#include "ObjectPalettePanel.h"
#include "format/msg/Msg.h"
#include "format/map/Map.h"
#include "format/lst/Lst.h"
#include "format/pro/Pro.h"
#include "fission/FissionIds.h"
#include "resource/GameResources.h"
#include "util/Constants.h"
#include "util/ColorUtils.h"
#include "util/ProHelper.h"
#include "ui/FrmThumbnailGenerator.h"
#include "ui/common/BaseWidget.h"
#include "ui/dragdrop/MimeTypes.h"
#include "ui/theme/ThemeManager.h"
#include "ui/QtDialogs.h"

#include <QPainter>
#include <QMouseEvent>
#include <QApplication>
#include <QByteArray>
#include <QStyle>
#include <QFileInfo>
#include <QDir>
#include <SFML/Graphics.hpp>
#include <spdlog/spdlog.h>
#include <QStandardItemModel>

#include <algorithm>
#include <set>
#include <string_view>

namespace geck {
namespace {

std::string lowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : static_cast<char>(ch);
    });
    return value;
}

std::filesystem::path normalizedAbsolutePath(const std::filesystem::path& path)
{
    std::error_code ec;
    const auto canonical = std::filesystem::weakly_canonical(path, ec);
    return ec ? std::filesystem::absolute(path).lexically_normal() : canonical;
}

std::optional<std::filesystem::path> findChildIgnoreCase(
    const std::filesystem::path& parent,
    std::string_view wantedName)
{
    std::error_code ec;
    std::filesystem::directory_iterator it(parent, ec);
    if (ec) {
        return std::nullopt;
    }
    const std::string wanted = lowerAscii(std::string(wantedName));
    for (const auto& entry : it) {
        if (lowerAscii(entry.path().filename().string()) == wanted) {
            return entry.path();
        }
    }
    return std::nullopt;
}

struct ExternalReferenceLayout {
    std::filesystem::path groupRoot;
    std::vector<std::filesystem::path> layers;
};

ExternalReferenceLayout externalReferenceLayout(const std::filesystem::path& selectedPath)
{
    const std::filesystem::path selected = normalizedAbsolutePath(selectedPath);
    const std::filesystem::path parent = selected.parent_path();
    const std::string selectedName = lowerAscii(selected.filename().string());
    std::error_code ec;
    const bool selectedIsDirectory = std::filesystem::is_directory(selected, ec) && !ec;
    const bool selectedIsDat = lowerAscii(selected.extension().string()) == ".dat";

    const auto findLayer = [](const std::filesystem::path& directory, std::string_view name) {
        auto result = findChildIgnoreCase(directory, std::string(name) + ".dat");
        return result ? result : findChildIgnoreCase(directory, name);
    };
    const auto parentMaster = findLayer(parent, "master");
    const auto parentCritter = findLayer(parent, "critter");
    const auto parentData = findChildIgnoreCase(parent, "data");
    const bool parentHasGameArchives = parentMaster.has_value() || parentCritter.has_value();

    const auto ownMaster = selectedIsDirectory ? findLayer(selected, "master") : std::nullopt;
    const auto ownCritter = selectedIsDirectory ? findLayer(selected, "critter") : std::nullopt;
    const auto ownData = selectedIsDirectory ? findChildIgnoreCase(selected, "data") : std::nullopt;

    ExternalReferenceLayout layout;
    const auto appendUnique = [&layout](const std::filesystem::path& path) {
        const auto normalized = normalizedAbsolutePath(path);
        if (std::find(layout.layers.begin(), layout.layers.end(), normalized) == layout.layers.end()) {
            layout.layers.push_back(normalized);
        }
    };

    // A selected installation folder may contain the game's DAT archives and loose
    // data directory. Mount only those resource layers: mounting the installation root
    // itself would expose paths such as master.dat/proto/... instead of proto/....
    if (selectedIsDirectory && (ownMaster || ownCritter || ownData)) {
        layout.groupRoot = selected;
        if (ownMaster) appendUnique(*ownMaster);
        if (ownCritter) appendUnique(*ownCritter);
        if (ownData) appendUnique(*ownData);
        return layout;
    }

    // When a DAT, extracted master/critter folder, or loose data folder is selected,
    // collect its sibling game layers into one resolver context. A critter PRO needs
    // critters.lst (normally in master.dat) while its FRMs live in critter.dat.
    const bool selectedLooksLikeGameLayer = selectedIsDat
        || selectedName == "master.dat" || selectedName == "master"
        || selectedName == "critter.dat" || selectedName == "critter"
        || selectedName == "data";
    if (selectedLooksLikeGameLayer && parentHasGameArchives) {
        layout.groupRoot = parent;
        if (parentMaster) appendUnique(*parentMaster);

        if (selectedIsDirectory && selectedName != "master.dat" && selectedName != "master"
            && selectedName != "critter.dat" && selectedName != "critter" && selectedName != "data") {
            appendUnique(selected);
        }

        if (parentCritter) appendUnique(*parentCritter);
        if (parentData) appendUnique(*parentData);
        if (std::find(layout.layers.begin(), layout.layers.end(), selected) == layout.layers.end()) {
            appendUnique(selected);
        }
        return layout;
    }

    // Also recognize an extracted master folder renamed by the user when its sibling
    // critter.dat identifies the containing game installation.
    if (selectedIsDirectory && parentHasGameArchives) {
        layout.groupRoot = parent;
        if (parentMaster) appendUnique(*parentMaster);
        if (selectedName != "master.dat" && selectedName != "master" && selectedName != "data") {
            appendUnique(selected);
        }
        if (parentCritter) appendUnique(*parentCritter);
        if (parentData) appendUnique(*parentData);
        return layout;
    }

    // A standalone DAT with no sibling master/critter archive is its own reference source.
    layout.groupRoot = selected;
    appendUnique(selected);
    return layout;
}

} // namespace


ObjectPalettePanel::ObjectPalettePanel(resource::GameResources& resources, QWidget* parent)
    : BasePanel("Objects", parent)
    , _resources(resources) {
    setupUI();
    spdlog::debug("ObjectPalettePanel: Created object palette panel");
}

ObjectPalettePanel::~ObjectPalettePanel() {
    // The resource repository manages Pro object lifetime, not us
    spdlog::debug("ObjectPalettePanel: Clearing object lists before destruction");

    _objectsByCategory.clear();

    spdlog::debug("ObjectPalettePanel: Destructor completed");
}

