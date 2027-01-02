#include "FileBrowserPanel.h"
#include "resource/GameResources.h"
#include "resource/ExternalResourceSourceManager.h"
#include "project/FissionProjectResourcePolicy.h"
#include "ui/QtDialogs.h"
#include "ui/Settings.h"
#include "ui/dialogs/ProEditorDialog.h"
#include "ui/theme/ThemeManager.h"
#include "reader/pro/ProReader.h"
#include "reader/ReaderFactory.h"
#include "format/pro/Pro.h"
#include "format/msg/Msg.h"
#include "ui/IconHelper.h"
#include "ui/GameEnums.h"

#include <QCheckBox>
#include <QSettings>
#include <QSignalBlocker>
#include <QFileInfo>
#include <QDir>
#include <QHeaderView>
#include <QSplitter>
#include <QGroupBox>
#include <QScrollBar>
#include <QApplication>
#include <QStyle>
#include <QMessageBox>
#include <QFile>
#include <QSaveFile>
#include <QDirIterator>
#include <QFileDialog>
#include <QProgressBar>
#include <QThread>
#include <QMetaObject>
#include <QRegularExpression>
#include <chrono>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <filesystem>
#include <unordered_map>
#include <utility>
#include <util/ProHelper.h>
#include <util/GameDataPathResolver.h>

namespace geck {

FileBrowserProxyModel::FileBrowserProxyModel(QObject* parent)
    : QSortFilterProxyModel(parent) {
    setFilterCaseSensitivity(Qt::CaseInsensitive);
    setRecursiveFilteringEnabled(true);
}

bool FileBrowserProxyModel::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const {
    if (filterRegularExpression().pattern().isEmpty()) {
        return true;
    }

    QModelIndex sourceModel = this->sourceModel()->index(sourceRow, 0, sourceParent);
    if (!sourceModel.isValid()) {
        return false;
    }

    QString fileName = sourceModel.data(Qt::DisplayRole).toString();

    QModelIndex proNameIndex = this->sourceModel()->index(sourceRow, 4, sourceParent);
    QString proName = proNameIndex.isValid() ? proNameIndex.data(Qt::DisplayRole).toString() : QString();

    QModelIndex sourceIndex = this->sourceModel()->index(sourceRow, 2, sourceParent);
    QString sourceName = sourceIndex.isValid() ? sourceIndex.data(Qt::DisplayRole).toString() : QString();

    bool fileNameMatches = fileName.contains(filterRegularExpression());
    bool proNameMatches = !proName.isEmpty() && proName.contains(filterRegularExpression());
    bool sourceMatches = !sourceName.isEmpty() && sourceName.contains(filterRegularExpression());

    return fileNameMatches || proNameMatches || sourceMatches;
}

bool FileBrowserProxyModel::lessThan(const QModelIndex& left, const QModelIndex& right) const {
    if (!left.isValid() || !right.isValid()) {
        return QSortFilterProxyModel::lessThan(left, right);
    }

    QModelIndex leftTypeIndex = left.sibling(left.row(), 1);
    QModelIndex rightTypeIndex = right.sibling(right.row(), 1);

    QString leftType = leftTypeIndex.data(Qt::DisplayRole).toString();
    QString rightType = rightTypeIndex.data(Qt::DisplayRole).toString();

    bool leftIsDir = (leftType == "Directory");
    bool rightIsDir = (rightType == "Directory");

    if (leftIsDir && !rightIsDir) {
        return true;
    }
    if (!leftIsDir && rightIsDir) {
        return false;
    }

    return QSortFilterProxyModel::lessThan(left, right);
}

namespace {

