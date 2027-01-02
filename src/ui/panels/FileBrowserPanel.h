#pragma once

#include <QWidget>
#include <chrono>
#include <QTreeView>
#include <QStandardItemModel>
#include <QSortFilterProxyModel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QCheckBox>
#include <QPushButton>
#include <QLabel>
#include <QHeaderView>
#include <QTimer>
#include <QStandardItem>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <QMenu>
#include <QAction>
#include <QThread>
#include <QProgressBar>
#include <QPalette>
#include <vector>
#include <memory>
#include <unordered_set>
#include <unordered_map>
#include <atomic>
#include <QSet>
#include <QHash>

namespace geck {

namespace resource {
    class GameResources;
    class DataFileSystem;
    class ExternalResourceSourceManager;
}

class Settings;

/// One VFS file plus the display metadata the tree shows. The loader worker computes every
/// field on its background thread (source labels and PRO names hit the VFS and the proto
/// repository), so populating the tree on the UI thread is only item construction + appendRow.
struct FileBrowserEntry {
    QString path;           //!< unique virtual/display path; external paths include their source namespace
    QString normalizedPath; //!< display path, relative to its providing mount
    QString extension;      //!< lowercase ".ext", empty when the file has none
    QString source;         //!< display label of the mount that provides the file
    QString sourcePath;     //!< physical directory or archive providing the winning copy
    bool fromArchive = false; //!< provided by a .dat archive
    bool fromProject = false; //!< winning source is inside the active project
    bool external = false; //!< file belongs to an independent reference source
    QString resourcePath; //!< path inside the owning resource source, without its VFB namespace
    QString externalSourceId; //!< stable identity of the owning external reference source
};

/**
 * @brief Worker class for loading files in background thread
 */
class FileLoaderWorker : public QObject {
    Q_OBJECT

public:
    explicit FileLoaderWorker(std::shared_ptr<resource::GameResources> resources, QObject* parent = nullptr);

    /// Directories the display paths are normalized against; set before the thread starts.
    void setNativeDirectories(std::vector<std::filesystem::path> dirs) { _nativeDirectories = std::move(dirs); }
    void setProjectRoot(std::filesystem::path root) { _projectRoot = std::move(root); }
    void setProjectDependencies(std::vector<std::string> dependencies) { _projectDependencies = std::move(dependencies); }

    std::atomic<bool> _shouldStop{ false };

public slots:
    void loadFiles();

signals:
    void filesLoaded(const std::vector<FileBrowserEntry>& entries);
    /// PRO display names, resolved in a second pass after filesLoaded: parsing thousands of
    /// protos (and their msg files) is the one expensive per-file job, so it must not delay
    /// the tree. Emitted in batches; keyed by the entry's raw VFS path.
    void proNamesResolved(const QHash<QString, QString>& namesByPath);
    void fileTypesExtracted(const std::unordered_set<std::string>& fileTypes);
    void loadingProgress(int current, int total, const QString& status);
    void loadingError(const QString& error);
    void loadingComplete();

private:
    QString resolveProName(const std::string& vfsPath) const;

    std::shared_ptr<resource::GameResources> _resources;
    std::vector<std::filesystem::path> _nativeDirectories;
    std::filesystem::path _projectRoot;
    std::vector<std::filesystem::path> _baseGameDataPaths;
    std::vector<std::string> _projectDependencies;
};

/**
 * @brief Custom proxy model that filters on both filename and PRO name columns
 */
class FileBrowserProxyModel : public QSortFilterProxyModel {
    Q_OBJECT

public:
    explicit FileBrowserProxyModel(QObject* parent = nullptr);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;
    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;
};

/**
 * @brief Custom QStandardItem for file/directory entries
 */
class FileTreeItem : public QStandardItem {
public:
    enum ItemType {
        Directory,
        File
    };

    explicit FileTreeItem(const QString& name, ItemType type);

    ItemType getType() const { return _type; }
    void setFilePath(const QString& path) { _filePath = path; }
    QString getFilePath() const { return _filePath; }
    void setFileSize(qint64 size) { _fileSize = size; }
    qint64 getFileSize() const { return _fileSize; }

    static QIcon getFileIcon(const QString& fileName);

private:
    ItemType _type;
    QString _filePath;
    qint64 _fileSize = 0;
};

/**
 * @brief Panel for browsing all files in the virtual file system
 *
 * Features:
 * - Tree view showing directory hierarchy
 * - Search/filter functionality
 * - File type filtering
 * - File information display
 * - Refresh capability
 */
class FileBrowserPanel : public QWidget {
    Q_OBJECT

public:
    FileBrowserPanel(std::shared_ptr<resource::GameResources> resources, std::shared_ptr<Settings> settings, QWidget* parent = nullptr);
    ~FileBrowserPanel();