std::vector<std::unique_ptr<ObjectInfo>>& ObjectPalettePanel::getObjectList(ObjectCategory category) {
    return _objectsByCategory[category];
}

const std::vector<std::unique_ptr<ObjectInfo>>& ObjectPalettePanel::getObjectList(ObjectCategory category) const {
    static const std::vector<std::unique_ptr<ObjectInfo>> empty;
    auto it = _objectsByCategory.find(category);
    if (it != _objectsByCategory.end()) {
        return it->second;
    }
    return empty;
}

void ObjectPalettePanel::setupUI() {
    _mainLayout = new QVBoxLayout(this);
    _mainLayout->setSpacing(ui::constants::SPACING_TIGHT);
    _mainLayout->setContentsMargins(ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN);

    setupSourceScopePicker();
    setupCategoryTabs();
    setupSearchControls();
    setupObjectView();

    _statusLabel = new QLabel("No objects loaded", this);
    _statusLabel->setStyleSheet(ui::theme::styles::italicSecondaryText());
    _mainLayout->addWidget(_statusLabel);

    _mainLayout->addStretch();
}


void ObjectPalettePanel::setupSourceScopePicker() {
    auto* row = new QHBoxLayout();
    row->addWidget(new QLabel("Source:", this));
    _sourceScopeCombo = new QComboBox(this);
    _sourceScopeCombo->setObjectName(QStringLiteral("sourceScopePicker"));
    _sourceScopeCombo->addItem("All Mounted Resources", QStringLiteral("all"));
    _sourceScopeCombo->addItem("Project", QStringLiteral("project"));
    _sourceScopeCombo->addItem("Target & Dependencies", QStringLiteral("target"));
    _sourceScopeCombo->setToolTip(
        "Choose whether the palette shows all mounted resources, only this project, or the active target and its dependencies.");
    connect(_sourceScopeCombo, &QComboBox::currentIndexChanged,
        this, &ObjectPalettePanel::onSourceScopeChanged);
    row->addWidget(_sourceScopeCombo, 1);
    _mainLayout->addLayout(row);
}

void ObjectPalettePanel::onSourceScopeChanged(int index) {
    if (!_sourceScopeCombo || index < 0) {
        return;
    }
    const QString scope = _sourceScopeCombo->itemData(index).toString();
    if (scope == _sourceScope) {
        return;
    }
    if (scope == QLatin1String("project") && _projectRoot.empty()) {
        const QSignalBlocker blocker(_sourceScopeCombo);
        _sourceScopeCombo->setCurrentIndex(_sourceScopeCombo->findData(_sourceScope));
        return;
    }

    _sourceScope = scope;
    _objectsByCategory.clear();
    clearObjectSelection();
    loadObjects();
}

void ObjectPalettePanel::rebuildTargetResources() {
    _targetResources = std::make_unique<resource::GameResources>();
    const auto normalized = [](const std::filesystem::path& path) {
        std::error_code ec;
        auto result = std::filesystem::weakly_canonical(path, ec);
        return ec ? std::filesystem::absolute(path).lexically_normal() : result;
    };
    const auto projectRoot = _projectRoot.empty() ? std::filesystem::path{} : normalized(_projectRoot);
    for (const auto& mount : _resources.files().mounts()) {
        if (!_projectRoot.empty() && mount.kind == resource::MountedSourceInfo::Kind::Directory
            && normalized(mount.sourcePath) == projectRoot) {
            continue;
        }
        _targetResources->files().addDataPath(mount.sourcePath);
    }
}

resource::GameResources& ObjectPalettePanel::activeResources() const {
    if (_sourceScope == QLatin1String("target") && _targetResources) {
        return *_targetResources;
    }
    return _resources;
}

bool ObjectPalettePanel::isProjectOwnedPath(const std::filesystem::path& path) const {
    if (_projectRoot.empty()) {
        return false;
    }
    const auto source = _resources.files().sourceInfo(path);
    if (!source || source->kind != resource::MountedSourceInfo::Kind::Directory) {
        return false;
    }
    std::error_code leftError;
    std::error_code rightError;
    auto root = std::filesystem::weakly_canonical(_projectRoot, leftError);
    auto mountedRoot = std::filesystem::weakly_canonical(source->sourcePath, rightError);
    if (leftError) root = std::filesystem::absolute(_projectRoot).lexically_normal();
    if (rightError) mountedRoot = std::filesystem::absolute(source->sourcePath).lexically_normal();
    return root == mountedRoot;
}

void ObjectPalettePanel::populateObjectSource(
    ObjectInfo& objectInfo,
    resource::GameResources& resources,
    const std::filesystem::path& vfsPath) const
{
    const auto source = resources.files().sourceInfo(vfsPath);
    objectInfo.sourceVfsPath = vfsPath;
    objectInfo.projectOwned = (&resources == &_resources) && isProjectOwnedPath(vfsPath);
    if (!source) {
        objectInfo.sourcePath = QString::fromStdString(vfsPath.generic_string());
        return;
    }

    std::string resolvedPath;
    if (source->kind == resource::MountedSourceInfo::Kind::Directory) {
        resolvedPath = (source->sourcePath / vfsPath).lexically_normal().string();
    } else {
        resolvedPath = source->sourcePath.string() + " :: " + vfsPath.generic_string();
    }
    objectInfo.sourcePath = QString::fromStdString(resolvedPath);
}

void ObjectPalettePanel::setOtherGameLayersProvider(GameLayersProvider layers) {
    _gameLayersProvider = std::move(layers);
}

bool ObjectPalettePanel::loadOtherGame(const QString& id, const QString& label) {
    QString error;
    std::vector<std::filesystem::path> layers;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    if (_gameLayersProvider) {
        if (auto gameData = _gameLayersProvider(id, &error)) {
            layers = std::move(gameData->layers);
        }
    }
    auto game = std::make_unique<resource::GameResources>();
    try {
        for (const auto& layer : layers) {
            game->files().addDataPath(layer);
        }
    } catch (const std::exception& e) {
        error = QString("Couldn't open %1's data: %2").arg(label, e.what());
    }
    QApplication::restoreOverrideCursor();

    if (error.isEmpty() && layers.empty()) {
        error = QString("The mod tools gave no data paths for %1.").arg(label);
    }
    if (error.isEmpty() && !game->files().exists("color.pal")) {
        error = QString("%1's data has no color.pal, so its pieces can't be drawn.").arg(label);
    }
    if (!error.isEmpty()) {
        QtDialogs::showWarning(this, "Other Game", error);
        return false;
    }
    spdlog::info("ObjectPalettePanel: loaded {} ({} data paths) for the other-game resource browser", label.toStdString(), layers.size());
    _otherGames[id] = std::move(game);
    _otherGameLayers[id] = std::move(layers);
    return true;
}

