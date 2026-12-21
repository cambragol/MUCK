#include <catch2/catch_test_macros.hpp>

#include <QString>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "editor/HexagonGrid.h"
#include "editor/TileChange.h"
#include "format/map/Map.h"
#include "format/map/Tile.h"
#include "selection/SelectionDataProvider.h"
#include "selection/SelectionManager.h"
#include "editing/input/InputHandler.h"
#include "ui/tiles/TilePlacementContext.h"
#include "ui/tiles/TilePlacementManager.h"
#include "ui/tools/EraseTilesTool.h"

using namespace geck;

namespace {

constexpr auto EMPTY = static_cast<uint16_t>(Map::EMPTY_TILE);

// ---------------------------------------------------------------- the eraser's stroke

// A scripted host: world x resolves to square floor(x/10); the squares hold the tile ids in
// `tiles` (EMPTY where nothing is); every erase and the batch lifecycle are recorded.
struct EraserHarness {
    std::vector<uint16_t> tiles = std::vector<uint16_t>(10, 50);
    std::vector<std::pair<int, bool>> erased;
    std::vector<std::string> batchLog;

    EraseTilesTool makeTool(bool roof) {
        return EraseTilesTool(EraseTilesTool::Host{
            .resolveTile = [this](sf::Vector2f worldPos, bool) -> std::optional<int> {
                const int square = static_cast<int>(worldPos.x) / 10;
                if (worldPos.x < 0 || square >= static_cast<int>(tiles.size())) {
                    return std::nullopt;
                }
                return square;
            },
            .tileAt = [this](int square, bool) { return tiles.at(static_cast<size_t>(square)); },
            .eraseTile = [this](int square, bool isRoof) {
                erased.emplace_back(square, isRoof);
                tiles.at(static_cast<size_t>(square)) = EMPTY;
            },
            .beginStroke = [this](const std::string& description) { batchLog.push_back("begin:" + description); },
            .endStroke = [this]() { batchLog.push_back("end"); },
            .isRoof = roof,
        });
    }

    static ToolMouseEvent at(float x, std::optional<sf::Mouse::Button> button = std::nullopt) {
        ToolMouseEvent event;
        event.worldPos = { x, 0.f };
        event.button = button;
        return event;
    }
};

// ---------------------------------------------------------------- erasing on a map

// The selection's view of the map: x/32 is the column and y/24 the row (the same stub the
// selection manager's own tests use), every square has a floor and a roof.
class GridProvider : public selection::SelectionDataProvider {
public:
    explicit GridProvider(Map& map)
        : _map(map) {
    }
    const std::vector<std::shared_ptr<Object>>& getObjects() const override { return _objects; }
    const std::vector<sf::Sprite>& getFloorSprites() const override { return _sprites; }
    const std::vector<sf::Sprite>& getRoofSprites() const override { return _sprites; }
    const HexagonGrid* getHexagonGrid() const override { return &_grid; }
    Map::MapFile& getMapFile() override { return _map.getMapFile(); }
    const Map::MapFile& getMapFile() const override { return _map.getMapFile(); }
    int getCurrentElevation() const override { return 0; }
    ViewportController* getViewportController() const override { return nullptr; }
    bool isRoofVisible() const override { return true; }
    bool isObjectSelectable(const std::shared_ptr<Object>&) const override { return true; }
    std::vector<std::shared_ptr<Object>> getObjectsAtPosition(sf::Vector2f) override { return {}; }
    std::optional<int> getTileAtPosition(sf::Vector2f worldPos, bool) override {
        if (worldPos.x < 0 || worldPos.y < 0) {
            return std::nullopt;
        }
        return static_cast<int>(worldPos.y) / 24 * 100 + static_cast<int>(worldPos.x) / 32;
    }
    std::optional<int> getRoofTileAtPositionIncludingEmpty(sf::Vector2f worldPos) override {
        return getTileAtPosition(worldPos, true);
    }

private:
    Map& _map;
    std::vector<std::shared_ptr<Object>> _objects;
    std::vector<sf::Sprite> _sprites;
    HexagonGrid _grid;
};

// The editor as tile placement sees it: one elevation of 100x100 squares, floor 20 and roof 30
// everywhere, and a record of every undo entry and sprite refresh.
struct TileHost : TilePlacementContext {
    Map map{ std::filesystem::path{} };
    GridProvider provider{ map };
    selection::SelectionManager selection{ provider };
    std::vector<std::pair<QString, std::vector<TileChange>>> edits;
    std::vector<std::pair<int, bool>> refreshed;