    // Display path relative to the native mount that contains it (VFS paths may carry the
    // mount prefix and doubled leading slashes); falls back to stripping leading slashes.
    QString normalizeForDisplay(const QString& fullPath, const std::vector<std::filesystem::path>& nativeDirectories) {
        std::string fullPathStr = fullPath.toStdString();

        for (const auto& nativeDir : nativeDirectories) {
            std::string nativeDirStr = nativeDir.string();

            if (!nativeDirStr.empty() && nativeDirStr.back() != '/') {
                nativeDirStr += '/';
            }

            size_t pos = fullPathStr.find(nativeDirStr);
            if (pos != std::string::npos) {
                std::string relativePath = fullPathStr.substr(pos + nativeDirStr.length());
                return QString::fromStdString(relativePath);
            }
        }

        QString result = fullPath;
        while (result.startsWith('/')) {
            result = result.mid(1);
        }

        return result;
    }

} // namespace

FileLoaderWorker::FileLoaderWorker(std::shared_ptr<resource::GameResources> resources, QObject* parent)
    : QObject(parent)
    , _resources(std::move(resources)) {
}

QString FileLoaderWorker::resolveProName(const std::string& vfsPath) const {
    try {
        std::string path = vfsPath;
        if (!path.empty() && path.front() == '/') {
            path = path.substr(1);
        }

        const auto* pro = _resources->repository().load<Pro>(path);
        if (!pro) {
            return QStringLiteral("Failed to load");
        }

        const Msg* msgFile = nullptr;
        try {
            msgFile = ProHelper::msgFile(*_resources, pro->type());
        } catch (const std::exception&) {
            msgFile = nullptr; // repository().load throws when the msg file isn't mounted
        }
        if (!msgFile) {
            return QStringLiteral("MSG not found");
        }

        // getMessages().find(), not Msg::message(): the latter is a map operator[] that INSERTS a blank
        // entry for a missing id, mutating the shared cached Msg from a worker thread.
        const auto messageId = static_cast<int>(pro->header.message_id);
        const auto& messages = msgFile->getMessages();
        const auto it = messages.find(messageId);
        if (it == messages.end() || it->second.text.empty()) {
            return QStringLiteral("No name (ID: %1)").arg(messageId);
        }
        return QString::fromStdString(it->second.text);
    } catch (const std::exception& e) {
        spdlog::debug("FileLoaderWorker: failed to resolve PRO name for '{}': {}", vfsPath, e.what());
        return QStringLiteral("Error: %1").arg(e.what());
    }
}

void FileLoaderWorker::loadFiles() {
    const auto workStart = std::chrono::steady_clock::now();
    try {
        spdlog::debug("FileLoaderWorker: Starting background file loading...");
        Q_EMIT loadingProgress(0, 100, "Initializing file system...");

        spdlog::debug("FileLoaderWorker: Listing mounted files...");
        auto filePaths = _resources->files().list();
        std::vector<std::string> allFiles;
        allFiles.reserve(filePaths.size());
        for (const auto& path : filePaths) {
            allFiles.push_back(path.generic_string());
        }
        spdlog::debug("FileLoaderWorker: Got {} files from data paths", allFiles.size());

        // An empty target/dependency stack must not prevent project reference sources
        // from appearing. onFilesLoaded() appends those independent source catalogues
        // after this worker emits the (possibly empty) target entry list.
        if (allFiles.empty()) {
            spdlog::debug("FileLoaderWorker: Target/dependency filesystem is empty; continuing so reference sources can be displayed");
        }

        Q_EMIT loadingProgress(50, 100, "Processing file list...");

        if (_shouldStop.load()) {
            return;
        }

        std::unordered_set<std::string> fileTypes;
        std::vector<FileBrowserEntry> entries;
        entries.reserve(allFiles.size());
        int processed = 0;
        const int totalFiles = static_cast<int>(allFiles.size());

        for (const auto& file : allFiles) {
            if (_shouldStop.load()) {
                return;
            }

            FileBrowserEntry entry;
            entry.path = QString::fromStdString(file);
            entry.resourcePath = entry.path;
            while (entry.resourcePath.startsWith('/')) {
                entry.resourcePath.remove(0, 1);
            }
            entry.normalizedPath = normalizeForDisplay(entry.path, _nativeDirectories);

            QString suffix = QFileInfo(entry.path).suffix().toLower();
            if (!suffix.isEmpty()) {
                entry.extension = "." + suffix;
                fileTypes.insert(entry.extension.toStdString());
            }

            if (auto source = _resources->files().sourceInfo(file)) {
                entry.source = QString::fromStdString(source->displayLabel);
                entry.sourcePath = QString::fromStdString(source->sourcePath.string());
                entry.fromArchive = source->kind == resource::MountedSourceInfo::Kind::Dat;
                if (entry.fromArchive) {
                    const std::string sourceName = source->sourcePath.filename().string();
                    for (const std::string& dependency : _projectDependencies) {
                        std::string expected = "mod_" + dependency + ".dat";
                        std::transform(expected.begin(), expected.end(), expected.begin(),
                            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        std::string actual = sourceName;
                        std::transform(actual.begin(), actual.end(), actual.begin(),
                            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        if (actual == expected) {
                            entry.source = QStringLiteral("Dependency: %1").arg(QString::fromStdString(dependency));
                            break;
                        }
                    }
                }
                // sourceInfo() reports the mount root, not the individual file path.
                // Only a directory mount rooted at the project workspace is project-owned;
                // a DAT archive stored under the same disk directory is still an archive.
                if (!_projectRoot.empty() && source->kind == resource::MountedSourceInfo::Kind::Directory) {
                    const auto root = std::filesystem::absolute(_projectRoot).lexically_normal();
                    const auto candidate = std::filesystem::absolute(source->sourcePath).lexically_normal();
                    entry.fromProject = candidate == root;
                    if (entry.fromProject) {
                        entry.source = QStringLiteral("Project");
                    }
                }
            } else {
                entry.source = QStringLiteral("Unknown");
            }

            const QString namespaceName = entry.fromProject
                ? QStringLiteral("Project") : QStringLiteral("Target & Dependencies");
            entry.normalizedPath = namespaceName + QLatin1Char('/') + entry.normalizedPath;
            entries.push_back(std::move(entry));

            if (++processed % 1000 == 0) {
                int progressPercent = 50 + (processed * 50) / totalFiles;
                Q_EMIT loadingProgress(progressPercent, 100,
                    QString("Indexing files... %1/%2").arg(processed).arg(totalFiles));
            }
        }

        Q_EMIT loadingProgress(100, 100, "File loading completed");
        spdlog::debug("FileLoaderWorker: Emitting fileTypesExtracted with {} types", fileTypes.size());
        Q_EMIT fileTypesExtracted(fileTypes);
        spdlog::info("FileLoaderWorker: listed and indexed {} files in {}ms", entries.size(),
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - workStart).count());
        Q_EMIT filesLoaded(entries);

        spdlog::debug("FileLoaderWorker: Loaded {} files with {} file types",
            allFiles.size(), fileTypes.size());

        // Second pass: parsing every proto and its msg file is the one expensive per-file job, so it runs
        // after the tree is delivered and trickles in as batched column updates.
        QHash<QString, QString> names;
        for (const auto& entry : entries) {
            if (_shouldStop.load()) {
                return;
            }
            if (entry.extension != QLatin1String(".pro")) {
                continue;
            }
            names.insert(entry.path, resolveProName(entry.path.toStdString()));
            if (names.size() >= 500) {
                Q_EMIT proNamesResolved(names);
                names.clear();
            }
        }
        if (!names.isEmpty()) {
            Q_EMIT proNamesResolved(names);
        }

        Q_EMIT loadingComplete();

    } catch (const std::exception& e) {
        spdlog::error("FileLoaderWorker: Error loading files: {}", e.what());
        Q_EMIT loadingError(QString::fromStdString(e.what()));
        Q_EMIT loadingComplete();
    }
}

FileTreeItem::FileTreeItem(const QString& name, ItemType type)
    : QStandardItem(name)
    , _type(type) {
    setEditable(false);

    if (type == Directory) {
        setIcon(createIcon(":/icons/filetypes/folder.svg"));
    } else {
        setIcon(getFileIcon(name));
    }
}

QIcon FileTreeItem::getFileIcon(const QString& fileName) {
    QFileInfo fileInfo(fileName);
    QString suffix = fileInfo.suffix().toLower();

    static const QMap<QString, QString> iconMap = {
        { "map", ":/icons/filetypes/map.svg" },
        { "frm", ":/icons/filetypes/image.svg" },
        { "pro", ":/icons/filetypes/proto.svg" },
        { "msg", ":/icons/filetypes/message.svg" },
        { "dat", ":/icons/filetypes/data.svg" },
        { "lst", ":/icons/filetypes/list.svg" },
        { "int", ":/icons/filetypes/script.svg" },
        { "ssl", ":/icons/filetypes/script.svg" },
        { "luau", ":/icons/filetypes/luau.svg" },
        { "lua", ":/icons/filetypes/luau.svg" },
        { "txt", ":/icons/filetypes/text.svg" },
        { "cfg", ":/icons/filetypes/text.svg" },
        { "gam", ":/icons/filetypes/text.svg" },
        { "ini", ":/icons/filetypes/text.svg" },
        { "pal", ":/icons/filetypes/palette.svg" }
    };

    if (iconMap.contains(suffix)) {
        return createIcon(iconMap[suffix]);
    }

    return createIcon(":/icons/filetypes/default.svg");
}

bool FileBrowserPanel::isTextFile(const QString& filePath) const {
    QString suffix = QFileInfo(filePath).suffix().toLower();
    return game::enums::textFileExtensions().contains(suffix);
}

FileBrowserPanel::FileBrowserPanel(std::shared_ptr<resource::GameResources> resources, std::shared_ptr<Settings> settings, QWidget* parent)
    : QWidget(parent)
    , _mainLayout(nullptr)
    , _filterLayout(nullptr)
    , _searchLineEdit(nullptr)
    , _fileTypeComboBox(nullptr)
    , _refreshButton(nullptr)
    , _treeView(nullptr)
    , _treeModel(nullptr)
    , _statusLabel(nullptr)
    , _progressBar(nullptr)
    , _loaderThread(nullptr)
    , _loaderWorker(nullptr)
    , _currentSearchFilter("")
    , _currentFileTypeFilter("All Files")
    , _chunkTimer(new QTimer(this))
    , _searchTimer(new QTimer(this))
    , _isLoading(false)
    , _resourcesShared(std::move(resources))
    , _settings(std::move(settings)) {

    setupUI();
    setProjectContext({}, {});

    _chunkTimer->setSingleShot(true);
    _chunkTimer->setInterval(CHUNK_DELAY_MS);
    connect(_chunkTimer, &QTimer::timeout, this, &FileBrowserPanel::processNextChunk);

    _searchTimer->setSingleShot(true);
    _searchTimer->setInterval(300);
    connect(_searchTimer, &QTimer::timeout, this, &FileBrowserPanel::performDebouncedSearch);

    _statusLabel->setText("Ready - Click Refresh to load files");
}

void FileBrowserPanel::stopAndDestroyLoader() noexcept {
    if (!_loaderThread) {
        return;
    }

    if (_loaderWorker) {
        // loadFiles() polls _shouldStop, so cancelling lets the worker's loop exit and wait() return.
        // Disconnect first so a late queued signal cannot reach a half-torn-down panel.
        _loaderWorker->_shouldStop.store(true);
        disconnect(_loaderWorker, nullptr, this, nullptr);
    }
    disconnect(_loaderThread, nullptr, this, nullptr);

    if (_loaderThread->isRunning()) {
        _loaderThread->quit();
        if (!_loaderThread->wait(3000)) {
            // Only reachable if the worker is stuck in the one step that cannot poll _shouldStop, the initial
            // files().list(). Force-stop as a last resort so it can be freed without a data race.
            spdlog::warn("FileBrowserPanel: loader thread didn't stop within 3s, forcing termination");
            _loaderThread->terminate();
            _loaderThread->wait();
        }
    }

    // Deleted directly, not deleteLater(): the worker lives in a thread whose event loop has already
    // exited, so a deferred delete would never run.
    delete _loaderWorker;
    _loaderWorker = nullptr;
    delete _loaderThread;
    _loaderThread = nullptr;
}

FileBrowserPanel::~FileBrowserPanel() {
    spdlog::debug("FileBrowserPanel: Destructor called, cleaning up threads...");

    if (_loaderWorker) {
        _loaderWorker->_shouldStop.store(true);
    }

    if (_chunkTimer) {
        _chunkTimer->stop();
    }

    if (_searchTimer) {
        _searchTimer->stop();
    }

    stopAndDestroyLoader();

    spdlog::debug("FileBrowserPanel: Destructor completed");
}

void FileBrowserPanel::setupUI() {
    _mainLayout = new QVBoxLayout(this);
    _mainLayout->setContentsMargins(ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN);
    _mainLayout->setSpacing(ui::constants::SPACING_TIGHT);

    setupFilterControls();
    setupTreeView();
    setupStatusBar();

    setLayout(_mainLayout);
    setMinimumWidth(0);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
}

void FileBrowserPanel::setupFilterControls() {
    QGroupBox* filterGroup = new QGroupBox("Filters", this);
    QVBoxLayout* filterGroupLayout = new QVBoxLayout(filterGroup);

    QHBoxLayout* searchLayout = new QHBoxLayout();
    searchLayout->addWidget(new QLabel("Search:", this));

    _searchLineEdit = new QLineEdit(this);
    _searchLineEdit->setPlaceholderText("Type to search in all files instantly...");
    _searchLineEdit->setClearButtonEnabled(true);
    _searchLineEdit->setMinimumWidth(0);
    _searchLineEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(_searchLineEdit, &QLineEdit::textChanged, this, &FileBrowserPanel::onSearchTextChanged);
    searchLayout->addWidget(_searchLineEdit, 1);

    filterGroupLayout->addLayout(searchLayout);

    QHBoxLayout* typeLayout = new QHBoxLayout();
    typeLayout->addWidget(new QLabel("Type:", this));

    _fileTypeComboBox = new QComboBox(this);
    _fileTypeComboBox->addItem("All Files");
    _fileTypeComboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    _fileTypeComboBox->setMinimumContentsLength(8);
    connect(_fileTypeComboBox, QOverload<const QString&>::of(&QComboBox::currentTextChanged),
        this, &FileBrowserPanel::onFileTypeChanged);
    typeLayout->addWidget(_fileTypeComboBox, 1);

    _refreshButton = new QPushButton("Refresh", this);
    _refreshButton->setIcon(createIcon(":/icons/ui/refresh.svg"));
    connect(_refreshButton, &QPushButton::clicked, this, &FileBrowserPanel::onRefreshClicked);
    typeLayout->addWidget(_refreshButton);

    filterGroupLayout->addLayout(typeLayout);

    QHBoxLayout* sourceLayout = new QHBoxLayout();
    sourceLayout->addWidget(new QLabel("Sources:", this));
    _sourceScopeComboBox = new QComboBox(this);
    _sourceScopeComboBox->setObjectName(QStringLiteral("fileBrowserSourceScope"));
    _sourceScopeComboBox->addItem("All Mounted Resources", "all");
    _sourceScopeComboBox->addItem("Project", "project");
    _sourceScopeComboBox->addItem("Target & Dependencies", "target");
    _sourceScopeComboBox->addItem("Project + Target & Dependencies", "project-target");
    _sourceScopeComboBox->setItemData(3,
        "Shows active-project files together with the selected target installation and mounted dependencies, excluding independent reference sources.",
        Qt::ToolTipRole);
    _sourceScopeComboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    _sourceScopeComboBox->setMinimumContentsLength(10);
    _sourceScopeComboBox->setItemData(2,
        "Shows target-game resources and dependency archives that are currently mounted by MUCK.",
        Qt::ToolTipRole);
    connect(_sourceScopeComboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
        buildFileTreeProgressive(_allEntries);
    });
    sourceLayout->addWidget(_sourceScopeComboBox, 1);

    _mountExternalButton = new QPushButton("Mount Resources...", this);
    _mountExternalButton->setToolTip("Mount an independent, read-only resource source from another game, mod, or folder.");
    auto* mountMenu = new QMenu(_mountExternalButton);
    QAction* mountFolderAction = mountMenu->addAction("Mount Folder...");
    QAction* mountArchiveAction = mountMenu->addAction("Mount .DAT Archive...");
    connect(mountFolderAction, &QAction::triggered, this, &FileBrowserPanel::onMountExternalFolderClicked);
    connect(mountArchiveAction, &QAction::triggered, this, &FileBrowserPanel::onMountExternalArchiveClicked);
    _mountExternalButton->setMenu(mountMenu);
    _mountExternalButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    _importButton = new QPushButton("Import into Project", this);
    _importButton->setIcon(createIcon(":/icons/actions/save.svg"));
    _importButton->setToolTip("Copy the selected reference resource into the active project.");
    _importButton->setEnabled(false);
    _importButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(_importButton, &QPushButton::clicked, this, &FileBrowserPanel::importSelectedResource);
    filterGroupLayout->addLayout(sourceLayout);

    // Keep the action buttons in their own vertical stack. This lets the VFB become
    // substantially narrower without forcing every tabified palette to the same width.
    QVBoxLayout* resourceActionsLayout = new QVBoxLayout();
    resourceActionsLayout->setSpacing(ui::constants::SPACING_TIGHT);
    resourceActionsLayout->addWidget(_mountExternalButton);
    resourceActionsLayout->addWidget(_importButton);
    filterGroupLayout->addLayout(resourceActionsLayout);

    _projectOnlyCheckBox = new QCheckBox("Only show files owned by this project", this);
    _projectOnlyCheckBox->setChecked(QSettings().value("fileBrowser/projectOnly", false).toBool());
    _projectOnly = _projectOnlyCheckBox->isChecked();
    connect(_projectOnlyCheckBox, &QCheckBox::toggled, this, [this](bool on) {
        _projectOnly = on;
        QSettings().setValue("fileBrowser/projectOnly", on);
        buildFileTreeProgressive(_allEntries);
    });
    filterGroupLayout->addWidget(_projectOnlyCheckBox);

    _mainLayout->addWidget(filterGroup);
}

void FileBrowserPanel::setupTreeView() {
    _treeView = new QTreeView(this);
    _treeModel = new QStandardItemModel(this);
    _proxyModel = new FileBrowserProxyModel(this);

    _treeModel->setHorizontalHeaderLabels(QStringList() << "Name" << "Type" << "Source" << "Path" << "PRO Name");
    _proxyModel->setSourceModel(_treeModel);

    _treeView->setModel(_proxyModel);
    _treeView->setAlternatingRowColors(true);
    _treeView->setSelectionBehavior(QAbstractItemView::SelectRows);
    _treeView->setSelectionMode(QAbstractItemView::SingleSelection);
    _treeView->setSortingEnabled(true);
    _treeView->sortByColumn(0, Qt::AscendingOrder);
    connect(_treeView->selectionModel(), &QItemSelectionModel::selectionChanged, this,
        [this] { updateImportButton(); });
    connect(_treeView->selectionModel(), &QItemSelectionModel::currentChanged, this,
        [this] { updateImportButton(); });

    _treeView->setMinimumWidth(0);
    _treeView->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    _treeView->setUniformRowHeights(true);
    _treeView->setAnimated(false);

    QHeaderView* header = _treeView->header();
    header->setStretchLastSection(true);                       // Let the last visible column stretch
    header->setSectionResizeMode(0, QHeaderView::Interactive); // Name column user-resizable
    header->resizeSection(0, 300);                             // Start with wider default for long filenames
    header->resizeSection(1, 80);                              // Type column fixed width
    header->resizeSection(2, 110);                             // Source column reasonable default
    header->setSectionResizeMode(2, QHeaderView::Interactive); // Source column user-resizable
    header->setSectionResizeMode(3, QHeaderView::Interactive); // Path column user-resizable when visible
    header->setSectionResizeMode(4, QHeaderView::Interactive); // PRO Name column user-resizable

    applyDefaultColumnVisibility();

    _treeView->setContextMenuPolicy(Qt::CustomContextMenu);
    setupHeaderContextMenu();

    connect(_treeView, &QTreeView::clicked, this, &FileBrowserPanel::onTreeItemClicked);
    connect(_treeView, &QTreeView::doubleClicked, this, &FileBrowserPanel::onTreeItemDoubleClicked);
    connect(_treeView, &QTreeView::customContextMenuRequested, this, &FileBrowserPanel::onCustomContextMenuRequested);

    _mainLayout->addWidget(_treeView, 1);
}

void FileBrowserPanel::setupStatusBar() {
    QHBoxLayout* statusLayout = new QHBoxLayout();

    _statusLabel = new QLabel("Ready", this);
    _statusLabel->setStyleSheet(ui::theme::styles::smallLabel());
    _statusLabel->setMinimumWidth(0);
    _statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    statusLayout->addWidget(_statusLabel, 1);

    _progressBar = new QProgressBar(this);
    _progressBar->setMinimumWidth(120);
    _progressBar->setTextVisible(true);
    _progressBar->setStyleSheet(ui::theme::styles::progressBarStyle());
    _progressBar->setVisible(false);
    statusLayout->addWidget(_progressBar);

    _mainLayout->addLayout(statusLayout);
}

void FileBrowserPanel::loadFiles() {
    if (_isLoading) {
        stopLoading();
    }

    _isLoading = true;
    _allEntries.clear();
    _resolvedProNames.clear();
    _proNameItems.clear();
    _fileTypes.clear();
    _pendingEntries.clear();
    _currentChunkIndex = 0;

    _savedExpandedPaths = saveExpandedPaths();

    _treeModel->clear();
    _treeModel->setHorizontalHeaderLabels(QStringList() << "Name" << "Type" << "Source" << "Path" << "PRO Name");
    applyDefaultColumnVisibility();

    _progressBar->setVisible(true);
    _progressBar->setRange(0, 100);
    _progressBar->setValue(0);
    _statusLabel->setText("Starting file loading...");

    stopAndDestroyLoader();

    // NativeFileSystem snapshots its directory listing when mounted. Re-scan mounted
    // folders before every browser refresh so newly created or imported project files
    // appear without requiring the project to be reopened.
    _resourcesShared->files().refresh();

    _loaderThread = new QThread(this);
    _loaderWorker = new FileLoaderWorker(_resourcesShared);
    _loaderWorker->setNativeDirectories(getNativeDirectoryPaths());
    _loaderWorker->setProjectRoot(_projectRoot);
    _loaderWorker->setProjectDependencies(_projectDependencies);
    _loaderWorker->moveToThread(_loaderThread);

    spdlog::debug("FileBrowserPanel: Connecting worker signals...");
    connect(_loaderThread, &QThread::started, _loaderWorker, &FileLoaderWorker::loadFiles);
    connect(_loaderWorker, &FileLoaderWorker::filesLoaded, this, &FileBrowserPanel::onFilesLoaded, Qt::QueuedConnection);
    connect(_loaderWorker, &FileLoaderWorker::proNamesResolved, this, &FileBrowserPanel::onProNamesResolved, Qt::QueuedConnection);
    connect(_loaderWorker, &FileLoaderWorker::fileTypesExtracted, this, &FileBrowserPanel::onFileTypesExtracted, Qt::QueuedConnection);
    connect(_loaderWorker, &FileLoaderWorker::loadingProgress, this, &FileBrowserPanel::onLoadingProgress, Qt::QueuedConnection);
    connect(_loaderWorker, &FileLoaderWorker::loadingError, this, &FileBrowserPanel::onLoadingError, Qt::QueuedConnection);
    connect(_loaderWorker, &FileLoaderWorker::loadingComplete, _loaderThread, &QThread::quit, Qt::QueuedConnection);

    spdlog::debug("FileBrowserPanel: Worker signals connected");
    spdlog::debug("FileBrowserPanel: Starting background file loading...");
    _loaderThread->start();
}

void FileBrowserPanel::stopLoading() {
    spdlog::debug("FileBrowserPanel: Stopping loading operations...");

    _isLoading = false;

    if (_loaderWorker) {
        _loaderWorker->_shouldStop.store(true);
    }

    if (_loaderThread && _loaderThread->isRunning()) {
        _loaderThread->quit();
    }

    if (_chunkTimer) {
        _chunkTimer->stop();
    }

    if (_searchTimer) {
        _searchTimer->stop();
    }

    if (_progressBar) {
        _progressBar->setVisible(false);
    }

    if (_statusLabel) {
        _statusLabel->setText("Loading stopped");
    }
}

void FileBrowserPanel::updateFileTypeComboBox() {
    QString currentSelection = _fileTypeComboBox->currentText();

    _fileTypeComboBox->clear();
    _fileTypeComboBox->addItem("All Files");

    std::vector<std::string> sortedTypes(_fileTypes.begin(), _fileTypes.end());
    std::sort(sortedTypes.begin(), sortedTypes.end());

    for (const auto& type : sortedTypes) {
        _fileTypeComboBox->addItem(QString::fromStdString(type));
    }

    int index = _fileTypeComboBox->findText(currentSelection);
    if (_resourcePickerMode) {
        index = _fileTypeComboBox->findText(QStringLiteral(".frm"));
        if (index < 0) {
            _fileTypeComboBox->addItem(QStringLiteral(".frm"));
            index = _fileTypeComboBox->count() - 1;
        }
        _fileTypeComboBox->setEnabled(false);
    }
    if (index >= 0) {
        _fileTypeComboBox->setCurrentIndex(index);
    }
}

void FileBrowserPanel::insertFileRow(FileTreeItem* rootItem, const FileBrowserEntry& entry) {
    QStringList pathComponents = entry.normalizedPath.split('/', Qt::SkipEmptyParts);
    if (pathComponents.isEmpty())
        return;

    FileTreeItem* currentParent = rootItem;
    int firstDirectory = 0;
    if (entry.external && !entry.externalSourceId.isEmpty()) {
        // The first component is the source namespace root (for example, Sonora/).
        // It must remain a distinct root even if the target has a directory with the
        // same display name. The source ID, not the label, identifies this namespace.
        const QString sourceNamespace = pathComponents.front();
        for (int row = 0; row < rootItem->rowCount(); ++row) {
            auto* candidate = dynamic_cast<FileTreeItem*>(rootItem->child(row, 0));
            if (candidate && candidate->getType() == FileTreeItem::Directory
                && candidate->text().compare(sourceNamespace, Qt::CaseInsensitive) == 0
                && candidate->data(Qt::UserRole + 5).toString() == entry.externalSourceId) {
                currentParent = candidate;
                break;
            }
        }
        if (currentParent == rootItem) {
            currentParent = new FileTreeItem(sourceNamespace, FileTreeItem::Directory);
            auto* typeItem = new QStandardItem("Directory");
            auto* sourceItem = new QStandardItem(entry.source);
            auto* pathItem = new QStandardItem(entry.sourcePath);
            auto* proNameItem = new QStandardItem();
            typeItem->setEditable(false);
            sourceItem->setEditable(false);
            pathItem->setEditable(false);
            proNameItem->setEditable(false);
            rootItem->appendRow(QList<QStandardItem*>()
                << currentParent << typeItem << sourceItem << pathItem << proNameItem);
        }
        currentParent->setData(true, Qt::UserRole + 1);
        currentParent->setData(entry.externalSourceId, Qt::UserRole + 5);
        currentParent->setData(entry.sourcePath, Qt::UserRole + 4);
        currentParent->setData(entry.source, Qt::UserRole + 6);
        currentParent->setToolTip(entry.sourcePath);
        if (QStandardItem* sourceCell = _treeModel->item(currentParent->row(), 2)) {
            sourceCell->setText(entry.source);
            sourceCell->setToolTip(entry.sourcePath);
        }
        firstDirectory = 1;
    }
    for (int i = firstDirectory; i < pathComponents.size() - 1; ++i) {
        currentParent = findOrCreateDirectory(currentParent, pathComponents[i]);
    }

    FileTreeItem* fileItem = new FileTreeItem(pathComponents.last(), FileTreeItem::File);
    fileItem->setFilePath(entry.path);
    fileItem->setData(entry.external, Qt::UserRole + 1);
    fileItem->setData(entry.resourcePath, Qt::UserRole + 2);
    fileItem->setData(entry.fromProject, Qt::UserRole + 3);
    fileItem->setData(entry.sourcePath, Qt::UserRole + 4);
    fileItem->setData(entry.externalSourceId, Qt::UserRole + 5);

    QStandardItem* typeItem = new QStandardItem(entry.extension);
    typeItem->setEditable(false);

    QStandardItem* sourceItem = new QStandardItem(entry.source);
    sourceItem->setEditable(false);
    if (!entry.sourcePath.isEmpty()) {
        sourceItem->setToolTip(entry.sourcePath);
    }

    QStandardItem* pathItem = new QStandardItem(entry.resourcePath);
    pathItem->setEditable(false);

    QStandardItem* proNameItem = new QStandardItem();
    proNameItem->setEditable(false);
    if (entry.extension == QLatin1String(".pro")) {
        proNameItem->setText(_resolvedProNames.value(entry.path));
        _proNameItems.insert(entry.path, proNameItem);
    }

    currentParent->appendRow(QList<QStandardItem*>() << fileItem << typeItem << sourceItem << pathItem << proNameItem);
}

void FileBrowserPanel::onProNamesResolved(const QHash<QString, QString>& namesByPath) {
    for (auto it = namesByPath.constBegin(); it != namesByPath.constEnd(); ++it) {
        _resolvedProNames.insert(it.key(), it.value());
        if (QStandardItem* item = _proNameItems.value(it.key())) {
            item->setText(it.value());
        }
    }
}

std::vector<FileBrowserEntry> FileBrowserPanel::filterEntriesForDisplay(
    const std::vector<FileBrowserEntry>& entries) const
{
    std::vector<FileBrowserEntry> filteredEntries;
    filteredEntries.reserve(entries.size());

    // Collapse case-only path aliases within the displayed namespace. External
    // sources already carry independent virtual roots, so identical internal paths
    // from different sources remain separate entries in All Mounted Resources.
    std::unordered_map<std::string, std::string> firstSpellingByFoldedPath;
    firstSpellingByFoldedPath.reserve(entries.size());
    for (const auto& entry : entries) {
        if (_resourcePickerMode) {
            if (entry.extension != QLatin1String(".frm")) {
                continue;
            }
            if (!_resourcePickerAllowsExternal && entry.external) {
                continue;
            }
            // Import mode deliberately excludes project-owned files: these are already
            // available to register directly through the Project + Target picker.
            if (_resourcePickerAllowsImport && entry.fromProject) {
                continue;
            }
            QString resourcePath = QDir::cleanPath(QDir::fromNativeSeparators(entry.resourcePath));
            while (resourcePath.startsWith(QLatin1Char('/'))) {
                resourcePath.remove(0, 1);
            }
            // FISSION's authored art paths are canonical lower-case directories with
            // lower-case .frm extensions. Do not offer a path which would be copied
            // verbatim but later fail to resolve on a case-sensitive runtime.
            if (!resourcePath.startsWith(_resourcePickerDirectory, Qt::CaseSensitive)
                || !resourcePath.endsWith(QStringLiteral(".frm"), Qt::CaseSensitive)) {
                continue;
            }
            const QString remainder = resourcePath.mid(_resourcePickerDirectory.size());
            if (remainder.isEmpty() || remainder.contains(QLatin1Char('/'))) {
                continue; // FISSION art registries address direct children by basename.
            }
            const std::string basename = QFileInfo(remainder).completeBaseName().toLower().toStdString();
            const bool validAssetName = !basename.empty() && basename.size() <= 31
                && std::all_of(basename.begin(), basename.end(), [](unsigned char ch) {
                    return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_';
                });
            if (!validAssetName || _resourcePickerExcludedNames.contains(basename)) {
                continue;
            }
        }
        if (_currentFileTypeFilter != "All Files" && entry.extension != _currentFileTypeFilter) {
            continue;
        }
        if (!entryMatchesScope(entry)) {
            continue;
        }

        const QString normalizedPath = QDir::cleanPath(QDir::fromNativeSeparators(entry.normalizedPath));
        const std::string spelling = normalizedPath.toUtf8().toStdString();
        std::string folded = spelling;
        std::transform(folded.begin(), folded.end(), folded.begin(), [](unsigned char ch) {
            return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A')) : static_cast<char>(ch);
        });
        const auto [first, inserted] = firstSpellingByFoldedPath.emplace(folded, spelling);
        if (!inserted && first->second != spelling) {
            // Primary mounted resources arrive before raw external browse entries,
            // so retain the path spelling used by the active resource stack.
            spdlog::debug("FileBrowserPanel: hiding case-only duplicate '{}' (using '{}')",
                spelling, first->second);
            continue;
        }
        filteredEntries.push_back(entry);
    }
    return filteredEntries;
}

void FileBrowserPanel::buildFileTree(const std::vector<FileBrowserEntry>& entries) {
    _proxyModel->setDynamicSortFilter(false); // bulk build: sort once at the end
    _proNameItems.clear();                    // the model clear below deletes the indexed items
    _treeModel->clear();
    _treeModel->setHorizontalHeaderLabels(QStringList() << "Name" << "Type" << "Source" << "Path" << "PRO Name");

    applyDefaultColumnVisibility();

    FileTreeItem* rootItem = static_cast<FileTreeItem*>(_treeModel->invisibleRootItem());

    const auto filteredEntries = filterEntriesForDisplay(entries);
    for (const auto& entry : filteredEntries) {
        if (!_currentSearchFilter.isEmpty() && !entry.path.contains(_currentSearchFilter, Qt::CaseInsensitive)) {
            continue;
        }
        insertFileRow(rootItem, entry);
    }

    for (int i = 0; i < _treeModel->rowCount(); ++i) {
        QModelIndex index = _treeModel->index(i, 0);
        _treeView->expand(index);
    }

    _proxyModel->setSourceModel(_treeModel);
    _proxyModel->sort(0, Qt::AscendingOrder);
    resizeNameColumnToContent();
    updateImportButton();
}

FileTreeItem* FileBrowserPanel::findOrCreateDirectory(FileTreeItem* parent, const QString& dirName) {
    for (int i = 0; i < parent->rowCount(); ++i) {
        QStandardItem* child = parent->child(i, 0);
        FileTreeItem* treeItem = static_cast<FileTreeItem*>(child);

        if (treeItem && treeItem->getType() == FileTreeItem::Directory
            && treeItem->text().compare(dirName, Qt::CaseInsensitive) == 0) {
            return treeItem;
        }
    }

    FileTreeItem* dirItem = new FileTreeItem(dirName, FileTreeItem::Directory);
    QStandardItem* typeItem = new QStandardItem("Directory");
    typeItem->setEditable(false);
    QStandardItem* sourceItem = new QStandardItem("");
    sourceItem->setEditable(false);
    QStandardItem* pathItem = new QStandardItem("");
    pathItem->setEditable(false);
    QStandardItem* proNameItem = new QStandardItem("");
    proNameItem->setEditable(false);

    parent->appendRow(QList<QStandardItem*>() << dirItem << typeItem << sourceItem << pathItem << proNameItem);
    return dirItem;
}

QString FileBrowserPanel::getFileExtension(const QString& filePath) const {
    QFileInfo fileInfo(filePath);
    QString suffix = fileInfo.suffix().toLower();
    return suffix.isEmpty() ? QString() : "." + suffix;
}

QString FileBrowserPanel::getFileIcon(const QString& extension) const {
    return extension;
}

void FileBrowserPanel::updateFileCount() {
    int totalFiles = static_cast<int>(_allEntries.size());

    // With no filter active every file is visible; skip the recursive proxy walk, which is
    // not cheap over tens of thousands of rows.
    if (_currentSearchFilter.isEmpty() && _currentFileTypeFilter == "All Files") {
        _statusLabel->setText(QString("%1 files loaded").arg(totalFiles));
        return;
    }

    int visibleFiles = 0;

    std::function<void(const QModelIndex&)> countVisibleFiles = [&](const QModelIndex& parent) {
        int rowCount = _proxyModel->rowCount(parent);
        for (int i = 0; i < rowCount; ++i) {
            QModelIndex proxyIndex = _proxyModel->index(i, 0, parent);
            if (proxyIndex.isValid()) {
                QModelIndex sourceIndex = _proxyModel->mapToSource(proxyIndex);
                QStandardItem* item = _treeModel->itemFromIndex(sourceIndex);
                if (item) {
                    FileTreeItem* treeItem = static_cast<FileTreeItem*>(item);
                    if (treeItem->getType() == FileTreeItem::File) {
                        visibleFiles++;
                    }
                }
                countVisibleFiles(proxyIndex);
            }
        }
    };

    countVisibleFiles(QModelIndex());

    if (!_currentSearchFilter.isEmpty() || _currentFileTypeFilter != "All Files") {
        _statusLabel->setText(QString("Showing %1 of %2 files")
                .arg(visibleFiles)
                .arg(totalFiles));
    } else {
        _statusLabel->setText(QString("%1 files loaded").arg(totalFiles));
    }
}

void FileBrowserPanel::refreshFileList() {
    spdlog::debug("FileBrowserPanel: Refreshing file list");
    loadFiles();
}

void FileBrowserPanel::setSearchFilter(const QString& filter) {
    _currentSearchFilter = filter;
    updateFileDisplay();
}

void FileBrowserPanel::setFileTypeFilter(const QString& fileType) {
    _currentFileTypeFilter = fileType;
    updateFileDisplay();
}

void FileBrowserPanel::onSearchTextChanged(const QString& text) {
    _currentSearchFilter = text;

    _searchTimer->stop();
    _searchTimer->start();
}

void FileBrowserPanel::performDebouncedSearch() {
    if (!_currentSearchFilter.isEmpty()) {
        QString escapedText = QRegularExpression::escape(_currentSearchFilter);
        QRegularExpression regex(escapedText, QRegularExpression::CaseInsensitiveOption);
        _proxyModel->setFilterRegularExpression(regex);
        expandFilteredItems();
    } else {
        _proxyModel->setFilterRegularExpression(QRegularExpression(""));
        _treeView->collapseAll();
        for (int i = 0; i < _proxyModel->rowCount(); ++i) {
            _treeView->expand(_proxyModel->index(i, 0));
        }
    }

    updateFileCount();
}

void FileBrowserPanel::onFileTypeChanged(const QString& fileType) {
    setFileTypeFilter(fileType);
}

void FileBrowserPanel::onRefreshClicked() {
    refreshFileList();
}

void FileBrowserPanel::onTreeItemClicked(const QModelIndex& index) {
    if (!index.isValid())
        return;

    QModelIndex sourceIndex = _proxyModel->mapToSource(index);
    QStandardItem* item = _treeModel->itemFromIndex(sourceIndex);
    FileTreeItem* treeItem = static_cast<FileTreeItem*>(item);

    if (treeItem && treeItem->getType() == FileTreeItem::Directory) {
        const QString sourceId = treeItem->data(Qt::UserRole + 5).toString();
        if (!sourceId.isEmpty()) {
            const QString sourceName = treeItem->data(Qt::UserRole + 6).toString();
            const QString sourcePath = treeItem->data(Qt::UserRole + 4).toString();
            Q_EMIT statusMessageRequested(QStringLiteral("%1 :: %2").arg(sourceName, sourcePath));
        }
        return;
    }

    if (treeItem && treeItem->getType() == FileTreeItem::File) {
        QString filePath = treeItem->getFilePath();
        spdlog::debug("FileBrowserPanel: File selected: {}", filePath.toStdString());
        Q_EMIT fileSelected(filePath);

        const QString sourcePath = treeItem->data(Qt::UserRole + 4).toString();
        const QString relativePath = treeItem->data(Qt::UserRole + 2).toString();
        const QString externalSourceId = treeItem->data(Qt::UserRole + 5).toString();
        QString physicalPath;
        if (!externalSourceId.isEmpty()) {
            physicalPath = QStringLiteral("%1 :: %2").arg(sourcePath, relativePath);
        } else if (treeItem->data(Qt::UserRole + 1).toBool()) {
            physicalPath = QDir(sourcePath).absoluteFilePath(relativePath);
        } else if (!sourcePath.isEmpty()) {
            physicalPath = QDir(sourcePath).absoluteFilePath(relativePath);
        } else {
            physicalPath = QFileInfo(filePath).absoluteFilePath();
        }
        Q_EMIT statusMessageRequested(QDir::toNativeSeparators(physicalPath));
    }
}

void FileBrowserPanel::onTreeItemDoubleClicked(const QModelIndex& index) {
    if (_resourcePickerMode) {
        return;
    }
    if (!index.isValid())
        return;

    if (_isLoading) {
        QMessageBox::information(this, "Loading in Progress",
            "Files are still being loaded. Please wait for loading to complete before opening files.");
        return;
    }

    QModelIndex sourceIndex = _proxyModel->mapToSource(index);
    QModelIndex fileItemIndex = sourceIndex.sibling(sourceIndex.row(), 0);
    QStandardItem* item = _treeModel->itemFromIndex(fileItemIndex);
    FileTreeItem* treeItem = static_cast<FileTreeItem*>(item);
    if (!treeItem || treeItem->getType() != FileTreeItem::File) {
        return;
    }

    const QString filePath = treeItem->getFilePath();
    const QString relativePath = treeItem->data(Qt::UserRole + 2).toString();
    const bool external = treeItem->data(Qt::UserRole + 1).toBool();
    const bool fromProject = treeItem->data(Qt::UserRole + 3).toBool();
    const QString scope = _sourceScopeComboBox->currentData().toString();

    if (_isFissionModProject
        && project::isFissionManagedResourcePath(relativePath.toStdString())) {
        QMessageBox::information(this, tr("Project-Managed Resource"),
            tr("This FISSION registry or index is generated from the project model. Edit the corresponding project data in MUCK instead of opening or importing this generated file directly."));
        return;
    }

    // The combined view is an import staging area: references are never opened directly.
    // In Target & Dependencies, double-clicking an editable reference explicitly starts
    // a project override before handing the project-owned path to the normal editor flow.
    if (!fromProject) {
        if (external && scope == QLatin1String("all")) {
            const bool editable = isEditableResource(filePath);
            const auto answer = QMessageBox::question(this, tr("Import Resource into Project?"),
                editable
                    ? tr("This resource is outside your project. Would you like to import a copy into the project before opening it?\n\nThe original resource will not be modified.")
                    : tr("This resource is outside your project. Would you like to import a copy into the project?\n\nThe original resource will not be modified."),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
            if (answer != QMessageBox::Yes) {
                return;
            }
            if (importExternalFile(filePath, relativePath, true,
                    treeItem->data(Qt::UserRole + 5).toString(), false)) {
                if (editable) {
                    if (relativePath.endsWith(".pro", Qt::CaseInsensitive)) {
                        openProEditor(relativePath);
                    } else if (relativePath.endsWith(".map", Qt::CaseInsensitive)) {
                        Q_EMIT fileDoubleClicked(relativePath);
                    } else {
                        const std::filesystem::path projectFile = _projectRoot
                            / std::filesystem::path(relativePath.toStdString());
                        Q_EMIT fileDoubleClicked(QString::fromStdString(projectFile.string()));
                    }
                }
                refreshFileList();
            }
            return;
        }
        if (scope != QLatin1String("target") || !isEditableResource(filePath)) {
            return;
        }
        if (importExternalFile(filePath, relativePath, external, treeItem->data(Qt::UserRole + 5).toString(), false)) {
            if (filePath.endsWith(".pro", Qt::CaseInsensitive)) {
                openProEditor(filePath);
            } else {
                Q_EMIT fileDoubleClicked(filePath);
            }
            refreshFileList();
        }
        return;
    }

    if (filePath.endsWith(".pro", Qt::CaseInsensitive)) {
        openProEditor(filePath);
        return;
    }
    Q_EMIT fileDoubleClicked(filePath);
}

void FileBrowserPanel::updateFileDisplay() {
    if (_isLoading) {
        return;
    }
    buildFileTree(_allEntries);
    updateFileCount();
}

void FileBrowserPanel::onFilesLoaded(const std::vector<FileBrowserEntry>& entries) {
    spdlog::debug("FileBrowserPanel::onFilesLoaded called with {} target/project entries", entries.size());
    _allEntries = entries;

    if (_externalResourceSources != nullptr) {
        for (const resource::ExternalResourceSourceInfo& source : _externalResourceSources->sources()) {
            if (source.resources == nullptr) {
                continue;
            }
            const auto sourceFiles = source.resources->files().list();
            for (const auto& sourceFile : sourceFiles) {
                QString resourcePath = QString::fromStdString(sourceFile.generic_string());
                while (resourcePath.startsWith('/')) {
                    resourcePath.remove(0, 1);
                }
                if (resourcePath.isEmpty()
                    || resourcePath.startsWith(QStringLiteral(".git/"), Qt::CaseInsensitive)
                    || resourcePath.startsWith(QStringLiteral(".muck/"), Qt::CaseInsensitive)) {
                    continue;
                }

                FileBrowserEntry entry;
                const QString sourceNamespace = QString::fromStdString(source.name);
                entry.path = sourceNamespace + QLatin1Char('/') + resourcePath;
                entry.resourcePath = resourcePath;
                entry.normalizedPath = entry.path;
                const QString suffix = QFileInfo(resourcePath).suffix().toLower();
                if (!suffix.isEmpty()) {
                    entry.extension = QLatin1Char('.') + suffix;
                    _fileTypes.insert(entry.extension.toStdString());
                }
                entry.source = tr("Reference: %1").arg(QString::fromStdString(source.name));
                entry.sourcePath = QString::fromStdString(source.rootPath.string());
                entry.external = true;
                entry.externalSourceId = QString::fromStdString(source.id);
                if (const auto mountInfo = source.resources->files().sourceInfo(resourcePath.toStdString())) {
                    entry.fromArchive = mountInfo->kind == resource::MountedSourceInfo::Kind::Dat;
                }
                _allEntries.push_back(std::move(entry));
            }
        }
    }

    updateFileTypeComboBox();
    buildFileTreeProgressive(_allEntries);
}

void FileBrowserPanel::onFileTypesExtracted(const std::unordered_set<std::string>& fileTypes) {
    spdlog::debug("FileBrowserPanel::onFileTypesExtracted called with {} types", fileTypes.size());
    _fileTypes = fileTypes;

    updateFileTypeComboBox();

    spdlog::debug("FileBrowserPanel: Extracted {} file types", fileTypes.size());
}

void FileBrowserPanel::onLoadingProgress(int current, int total, const QString& status) {
    if (total > 0) {
        _progressBar->setRange(0, total);
        _progressBar->setValue(current);
    }
    _statusLabel->setText(status);
}

void FileBrowserPanel::onLoadingError(const QString& error) {
    spdlog::error("FileBrowserPanel: Loading error: {}", error.toStdString());
    _statusLabel->setText("Error: " + error);
    _progressBar->setVisible(false);
    _isLoading = false;
}

void FileBrowserPanel::buildFileTreeProgressive(const std::vector<FileBrowserEntry>& entries) {
    auto filteredEntries = filterEntriesForDisplay(entries);
    spdlog::debug("FileBrowserPanel: Starting progressive build of {} filtered files", filteredEntries.size());
    startProgressiveTreeBuild(std::move(filteredEntries));
}

void FileBrowserPanel::startProgressiveTreeBuild(std::vector<FileBrowserEntry> filteredEntries) {
    _populationStart = std::chrono::steady_clock::now();
    _pendingEntries = std::move(filteredEntries);
    _currentChunkIndex = 0;

    // Detached from the proxy for the bulk build: attached, every appendRow pays proxy mapping and a
    // sorted insert. Detached, the proxy maps everything once on re-attach.
    _proxyModel->setSourceModel(nullptr);

    _proNameItems.clear(); // the model clear below deletes the indexed items
    _treeModel->clear();
    _treeModel->setHorizontalHeaderLabels(QStringList() << "Name" << "Type" << "Source" << "Path" << "PRO Name");
    applyDefaultColumnVisibility();

    _chunkTimer->stop(); // a pending re-queue from a previous population must not double-pump
    _progressBar->setRange(0, static_cast<int>(_pendingEntries.size()));
    _progressBar->setValue(0);
    _statusLabel->setText("Building file tree...");

    processNextChunk();
}

void FileBrowserPanel::processNextChunk() {
    if (_currentChunkIndex >= _pendingEntries.size()) {
        _isLoading = false;
        _progressBar->setVisible(false);

        _proxyModel->setSourceModel(_treeModel);
        _proxyModel->sort(0, Qt::AscendingOrder);

        if (!_savedExpandedPaths.isEmpty()) {
            restoreExpandedPaths(_savedExpandedPaths);
            _savedExpandedPaths.clear();
        }

        resizeNameColumnToContent();
        updateFileCount();
        updateImportButton();

        spdlog::info("FileBrowserPanel: built tree with {} rows in {}ms", _pendingEntries.size(),
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - _populationStart).count());
        return;
    }

    FileTreeItem* rootItem = static_cast<FileTreeItem*>(_treeModel->invisibleRootItem());

    // No nested processEvents here. Re-entrant pumping let other timers - notably the SFML render
    // loop - run long work re-entrantly, freezing a map load's progress bar until the load finished,
    // and let a settings change delete this panel mid-chunk. The queued re-invoke below yields instead.
    const auto chunkStart = std::chrono::steady_clock::now();
    size_t endIndex = std::min(_currentChunkIndex + CHUNK_SIZE, _pendingEntries.size());
    for (size_t i = _currentChunkIndex; i < endIndex; ++i) {
        insertFileRow(rootItem, _pendingEntries[i]);
    }
    // A chunk is pure in-memory work and should take low milliseconds; if one is slow the
    // whole "Building tree" phase crawls, so make the culprit visible in the Log panel.
    const auto chunkMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - chunkStart).count();
    if (chunkMs > 250) {
        spdlog::warn("FileBrowserPanel: tree-build chunk {}..{} took {}ms", _currentChunkIndex, endIndex, chunkMs);
    }

