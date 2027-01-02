#include "ui/dialogs/PatternBrowserDialog.h"

#include <algorithm>

#include <QApplication>
#include <QColor>
#include <QDir>
#include <QDirIterator>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QInputDialog>
#include <QSaveFile>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QCollator>
#include <QRegularExpression>
#include <QSortFilterProxyModel>
#include <QPushButton>
#include <QSplitter>
#include <QTreeView>
#include <QVBoxLayout>
#include <QSignalBlocker>

#include "editor/HexagonGrid.h"
#include "format/map/Map.h"
#include "pattern/PatternLibrary.h"
#include "pattern/PatternProjectCompatibility.h"
#include "pattern/PatternSerializer.h"
#include "pattern/PatternThumbnail.h"
#include "resource/GameResources.h"
#include "project/Project.h"
#include "resource/MapCompleteness.h"
#include "resource/ResourcePaths.h"
#include "ui/theme/ThemeManager.h"
#include "ui/QtDialogs.h"

namespace geck {

namespace {
    constexpr int THUMBNAIL_SIZE = 96;
    constexpr int PATH_ROLE = Qt::UserRole + 1;
    constexpr int FOLDER_ROLE = Qt::UserRole + 2;  ///< a subfolder's tile: the folder it opens
    constexpr int MISSING_ROLE = Qt::UserRole + 3; ///< how many of the stamp's references this resource set can't resolve

    /// What a stamp that can't be drawn whole is told by: the Restoration Project's art, where it isn't mounted.
    QString missingNote(std::size_t missing, resource::GameResources& resources) {
        QString note = QString("%1 of its pieces are art this game doesn't have.").arg(missing);
        if (!resource::restorationProjectMounted(resources.files().mounts())) {
            note += " It was made with the Restoration Project Unofficial, which isn't installed here: without it "
                    "those pieces are missing, and some of Fallout 2's own art shows as red UNUSED ART boxes.";
        }
        return note;
    }

    /// The stamp library's own layout (resources/stamps/README.md): these top folders are in Fallout
    /// 2's numbers, the map's own; every other one was cut from another game.
    const QStringList& ownNumbersFolders() {
        static const QStringList folders{ QStringLiteral("Fallout 2"), QStringLiteral("HogLord Props") };
        return folders;
    }

    bool holdsStamps(const QString& folder) {
        return QDirIterator(folder, { QStringLiteral("*.json") }, QDir::Files, QDirIterator::Subdirectories).hasNext();
    }

    QString bundledSourceGameKey(const QString& folderName) {
        const QString key = folderName.trimmed().toLower();
        if (key == QStringLiteral("fallout 1") || key == QStringLiteral("fallout1")) return QStringLiteral("fallout1");
        if (key == QStringLiteral("fallout 2") || key == QStringLiteral("fallout2")
            || key == QStringLiteral("hoglord props")) return QStringLiteral("fallout2");
        if (key == QStringLiteral("fallout sonora") || key == QStringLiteral("sonora")
            || key == QStringLiteral("falloutsonora")) return QStringLiteral("sonora");
        if (key == QStringLiteral("fallout nevada") || key == QStringLiteral("nevada")
            || key == QStringLiteral("falloutnevada")) return QStringLiteral("nevada");
        return {};
    }

    /// The stamp library's order: by name, with numbers read as numbers ("#3" before "#13").
    bool libraryLess(const QString& left, const QString& right) {
        static const QCollator collator = [] {
            QCollator c;
            c.setNumericMode(true);
            c.setCaseSensitivity(Qt::CaseInsensitive);
            return c;
        }();
        return collator.compare(left, right) < 0;
    }

    class LibraryOrder final : public QSortFilterProxyModel {
    public:
        using QSortFilterProxyModel::QSortFilterProxyModel;

    protected:
        bool lessThan(const QModelIndex& left, const QModelIndex& right) const override {
            return libraryLess(left.data().toString(), right.data().toString());
        }
    };

    /// The folder a converted stamp goes in, under Custom: "From <game>", without the characters a
    /// Windows folder name can't hold (gecko_assets.py stamp-convert names it the same way).
    QString convertedFolder(const QString& label) {
        return "From " + QString(label).remove(QRegularExpression(R"([<>:"/\\|?*])")).trimmed();
    }

    std::optional<pattern::Pattern> loadPattern(const QString& path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return std::nullopt;
        }
        return pattern::PatternSerializer::deserialize(file.readAll());
    }

    QString lowerKey(QString value) {
        return value.trimmed().toLower();
    }

    QString unavailableProjectNote(std::size_t missing) {
        return QString("%1 resource reference(s) are unavailable in this project's effective resources. "
                       "The stamp cannot be placed until the required target/dependency resources are present.")
            .arg(static_cast<qulonglong>(missing));
    }