resource::GameResources* ObjectPalettePanel::otherGameResources(const QString& id, const QString& label) {
    if (!_otherGames.contains(id) && !loadOtherGame(id, label)) {
        return nullptr;
    }
    return _otherGames.at(id).get();
}

std::vector<std::filesystem::path> ObjectPalettePanel::otherGameLayers(const QString& id) const {
    const auto found = _otherGameLayers.find(id);
    return found != _otherGameLayers.end() ? found->second : std::vector<std::filesystem::path>{};
}

void ObjectPalettePanel::releaseOtherGames() {
    for (auto& [id, game] : _otherGames) {
        game->clearCaches(); // textures go while the GL context is still there
    }
    _otherGames.clear();
    _otherGameLayers.clear();
}

void ObjectPalettePanel::setupCategoryTabs() {
    _categoryTabs = new QTabWidget(this);

    _categoryTabs->addTab(new QWidget(), getCategoryDisplayName(ObjectCategory::ITEMS));
    _categoryTabs->addTab(new QWidget(), getCategoryDisplayName(ObjectCategory::SCENERY));
    _categoryTabs->addTab(new QWidget(), getCategoryDisplayName(ObjectCategory::CRITTERS));
    _categoryTabs->addTab(new QWidget(), getCategoryDisplayName(ObjectCategory::WALLS));
    _categoryTabs->addTab(new QWidget(), getCategoryDisplayName(ObjectCategory::MISC));

    connect(_categoryTabs, &QTabWidget::currentChanged, this, &ObjectPalettePanel::onCategoryChanged);

    _mainLayout->addWidget(_categoryTabs);
}

void ObjectPalettePanel::setupSearchControls() {
    _searchGroup = new QGroupBox("Filter", this);
    auto* searchLayout = new QHBoxLayout(_searchGroup);

    searchLayout->addWidget(new QLabel("Search:", this));
    _searchLineEdit = new QLineEdit(this);
    _searchLineEdit->setPlaceholderText("Enter object name...");
    _searchLineEdit->setClearButtonEnabled(true);
    searchLayout->addWidget(_searchLineEdit, 1);

    connect(_searchLineEdit, &QLineEdit::textChanged, this, &ObjectPalettePanel::onSearchTextChanged);

    _mainLayout->addWidget(_searchGroup);
}

void ObjectPalettePanel::setupObjectView() {
    _model = new ui::PaletteModel(this);
    _model->setObjectName(QStringLiteral("objectPaletteModel"));
    _model->setIconProvider([this](const ui::PaletteItem& item) {
        const ObjectInfo* info = getObjectInfo(item.engineIndex, _currentCategory);
        return info ? createObjectThumbnail(info, _currentCategory) : QPixmap();
    });
    // The view starts the drag; the model only supplies the payload the map drop handler expects.
    _model->setMimeProvider(ui::mime::GECK_OBJECT, [this](const ui::PaletteItem& item) {
        // No setText(): with no drag pixmap the platform falls back to showing the plain text, which
        // put "geck/object" next to the cursor. The custom type is what the map's drop handler reads.
        auto* payload = new QMimeData; // not `data`: QWidget has a member of that name (MSVC C4458)
        payload->setData(ui::mime::GECK_OBJECT,
            QByteArray::number(item.engineIndex) + "," + QByteArray::number(static_cast<int>(_currentCategory)));
        return payload;
    });

    _filter = new QSortFilterProxyModel(this);
    _filter->setSourceModel(_model);
    _filter->setFilterCaseSensitivity(Qt::CaseInsensitive);
    _filter->setFilterRole(ui::PaletteModel::LabelRole);

    // Caption each icon with the proto's engine name (protoDisplayName), falling back to its .pro
    // filename. Both halves are needed: the model supplies the text, the view the room for it.
    _model->setShowLabels(true);

    _objectView = new ui::PaletteView(OBJECT_SIZE, this);
    _objectView->setShowLabels(true);
    _objectView->setModel(_filter);
    _objectView->setDragEnabled(true);
    _objectView->setDragDropMode(QAbstractItemView::DragOnly);

    connect(_objectView->selectionModel(), &QItemSelectionModel::currentChanged, this,
        [this](const QModelIndex& current, const QModelIndex&) {
            if (current.isValid()) {
                onObjectClicked(current.data(ui::PaletteModel::EngineIndexRole).toInt());
            }
        });

    _mainLayout->addWidget(_objectView, 1);
}

void ObjectPalettePanel::loadObjects() {
    spdlog::debug("ObjectPalettePanel: Loading objects from LST files");

    loadCategoryObjects(_currentCategory);
    rebuildItems();
}

void ObjectPalettePanel::refreshObjects() {
    _objectsByCategory.clear();
    clearObjectSelection();
    loadObjects();
}

void ObjectPalettePanel::setProjectContext(const std::filesystem::path& projectRoot, const QString& fissionModName) {
    const bool changed = _projectRoot != projectRoot || _fissionProjectModName != fissionModName;
    if (!changed) {
        return;
    }
    _projectRoot = projectRoot;
    _fissionProjectModName = fissionModName;
    rebuildTargetResources();
    if (_sourceScope == QLatin1String("project") && _projectRoot.empty()) {
        _sourceScope = QStringLiteral("all");
        const QSignalBlocker blocker(_sourceScopeCombo);
        _sourceScopeCombo->setCurrentIndex(_sourceScopeCombo->findData(_sourceScope));
    }
    if (_sourceScopeCombo) {
        const QSignalBlocker blocker(_sourceScopeCombo);
        const int projectIndex = _sourceScopeCombo->findData(QStringLiteral("project"));
        if (auto* model = qobject_cast<QStandardItemModel*>(_sourceScopeCombo->model())) {
            if (auto* item = model->item(projectIndex)) {
                item->setEnabled(!_projectRoot.empty());
            }
        }
    }

    _objectsByCategory.clear();
    clearObjectSelection();
    loadObjects();
}