    _currentChunkIndex = endIndex;
    _progressBar->setValue(static_cast<int>(_currentChunkIndex));
    _statusLabel->setText(QString("Building tree... %1/%2 files")
            .arg(_currentChunkIndex)
            .arg(_pendingEntries.size()));

    // A single-shot timer, NOT a queued invocation: a self-re-posting event chain never lets the loop
    // reach its about-to-idle phase, which on macOS is when widget paints flush, so progress updated
    // but never painted. A 1ms timer lets the loop sleep briefly between chunks.
    _chunkTimer->start();
}

void FileBrowserPanel::onCustomContextMenuRequested(const QPoint& pos) {
    QModelIndex index = _treeView->indexAt(pos);
    if (!index.isValid()) {
        return;
    }
    _treeView->setCurrentIndex(index);

    QModelIndex sourceIndex = _proxyModel->mapToSource(index);
    QModelIndex nameIndex = sourceIndex.sibling(sourceIndex.row(), 0);
    FileTreeItem* item = static_cast<FileTreeItem*>(_treeModel->itemFromIndex(nameIndex));
    if (!item) {
        return;
    }

    if (item->getType() == FileTreeItem::Directory) {
        const QString sourceId = item->data(Qt::UserRole + 5).toString();
        if (sourceId.isEmpty()) {
            return;
        }
        QMenu contextMenu(this);
        QAction* unmountAction = contextMenu.addAction(tr("Unmount Reference Source"));
        QAction* selectedAction = contextMenu.exec(_treeView->viewport()->mapToGlobal(pos));
        if (selectedAction == unmountAction) {
            Q_EMIT externalResourceUnmountRequested(sourceId);
        }
        return;
    }
    if (item->getType() != FileTreeItem::File) {
        return;
    }

    const QString filePath = item->getFilePath();
    const bool external = item->data(Qt::UserRole + 1).toBool();
    const QString relativePath = item->data(Qt::UserRole + 2).toString();
    const bool fromProject = item->data(Qt::UserRole + 3).toBool();
    const bool targetScope = _sourceScopeComboBox->currentData().toString() == QLatin1String("target");

    QMenu contextMenu(this);
    QAction* openAction = nullptr;
    QAction* editProAction = nullptr;
    QAction* executeScriptAction = nullptr;
    QAction* editInProjectAction = nullptr;
    QAction* importAction = nullptr;
    QAction* exportAction = nullptr;

    if (fromProject) {
        if (filePath.endsWith(".map", Qt::CaseInsensitive)) {
            openAction = contextMenu.addAction("Open Map");
            openAction->setIcon(createIcon(":/icons/filetypes/map.svg"));
        } else if (filePath.endsWith(".pro", Qt::CaseInsensitive)) {
            editProAction = contextMenu.addAction("Edit PRO");
            editProAction->setIcon(createIcon(":/icons/actions/settings.svg"));
            contextMenu.addSeparator();
            openAction = contextMenu.addAction("Open with System Editor");
            openAction->setIcon(createIcon(":/icons/actions/open.svg"));
#ifdef GECK_SCRIPTING_ENABLED
        } else if (filePath.endsWith(".luau", Qt::CaseInsensitive) || filePath.endsWith(".lua", Qt::CaseInsensitive)) {
            executeScriptAction = contextMenu.addAction("Execute script");
            executeScriptAction->setIcon(createIcon(":/icons/filetypes/luau.svg"));
            contextMenu.addSeparator();
            openAction = contextMenu.addAction("Open with System Editor");
            openAction->setIcon(createIcon(":/icons/filetypes/text.svg"));
#endif
        } else if (isTextFile(filePath)) {
            openAction = contextMenu.addAction("Open with System Editor");
            openAction->setIcon(createIcon(":/icons/filetypes/text.svg"));
        } else {
            openAction = contextMenu.addAction("Open");
            openAction->setIcon(createIcon(":/icons/actions/open.svg"));
        }
        exportAction = contextMenu.addAction("Export");
        exportAction->setIcon(createIcon(":/icons/actions/save.svg"));
    } else {
        // Every reference source is read-only. It can be imported into the project or
        // exported as a standalone file, but is never opened for in-place editing.
        importAction = contextMenu.addAction("Import into Project");
        importAction->setIcon(createIcon(":/icons/actions/save.svg"));
        const bool managedRegistry = _isFissionModProject
            && project::isFissionManagedResourcePath(relativePath.toStdString());
        importAction->setEnabled(!_projectRoot.empty() && !managedRegistry);
        if (managedRegistry) {
            importAction->setToolTip(tr("This index is generated by MUCK from the project model."));
        }
        if (targetScope && !_projectRoot.empty() && !managedRegistry && isEditableResource(filePath)) {
            editInProjectAction = contextMenu.addAction("Edit in Project");
            editInProjectAction->setIcon(createIcon(":/icons/actions/open.svg"));
        }
        exportAction = contextMenu.addAction("Export");
        exportAction->setIcon(createIcon(":/icons/actions/save.svg"));
    }

    QAction* selectedAction = contextMenu.exec(_treeView->viewport()->mapToGlobal(pos));
    if (!selectedAction) {
        return;
    }

    if (selectedAction == openAction) {
        Q_EMIT fileDoubleClicked(filePath);
    } else if (selectedAction == executeScriptAction) {
        executeScript(filePath);
    } else if (selectedAction == editProAction) {
        openProEditor(filePath);
    } else if (selectedAction == importAction) {
        importExternalFile(filePath, relativePath, external, item->data(Qt::UserRole + 5).toString());
    } else if (selectedAction == editInProjectAction) {
        if (importExternalFile(filePath, relativePath, external, item->data(Qt::UserRole + 5).toString(), false)) {
            if (filePath.endsWith(".pro", Qt::CaseInsensitive)) {
                openProEditor(filePath);
            } else {
                Q_EMIT fileDoubleClicked(filePath);
            }
            refreshFileList();
        }
    } else if (selectedAction == exportAction) {
        exportFile(filePath,
            external ? item->data(Qt::UserRole + 5).toString() : QString(),
            external ? relativePath : QString());
    }
}