    bool relativePathWithin(const std::filesystem::path& root,
        const std::filesystem::path& path, std::filesystem::path& relative) {
        relative = path.lexically_relative(root);
        if (relative.empty() || relative.is_absolute()) return false;
        for (const auto& part : relative) {
            if (part == "..") return false;
        }
        return true;
    }
} // namespace

PatternBrowserDialog::PatternBrowserDialog(resource::GameResources& resources, QWidget* parent)
    : QDialog(parent)
    , _resources(resources)
    , _hexgrid(std::make_unique<HexagonGrid>()) {
    setWindowTitle("Pattern Library");
    resize(720, 480);

    const QString root = pattern::PatternLibrary::rootDir();

    _folderModel = new QFileSystemModel(this);
    _folderModel->setRootPath(root);
    _folderModel->setFilter(QDir::Dirs | QDir::NoDotAndDotDot);

    _folderOrder = new LibraryOrder(this);
    _folderOrder->setSourceModel(_folderModel);
    _folderOrder->sort(0);
    _folderTree = new QTreeView(this);
    _folderTree->setModel(_folderOrder);
    _folderTree->setRootIndex(_folderOrder->mapFromSource(_folderModel->index(root)));
    _folderTree->setHeaderHidden(true);
    for (int column = 1; column < _folderModel->columnCount(); ++column) {
        _folderTree->hideColumn(column); // show names only, not size/type/date
    }

    _grid = new QListWidget(this);
    _grid->setViewMode(QListView::IconMode);
    _grid->setIconSize(QSize(THUMBNAIL_SIZE, THUMBNAIL_SIZE));
    _grid->setGridSize(QSize(THUMBNAIL_SIZE + 24, THUMBNAIL_SIZE + 36));
    _grid->setResizeMode(QListView::Adjust);
    _grid->setMovement(QListView::Static);
    _grid->setWordWrap(true);

    // Left: the user's own stamps, then the ones that came with gecko, each a folder tree.
    auto* folders = new QWidget(this);
    _foldersLayout = new QVBoxLayout(folders);
    _foldersLayout->setContentsMargins(0, 0, 0, 0);
    auto* userStampsHeading = new QLabel("Your stamps", folders);
    userStampsHeading->setToolTip("In a project, user-library stamps are placeable only when their source-game and project provenance "
                                  "match the target/dependencies and all referenced resources are available.");
    _foldersLayout->addWidget(userStampsHeading);
    _foldersLayout->addWidget(_folderTree, 1);
    const QString bundled = pattern::PatternLibrary::bundledDir();
    if (!bundled.isEmpty()) {
        _bundledModel = new QFileSystemModel(this);
        _bundledModel->setRootPath(bundled);
        _bundledModel->setFilter(QDir::Dirs | QDir::NoDotAndDotDot);
        _bundledModel->setReadOnly(true);
        _bundledOrder = new LibraryOrder(this);
        _bundledOrder->setSourceModel(_bundledModel);
        _bundledOrder->sort(0);
        _bundledTree = new QTreeView(folders);
        _bundledTree->setObjectName("bundledStampsTree");
        _bundledTree->setModel(_bundledOrder);
        _bundledTree->setRootIndex(_bundledOrder->mapFromSource(_bundledModel->index(bundled)));
        _bundledTree->setHeaderHidden(true);
        for (int column = 1; column < _bundledModel->columnCount(); ++column) {
            _bundledTree->hideColumn(column);
        }
        auto* heading = new QLabel("Came with M.U.C.K.", folders);
        heading->setToolTip("A stamp contains numeric resource IDs, not pictures. In a project, only matching target-game stamps "
                            "with available target/dependency resources can be placed; other games are reference-only.");
        _foldersLayout->addWidget(heading);
        _foldersLayout->addWidget(_bundledTree, 2);
        connect(_bundledTree->selectionModel(), &QItemSelectionModel::currentChanged,
            this, [this](const QModelIndex& current, const QModelIndex&) { onBundledFolderSelected(current); });
    }

    auto* splitter = new QSplitter(this);
    splitter->addWidget(folders);
    splitter->addWidget(_grid);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);

    auto* importButton = new QPushButton("Import…", this);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    buttons->addButton(importButton, QDialogButtonBox::ActionRole);

    _gameNote = new QLabel(this);
    _gameNote->setWordWrap(true);
    _gameNote->setVisible(false);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(_gameNote);
    layout->addWidget(splitter, 1);
    layout->addWidget(buttons);

    connect(_folderTree->selectionModel(), &QItemSelectionModel::currentChanged,
        this, [this](const QModelIndex& current, const QModelIndex&) { onFolderSelected(current); });
    connect(_grid, &QListWidget::itemActivated, this, &PatternBrowserDialog::onPatternActivated);
    connect(importButton, &QPushButton::clicked, this, &PatternBrowserDialog::onImport);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // Open on the user's own patterns. The tree lists folders only, so the root itself can't be
    // picked; selecting Custom also stops the tree defaulting to its first (library) folder.
    const QModelIndex custom = _folderOrder->mapFromSource(_folderModel->index(pattern::PatternLibrary::customDir()));
    if (custom.isValid()) {
        _folderTree->setCurrentIndex(custom); // currentChanged fills the grid
        _folderTree->scrollTo(custom);
    } else {
        populateGrid(root, &_resources);
    }

    // Someone with no stamps of their own yet opens on Fallout 2's that came with gecko, its folders
    // showing, rather than on an empty Custom folder.
    if (_bundledTree && !holdsStamps(root)) {
        const QModelIndex start = _bundledOrder->mapFromSource(
            _bundledModel->index(QDir(pattern::PatternLibrary::bundledDir()).filePath(ownNumbersFolders().front())));
        if (start.isValid()) {
            _bundledTree->expand(start);
            _bundledTree->setCurrentIndex(start); // currentChanged fills the grid with its folders
        }
    }
}