    TileHost() {
        map.setMapFile(std::make_unique<Map::MapFile>(Map::createEmptyMapFile()));
        map.getMapFile().tiles[0] = std::vector<Tile>(10000, Tile(20, 30));
    }

    Tile& square(int index) { return map.getMapFile().tiles.at(0).at(static_cast<size_t>(index)); }

    Map* getMap() const override { return const_cast<Map*>(&map); }
    void updateTileSprite(int hexIndex, bool isRoof) override { refreshed.emplace_back(hexIndex, isRoof); }
    void updateTileSprite(int hexIndex, bool isRoof, int) override { refreshed.emplace_back(hexIndex, isRoof); }
    selection::SelectionManager* getSelectionManager() const override {
        return const_cast<selection::SelectionManager*>(&selection);
    }
    ViewportController* getViewportController() const override { return nullptr; }
    int getCurrentElevation() const override { return 0; }
    std::vector<Tile>& ensureElevationTiles(int elevation) override { return map.getMapFile().tiles.at(elevation); }
    void registerTileEdit(const QString& description, const std::vector<TileChange>& changes) override {
        edits.emplace_back(description, changes);
    }
};

} // namespace

TEST_CASE("EraseTilesTool empties each square of a stroke once, inside one batch", "[tools][erase]") {
    EraserHarness h;
    h.tiles[3] = EMPTY; // already empty: the stroke passes over it and leaves it alone
    EraseTilesTool tool = h.makeTool(false);
    CHECK(tool.id() == EraseTilesTool::FLOOR_ID);

    CHECK(tool.onMousePressed(EraserHarness::at(15.f, sf::Mouse::Button::Left)));
    CHECK(tool.strokeActive());
    CHECK(tool.onMouseMoved(EraserHarness::at(18.f))); // same square
    CHECK(tool.onMouseMoved(EraserHarness::at(25.f)));
    CHECK(tool.onMouseMoved(EraserHarness::at(35.f))); // the empty square
    CHECK(tool.onMouseMoved(EraserHarness::at(45.f)));
    CHECK(tool.onMouseMoved(EraserHarness::at(12.f))); // back over erased ground
    CHECK(tool.onMouseReleased(EraserHarness::at(12.f, sf::Mouse::Button::Left)));
    CHECK_FALSE(tool.strokeActive());

    REQUIRE(h.erased.size() == 3);
    CHECK(h.erased[0] == std::pair{ 1, false });
    CHECK(h.erased[1] == std::pair{ 2, false });
    CHECK(h.erased[2] == std::pair{ 4, false });
    CHECK(h.batchLog == std::vector<std::string>{ "begin:Erase Floor", "end" });
}

TEST_CASE("EraseTilesTool for the roof erases roofs and names its undo step", "[tools][erase]") {
    EraserHarness h;
    EraseTilesTool tool = h.makeTool(true);
    CHECK(tool.id() == EraseTilesTool::ROOF_ID);
    CHECK(QString::fromUtf8(tool.statusHint().data(), static_cast<int>(tool.statusHint().size())).contains("roof"));

    tool.onMousePressed(EraserHarness::at(55.f, sf::Mouse::Button::Left));
    tool.onMouseReleased(EraserHarness::at(55.f, sf::Mouse::Button::Left));
    REQUIRE(h.erased.size() == 1);
    CHECK(h.erased[0] == std::pair{ 5, true });
    CHECK(h.batchLog.front() == "begin:Erase Roof");
}

TEST_CASE("EraseTilesTool shows the tile a square would lose, and nothing on an empty one", "[tools][erase]") {
    EraserHarness h;
    h.tiles[2] = 77;
    h.tiles[6] = EMPTY;
    EraseTilesTool floor = h.makeTool(false);
    const ToolPreviewSpec spec = floor.buildPreview(EraserHarness::at(25.f));
    REQUIRE(spec.floorTiles.size() == 1);
    CHECK(spec.floorTiles[0].tileIndex == 2);
    CHECK(spec.floorTiles[0].tileId == 77);
    CHECK(spec.floorTiles[0].erase);
    CHECK(spec.roofTiles.empty());
    CHECK(floor.buildPreview(EraserHarness::at(65.f)).empty());  // empty square
    CHECK(floor.buildPreview(EraserHarness::at(-5.f)).empty());  // off the map

    EraseTilesTool roof = h.makeTool(true);
    const ToolPreviewSpec roofSpec = roof.buildPreview(EraserHarness::at(25.f));
    REQUIRE(roofSpec.roofTiles.size() == 1);
    CHECK(roofSpec.floorTiles.empty());
}