void FileBrowserPanel::exportFile(
    const QString& filePath,
    const QString& externalSourceId,
    const QString& externalResourcePath) {
    try {
        _statusLabel->setText(QString("Exporting %1...").arg(filePath));

        QFileInfo fileInfo(filePath);
        QString defaultFileName = fileInfo.fileName();

        QString filter = QString("*%1;;All Files (*.*)").arg(fileInfo.suffix().isEmpty() ? "" : "." + fileInfo.suffix());
        QString saveFilePath = QtDialogs::saveFile(this, "Export File", filter);

        if (saveFilePath.isEmpty()) {
            _statusLabel->setText("Export cancelled");
            return;
        }

        QFileInfo saveInfo(saveFilePath);
        if (saveInfo.suffix().isEmpty() && !fileInfo.suffix().isEmpty()) {
            saveFilePath += "." + fileInfo.suffix();
        }

        const auto buffer = externalSourceId.isEmpty()
            ? _resourcesShared->files().readRawBytes(filePath.toStdString())
            : (_externalResourceSources != nullptr
                ? _externalResourceSources->readRawBytes(externalSourceId.toStdString(),
                    (externalResourcePath.isEmpty() ? filePath : externalResourcePath).toStdString())
                : std::nullopt);
        if (!buffer) {
            QMessageBox::critical(this, "Export Error",
                QString("Failed to open file from data paths: %1").arg(filePath));
            _statusLabel->setText("Export failed: Could not open source file");
            return;
        }

        QFile outputFile(saveFilePath);
        if (!outputFile.open(QIODevice::WriteOnly)) {
            QMessageBox::critical(this, "Export Error",
                QString("Failed to create output file: %1\n%2").arg(saveFilePath).arg(outputFile.errorString()));
            _statusLabel->setText("Export failed: Could not create output file");
            return;
        }

        qint64 bytesWritten = outputFile.write(reinterpret_cast<const char*>(buffer->data()), static_cast<qint64>(buffer->size()));
        outputFile.close();

        if (bytesWritten != static_cast<qint64>(buffer->size())) {
            QMessageBox::warning(this, "Export Warning",
                QString("File was partially written: %1 of %2 bytes").arg(bytesWritten).arg(buffer->size()));
        }

        _statusLabel->setText(QString("Exported %1 (%2 bytes)").arg(fileInfo.fileName()).arg(bytesWritten));
        spdlog::debug("FileBrowserPanel: Exported {} to {} ({} bytes)",
            filePath.toStdString(), saveFilePath.toStdString(), bytesWritten);

        Q_EMIT fileExportRequested(filePath);

    } catch (const std::exception& e) {
        QMessageBox::critical(this, "Export Error",
            QString("An error occurred during export: %1").arg(e.what()));
        _statusLabel->setText("Export failed");
        spdlog::error("FileBrowserPanel: Export failed for {}: {}", filePath.toStdString(), e.what());
    }
}