void PatternBrowserDialog::setOtherGames(StampGamesProvider games, GameResourcesProvider resources) {
    _stampGames = std::move(games);
    _gameResources = std::move(resources);
    _games.reset();
}

bool PatternBrowserDialog::setProjectContext(const project::Project& project) {
    if (_project == &project && _projectTree != nullptr) return true;

    const std::filesystem::path projectRoot = project.workspace().rootPath();
    const std::filesystem::path editorRoot = project.workspace().editorDataPath();
    const std::filesystem::path patternsRoot = editorRoot / "patterns";
    const std::filesystem::path customRoot = patternsRoot / "Custom";
    if (!project.workspace().isSafeContentPath(customRoot)) {
        QtDialogs::showWarning(this, "Project Patterns",
            "The project's private pattern folder resolves outside its workspace and cannot be used.");
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(customRoot, ec);
    if (ec) {
        QtDialogs::showWarning(this, "Project Patterns",
            QString("Could not create the project's pattern folder: %1").arg(QString::fromStdString(ec.message())));
        return false;
    }
    const auto canonicalProjectRoot = std::filesystem::canonical(projectRoot, ec);
    if (ec) {
        QtDialogs::showWarning(this, "Project Patterns", "The project workspace could not be resolved safely.");
        return false;
    }
    ec.clear();
    const auto canonicalEditorRoot = std::filesystem::canonical(editorRoot, ec);
    if (ec) {
        QtDialogs::showWarning(this, "Project Patterns", "The project's private editor-data folder could not be resolved safely.");
        return false;
    }
    ec.clear();
    const auto canonicalPatternsRoot = std::filesystem::canonical(patternsRoot, ec);
    if (ec) {
        QtDialogs::showWarning(this, "Project Patterns", "The project's pattern folder could not be resolved safely.");
        return false;
    }
    ec.clear();
    const auto canonicalCustomRoot = std::filesystem::canonical(customRoot, ec);
    std::filesystem::path relativeEditor;
    std::filesystem::path relativePatterns;
    std::filesystem::path relativeCustom;
    if (ec || !relativePathWithin(canonicalProjectRoot, canonicalEditorRoot, relativeEditor)
        || relativeEditor.generic_string() != ".muck"
        || !relativePathWithin(canonicalEditorRoot, canonicalPatternsRoot, relativePatterns)
        || relativePatterns.generic_string() != "patterns"
        || !relativePathWithin(canonicalPatternsRoot, canonicalCustomRoot, relativeCustom)
        || relativeCustom.generic_string() != "Custom") {
        QtDialogs::showWarning(this, "Project Patterns",
            "The project's pattern folder resolves outside its private .muck data directory.");
        return false;
    }
    _project = &project;
    _projectPatternsRoot = canonicalPatternsRoot;

    _projectModel = new QFileSystemModel(this);
    _projectModel->setRootPath(QString::fromStdString(canonicalPatternsRoot.string()));
    _projectModel->setFilter(QDir::Dirs | QDir::NoDotAndDotDot);
    _projectOrder = new LibraryOrder(this);
    _projectOrder->setSourceModel(_projectModel);
    _projectOrder->sort(0);
    _projectTree = new QTreeView(this);
    _projectTree->setObjectName(QStringLiteral("projectPatternsTree"));
    _projectTree->setModel(_projectOrder);
    _projectTree->setRootIndex(_projectOrder->mapFromSource(_projectModel->index(QString::fromStdString(canonicalPatternsRoot.string()))));
    _projectTree->setHeaderHidden(true);
    for (int column = 1; column < _projectModel->columnCount(); ++column) {
        _projectTree->hideColumn(column);
    }
    auto* projectHeading = new QLabel("This Project", parentWidget());
    projectHeading->setToolTip("Private project stamps. They are checked against Project + Target & Dependencies before placement.");
    _foldersLayout->insertWidget(0, projectHeading);
    _foldersLayout->insertWidget(1, _projectTree, 2);
    connect(_projectTree->selectionModel(), &QItemSelectionModel::currentChanged,
        this, [this](const QModelIndex& current, const QModelIndex&) { onProjectFolderSelected(current); });

    const QString customPath = QString::fromStdString(canonicalCustomRoot.string());
    const QModelIndex custom = _projectOrder->mapFromSource(_projectModel->index(customPath));
    if (custom.isValid()) {
        _projectTree->setCurrentIndex(custom);
        _projectTree->scrollTo(custom);
    }
    // QFileSystemModel may not have populated the nested Custom index yet. Do not leave
    // the dialog showing the global library while this project is active.
    populateGrid(customPath, &_resources);
    return true;
}

bool PatternBrowserDialog::isSafeProjectPatternPath(const std::filesystem::path& path) const {
    if (_project == nullptr || _projectPatternsRoot.empty()) return false;
    std::error_code ec;
    const auto canonical = std::filesystem::weakly_canonical(path, ec);
    if (ec) return false;
    const auto canonicalRoot = std::filesystem::weakly_canonical(_projectPatternsRoot, ec);
    if (ec) return false;
    if (canonical != canonicalRoot) {
        std::filesystem::path relative;
        if (!relativePathWithin(canonicalRoot, canonical, relative)) return false;
    }
    return _project->workspace().isSafeContentPath(canonical);
}

std::optional<PatternBrowserDialog::StampGame> PatternBrowserDialog::bundledGame(const QString& folder) {
    const QString bundled = pattern::PatternLibrary::bundledDir();
    if (bundled.isEmpty()) {
        return std::nullopt;
    }
    const QString below = QDir(bundled).relativeFilePath(QFileInfo(folder).canonicalFilePath());
    const QString top = below.section('/', 0, 0);
    if (top.isEmpty() || top == "." || top == ".." || ownNumbersFolders().contains(top, Qt::CaseInsensitive)) {
        return std::nullopt;
    }
    if (_stampGames && !_games) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        _games = _stampGames();
        QApplication::restoreOverrideCursor();
    }
    if (_games && !_games->empty()) {
        if (const auto found = _games->find(top); found != _games->end()) {
            return found->second;
        }
        return std::nullopt;
    }
    // No answer from the mod tools (there are none, or Python isn't there to run them). Drawn with
    // this game's data these stamps would show, and stamp, the wrong pieces.
    return StampGame{ QString(), top, false,
        "the map workflow, which converts them, isn't set up here (it needs Python 3.10 or newer: run "
        "python setup.py in the workflow folder beside MUCK.exe)" };
}