bool ObjectPalettePanel::addExternalReferenceMount(const std::filesystem::path& sourcePath, QString* error) {
    const ExternalReferenceLayout layout = externalReferenceLayout(sourcePath);
    if (layout.layers.empty()) {
        if (error) *error = QStringLiteral("MUCK could not identify any resource layers for this external source.");
        return false;
    }

    const auto existingLayers = _externalReferenceLayerPaths.find(layout.groupRoot);
    if (existingLayers != _externalReferenceLayerPaths.end() && existingLayers->second == layout.layers) {
        if (error) error->clear();
        return true;
    }

    auto resources = std::make_unique<resource::GameResources>();
    try {
        for (const auto& layer : layout.layers) {
            resources->files().addDataPath(layer);
        }
        if (resources->files().mounts().empty()) {
            if (error) *error = QStringLiteral("MUCK could not mount this folder or archive as a resource source.");
            return false;
        }
        (void)resources->rebuildFissionProtoRegistry();
        (void)resources->rebuildFissionArtRegistry();
        (void)resources->rebuildFissionMessageRegistry();
    } catch (const std::exception& e) {
        if (error) *error = QString::fromUtf8(e.what());
        return false;
    }

    // ObjectInfo instances retain pointers into these resource sets. Clear them before
    // replacing an already-mounted game group with an expanded layer set.
    _objectsByCategory.clear();
    clearObjectSelection();
    _externalReferenceResources[layout.groupRoot] = std::move(resources);
    _externalReferenceLayerPaths[layout.groupRoot] = layout.layers;

    spdlog::info("ObjectPalettePanel: mounted external reference group '{}' with {} resource layer(s)",
        layout.groupRoot.string(), layout.layers.size());
    for (const auto& layer : layout.layers) {
        spdlog::info("ObjectPalettePanel: external reference layer '{}'", layer.string());
    }

    if (_sourceScope == QLatin1String("all")) {
        loadObjects();
    }
    if (error) error->clear();
    return true;
}

void ObjectPalettePanel::loadCategoryObjects(ObjectCategory category) {
    const QString categoryPath = getCategoryPath(category);
    const QString lstPath = QString("%1/%2.lst").arg(categoryPath).arg(getCategoryDisplayName(category).toLower());

    spdlog::debug("ObjectPalettePanel: Loading category {} from {}",
        static_cast<int>(category), lstPath.toStdString());

    auto& targetList = getObjectList(category);
    targetList.clear();
    resource::GameResources& resources = activeResources();
    const bool projectOnly = _sourceScope == QLatin1String("project");

    try {
        const Lst* lst = nullptr;
        if (!projectOnly) {
            lst = resources.repository().find<Lst>(lstPath.toStdString());
            if (!lst) {
                lst = resources.repository().load<Lst>(lstPath.toStdString());
            }
        }

        if (!projectOnly && (!lst || lst->list().empty())) {
            spdlog::debug("ObjectPalettePanel: No base-game objects found in {}", lstPath.toStdString());
        } else if (!projectOnly) {
            const auto& proFiles = lst->list();
            int loadedCount = 0;

            const int totalObjects = static_cast<int>(proFiles.size());
            for (int i = 0; i < totalObjects; ++i) {
                try {
                    const std::string& proFileName = proFiles[static_cast<std::size_t>(i)];
                    const QString qProFileName = QString::fromStdString(proFileName);
                    auto objectInfo = std::make_unique<ObjectInfo>(qProFileName, i);
                    objectInfo->resources = &resources;
                    const std::string proFilePath = categoryPath.toStdString() + "/" + proFileName;
                    populateObjectSource(*objectInfo, resources, proFilePath);
                    // These entries come from the active target/dependency resource set.
                    // They remain target resources; only independent reference mounts are adopted.
                    objectInfo->pro = resources.repository().load<Pro>(proFilePath);

                    if (objectInfo->pro) {
                        objectInfo->displayName = protoDisplayName(*objectInfo->pro, qProFileName);
                        try {
                            const std::string frmPath = resources.frmResolver().resolve(objectInfo->pro->header.FID);
                            objectInfo->frmPath = QString::fromStdString(frmPath);
                        } catch (const std::exception& e) {
                            spdlog::debug("ObjectPalettePanel: Could not resolve FID for {}: {}", proFileName, e.what());
                            objectInfo->frmPath.clear();
                        }
                    } else {
                        objectInfo->displayName = qProFileName;
                        objectInfo->frmPath.clear();
                    }

                    targetList.push_back(std::move(objectInfo));
                    ++loadedCount;
                } catch (const std::exception& e) {
                    spdlog::debug("ObjectPalettePanel: Failed to load PRO {}: {}", proFiles[static_cast<std::size_t>(i)], e.what());
                }
            }

            spdlog::debug("ObjectPalettePanel: Loaded {} objects for category {} from {}",
                loadedCount, getCategoryDisplayName(category).toStdString(), lstPath.toStdString());
        }
    } catch (const std::exception& e) {
        spdlog::error("ObjectPalettePanel: Failed to load category {}: {}",
            getCategoryDisplayName(category).toStdString(), e.what());
    }

    if (_sourceScope != QLatin1String("target")) {
        appendProjectObjects(category, targetList, _resources);
    }
    if (_sourceScope == QLatin1String("all")) {
        appendExternalReferenceObjects(category, targetList);
    }
}

