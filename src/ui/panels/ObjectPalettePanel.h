#pragma once

#include "ui/common/BasePanel.h"
#include "ui/palette/PaletteModel.h"
#include "ui/theme/ThemeManager.h"
#include "ui/palette/PaletteView.h"
#include <QComboBox>
#include <QSortFilterProxyModel>
#include <QTabWidget>
#include <QDrag>
#include <QMimeData>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <vector>
#include <memory>
#include <optional>
#include <utility>
#include <unordered_map>

namespace geck {

class Map;
class Lst;
class Pro;
namespace resource {
    class GameResources;
}

class ObjectPalettePanel;

// Defined outside the class so it can be used as an unordered_map key.
enum class ObjectCategory {
    ITEMS,    // Weapons, armor, consumables, etc.
    SCENERY,  // Furniture, decorations, interactive objects
    CRITTERS, // NPCs, monsters, characters
    WALLS,    // Wall segments and structural elements
    MISC      // Miscellaneous objects
};

} // namespace geck

// Hash function for ObjectCategory to use in unordered_map
template <>
struct std::hash<geck::ObjectCategory> {
    std::size_t operator()(geck::ObjectCategory c) const noexcept {
        return static_cast<std::size_t>(c);
    }
};

namespace geck {

/**
 * @brief Information about a loaded object for the palette
 */
struct ObjectInfo {
    QString proFileName; // Original .pro filename from LST
    QString displayName; // Human-readable name for display
    const Pro* pro;      // Raw pointer to PRO file (managed by ResourceRepository cache)
    QString frmPath;     // Path to FRM file for thumbnail
    int listIndex;       // Index in the category list
    // Resource set that owns the parsed PRO and its artwork. This matters when drawing the thumbnail
    // for a target-only object, whose resources are intentionally separate from the project overlay.
    resource::GameResources* resources = nullptr;
    QString sourceGame; // reserved for imported external-game objects

    ObjectInfo(const QString& fileName, int index)
        : proFileName(fileName)
        , pro(nullptr)
        , listIndex(index) { }
};

/**
 * @brief Panel showing all available objects organized by category
 *
 * Features:
 * - Tabbed display by object type (Items, Scenery, Critters, Walls, Misc)
 * - Grid display of objects with Qt pixmaps
 * - Object selection for placement
 * - Search functionality within categories
 * - Single object placement mode
 */
class ObjectPalettePanel : public BasePanel {
    Q_OBJECT

public:
    explicit ObjectPalettePanel(resource::GameResources& resources, QWidget* parent = nullptr);
    ~ObjectPalettePanel();

    /// Data paths for another game's resources. Used by the Map Browser and Pattern Library.
    struct OtherGameData {
        std::vector<std::filesystem::path> layers; ///< its data paths, lowest priority first
    };
    using GameLayersProvider = std::function<std::optional<OtherGameData>(const QString& id, QString* error)>;
    void setOtherGameLayersProvider(GameLayersProvider layers);
    /// Drop cached other-game data and textures before the main resource set is replaced.
    void releaseOtherGames();
    /// Another game's data, loaded on first request; null after reporting why it can't be read.
    /// The Map Browser and Pattern Library use it to draw that game's resources.
    resource::GameResources* otherGameResources(const QString& id, const QString& label);
    /// The data paths another game was loaded from (lowest priority first); empty until it is.
    [[nodiscard]] std::vector<std::filesystem::path> otherGameLayers(const QString& id) const;

    // Initialization
    void loadObjects();
    void setMap(Map* map) { _map = map; }
    /// Configure the same source scopes used by the Resource Browser. Project resources are
    /// shown separately; Target & Dependencies excludes the project overlay.
    void setProjectContext(const std::filesystem::path& projectRoot, const QString& fissionModName);

    // Object selection
    int getSelectedObjectIndex() const { return _selectedObjectIndex; }
    ObjectCategory getCurrentCategory() const { return _currentCategory; }
    bool hasSelectedObject() const { return _selectedObjectIndex >= 0; }