PatternBrowserDialog::~PatternBrowserDialog() = default;

void PatternBrowserDialog::onFolderSelected(const QModelIndex& index) {
    if (index.isValid()) {
        if (_bundledTree) {
            const QSignalBlocker block(_bundledTree->selectionModel());
            _bundledTree->clearSelection();
            _bundledTree->setCurrentIndex({});
        }
        if (_projectTree) {
            const QSignalBlocker block(_projectTree->selectionModel());
            _projectTree->clearSelection();
            _projectTree->setCurrentIndex({});
        }
        _currentGame.reset();
        _gameNote->setVisible(false);
        populateGrid(_folderModel->filePath(_folderOrder->mapToSource(index)), &_resources);
    }
}

void PatternBrowserDialog::onProjectFolderSelected(const QModelIndex& index) {
    if (!index.isValid()) return;
    const QString folder = _projectModel->filePath(_projectOrder->mapToSource(index));
    if (!isSafeProjectPatternPath(std::filesystem::path(folder.toStdString()))) {
        QtDialogs::showWarning(this, "Project Patterns",
            "This folder resolves outside the project's private .muck/patterns directory and cannot be browsed.");
        return;
    }
    const QSignalBlocker folderBlock(_folderTree->selectionModel());
    _folderTree->clearSelection();
    _folderTree->setCurrentIndex({});
    if (_bundledTree) {
        const QSignalBlocker bundledBlock(_bundledTree->selectionModel());
        _bundledTree->clearSelection();
        _bundledTree->setCurrentIndex({});
    }
    _currentGame.reset();
    _gameNote->setVisible(false);
    populateGrid(folder, &_resources);
}