void ObjectPalettePanel::appendProjectObjects(
    ObjectCategory category,
    std::vector<std::unique_ptr<ObjectInfo>>& targetList,
    resource::GameResources& resources)
{
    if (_projectRoot.empty()) {
        return;
    }

    std::set<QString> seenNames;
    for (const auto& object : targetList) {
        seenNames.insert(object->proFileName.toLower());
    }

    Pro::OBJECT_TYPE expectedType;
    switch (category) {
        case ObjectCategory::ITEMS: expectedType = Pro::OBJECT_TYPE::ITEM; break;
        case ObjectCategory::SCENERY: expectedType = Pro::OBJECT_TYPE::SCENERY; break;
        case ObjectCategory::CRITTERS: expectedType = Pro::OBJECT_TYPE::CRITTER; break;
        case ObjectCategory::WALLS: expectedType = Pro::OBJECT_TYPE::WALL; break;
        case ObjectCategory::MISC: expectedType = Pro::OBJECT_TYPE::MISC; break;
        default: return;
    }

    // FISSION project prototypes need loadPro(): it applies the registry's generated PID and
    // per-list overrides. Their files are also found by the scan below, so remember their names.
    if (!_fissionProjectModName.isEmpty()) {
        const QByteArray modNameUtf8 = _fissionProjectModName.toUtf8();
        const auto entries = resources.fissionPrototypes(
            std::string_view(modNameUtf8.constData(), static_cast<std::size_t>(modNameUtf8.size())));
        for (const fission::FissionProtoEntry& entry : entries) {
            if (entry.type != expectedType) {
                continue;
            }
            try {
                const auto protoPath = resources.protoPath(entry.pid);
                if (!isProjectOwnedPath(protoPath)) {
                    continue;
                }
                const QString fileName = QString::fromStdString(entry.protoName) + QStringLiteral(".pro");
                if (seenNames.contains(fileName.toLower())) {
                    continue; // already present through the effective category LST
                }
                Pro* pro = resources.loadPro(entry.pid);
                if (pro == nullptr) {
                    continue;
                }
                seenNames.insert(fileName.toLower());

                auto objectInfo = std::make_unique<ObjectInfo>(fileName, static_cast<int>(targetList.size()));
                objectInfo->resources = &resources;
                populateObjectSource(*objectInfo, resources, protoPath);
                objectInfo->pro = pro;
                objectInfo->displayName = protoDisplayName(*pro, fileName);
                try {
                    objectInfo->frmPath = QString::fromStdString(resources.frmResolver().resolve(pro->header.FID));
                } catch (const std::exception& e) {
                    spdlog::debug("ObjectPalettePanel: Could not resolve FISSION artwork for {}: {}", entry.protoName, e.what());
                    objectInfo->frmPath.clear();
                }
                targetList.push_back(std::move(objectInfo));
            } catch (const std::exception& e) {
                spdlog::warn("ObjectPalettePanel: Could not load project object {}: {}", entry.protoName, e.what());
            }
        }
    }

    // Also expose project-owned PRO files that are not represented by a FISSION registry
    // (for example, objects in a total-conversion workspace or imported project resources).
    // Enumerate the workspace directory directly: DataFileSystem::list() returns VFS-rooted
    // paths, while its wildcard matcher is a whole-path match and a category-relative pattern
    // can therefore miss every entry. The prototype itself is still loaded through the VFS so
    // the same resource resolution and cache rules apply as in the other palette scopes.
    const QString categoryPath = getCategoryPath(category);
    const std::filesystem::path projectCategoryPath = _projectRoot / categoryPath.toStdString();
    std::error_code directoryError;
    if (std::filesystem::is_directory(projectCategoryPath, directoryError) && !directoryError) {
        std::filesystem::directory_iterator it(projectCategoryPath, directoryError);
        const std::filesystem::directory_iterator end;
        while (!directoryError && it != end) {
            const std::filesystem::path diskPath = it->path();
            std::error_code fileError;
            const bool regularFile = it->is_regular_file(fileError);
            const bool isPrototype = QString::fromStdString(diskPath.extension().string())
                .compare(QStringLiteral(".pro"), Qt::CaseInsensitive) == 0;
            if (!fileError && regularFile && isPrototype) {
                const std::filesystem::path vfsPath =
                    (std::filesystem::path(categoryPath.toStdString()) / diskPath.filename()).lexically_normal();
                if (isProjectOwnedPath(vfsPath)) {
                    const QString fileName = QString::fromStdString(diskPath.filename().string());
                    if (!seenNames.contains(fileName.toLower())) {
                        try {
                            Pro* pro = resources.repository().load<Pro>(vfsPath.generic_string());
                            if (pro != nullptr) {
                                auto objectInfo = std::make_unique<ObjectInfo>(fileName, static_cast<int>(targetList.size()));
                                objectInfo->resources = &resources;
                                populateObjectSource(*objectInfo, resources, vfsPath);
                                objectInfo->pro = pro;
                                objectInfo->displayName = protoDisplayName(*pro, fileName);
                                try {
                                    objectInfo->frmPath = QString::fromStdString(resources.frmResolver().resolve(pro->header.FID));
                                } catch (const std::exception& e) {
                                    spdlog::debug("ObjectPalettePanel: Could not resolve project artwork for {}: {}", fileName.toStdString(), e.what());
                                    objectInfo->frmPath.clear();
                                }
                                seenNames.insert(fileName.toLower());
                                targetList.push_back(std::move(objectInfo));
                            }
                        } catch (const std::exception& e) {
                            spdlog::warn("ObjectPalettePanel: Could not load project PRO {}: {}", vfsPath.string(), e.what());
                        }
                    }
                }
            }
            it.increment(directoryError);
        }
    } else if (directoryError) {
        spdlog::warn("ObjectPalettePanel: Could not enumerate project prototype directory '{}': {}",
            projectCategoryPath.string(), directoryError.message());
    }
}