void FileBrowserPanel::executeScript(const QString& filePath) {
    auto buffer = _resourcesShared->files().readRawBytes(filePath.toStdString());
    if (!buffer) {
        QMessageBox::critical(this, "Execute Script",
            QString("Failed to read script from data paths: %1").arg(filePath));
        return;
    }

    const QString source = QString::fromUtf8(reinterpret_cast<const char*>(buffer->data()),
        static_cast<qsizetype>(buffer->size()));
    spdlog::debug("FileBrowserPanel: Loading script into the console: {}", filePath.toStdString());
    Q_EMIT executeScriptRequested(source);
}

void FileBrowserPanel::resizeNameColumnToContent() {
    if (!_treeView || !_treeModel) {
        return;
    }

    _treeView->resizeColumnToContents(0);

    QHeaderView* header = _treeView->header();
    if (header->sectionSize(0) > 500) {
        header->resizeSection(0, 500);
    }
}

QSet<QString> FileBrowserPanel::saveExpandedPaths() const {
    QSet<QString> expanded;
    if (!_treeView || !_proxyModel || !_treeModel) {
        return expanded;
    }

    std::function<void(const QModelIndex&, const QString&)> collect =
        [&](const QModelIndex& proxyParent, const QString& parentPath) {
            for (int i = 0; i < _proxyModel->rowCount(proxyParent); ++i) {
                QModelIndex proxyIndex = _proxyModel->index(i, 0, proxyParent);
                QModelIndex sourceIndex = _proxyModel->mapToSource(proxyIndex);
                auto* item = dynamic_cast<FileTreeItem*>(_treeModel->itemFromIndex(sourceIndex));
                if (!item || item->getType() != FileTreeItem::Directory) {
                    continue;
                }
                QString path = parentPath + "/" + item->text();
                if (_treeView->isExpanded(proxyIndex)) {
                    expanded.insert(path);
                    collect(proxyIndex, path);
                }
            }
        };

    collect(QModelIndex(), "");
    return expanded;
}