void PatternBrowserDialog::onBundledFolderSelected(const QModelIndex& index) {
    if (!index.isValid()) {
        return;
    }
    const QSignalBlocker block(_folderTree->selectionModel());
    _folderTree->clearSelection();
    _folderTree->setCurrentIndex({});
    if (_projectTree) {
        const QSignalBlocker projectBlock(_projectTree->selectionModel());
        _projectTree->clearSelection();
        _projectTree->setCurrentIndex({});
    }
    const QString folder = _bundledModel->filePath(_bundledOrder->mapToSource(index));
    _currentGame = bundledGame(folder);

    const QString bundled = pattern::PatternLibrary::bundledDir();
    const QString below = QDir(bundled).relativeFilePath(QFileInfo(folder).canonicalFilePath());
    const QString top = below.section('/', 0, 0);
    QString sourceGameKey = bundledSourceGameKey(top);
    if (sourceGameKey.isEmpty()) {
        sourceGameKey = _currentGame && !_currentGame->id.isEmpty()
            ? lowerKey(_currentGame->id) : lowerKey(top);
    }

    const bool targetSource = _project != nullptr
        && lowerKey(QString::fromUtf8(_project->targetProfile().sourceGameKey.data(),
            static_cast<qsizetype>(_project->targetProfile().sourceGameKey.size()))) == sourceGameKey;
    resource::GameResources* resources = nullptr;
    _currentReferenceOnly = false;
    if (!_project || targetSource) {
        resources = targetSource || !_currentGame ? &_resources
            : (_currentGame->available && _gameResources ? _gameResources(_currentGame->id, _currentGame->label) : nullptr);
    } else {
        _currentReferenceOnly = true;
        resources = _currentGame && _currentGame->available && _gameResources
            ? _gameResources(_currentGame->id, _currentGame->label) : nullptr;
    }

    if (_project && targetSource) {
        _gameNote->setText(QString("Stamps from %1 match this project's target and are checked against "
                                   "Project + Target & Dependencies resources.")
            .arg(_currentGame ? _currentGame->label : top));
        _gameNote->setVisible(true);
    } else if (_project) {
        const QString label = _currentGame ? _currentGame->label : top;
        const QString why = _currentGame && !_currentGame->available
            ? _currentGame->why : QStringLiteral("this source game is not the active project target");
        _gameNote->setText(QString("Reference only: stamps from %1 are shown with their own game data. "
                                   "They cannot be placed directly into this project. %2")
            .arg(label, why));
        _gameNote->setVisible(true);
    } else if (_currentGame) {
        _gameNote->setText(resources
                ? QString("Stamps from %1, drawn with its own data. Picking one copies it into your stamps (Custom > "
                          "%2) with its pieces brought into your mod, so it stamps the same in your game.")
                      .arg(_currentGame->label, convertedFolder(_currentGame->label))
                : QString("Stamps from %1, which is in another game's numbers: %2.")
                      .arg(_currentGame->label, _currentGame->available ? QString("it couldn't be read") : _currentGame->why));
        _gameNote->setVisible(true);
    } else {
        _gameNote->setVisible(false);
    }
    populateGrid(folder, resources, sourceGameKey, _currentReferenceOnly);
}