TEST_CASE("EraseTilesTool leaves right-click to the host and closes a stroke on deactivate", "[tools][erase]") {
    EraserHarness h;
    EraseTilesTool tool = h.makeTool(false);
    CHECK_FALSE(tool.onMousePressed(EraserHarness::at(15.f, sf::Mouse::Button::Right)));
    CHECK(h.batchLog.empty());

    tool.onMousePressed(EraserHarness::at(15.f, sf::Mouse::Button::Left));
    tool.onDeactivate(); // the release was lost: the batch must still close
    CHECK_FALSE(tool.strokeActive());
    CHECK(h.batchLog == std::vector<std::string>{ "begin:Erase Floor", "end" });
}

TEST_CASE("Erasing a square empties that layer only, as one undo entry", "[tools][erase]") {
    TileHost host;
    TilePlacementManager tiles(host);

    CHECK(tiles.eraseTile(205, false));
    CHECK(host.square(205).getFloor() == EMPTY);
    CHECK(host.square(205).getRoof() == 30); // the roof stays
    REQUIRE(host.edits.size() == 1);
    CHECK(host.edits[0].first == "Erase Floor");
    REQUIRE(host.edits[0].second.size() == 1);
    const TileChange& change = host.edits[0].second[0];
    CHECK(change.tileIndex == 205);
    CHECK_FALSE(change.isRoof);
    CHECK(change.before == 20);
    CHECK(change.after == EMPTY);
    CHECK(host.refreshed.size() == 1);

    // Erasing it again changes nothing and records nothing.
    CHECK_FALSE(tiles.eraseTile(205, false));
    CHECK(host.edits.size() == 1);

    CHECK(tiles.eraseTile(205, true));
    CHECK(host.square(205).getRoof() == EMPTY);
    CHECK(host.edits.back().first == "Erase Roof");

    CHECK_FALSE(tiles.eraseTile(-1, false));
    CHECK_FALSE(tiles.eraseTile(10000, false));
}

TEST_CASE("Erase Selected Floor empties the selected squares and takes them out of the selection", "[tools][erase]") {
    TileHost host;
    TilePlacementManager tiles(host);
    // Three floor squares (columns 1, 2 and 3 of row 0) and one roof square selected.
    for (const float x : { 40.f, 70.f, 100.f }) {
        host.selection.addToSelection({ x, 5.f }, SelectionMode::FLOOR_TILES);
    }
    host.selection.addToSelection({ 200.f, 5.f }, SelectionMode::ROOF_TILES);
    host.square(3).setFloor(EMPTY); // one of them has no floor already
    REQUIRE(host.selection.getCurrentSelection().getFloorTileIndices().size() == 3);

    CHECK(tiles.eraseSelectedTiles(false) == 2);
    CHECK(host.square(1).getFloor() == EMPTY);
    CHECK(host.square(2).getFloor() == EMPTY);
    CHECK(host.square(1).getRoof() == 30);
    CHECK(host.square(6).getFloor() == 20); // not selected as floor: untouched
    REQUIRE(host.edits.size() == 1);        // one undo step for the lot
    CHECK(host.edits[0].first == "Erase Selected Floor");
    CHECK(host.edits[0].second.size() == 2);
    CHECK(host.selection.getCurrentSelection().getFloorTileIndices().empty());
    CHECK(host.selection.getCurrentSelection().getRoofTileIndices() == std::vector<int>{ 6 }); // the roof stays selected

    CHECK(tiles.eraseSelectedTiles(true) == 1);
    CHECK(host.square(6).getRoof() == EMPTY);
    CHECK(host.square(6).getFloor() == 20);
    CHECK(host.edits.back().first == "Erase Selected Roof");
    CHECK_FALSE(host.selection.hasSelection());

    CHECK(tiles.eraseSelectedTiles(true) == 0); // nothing selected: nothing recorded
    CHECK(host.edits.size() == 2);
}

TEST_CASE("Shift selects with add-or-remove; Ctrl and Alt keep their meaning", "[input][selection]") {
    using M = InputHandler::SelectionModifier;
    CHECK(InputHandler::selectionModifierFor(false, false, false) == M::NONE);
    CHECK(InputHandler::selectionModifierFor(false, false, true) == M::ADD_OR_REMOVE);
    CHECK(InputHandler::selectionModifierFor(false, true, false) == M::ADD);
    CHECK(InputHandler::selectionModifierFor(true, false, false) == M::TOGGLE);
    CHECK(InputHandler::selectionModifierFor(true, false, true) == M::TOGGLE); // Ctrl wins, as before
}