void FileBrowserPanel::restoreExpandedPaths(const QSet<QString>& paths) {
    if (paths.isEmpty() || !_treeView || !_proxyModel || !_treeModel) {
        return;
    }

    std::function<void(const QModelIndex&, const QString&)> restore =
        [&](const QModelIndex& proxyParent, const QString& parentPath) {
            for (int i = 0; i < _proxyModel->rowCount(proxyParent); ++i) {
                QModelIndex proxyIndex = _proxyModel->index(i, 0, proxyParent);
                QModelIndex sourceIndex = _proxyModel->mapToSource(proxyIndex);
                auto* item = dynamic_cast<FileTreeItem*>(_treeModel->itemFromIndex(sourceIndex));
                if (!item || item->getType() != FileTreeItem::Directory) {
                    continue;
                }
                QString path = parentPath + "/" + item->text();
                if (paths.contains(path)) {
                    _treeView->expand(proxyIndex);
                    restore(proxyIndex, path);
                }
            }
        };

    restore(QModelIndex(), "");
}

void FileBrowserPanel::openProEditor(const QString& filePath) {
    if (_isLoading) {
        QMessageBox::information(this, "Loading in Progress",
            "Files are still being loaded. Please wait for loading to complete before opening PRO files.");
        return;
    }

    try {
        _statusLabel->setText(QString("Loading PRO file: %1...").arg(filePath));

        auto buffer = _resourcesShared->files().readRawBytes(filePath.toStdString());
        if (!buffer) {
            QMessageBox::critical(this, "PRO Editor Error",
                QString("Failed to open PRO file from data paths: %1").arg(filePath));
            _statusLabel->setText("PRO Editor failed: Could not open PRO file");
            return;
        }
        auto pro = ReaderFactory::readFileFromMemory<Pro>(*buffer, filePath.toStdString());

        if (!pro) {
            QMessageBox::critical(this, "PRO Editor Error",
                "Failed to parse PRO file. It may be corrupted or in an unsupported format.");
            _statusLabel->setText("PRO Editor failed: Could not parse PRO file");

            return;
        }

        pro->setPath(std::filesystem::path(filePath.toStdString()));

        ProEditorDialog dialog(*_resourcesShared, std::shared_ptr<Pro>(pro.release()), this);
        dialog.exec();

        _statusLabel->setText("Ready");

    } catch (const std::exception& e) {
        QMessageBox::critical(this, "PRO Editor Error",
            QString("Failed to open PRO editor: %1").arg(e.what()));
        _statusLabel->setText("PRO Editor failed");
        spdlog::error("FileBrowserPanel::openProEditor failed: {}", e.what());
    }
}