void PatternBrowserDialog::populateGrid(const QString& folder, resource::GameResources* resources,
    const QString& sourceGameKey, bool referenceOnly) {
    _currentFolder = folder;
    _currentSourceGameKey = sourceGameKey;
    _currentReferenceOnly = referenceOnly;
    _grid->clear();

    const std::filesystem::path folderPath(folder.toStdString());
    std::filesystem::path projectFolderRelative;
    const bool privateProjectFolder = _project != nullptr && !_projectPatternsRoot.empty()
        && relativePathWithin(_projectPatternsRoot, folderPath, projectFolderRelative);
    if (privateProjectFolder && !isSafeProjectPatternPath(folderPath)) {
        QtDialogs::showWarning(this, "Project Patterns",
            "This folder no longer resolves safely inside the project's private .muck/patterns directory.");
        return;
    }

    const QDir dir(folder);
    QStringList subfolders = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    std::sort(subfolders.begin(), subfolders.end(), libraryLess);
    const QIcon folderIcon = QFileIconProvider().icon(QFileIconProvider::Folder);
    for (const QString& name : subfolders) {
        auto* item = new QListWidgetItem(folderIcon, name, _grid);
        item->setData(FOLDER_ROLE, dir.filePath(name));
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);
        item->setToolTip("Double-click to open this folder");
    }

    QStringList files = dir.entryList({ QStringLiteral("*.json") }, QDir::Files);
    const bool judge = resources != nullptr && resources->files().exists(std::string(ResourcePaths::Lst::SCENERY));
    std::sort(files.begin(), files.end(), libraryLess);
    for (const QString& file : files) {
        const QString path = dir.filePath(file);
        if (privateProjectFolder && !isSafeProjectPatternPath(std::filesystem::path(path.toStdString()))) {
            // A JSON symlink must not pull a stamp from outside the project's private library.
            continue;
        }
        auto stamp = loadPattern(path);
        if (!stamp.has_value()) continue;

        if (_project && !stamp->origin && !sourceGameKey.isEmpty()) {
            stamp->origin = pattern::PatternOrigin{ sourceGameKey.toStdString(), {}, {}, {} };
        }
        const bool sourceFolderConflict = _project && !sourceGameKey.isEmpty() && stamp->origin
            && lowerKey(QString::fromStdString(stamp->origin->sourceGameKey)) != lowerKey(sourceGameKey);
        pattern::ProjectPatternCompatibility compatibility = _project
            ? pattern::checkProjectPatternCompatibility(*stamp, _project->descriptor())
            : pattern::ProjectPatternCompatibility{ pattern::ProjectPatternCompatibilityStatus::Compatible, {} };
        if (sourceFolderConflict) {
            compatibility = { pattern::ProjectPatternCompatibilityStatus::InvalidOriginMetadata,
                "The stamp's source-game metadata conflicts with the bundled folder it is stored in. "
                "Its numeric IDs cannot be interpreted safely." };
        }

        auto* item = new QListWidgetItem(QFileInfo(file).completeBaseName(), _grid);
        item->setData(PATH_ROLE, path);
        item->setTextAlignment(Qt::AlignHCenter | Qt::AlignTop);

        std::size_t unavailable = 0;
        if (_project) {
            if (!compatibility.compatible()) {
                item->setForeground(QColor(ui::theme::colors::WARNING));
                item->setToolTip(QString::fromStdString(compatibility.message));
            } else if (!referenceOnly && resources != nullptr) {
                unavailable = pattern::unavailableProjectPatternReferences(*stamp, *resources);
                if (unavailable > 0) {
                    item->setForeground(QColor(ui::theme::colors::WARNING));
                    item->setToolTip(unavailableProjectNote(unavailable));
                }
            }
        } else if (resources != nullptr) {
            unavailable = judge ? missingPieces(*stamp, *resources) : 0;
            if (unavailable > 0) {
                item->setForeground(QColor(ui::theme::colors::WARNING));
                item->setToolTip(missingNote(unavailable, *resources));
            }
        }
        if (unavailable > 0) {
            item->setData(MISSING_ROLE, static_cast<qulonglong>(unavailable));
        }

        if (resources == nullptr) continue;
        if (_project && sourceFolderConflict) continue;
        if (_project && !referenceOnly && !compatibility.compatible()) continue;
        if (_project && !referenceOnly && unavailable > 0) continue;
        // Reference-only previews use the source game's own isolated resource set. They are never
        // used for placement in a project with a different target.
        const QPixmap thumbnail = pattern::PatternThumbnail::forPattern(
            *stamp, path, *resources, *_hexgrid, THUMBNAIL_SIZE);
        if (!thumbnail.isNull()) item->setIcon(QIcon(thumbnail));
    }
}

std::size_t PatternBrowserDialog::missingPieces(const pattern::Pattern& pattern, resource::GameResources& resources) {
    std::size_t missing = 0;
    for (const auto& variant : pattern.variants) {
        for (const auto& object : variant.objects) {
            missing += resource::objectArtDraws(resources, object.frmPid) ? 0 : 1;
        }
        for (const auto* layer : { &variant.floor, &variant.roof }) {
            for (const auto& tile : *layer) {
                missing += resource::tileDraws(resources, tile.tileId) ? 0 : 1;
            }
        }
    }
    return missing;
}