    // Eyedropper: switch to the proto's category tab and filter to it so it is revealed and selected.
    // Returns the proto's {list index, category} — the caller uses it to arm click-to-place — or
    // std::nullopt if the PID's type is not shown here (e.g. a tile) or has no palette entry.
    std::optional<std::pair<int, ObjectCategory>> revealProto(uint32_t pid);

    // Access to object info for drag and drop
    const ObjectInfo* getObjectInfo(int objectIndex, ObjectCategory category) const;

signals:
    void objectSelected(int objectIndex, ObjectCategory category);
    void placeObjectRequested(int objectIndex, ObjectCategory category);

public slots:
    void onObjectClicked(int objectIndex);
    void onCategoryChanged(int tabIndex);
    void onSearchTextChanged(const QString& text) override;

public:
    static constexpr int OBJECT_SIZE = 64; // icon size in the grid

private:
    void setupUI() override;
    void setupGamePicker();
    void onSourceChanged(int index);
    [[nodiscard]] bool isProjectOwnedPath(const std::filesystem::path& path) const;
    void rebuildTargetResources();
    /// Mount `id`'s layers in a resource set of its own; false (after saying why) when it can't be read.
    bool loadOtherGame(const QString& id, const QString& label);
    [[nodiscard]] resource::GameResources& activeResources() const;
    void setupCategoryTabs();
    void setupSearchControls();
    void setupObjectView();

    /// The engine's own name for a proto, or the .pro file name when it has none.
    [[nodiscard]] QString protoDisplayName(const Pro& pro, const QString& proFileName) const;
    /// Feed the model the current category's objects.
    void rebuildItems();
    void updateStatusLabel();
    void selectRowForObject(int objectIndex);

    void loadCategoryObjects(ObjectCategory category);
    void appendProjectObjects(ObjectCategory category,
        std::vector<std::unique_ptr<ObjectInfo>>& targetList, resource::GameResources& resources);
    QPixmap createObjectThumbnail(const ObjectInfo* objectInfo, ObjectCategory category);
    QString getCategoryPath(ObjectCategory category) const;
    QString getCategoryDisplayName(ObjectCategory category) const;

    std::vector<std::unique_ptr<ObjectInfo>>& getObjectList(ObjectCategory category);
    const std::vector<std::unique_ptr<ObjectInfo>>& getObjectList(ObjectCategory category) const;

    void clearObjectSelection();

    // UI Components
    QVBoxLayout* _mainLayout = nullptr;

    // Source selector mirrors the Resource Browser scopes.
    QComboBox* _gameCombo = nullptr;
    QLabel* _gameNote = nullptr;
    GameLayersProvider _gameLayersProvider;
    std::map<QString, std::unique_ptr<resource::GameResources>> _otherGames;
    std::map<QString, std::vector<std::filesystem::path>> _otherGameLayers; ///< what each was mounted from
    std::filesystem::path _projectRoot;
    std::unique_ptr<resource::GameResources> _targetResources;

    // Category tabs
    QTabWidget* _categoryTabs = nullptr;

    // Search controls
    QGroupBox* _searchGroup = nullptr;

    ui::PaletteView* _objectView = nullptr;
    ui::PaletteModel* _model = nullptr;
    QSortFilterProxyModel* _filter = nullptr;

    QLabel* _statusLabel = nullptr;

    // Data
    resource::GameResources& _resources;
    QString _fissionProjectModName;
    QString _sourceScope = QStringLiteral("all");
    Map* _map = nullptr;

    // State
    int _selectedObjectIndex = -1;
    ObjectCategory _currentCategory = ObjectCategory::ITEMS;

    // Object lists by category
    std::unordered_map<ObjectCategory, std::vector<std::unique_ptr<ObjectInfo>>> _objectsByCategory;
};

} // namespace geck