    // File operations
    void refreshFileList();
    void loadFiles();
    void stopLoading();
    // Cooperatively cancels and tears down the background loader thread + worker (shared by the
    // destructor and the reload path). noexcept: it runs from ~FileBrowserPanel, and its steps
    // (atomic store, Qt disconnect/quit/wait, delete) do not throw.
    void stopAndDestroyLoader() noexcept;

    // Search and filtering
    void setSearchFilter(const QString& filter);
    void setFileTypeFilter(const QString& fileType);
    void setProjectContext(const std::filesystem::path& root, const std::vector<std::string>& dependencies,
        bool fissionModProject = false,
        const std::vector<std::filesystem::path>& baseGameDataPaths = {});
    /// Use the same project-scoped external sources as the Object Palette.
    void setExternalResourceSourceManager(resource::ExternalResourceSourceManager* manager);
    /// Restrict this VFB instance to direct-child FRMs in one FISSION art directory.
    /// Registration mode uses Project + Target & Dependencies; import mode uses All Mounted Resources.
    void setResourcePickerMode(const QString& resourceDirectory, bool allowExternalSources, bool allowImport,
        const std::vector<std::string>& excludedAssetNames = {});
    [[nodiscard]] std::optional<FileBrowserEntry> selectedResourceEntry() const;
    /// Optional project-workspace boundary check used before a resource-picker import writes a file.
    void setResourcePickerDestinationValidator(std::function<bool(const std::filesystem::path&)> validator);

signals:
    void fileSelected(const QString& filePath);
    void statusMessageRequested(const QString& absolutePath);
    void fileDoubleClicked(const QString& filePath);
    void fileExportRequested(const QString& filePath);
    /// Carries a Luau script's *source* (read from the VFS), to be loaded into the Script Console.
    void executeScriptRequested(const QString& source);
    /// A resource was copied into the active project; consumers can invalidate parsed data and refresh.
    void projectResourceImported(const QString& projectRelativePath);
    /// Request that MainWindow mount a folder or DAT as a project reference source.
    void externalResourceMountRequested(const QString& sourcePath);
    /// Request that MainWindow unmount a project reference source by stable identity.
    void externalResourceUnmountRequested(const QString& sourceId);

public slots:
    void onSearchTextChanged(const QString& text);
    void onFileTypeChanged(const QString& fileType);
    void onRefreshClicked();
    void onMountExternalFolderClicked();
    void onMountExternalArchiveClicked();
    void onTreeItemClicked(const QModelIndex& index);
    void onTreeItemDoubleClicked(const QModelIndex& index);

private slots:
    void updateFileDisplay();
    void onCustomContextMenuRequested(const QPoint& pos);
    void onFilesLoaded(const std::vector<FileBrowserEntry>& entries);
    void onProNamesResolved(const QHash<QString, QString>& namesByPath);
    void onFileTypesExtracted(const std::unordered_set<std::string>& fileTypes);
    void onLoadingProgress(int current, int total, const QString& status);
    void onLoadingError(const QString& error);
    void processNextChunk();
    void performDebouncedSearch();

private:
    void setupUI();
    void setupTreeView();
    void setupFilterControls();
    void setupStatusBar();

    std::vector<FileBrowserEntry> filterEntriesForDisplay(const std::vector<FileBrowserEntry>& entries) const;
    void buildFileTree(const std::vector<FileBrowserEntry>& entries);
    void buildFileTreeProgressive(const std::vector<FileBrowserEntry>& entries);
    void startProgressiveTreeBuild(std::vector<FileBrowserEntry> filteredEntries);
    FileTreeItem* createDirectoryStructure(const QString& path);
    FileTreeItem* findOrCreateDirectory(FileTreeItem* parent, const QString& dirName);
    // Builds the directory path + 5-column row for one precomputed entry and appends it
    // under rootItem. Shared by the one-shot (buildFileTree) and progressive
    // (processNextChunk) tree builders so the row layout stays in one place.
    void insertFileRow(FileTreeItem* rootItem, const FileBrowserEntry& entry);
    QString getFileExtension(const QString& filePath) const;
    QString getFileIcon(const QString& extension) const;
    void updateFileCount();
    void updateFileTypeComboBox();
    void exportFile(const QString& filePath, const QString& externalSourceId = QString(),
        const QString& externalResourcePath = QString());
    bool importExternalFile(const QString& filePath, const QString& relativePath, bool external,
        const QString& externalSourceId, bool refreshBrowser = true);
    void importSelectedResource();
    void updateImportButton();
    bool isEditableResource(const QString& filePath) const;
    bool entryMatchesScope(const FileBrowserEntry& entry) const;
    void executeScript(const QString& filePath);
    void openProEditor(const QString& filePath);
    void resizeNameColumnToContent();
    bool isTextFile(const QString& filePath) const;
    void expandFilteredItems();