void PatternBrowserDialog::onPatternActivated(QListWidgetItem* item) {
    if (item == nullptr) {
        return;
    }
    if (const QString folder = item->data(FOLDER_ROLE).toString(); !folder.isEmpty()) {
        openFolder(folder);
        return;
    }
    const QString path = item->data(PATH_ROLE).toString();
    auto pattern = loadPattern(path);
    if (!pattern.has_value()) {
        return;
    }
    if (_project) {
        if (!pattern->origin && !_currentSourceGameKey.isEmpty()) {
            pattern->origin = pattern::PatternOrigin{ _currentSourceGameKey.toStdString(), {}, {}, {} };
        }
        if (!_currentSourceGameKey.isEmpty() && pattern->origin
            && lowerKey(QString::fromStdString(pattern->origin->sourceGameKey)) != lowerKey(_currentSourceGameKey)) {
            QtDialogs::showInfo(this, "Stamp Origin Conflict",
                "The stamp's source-game metadata conflicts with its bundled folder. Its numeric IDs cannot be interpreted safely.");
            return;
        }
        const auto compatibility = pattern::checkProjectPatternCompatibility(*pattern, _project->descriptor());
        if (!compatibility.compatible()) {
            QtDialogs::showInfo(this, "Pattern Not Compatible With Project",
                QString::fromStdString(compatibility.message));
            return;
        }
        if (_currentReferenceOnly) {
            QtDialogs::showInfo(this, "Reference Stamp",
                "This stamp is shown for reference using its source game's resources. It must be imported and "
                "validated against the active project before it can be placed.");
            return;
        }
        if (const qulonglong missing = item->data(MISSING_ROLE).toULongLong(); missing > 0) {
            QtDialogs::showWarning(this, "Project Resources Missing", unavailableProjectNote(static_cast<std::size_t>(missing)));
            return;
        }
        _selected = std::move(pattern);
        _selectedPath = path;
        _selectedGame.clear();
        accept();
        return;
    }
    if (const qulonglong missing = item->data(MISSING_ROLE).toULongLong(); missing > 0) {
        if (!QtDialogs::showQuestion(this, "Pattern Library",
                missingNote(missing, _resources) + "\n\nStamp it anyway?")) {
            return;
        }
    }
    QString game = _currentGame ? _currentGame->id : QString();
    if (_currentGame && !_currentGame->available) {
        // Right as it is only for someone editing that game itself; in any other it can't be converted.
        if (!QtDialogs::showQuestion(this, "Pattern Library",
                QString("This stamp is in %1's numbers, and %1 isn't set up here: %2.\n\n"
                        "Stamp it as it is? That is only right while the game you are editing is %1 itself; "
                        "in any other game it places the wrong pieces.")
                    .arg(_currentGame->label, _currentGame->why))) {
            return;
        }
        game.clear(); // as it is: nothing to convert
    }
    _selected = std::move(pattern);
    _selectedPath = path;
    _selectedGame = game;
    accept();
}

void PatternBrowserDialog::openFolder(const QString& path) {
    const QString bundled = pattern::PatternLibrary::bundledDir();
    const QString cleanPath = QDir::cleanPath(path);
    const QString projectPatternsPath = QString::fromStdString(_projectPatternsRoot.string());
    const bool projectFolder = _projectTree && !projectPatternsPath.isEmpty()
        && (cleanPath == projectPatternsPath
            || cleanPath.startsWith(projectPatternsPath + QDir::separator(), Qt::CaseInsensitive));
    if (projectFolder && !isSafeProjectPatternPath(std::filesystem::path(path.toStdString()))) {
        QtDialogs::showWarning(this, "Project Patterns",
            "This folder resolves outside the project's private .muck/patterns directory and cannot be browsed.");
        return;
    }
    const bool came = _bundledTree && !bundled.isEmpty()
        && QFileInfo(path).canonicalFilePath().startsWith(bundled + '/', Qt::CaseInsensitive);
    QTreeView* tree = projectFolder ? _projectTree : (came ? _bundledTree : _folderTree);
    QFileSystemModel* files = projectFolder ? _projectModel : (came ? _bundledModel : _folderModel);
    QSortFilterProxyModel* order = projectFolder ? _projectOrder : (came ? _bundledOrder : _folderOrder);
    const QModelIndex index = order->mapFromSource(files->index(path));
    if (!index.isValid()) {
        populateGrid(path, projectFolder || !came ? &_resources : nullptr);
        return;
    }
    tree->expand(index.parent());
    tree->setCurrentIndex(index); // currentChanged fills the grid
    tree->scrollTo(index);
}

