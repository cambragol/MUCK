#pragma once

#include <functional>
#include <map>
#include <filesystem>
#include <memory>
#include <optional>

#include <QDialog>
#include <QString>

#include "pattern/Pattern.h"

class QFileSystemModel;
class QLabel;
class QSortFilterProxyModel;
class QListWidget;
class QListWidgetItem;
class QModelIndex;
class QTreeView;
class QVBoxLayout;

namespace geck {

namespace project { class Project; }
class HexagonGrid;
namespace resource {
    class GameResources;
}

/// Browses the user's pattern library as a folder tree + thumbnail grid, with import. The stamps that
/// come with gecko (PatternLibrary::bundledDir) are a second tree under it, read where they are.
/// Picking a pattern (double-click or Open) accepts the dialog; the chosen pattern is
/// then available via selectedPattern().
class PatternBrowserDialog : public QDialog {
    Q_OBJECT

public:
    explicit PatternBrowserDialog(resource::GameResources& resources, QWidget* parent = nullptr);
    ~PatternBrowserDialog() override;

    std::optional<pattern::Pattern> selectedPattern() const { return _selected; }
    /// The picked stamp's file and, only in the legacy non-project workflow, the foreign source-game
    /// key that requests the existing conversion step. Project mode never converts implicitly.
    QString selectedPath() const { return _selectedPath; }
    QString selectedGameId() const { return _selectedGame; }

    /// The source game a "Came with M.U.C.K." folder was cut from, as the mod tools say
    /// (gecko_assets.py stamp-games). Folders in Fallout 2's own numbers are not listed.
    struct StampGame {
        QString id;
        QString label;
        bool available = false; ///< set up here, so it can be drawn and converted
        QString why;            ///< why not, when it isn't
    };
    using StampGamesProvider = std::function<std::map<QString, StampGame>()>;
    using GameResourcesProvider = std::function<resource::GameResources*(const QString& id, const QString& label)>;
    /// Without these, foreign bundled folders can be identified by their folder names but cannot be
    /// previewed with an isolated source-game resource set.
    void setOtherGames(StampGamesProvider games, GameResourcesProvider resources);
    /// Enable project-aware stamp browsing. Only stamps whose source game and source-mod
    /// dependencies match this project can be placed; other games remain reference-only.
    [[nodiscard]] bool setProjectContext(const project::Project& project);

    /// How many of @p pattern's pieces (objects' art, floor and roof tiles, every variant) @p resources can't
    /// draw: a stamp made with art this game lacks (the Restoration Project's, on plain Fallout 2).
    static std::size_t missingPieces(const pattern::Pattern& pattern, resource::GameResources& resources);

private slots:
    void onFolderSelected(const QModelIndex& index);
    void onBundledFolderSelected(const QModelIndex& index);
    void onProjectFolderSelected(const QModelIndex& index);
    void onPatternActivated(QListWidgetItem* item);
    void onImport();

private:
    /// The folder's subfolders as tiles, then its stamps. `resources` draws the stamps' thumbnails;
    /// null draws none (a game that isn't set up here).
    void populateGrid(const QString& folder, resource::GameResources* resources,
        const QString& sourceGameKey = {}, bool referenceOnly = false);
    /// Select `path` in whichever tree holds it (the grid follows), its parent opened.
    void openFolder(const QString& path);
    /// Project pattern navigation and writes must stay beneath the canonical private patterns root.
    [[nodiscard]] bool isSafeProjectPatternPath(const std::filesystem::path& path) const;
    /// The game a bundled folder is in the numbers of, or nullopt for the map's own. When the mod
    /// tools can't say (none, or they don't run), every top folder but the map's own is another
    /// game that isn't set up here.
    std::optional<StampGame> bundledGame(const QString& folder);

    resource::GameResources& _resources;
    std::unique_ptr<HexagonGrid> _hexgrid;
    const project::Project* _project = nullptr;
    std::filesystem::path _projectPatternsRoot; ///< canonical .muck/patterns directory
    QVBoxLayout* _foldersLayout = nullptr;
    QFileSystemModel* _projectModel = nullptr;
    QSortFilterProxyModel* _projectOrder = nullptr;
    QTreeView* _projectTree = nullptr;
    QFileSystemModel* _folderModel = nullptr;
    QSortFilterProxyModel* _folderOrder = nullptr; ///< numbers sorted as numbers (see LibraryOrder)
    QTreeView* _folderTree = nullptr;
    QFileSystemModel* _bundledModel = nullptr; ///< null when gecko came with no stamps
    QSortFilterProxyModel* _bundledOrder = nullptr;
    QTreeView* _bundledTree = nullptr;
    QLabel* _gameNote = nullptr;
    StampGamesProvider _stampGames;
    GameResourcesProvider _gameResources;
    std::optional<std::map<QString, StampGame>> _games; ///< asked for once, when a bundled folder opens
    std::optional<StampGame> _currentGame;
    QString _selectedPath;
    QString _selectedGame;
    QListWidget* _grid = nullptr;
    QString _currentFolder;
    QString _currentSourceGameKey;
    bool _currentReferenceOnly = false;
    std::optional<pattern::Pattern> _selected;
};

} // namespace geck