void FileBrowserPanel::expandFilteredItems() {
    int totalVisibleRows = 0;

    std::function<void(const QModelIndex&)> countRows = [&](const QModelIndex& parent) {
        int rowCount = _proxyModel->rowCount(parent);
        totalVisibleRows += rowCount;
        if (totalVisibleRows > 200)
            return; // Stop counting if too many items

        for (int i = 0; i < rowCount && totalVisibleRows <= 200; ++i) {
            QModelIndex index = _proxyModel->index(i, 0, parent);
            if (index.isValid()) {
                countRows(index);
            }
        }
    };

    countRows(QModelIndex());

    if (totalVisibleRows > 200) {
        for (int i = 0; i < _proxyModel->rowCount(); ++i) {
            _treeView->expand(_proxyModel->index(i, 0));
        }
        return;
    }

    _treeView->setUpdatesEnabled(false);

    std::function<void(const QModelIndex&, int)> expandRecursive = [&](const QModelIndex& parent, int depth) {
        if (depth > 3)
            return; // Limit expansion depth to prevent UI freeze

        int rowCount = _proxyModel->rowCount(parent);
        for (int i = 0; i < rowCount; ++i) {
            QModelIndex index = _proxyModel->index(i, 0, parent);
            if (index.isValid()) {
                _treeView->expand(index);
                expandRecursive(index, depth + 1);
            }
        }
    };

    expandRecursive(QModelIndex(), 0);

    _treeView->setUpdatesEnabled(true);
}

void FileBrowserPanel::setupHeaderContextMenu() {
    QHeaderView* header = _treeView->header();
    header->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(header, &QHeaderView::customContextMenuRequested, this, &FileBrowserPanel::showHeaderContextMenu);
}

void FileBrowserPanel::showHeaderContextMenu(const QPoint& pos) {
    QHeaderView* header = _treeView->header();
    QMenu contextMenu(this);

    QStringList columnNames = { "Name", "Type", "Source", "Path", "PRO Name" };

    for (int i = 0; i < columnNames.size(); ++i) {
        QAction* action = contextMenu.addAction(columnNames[i]);
        action->setCheckable(true);
        action->setChecked(!_treeView->isColumnHidden(i));
        action->setData(i);

        if (i == 0) {
            action->setEnabled(false);
        }

        connect(action, &QAction::triggered, [this, i]() {
            toggleColumnVisibility(i);
        });
    }

    contextMenu.exec(header->mapToGlobal(pos));
}

void FileBrowserPanel::toggleColumnVisibility(int column) {
    if (column == 0)
        return;

    bool currentlyHidden = _treeView->isColumnHidden(column);
    _treeView->setColumnHidden(column, !currentlyHidden);
}

void FileBrowserPanel::applyDefaultColumnVisibility() {
    for (int i = 0; i < 5; ++i) {
        _treeView->setColumnHidden(i, !DEFAULT_COLUMN_VISIBILITY[i]);
    }
}

void FileBrowserPanel::setProjectContext(const std::filesystem::path& root, const std::vector<std::string>& dependencies,
    bool fissionModProject, const std::vector<std::filesystem::path>& baseGameDataPaths) {
    _projectRoot = root;
    _baseGameDataPaths = baseGameDataPaths;
    _projectDependencies = dependencies;
    _isFissionModProject = fissionModProject;
    _projectOnlyCheckBox->setEnabled(!_projectRoot.empty());

    // Project context is assigned programmatically as windows open, close, and switch
    // projects. Those transitions must not overwrite the user's persistent preference.
    // A project-only filter is meaningful only while a project is active, so temporarily
    // deactivate it for standalone browsing and restore the saved preference when a
    // project context becomes available again.
    const QSignalBlocker blocker(_projectOnlyCheckBox);
    if (_projectRoot.empty()) {
        _projectOnlyCheckBox->setChecked(false);
        _projectOnly = false;
    } else {
        const bool rememberedProjectOnly = QSettings().value("fileBrowser/projectOnly", false).toBool();
        _projectOnlyCheckBox->setChecked(rememberedProjectOnly);
        _projectOnly = rememberedProjectOnly;
    }
    updateImportButton();
}