void PatternBrowserDialog::onImport() {
    const QString source = QFileDialog::getOpenFileName(
        this, "Import Pattern", QString(), "M.U.C.K. Pattern (*.json)");
    if (source.isEmpty()) {
        return;
    }
    auto imported = loadPattern(source);
    if (!imported.has_value()) {
        QtDialogs::showWarning(this, "Import Pattern", "The selected file is not a valid M.U.C.K. pattern.");
        return;
    }

    QString targetDirectory = _currentFolder;
    if (_project) {
        targetDirectory = QString::fromStdString(
            (_project->workspace().editorDataPath() / "patterns" / "Custom").string());
        const QModelIndex custom = _projectOrder->mapFromSource(_projectModel->index(targetDirectory));
        if (custom.isValid()) {
            _projectTree->setCurrentIndex(custom);
            _projectTree->scrollTo(custom);
        }

        // Version-1 and otherwise unprovenanced stamps are readable, but their numeric IDs
        // cannot be assumed to belong to the active project. Let the user explicitly identify
        // a base-game namespace; this labels provenance but does not convert or remap IDs.
        if (!imported->origin) {
            const QStringList labels{
                QStringLiteral("Fallout 1"),
                QStringLiteral("Fallout 2"),
                QStringLiteral("Fallout Sonora"),
                QStringLiteral("Fallout Nevada"),
                QStringLiteral("Unknown / leave unverified"),
            };
            const QString defaultLabel = labels.back();
            bool accepted = false;
            const QString selected = QInputDialog::getItem(
                this, "Identify Stamp Source Game",
                "Import copies only this JSON file; it does not import game data or convert/remap IDs. "
                "Choose a base game only when you know every numeric PRO, art and tile ID belongs to that game's "
                "unmodified base resources. If the stamp uses a mod, project or dependency resource, or you are unsure, "
                "leave it Unknown. Unknown stamps remain reference-only in this project.",
                labels, labels.indexOf(defaultLabel), false, &accepted);
            if (!accepted) return;

            const QStringList keys{
                QStringLiteral("fallout1"), QStringLiteral("fallout2"),
                QStringLiteral("sonora"), QStringLiteral("nevada"), QString()
            };
            const int selectedIndex = labels.indexOf(selected);
            if (selectedIndex >= 0 && selectedIndex < 4) {
                imported->origin = pattern::PatternOrigin{ keys[selectedIndex].toStdString(), {}, {}, {} };
                imported->version = pattern::Pattern::CURRENT_VERSION;
            }
        }
    } else {
        // Outside a project, importing from a bundled tree routes the file to the user's
        // global Custom collection, preserving the pre-project workflow.
        const QString bundled = pattern::PatternLibrary::bundledDir();
        if (!bundled.isEmpty()
            && QFileInfo(_currentFolder).canonicalFilePath().startsWith(bundled, Qt::CaseInsensitive)) {
            targetDirectory = pattern::PatternLibrary::customDir();
            const QModelIndex custom = _folderOrder->mapFromSource(_folderModel->index(targetDirectory));
            if (custom.isValid()) {
                _folderTree->setCurrentIndex(custom);
                _folderTree->scrollTo(custom);
            }
        }
    }

    if (_project) {
        const std::filesystem::path privatePatternDirectory(targetDirectory.toStdString());
        if (!isSafeProjectPatternPath(privatePatternDirectory)) {
            QtDialogs::showWarning(this, "Import Pattern",
                "The project's private pattern folder no longer resolves safely inside the workspace.");
            return;
        }
    }

    const QString target = QDir(targetDirectory).filePath(QFileInfo(source).fileName());
    const QString sourceCanonical = QFileInfo(source).canonicalFilePath();
    const QString targetCanonical = QFileInfo(target).canonicalFilePath();
    const bool sameFile = !sourceCanonical.isEmpty() && sourceCanonical == targetCanonical;
    if (!sameFile && QFileInfo::exists(target)) {
        QtDialogs::showWarning(this, "Import Pattern",
            "A pattern with that filename already exists. The existing file was not overwritten.");
        return;
    }

    QSaveFile output(target);
    if (!output.open(QIODevice::WriteOnly)) {
        QtDialogs::showWarning(this, "Import Pattern", "The pattern could not be written to the selected library folder.");
        return;
    }
    const QByteArray serialized = pattern::PatternSerializer::serialize(*imported);
    if (output.write(serialized) != serialized.size() || !output.commit()) {
        QtDialogs::showWarning(this, "Import Pattern", "The pattern could not be saved completely.");
        return;
    }

    _gameNote->setVisible(false);
    populateGrid(targetDirectory, &_resources);
    if (_project) {
        const auto compatibility = pattern::checkProjectPatternCompatibility(*imported, _project->descriptor());
        if (!compatibility.compatible()) {
            QtDialogs::showInfo(this, "Stamp Imported for Reference",
                "The pattern JSON was copied into this project's private library. No game resources were imported, "
                "and its numeric IDs were not converted or remapped. It remains reference-only until its origin "
                "and project/dependency compatibility can be verified.");
        } else {
            const std::size_t missing = pattern::unavailableProjectPatternReferences(*imported, _resources);
            if (missing > 0) {
                QtDialogs::showInfo(this, "Stamp Imported - Resources Missing",
                    QString("The pattern JSON was copied, but %1 prototype/art/tile reference(s) are not available "
                            "in Project + Target & Dependencies. No game resources were imported; the stamp cannot "
                            "be placed until those references are provided.").arg(static_cast<qulonglong>(missing)));
            }
        }
    }
}

} // namespace geck