    // Tree expansion state management
    QSet<QString> saveExpandedPaths() const;
    void restoreExpandedPaths(const QSet<QString>& paths);

    // Column visibility management
    void setupHeaderContextMenu();
    void showHeaderContextMenu(const QPoint& pos);
    void toggleColumnVisibility(int column);
    void applyDefaultColumnVisibility();

    // Data paths the worker normalizes display paths against
    std::vector<std::filesystem::path> getNativeDirectoryPaths() const;

    // UI Components
    QVBoxLayout* _mainLayout = nullptr;

    // Filter controls
    QHBoxLayout* _filterLayout = nullptr;
    QLineEdit* _searchLineEdit = nullptr;
    QComboBox* _fileTypeComboBox = nullptr;
    QPushButton* _refreshButton = nullptr;
    QCheckBox* _projectOnlyCheckBox = nullptr;
    QComboBox* _sourceScopeComboBox = nullptr;
    QPushButton* _mountExternalButton = nullptr;
    QPushButton* _importButton = nullptr;
    bool _projectOnly = false;
    bool _resourcePickerMode = false;
    bool _resourcePickerAllowsExternal = false;
    bool _resourcePickerAllowsImport = false;
    QString _resourcePickerDirectory;
    std::unordered_set<std::string> _resourcePickerExcludedNames;
    std::function<bool(const std::filesystem::path&)> _resourcePickerDestinationValidator;
    resource::ExternalResourceSourceManager* _externalResourceSources = nullptr;
    std::filesystem::path _projectRoot;
    std::vector<std::filesystem::path> _baseGameDataPaths;
    std::vector<std::string> _projectDependencies;
    bool _isFissionModProject = false;

    // Tree view
    QTreeView* _treeView = nullptr;
    QStandardItemModel* _treeModel = nullptr;
    FileBrowserProxyModel* _proxyModel = nullptr;

    // Status and progress
    QLabel* _statusLabel = nullptr;
    QProgressBar* _progressBar = nullptr;

    // Background loading
    QThread* _loaderThread = nullptr;
    FileLoaderWorker* _loaderWorker = nullptr;

    // Data
    std::vector<FileBrowserEntry> _allEntries;
    // PRO names arrive from the worker after the tree is built; the cache survives rebuilds
    // (filter changes re-insert rows before resolution finishes) and the item index lets a
    // late batch update visible rows in place. The index is rebuilt with every population.
    QHash<QString, QString> _resolvedProNames;
    QHash<QString, QStandardItem*> _proNameItems;
    std::unordered_set<std::string> _fileTypes;

    // State
    QString _currentSearchFilter;
    QString _currentFileTypeFilter;

    // Progressive building state
    std::vector<FileBrowserEntry> _pendingEntries;
    size_t _currentChunkIndex = 0;
    QTimer* _chunkTimer = nullptr;
    std::chrono::steady_clock::time_point _populationStart; //!< for the built-in duration log
    QTimer* _searchTimer = nullptr;
    bool _isLoading = false;

    // Column visibility default state - used only for initialization
    static constexpr bool DEFAULT_COLUMN_VISIBILITY[5] = { true, false, true, false, true }; // Name, Type, Source, Path, PRO Name

    // Tree expansion state (saved across refreshes)
    QSet<QString> _savedExpandedPaths;

    std::shared_ptr<resource::GameResources> _resourcesShared;
    std::shared_ptr<Settings> _settings;

    // Constants
    static constexpr int CHUNK_SIZE = 2000; // Files per chunk: one event-loop turn each
    // Non-zero so the event loop sleeps between chunks: that idle moment is when macOS
    // flushes widget paints, i.e. what makes the build's progress visible at all.
    static constexpr int CHUNK_DELAY_MS = 1;
    // (with the proxy detached during the build, a row is a few microseconds of
    // QStandardItem work, so large chunks keep the turn under ~30ms)
};

} // namespace geck