void ObjectPalettePanel::appendExternalReferenceObjects(
    ObjectCategory category,
    std::vector<std::unique_ptr<ObjectInfo>>& targetList)
{
    Pro::OBJECT_TYPE expectedType;
    switch (category) {
        case ObjectCategory::ITEMS: expectedType = Pro::OBJECT_TYPE::ITEM; break;
        case ObjectCategory::SCENERY: expectedType = Pro::OBJECT_TYPE::SCENERY; break;
        case ObjectCategory::CRITTERS: expectedType = Pro::OBJECT_TYPE::CRITTER; break;
        case ObjectCategory::WALLS: expectedType = Pro::OBJECT_TYPE::WALL; break;
        case ObjectCategory::MISC: expectedType = Pro::OBJECT_TYPE::MISC; break;
        default: return;
    }

    for (auto& [mountPath, resourceSet] : _externalReferenceResources) {
        if (!resourceSet) {
            continue;
        }
        resource::GameResources& sourceResources = *resourceSet;
        const QString categoryPath = getCategoryPath(category);
        const QString lstPath = QStringLiteral("%1/%2.lst").arg(categoryPath, getCategoryDisplayName(category).toLower());
        std::set<QString> seenNames;

        try {
            // NativeFileSystem indexes the path with its on-disk casing, while the palette's
            // category names are canonical lowercase. Resolve requested paths against that index
            // so folders such as Sonora's proto/ITEMS remain readable on case-sensitive VFSes.
            const auto indexedFiles = sourceResources.files().list("*");
            const auto resolveIndexedPath = [&indexedFiles](const std::filesystem::path& requestedPath) {
                std::string requested = requestedPath.lexically_normal().generic_string();
                if (requested.empty()) {
                    return std::filesystem::path{};
                }
                if (requested.front() != '/') {
                    requested.insert(requested.begin(), '/');
                }
                const QString expectedPath = QString::fromStdString(requested);
                for (const auto& indexedPath : indexedFiles) {
                    const QString candidatePath = QString::fromStdString(indexedPath.generic_string());
                    if (QString::compare(candidatePath, expectedPath, Qt::CaseInsensitive) == 0) {
                        return indexedPath;
                    }
                }
                return std::filesystem::path{};
            };

            const std::filesystem::path indexedLstPath = resolveIndexedPath(lstPath.toStdString());
            if (!indexedLstPath.empty()) {
                const std::filesystem::path sourceLstPath = indexedLstPath.is_absolute()
                    ? indexedLstPath.relative_path() : indexedLstPath;
                const std::string sourceLstPathString = sourceLstPath.generic_string();
                spdlog::info("ObjectPalettePanel: external mount '{}' resolved category list '{}' to '{}'",
                    mountPath.string(), lstPath.toStdString(), sourceLstPathString);

                const Lst* lst = sourceResources.repository().find<Lst>(sourceLstPathString);
                if (!lst) {
                    lst = sourceResources.repository().load<Lst>(sourceLstPathString);
                }
                if (lst) {
                    spdlog::info("ObjectPalettePanel: external mount '{}' category '{}' has {} LST entr(y/ies)",
                        mountPath.string(), sourceLstPathString, lst->list().size());
                    int externalLoadedCount = 0;
                    for (const std::string& listedName : lst->list()) {
                        const QString fileName = QString::fromStdString(listedName);
                        const std::filesystem::path requestedProtoPath = sourceLstPath.parent_path() / listedName;
                        const std::filesystem::path indexedProtoPath = resolveIndexedPath(requestedProtoPath);
                        if (indexedProtoPath.empty()) {
                            spdlog::debug("ObjectPalettePanel: external LST entry '{}' was not found in the mounted source '{}'",
                                requestedProtoPath.generic_string(), mountPath.string());
                            continue;
                        }
                        const std::filesystem::path sourceProtoPath = indexedProtoPath.is_absolute()
                            ? indexedProtoPath.relative_path() : indexedProtoPath;
                        const std::string vfsPath = sourceProtoPath.generic_string();
                        try {
                            // Use the exact indexed path for both the prototype and its source metadata.
                            // The LST may live under a differently-cased directory than getCategoryPath().
                            Pro* pro = sourceResources.repository().load<Pro>(vfsPath);
                            if (!pro || pro->type() != expectedType) {
                                continue;
                            }
                            auto objectInfo = std::make_unique<ObjectInfo>(fileName, static_cast<int>(targetList.size()));
                            objectInfo->resources = &sourceResources;
                            objectInfo->externalReference = true;
                            objectInfo->requiresProjectAdoption = true;
                            objectInfo->externalMountPath = mountPath;
                            populateObjectSource(*objectInfo, sourceResources, sourceProtoPath);
                            objectInfo->displayName = protoDisplayName(*pro, fileName, &sourceResources);
                            objectInfo->pro = pro;
                            try {
                                objectInfo->frmPath = QString::fromStdString(sourceResources.frmResolver().resolve(
                                    static_cast<uint32_t>(pro->header.FID)));
                            } catch (const std::exception& e) {
                                spdlog::warn("ObjectPalettePanel: could not resolve external artwork for '{}' (FID 0x{:08X}, source '{}'): {}",
                                    vfsPath, static_cast<uint32_t>(pro->header.FID), mountPath.string(), e.what());
                            }
                            targetList.push_back(std::move(objectInfo));
                            seenNames.insert(fileName.toLower());
                            ++externalLoadedCount;
                        } catch (const std::exception& e) {
                            spdlog::warn("ObjectPalettePanel: could not load external proto {}: {}", vfsPath, e.what());
                        }
                    }
                    spdlog::info("ObjectPalettePanel: loaded {} external {} prototype(s) from '{}'",
                        externalLoadedCount, getCategoryDisplayName(category).toStdString(), mountPath.string());
                }
            } else {
                spdlog::debug("ObjectPalettePanel: external mount '{}' has no indexed category list matching '{}'",
                    mountPath.string(), lstPath.toStdString());
            }

            // Mod-defined prototypes are not necessarily present in the vanilla category LST.
            for (const fission::FissionProtoEntry& entry : sourceResources.fissionPrototypes()) {
                if (entry.type != expectedType) {
                    continue;
                }
                const QString fileName = QString::fromStdString(entry.protoName) + QStringLiteral(".pro");
                if (seenNames.contains(fileName.toLower())) {
                    continue;
                }
                try {
                    Pro* pro = sourceResources.loadPro(entry.pid);
                    if (!pro) {
                        continue;
                    }
                    auto objectInfo = std::make_unique<ObjectInfo>(fileName, static_cast<int>(targetList.size()));
                    objectInfo->resources = &sourceResources;
                    objectInfo->externalReference = true;
                    objectInfo->requiresProjectAdoption = true;
                    objectInfo->externalMountPath = mountPath;
                    populateObjectSource(*objectInfo, sourceResources, entry.protoPath);
                    objectInfo->displayName = protoDisplayName(*pro, fileName, &sourceResources);
                    objectInfo->pro = pro;
                    try {
                        objectInfo->frmPath = QString::fromStdString(sourceResources.frmResolver().resolve(
                            static_cast<uint32_t>(pro->header.FID)));
                    } catch (const std::exception& e) {
                        spdlog::warn("ObjectPalettePanel: could not resolve external FISSION artwork for '{}' (FID 0x{:08X}, source '{}'): {}",
                            entry.protoName, static_cast<uint32_t>(pro->header.FID), mountPath.string(), e.what());
                    }
                    targetList.push_back(std::move(objectInfo));
                    seenNames.insert(fileName.toLower());
                } catch (const std::exception& e) {
                    spdlog::debug("ObjectPalettePanel: could not load external FISSION proto {}: {}", entry.protoName, e.what());
                }
            }
        } catch (const std::exception& e) {
            spdlog::warn("ObjectPalettePanel: could not enumerate external objects from '{}': {}", mountPath.string(), e.what());
        }
    }
}