void FileBrowserPanel::setResourcePickerMode(
    const QString& resourceDirectory, bool allowExternalSources, bool allowImport,
    const std::vector<std::string>& excludedAssetNames)
{
    QString normalized = QDir::cleanPath(QDir::fromNativeSeparators(resourceDirectory));
    while (normalized.startsWith(QLatin1Char('/'))) {
        normalized.remove(0, 1);
    }
    if (!normalized.isEmpty() && !normalized.endsWith(QLatin1Char('/'))) {
        normalized += QLatin1Char('/');
    }
    _resourcePickerMode = true;
    _resourcePickerAllowsExternal = allowExternalSources;
    _resourcePickerAllowsImport = allowImport;
    _resourcePickerDirectory = normalized;
    _resourcePickerExcludedNames.clear();
    for (const std::string& name : excludedAssetNames) {
        std::string folded = name;
        std::transform(folded.begin(), folded.end(), folded.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        _resourcePickerExcludedNames.insert(std::move(folded));
    }
    _currentFileTypeFilter = QStringLiteral(".frm");
    if (_searchLineEdit) {
        _searchLineEdit->setPlaceholderText(tr("Search mounted FRM resources..."));
    }

    if (_mountExternalButton) {
        _mountExternalButton->hide();
    }
    if (_projectOnlyCheckBox) {
        // A user's saved "project only" preference must not silently narrow this
        // purpose-built picker. Registration needs Project + Target & Dependencies;
        // import needs All Mounted Resources.
        _projectOnly = false;
        {
            const QSignalBlocker blocker(_projectOnlyCheckBox);
            _projectOnlyCheckBox->setChecked(false);
        }
        _projectOnlyCheckBox->hide();
    }
    if (_sourceScopeComboBox) {
        const QString scope = allowExternalSources ? QStringLiteral("all") : QStringLiteral("project-target");
        const int scopeIndex = _sourceScopeComboBox->findData(scope);
        if (scopeIndex >= 0) {
            _sourceScopeComboBox->setCurrentIndex(scopeIndex);
        }
        _sourceScopeComboBox->setEnabled(false);
    }
    if (_importButton) {
        _importButton->setObjectName(QStringLiteral("fileBrowserImportResourceButton"));
        _importButton->setVisible(allowImport);
        _importButton->setText(tr("Import selected FRM into Project"));
        _importButton->setToolTip(tr("Copy the selected mounted FRM into this project's %1 folder.")
            .arg(normalized));
    }
    if (_fileTypeComboBox) {
        updateFileTypeComboBox();
        _fileTypeComboBox->setEnabled(false);
    }
    if (_treeView) {
        _treeView->setObjectName(QStringLiteral("fileBrowserResourcePickerTree"));
    }
    buildFileTreeProgressive(_allEntries);
}

void FileBrowserPanel::setResourcePickerDestinationValidator(
    std::function<bool(const std::filesystem::path&)> validator)
{
    _resourcePickerDestinationValidator = std::move(validator);
}

std::optional<FileBrowserEntry> FileBrowserPanel::selectedResourceEntry() const
{
    if (_treeView == nullptr || _proxyModel == nullptr || _treeModel == nullptr) {
        return std::nullopt;
    }
    const QModelIndex current = _treeView->currentIndex();
    if (!current.isValid()) {
        return std::nullopt;
    }
    const QModelIndex mapped = _proxyModel->mapToSource(current);
    const QModelIndex sourceIndex = mapped.sibling(mapped.row(), 0);
    const auto* item = dynamic_cast<const FileTreeItem*>(_treeModel->itemFromIndex(sourceIndex));
    if (item == nullptr || item->getType() != FileTreeItem::File) {
        return std::nullopt;
    }
    const QString path = item->getFilePath();
    const auto found = std::find_if(_allEntries.begin(), _allEntries.end(), [&path](const FileBrowserEntry& entry) {
        return entry.path == path;
    });
    if (found == _allEntries.end()) {
        return std::nullopt;
    }
    return *found;
}

void FileBrowserPanel::setExternalResourceSourceManager(resource::ExternalResourceSourceManager* manager) {
    if (_externalResourceSources == manager) {
        return;
    }
    _externalResourceSources = manager;
    if (manager != nullptr && _loaderThread == nullptr) {
        refreshFileList();
    }
}

bool FileBrowserPanel::entryMatchesScope(const FileBrowserEntry& entry) const {
    if (_projectOnly && !_projectRoot.empty() && !entry.fromProject) {
        return false;
    }
    const QString scope = _sourceScopeComboBox->currentData().toString();
    if (scope == QLatin1String("project")) {
        return entry.fromProject;
    }
    if (scope == QLatin1String("target")) {
        return !entry.fromProject && !entry.external;
    }
    if (scope == QLatin1String("project-target")) {
        return !entry.external;
    }
    // All Mounted Resources is the source-aware catalogue: project, target/dependencies,
    // and each independently mounted reference namespace are shown together.
    return true;
}

void FileBrowserPanel::onMountExternalFolderClicked() {
    const QString directory = QFileDialog::getExistingDirectory(
        this, tr("Mount Resource Folder"), QDir::homePath());
    if (!directory.isEmpty()) {
        Q_EMIT externalResourceMountRequested(directory);
    }
}

void FileBrowserPanel::onMountExternalArchiveClicked() {
    const QString archivePath = QFileDialog::getOpenFileName(
        this, tr("Mount .DAT Archive"), QDir::homePath(),
        tr("DAT Archives (*.dat *.DAT);;All Files (*.*)"));
    if (!archivePath.isEmpty()) {
        Q_EMIT externalResourceMountRequested(archivePath);
    }
}

bool FileBrowserPanel::isEditableResource(const QString& filePath) const {
    return filePath.endsWith(".map", Qt::CaseInsensitive)
        || filePath.endsWith(".pro", Qt::CaseInsensitive)
        || isTextFile(filePath);
}

void FileBrowserPanel::updateImportButton() {
    if (!_importButton || !_treeView || _projectRoot.empty()) {
        if (_importButton) {
            _importButton->setEnabled(false);
            _importButton->setToolTip(QString());
        }
        return;
    }

    const QModelIndex index = _treeView->currentIndex();
    if (!index.isValid()) {
        _importButton->setEnabled(false);
        _importButton->setToolTip(QString());
        return;
    }
    const QModelIndex sourceIndex = _proxyModel->mapToSource(index);
    const QModelIndex nameIndex = sourceIndex.sibling(sourceIndex.row(), 0);
    const auto* item = dynamic_cast<const FileTreeItem*>(_treeModel->itemFromIndex(nameIndex));
    const bool managedRegistry = item && _isFissionModProject
        && project::isFissionManagedResourcePath(item->data(Qt::UserRole + 2).toString().toStdString());
    _importButton->setEnabled(item && item->getType() == FileTreeItem::File
        && !item->data(Qt::UserRole + 3).toBool() && !managedRegistry);
    _importButton->setToolTip(managedRegistry
        ? tr("This index is generated by MUCK from the project model and cannot be imported directly.")
        : QString());
}

void FileBrowserPanel::importSelectedResource() {
    const QModelIndex index = _treeView->currentIndex();
    if (!index.isValid()) {
        return;
    }
    const QModelIndex sourceIndex = _proxyModel->mapToSource(index);
    const QModelIndex nameIndex = sourceIndex.sibling(sourceIndex.row(), 0);
    auto* item = dynamic_cast<FileTreeItem*>(_treeModel->itemFromIndex(nameIndex));
    if (!item || item->getType() != FileTreeItem::File || item->data(Qt::UserRole + 3).toBool()) {
        return;
    }
    importExternalFile(item->getFilePath(), item->data(Qt::UserRole + 2).toString(),
        item->data(Qt::UserRole + 1).toBool(), item->data(Qt::UserRole + 5).toString(),
        !_resourcePickerMode);
}

bool FileBrowserPanel::importExternalFile(const QString& filePath, const QString& relativePath,
    bool external, const QString& externalSourceId, bool refreshBrowser) {
    if (_projectRoot.empty()) {
        QMessageBox::information(this, tr("No Active Project"), tr("Open or create a project before importing resources."));
        return false;
    }

    std::filesystem::path relative = std::filesystem::path(relativePath.toStdString()).lexically_normal();
    if (_isFissionModProject && project::isFissionManagedResourcePath(relative.generic_string())) {
        QMessageBox::warning(this, tr("Import Not Allowed"),
            tr("This file is a FISSION-managed registry or index. MUCK generates these files from the project model; importing a copy from another game or mod could replace the project's registry and break runtime loading."));
        return false;
    }
    if (_isFissionModProject) {
        relative = project::canonicalFissionMapResourcePath(relative);
    }
    if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") {
        QMessageBox::critical(this, tr("Import Failed"), tr("The selected resource has an invalid project-relative path."));
        return false;
    }

    const std::filesystem::path destination = _projectRoot / relative;
    if (_resourcePickerMode && _resourcePickerDestinationValidator
        && !_resourcePickerDestinationValidator(destination)) {
        QMessageBox::warning(this, tr("Import Not Allowed"),
            tr("The selected destination is outside the safe project workspace or passes through a symbolic link."));
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(destination.parent_path(), ec);
    if (ec) {
        QMessageBox::critical(this, tr("Import Failed"), QString::fromStdString(ec.message()));
        return false;
    }

    const bool destinationAlreadyExists = std::filesystem::exists(destination, ec);
    if (destinationAlreadyExists) {
        const auto answer = QMessageBox::question(this, tr("Replace Existing Resource?"),
            tr("The project already contains %1. Replace it?").arg(relativePath),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes) {
            // Keep the reference source mounted; the project copy already wins in the
            // Project namespace and the source remains available for other objects.
            return true;
        }
    }

    QByteArray contents;
    if (external) {
        if (_externalResourceSources == nullptr) {
            QMessageBox::critical(this, tr("Import Failed"), tr("The external resource source is no longer available."));
            return false;
        }
        const auto bytes = _externalResourceSources->readRawBytes(
            externalSourceId.toStdString(), relative.generic_string());
        if (!bytes) {
            QMessageBox::critical(this, tr("Import Failed"), tr("Could not read the selected resource from its reference source."));
            return false;
        }
        contents = QByteArray(reinterpret_cast<const char*>(bytes->data()), static_cast<qsizetype>(bytes->size()));
    } else {
        const auto bytes = _resourcesShared->files().readRawBytes(filePath.toStdString());
        if (!bytes) {
            QMessageBox::critical(this, tr("Import Failed"), tr("Could not read the selected mounted resource."));
            return false;
        }
        contents = QByteArray(reinterpret_cast<const char*>(bytes->data()), static_cast<qsizetype>(bytes->size()));
    }

    QSaveFile output(QString::fromStdString(destination.string()));
    if (!output.open(QIODevice::WriteOnly) || output.write(contents) != contents.size() || !output.commit()) {
        QMessageBox::critical(this, tr("Import Failed"), tr("Could not write the resource into the project."));
        return false;
    }

    _resourcesShared->files().refresh();
    Q_EMIT projectResourceImported(QString::fromStdString(relative.generic_string()));
    if (refreshBrowser) {
        refreshFileList();
    }
    _statusLabel->setText(tr("Imported %1 into the project").arg(relativePath));
    if (!destinationAlreadyExists) {
        Q_EMIT statusMessageRequested(tr("Resource added to Project: %1")
            .arg(QDir::toNativeSeparators(QString::fromStdString(destination.string()))));
    }
    return true;
}

std::vector<std::filesystem::path> FileBrowserPanel::getNativeDirectoryPaths() const {
    std::vector<std::filesystem::path> nativeDirectories;

    // An open Project supplies its own base installation. Do not expose global standalone
    // Preferences paths as if they were part of this Project's native resource scope.
    auto dataPaths = _projectRoot.empty() ? _settings->getDataPaths() : _baseGameDataPaths;

    for (const auto& path : dataPaths) {
        if (std::filesystem::exists(path) && std::filesystem::is_directory(path)) {
            nativeDirectories.push_back(path);
        }
    }
    if (!_projectRoot.empty() && std::filesystem::exists(_projectRoot)
        && std::filesystem::is_directory(_projectRoot)) {
        nativeDirectories.push_back(_projectRoot);
    }

    return nativeDirectories;
}

} // namespace geck