QString ObjectPalettePanel::protoDisplayName(const Pro& pro, const QString& proFileName, resource::GameResources* sourceResources) const {
    resource::GameResources& messagesResources = sourceResources ? *sourceResources : _resources;
    try {
        if (fission::isModProtoPid(static_cast<uint32_t>(pro.header.PID))) {
            if (const auto message = messagesResources.fissionProtoMessage(
                    pro.type(), static_cast<int>(pro.header.message_id));
                message && !message->text.empty()) {
                return QString::fromStdString(message->text);
            }
        }

        // getMessages().find(), not Msg::message(): that one is a map operator[] and inserts a blank
        // entry for a missing id, mutating the shared cached Msg.
        if (const Msg* msg = ProHelper::msgFile(messagesResources, pro.type()); msg != nullptr) {
            const auto& messages = msg->getMessages();
            const auto found = messages.find(static_cast<int>(pro.header.message_id));
            if (found != messages.end() && !found->second.text.empty()) {
                return QString::fromStdString(found->second.text);
            }
        }
    } catch (const std::exception& e) {
        spdlog::debug("ObjectPalettePanel: no engine name for {}: {}", proFileName.toStdString(), e.what());
    }
    return proFileName;
}

void ObjectPalettePanel::rebuildItems() {
    if (_model == nullptr) {
        return;
    }

    const auto& objects = getObjectList(_currentCategory);
    std::vector<ui::PaletteItem> items;
    items.reserve(objects.size());
    // The index is the position in this list, which is what getObjectInfo() and revealProto() use.
    // ObjectInfo::listIndex is the .lst line instead, and the two diverge as soon as a proto fails
    // to load and its entry is skipped - placing then looked up the wrong object, or none.
    for (int position = 0; position < static_cast<int>(objects.size()); ++position) {
        const auto& info = objects[static_cast<size_t>(position)];
        if (!info) {
            continue;
        }
        const QString name = info->displayName.isEmpty() ? info->proFileName : info->displayName;
        const QString label = info->projectOwned ? QStringLiteral("* ") + name
            : info->externalReference ? QStringLiteral("[External] ") + name : name;
        QString tooltip = label == info->proFileName ? label : label + "\n" + info->proFileName;
        if (!info->sourcePath.isEmpty()) {
            tooltip += "\nSource: " + info->sourcePath;
        }
        items.push_back({ position, label, tooltip });
    }

    _model->setItems(std::move(items));
    updateStatusLabel();
}

void ObjectPalettePanel::updateStatusLabel() {
    if (_statusLabel == nullptr || _filter == nullptr) {
        return;
    }
    const int shown = _filter->rowCount();
    const int total = _model ? _model->rowCount() : 0;
    _statusLabel->setText(shown == total ? QString("%1 objects").arg(total)
                                         : QString("%1 of %2 objects").arg(shown).arg(total));
}

void ObjectPalettePanel::selectRowForObject(int objectIndex) {
    if (_objectView == nullptr || _model == nullptr || objectIndex < 0) {
        return;
    }
    const int row = _model->rowForEngineIndex(objectIndex);
    if (row < 0) {
        return;
    }
    const QModelIndex mapped = _filter->mapFromSource(_model->index(row, 0));
    if (!mapped.isValid()) {
        return;
    }
    QSignalBlocker blocker(_objectView->selectionModel());
    _objectView->setCurrentIndex(mapped);
    _objectView->scrollTo(mapped, QAbstractItemView::PositionAtCenter);
}

QPixmap ObjectPalettePanel::createObjectThumbnail(const ObjectInfo* objectInfo, ObjectCategory category) {
    QPixmap thumbnail(OBJECT_SIZE, OBJECT_SIZE);

    if (objectInfo && !objectInfo->frmPath.isEmpty()) {
        try {
            thumbnail = FrmThumbnailGenerator::fromFrmPath(objectInfo->resources ? *objectInfo->resources : _resources,
                objectInfo->frmPath.toStdString(),
                QSize(OBJECT_SIZE, OBJECT_SIZE));
            if (!thumbnail.isNull()) {
                return thumbnail;
            }
        } catch (const std::exception& e) {
            spdlog::debug("ObjectPalettePanel: Failed to load FRM for {}: {}",
                objectInfo->frmPath.toStdString(), e.what());
            // Fall through to placeholder generation
        }
    }

    // No FRM available: render a category-colored placeholder.
    QColor categoryColor;
    QString categoryText;

    switch (category) {
        case ObjectCategory::ITEMS:
            categoryColor = ui::theme::colors::categoryItems();
            categoryText = "ITEM";
            break;
        case ObjectCategory::SCENERY:
            categoryColor = ui::theme::colors::categoryScenery();
            categoryText = "SCEN";
            break;
        case ObjectCategory::CRITTERS:
            categoryColor = ui::theme::colors::categoryCritters();
            categoryText = "CRIT";
            break;
        case ObjectCategory::WALLS:
            categoryColor = ui::theme::colors::categoryWalls();
            categoryText = "WALL";
            break;
        case ObjectCategory::MISC:
            categoryColor = ui::theme::colors::categoryMisc();
            categoryText = "MISC";
            break;
    }

    thumbnail.fill(categoryColor);

    QPainter painter(&thumbnail);
    painter.setPen(ui::theme::colors::textDark());
    painter.setFont(ui::theme::fonts::compactBold());

    painter.drawText(QRect(0, 2, OBJECT_SIZE, 12),
        Qt::AlignCenter, categoryText);

    painter.setFont(ui::theme::fonts::tiny());
    QString displayText;
    if (objectInfo) {
        displayText = objectInfo->displayName.isEmpty() ? objectInfo->proFileName.left(10) : objectInfo->displayName.left(10);
    } else {
        displayText = "Unknown";
    }

    painter.drawText(QRect(2, OBJECT_SIZE / 2, OBJECT_SIZE - 4, OBJECT_SIZE / 2 - 2),
        Qt::AlignCenter | Qt::TextWordWrap, displayText);

    return thumbnail;
}

QString ObjectPalettePanel::getCategoryPath(ObjectCategory category) const {
    switch (category) {
        case ObjectCategory::ITEMS:
            return "proto/items";
        case ObjectCategory::SCENERY:
            return "proto/scenery";
        case ObjectCategory::CRITTERS:
            return "proto/critters";
        case ObjectCategory::WALLS:
            return "proto/walls";
        case ObjectCategory::MISC:
            return "proto/misc";
    }
    return "";
}

QString ObjectPalettePanel::getCategoryDisplayName(ObjectCategory category) const {
    switch (category) {
        case ObjectCategory::ITEMS:
            return "Items";
        case ObjectCategory::SCENERY:
            return "Scenery";
        case ObjectCategory::CRITTERS:
            return "Critters";
        case ObjectCategory::WALLS:
            return "Walls";
        case ObjectCategory::MISC:
            return "Misc";
    }
    return "Unknown";
}

void ObjectPalettePanel::onObjectClicked(int objectIndex) {
    // No selectRowForObject() here: this runs from the view's own currentChanged, so the row is
    // already current, and re-applying it would scrollTo(PositionAtCenter) and recentre the grid
    // under the still-pressed cursor - the click then landed on whatever item the scroll brought
    // under the mouse. Programmatic callers (revealProto, the search filter) sync the view
    // themselves.
    _selectedObjectIndex = objectIndex;

    Q_EMIT objectSelected(objectIndex, _currentCategory);

    spdlog::debug("ObjectPalettePanel: Selected object {} in category {}",
        objectIndex, static_cast<int>(_currentCategory));
}

void ObjectPalettePanel::onCategoryChanged(int tabIndex) {
    _currentCategory = static_cast<ObjectCategory>(tabIndex);

    spdlog::debug("ObjectPalettePanel: Changed to category {}", static_cast<int>(_currentCategory));

    loadCategoryObjects(_currentCategory);
    rebuildItems();
}

void ObjectPalettePanel::onSearchTextChanged(const QString& text) {
    _filter->setFilterFixedString(text.trimmed());
    selectRowForObject(_selectedObjectIndex);
    updateStatusLabel();
}

void ObjectPalettePanel::clearObjectSelection() {
    if (_objectView != nullptr) {
        QSignalBlocker blocker(_objectView->selectionModel());
        _objectView->clearSelection();
        _objectView->setCurrentIndex({});
    }
    _selectedObjectIndex = -1;
}

std::optional<std::pair<int, ObjectCategory>> ObjectPalettePanel::revealProto(uint32_t pid) {
    ObjectCategory category;
    switch (Pro::typeOfPid(pid)) {
        case Pro::OBJECT_TYPE::ITEM:
            category = ObjectCategory::ITEMS;
            break;
        case Pro::OBJECT_TYPE::CRITTER:
            category = ObjectCategory::CRITTERS;
            break;
        case Pro::OBJECT_TYPE::SCENERY:
            category = ObjectCategory::SCENERY;
            break;
        case Pro::OBJECT_TYPE::WALL:
            category = ObjectCategory::WALLS;
            break;
        case Pro::OBJECT_TYPE::MISC:
            category = ObjectCategory::MISC;
            break;
        default:
            return std::nullopt; // TILE / unknown types are not shown in this palette
    }

    // Resolve the proto's .pro filename so we match the exact palette entry without re-deriving the
    // PID<->filename off-by-one; the LST-sourced ObjectInfo::proFileName is the same basename.
    // basePath() throws on an out-of-range PID (corrupt map / mismatched resources) — treat that as
    // "not in this palette" rather than letting it terminate the app.
    QString fileName;
    try {
        const std::filesystem::path protoPath = fission::isModProtoPid(pid)
            ? _resources.protoPath(pid)
            : std::filesystem::path(ProHelper::basePath(_resources, pid));
        fileName = QString::fromStdString(protoPath.filename().string());
    } catch (const std::exception& e) {
        spdlog::warn("ObjectPalettePanel::revealProto: cannot resolve PID {}: {}", pid, e.what());
        return std::nullopt;
    }
    if (fileName.isEmpty()) {
        return std::nullopt;
    }

    // Categories are loaded lazily when their tab is first opened, so the eyedropper may target one
    // the user has never viewed (e.g. a critter while the Items tab is showing). Populate it first.
    if (getObjectList(category).empty()) {
        loadCategoryObjects(category);
    }

    // Locate the entry in the category's full list (robust: independent of which page is materialised).
    // This index is what getObjectInfo()/the ghost builder expect.
    const auto& objectList = getObjectList(category);
    int index = -1;
    for (int i = 0; i < static_cast<int>(objectList.size()); ++i) {
        if (!objectList[i]) {
            continue;
        }
        if (fission::isModProtoPid(pid)) {
            if (objectList[i]->pro
                && static_cast<uint32_t>(objectList[i]->pro->header.PID) == pid) {
                index = i;
                break;
            }
        } else if (objectList[i]->proFileName.compare(fileName, Qt::CaseInsensitive) == 0) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        return std::nullopt;
    }

    // Filter by the visible label, not the filename: the palette model searches labels.
    const QString filterText = objectList[static_cast<size_t>(index)]->displayName.isEmpty()
        ? objectList[static_cast<size_t>(index)]->proFileName
        : objectList[static_cast<size_t>(index)]->displayName;

    // Switch to the proto's category and filter to it so it is revealed and selected in the palette.
    _categoryTabs->setCurrentIndex(static_cast<int>(category));
    if (_searchLineEdit) {
        _searchLineEdit->setText(filterText);
    }
    clearObjectSelection();
    _selectedObjectIndex = index;
    selectRowForObject(index);
    Q_EMIT objectSelected(index, _currentCategory);
    return std::make_pair(index, category);
}

const ObjectInfo* ObjectPalettePanel::getObjectInfo(int objectIndex, ObjectCategory category) const {
    const auto& categoryList = getObjectList(category);

    if (objectIndex < 0 || objectIndex >= static_cast<int>(categoryList.size())) {
        return nullptr;
    }

    return categoryList[objectIndex].get();
}

} // namespace geck
