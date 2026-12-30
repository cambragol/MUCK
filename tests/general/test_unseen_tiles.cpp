#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>

#include "editor/HexagonGrid.h"
#include "format/map/Map.h"
#include "format/map/Tile.h"
#include "rendering/MapSpriteLoader.h"
#include "resource/GameResources.h"
#include "util/SpriteFactory.h"

using namespace geck;

namespace {

constexpr auto EMPTY = static_cast<uint16_t>(Map::EMPTY_TILE);
constexpr uint16_t GRASS = 2;     // listed, with art
constexpr uint16_t NOT_HERE = 3;  // listed, no art in the mounted data
constexpr uint16_t PAST_END = 3500; // a Restoration Project tile id, past this list's end

void putBE16(std::vector<char>& bytes, uint16_t value) {
    bytes.push_back(static_cast<char>(value >> 8));
    bytes.push_back(static_cast<char>(value & 0xFF));
}

void putBE32(std::vector<char>& bytes, uint32_t value) {
    putBE16(bytes, static_cast<uint16_t>(value >> 16));
    putBE16(bytes, static_cast<uint16_t>(value & 0xFFFF));
}

/// One direction, one 4x2 frame of one colour: enough for a tile (or blank.frm) to load.
std::vector<char> tinyFrm() {
    constexpr uint16_t width = 4;
    constexpr uint16_t height = 2;
    std::vector<char> bytes;
    putBE32(bytes, 4); // version
    putBE16(bytes, 10); // fps
    putBE16(bytes, 0); // action frame
    putBE16(bytes, 1); // frames per direction
    for (int i = 0; i < 6 * 2; ++i) {
        putBE16(bytes, 0); // shift x, then shift y, of each direction
    }
    for (int i = 0; i < 6; ++i) {
        putBE32(bytes, 0); // every direction's data is the first's
    }
    putBE32(bytes, 12 + width * height);
    putBE16(bytes, width);
    putBE16(bytes, height);
    putBE32(bytes, width * height);
    putBE16(bytes, 0);
    putBE16(bytes, 0);
    bytes.insert(bytes.end(), width * height, static_cast<char>(5));
    return bytes;
}

void writeFile(const std::filesystem::path& path, const std::vector<char>& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

/// A throwaway data folder: a palette, blank.frm, and a tiles.lst of four lines whose line 2 has art and line 3
/// has none, the way plain Fallout 2 (3,102 lines) stands to a map made with the Restoration Project (4,077).
struct UnseenTilesData {
    std::filesystem::path root;

    UnseenTilesData()
        : root(std::filesystem::temp_directory_path() / "geck_unseen_tiles") { // NOSONAR: throwaway test dir
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
        const auto tiles = root / "art" / "tiles";
        std::filesystem::create_directories(tiles);
        std::ofstream(tiles / "tiles.lst", std::ios::binary) << "reserved.frm\ngrid000.frm\ngrass.frm\nnothere.frm\n";
        writeFile(tiles / "grass.frm", tinyFrm());
        writeFile(tiles / "blank.frm", tinyFrm());
        writeFile(root / "color.pal", std::vector<char>(0x8300, 0));
    }

    UnseenTilesData(const UnseenTilesData&) = delete;
    UnseenTilesData& operator=(const UnseenTilesData&) = delete;

    ~UnseenTilesData() {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

std::optional<int> hexOnTile(const HexagonGrid& grid, int tileIndex) {
    for (int hex = 0; hex < HexagonGrid::GRID_WIDTH * HexagonGrid::GRID_HEIGHT; ++hex) {
        if (grid.tileIndexForPosition(hex) == tileIndex) {
            return hex;
        }
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("A tile the mounted game can't draw shows as an empty square instead of stopping the map", "[tiles][sprites]") {
    // The engine draws nothing for a tile id past tiles.lst's end (fallout2-ce art.cc artBuildFilePath). gecko used
    // to stop the whole map's load on the first one, with "invalid vector subscript".
    UnseenTilesData data;
    resource::GameResources resources;
    resources.files().addDataPath(data.root);

    CHECK(SpriteFactory::drawableTilePath(resources, GRASS) == std::optional<std::string>("art/tiles/grass.frm"));
    CHECK_FALSE(SpriteFactory::drawableTilePath(resources, EMPTY).has_value());
    CHECK_FALSE(SpriteFactory::drawableTilePath(resources, NOT_HERE).has_value());
    CHECK_FALSE(SpriteFactory::drawableTilePath(resources, PAST_END).has_value());

    Map map("unseen.map");
    map.setMapFile(std::make_unique<Map::MapFile>(Map::createEmptyMapFile()));
    auto& tiles = map.getMapFile().tiles[0];
    tiles.at(0) = Tile(GRASS, GRASS);
    tiles.at(1) = Tile(PAST_END, PAST_END);
    tiles.at(2) = Tile(NOT_HERE, NOT_HERE);

    HexagonGrid grid;
    MapSpriteLoader loader(resources, grid);
    std::vector<sf::Sprite> floors;
    std::vector<sf::Sprite> roofs;
    REQUIRE_NOTHROW(loader.loadTileSprites(map, 0, floors, roofs));
    REQUIRE(floors.size() == static_cast<std::size_t>(Map::TILES_PER_ELEVATION));
    CHECK(floors[0].getColor().a == 255);
    CHECK(roofs[0].getColor().a == 255);
    for (int index : { 1, 2 }) {
        CHECK(floors[index].getColor().a == 0);
        CHECK(roofs[index].getColor().a == 0);
    }
    // the map keeps its ids: saved on a game that has them, the squares draw again
    CHECK(tiles.at(1).getFloor() == PAST_END);
    CHECK(tiles.at(2).getRoof() == NOT_HERE);

    // one square changed to such a tile (a stamp laid with the Restoration Project's ground) goes blank too,
    // rather than keep showing the tile it had
    const auto hex = hexOnTile(grid, 0);
    REQUIRE(hex.has_value());
    tiles.at(0).setFloor(PAST_END);
    loader.updateTileSprite(*hex, false, 0, tiles, floors, roofs);
    CHECK(floors[0].getColor().a == 0);
    tiles.at(0).setFloor(GRASS);
    loader.updateTileSprite(*hex, false, 0, tiles, floors, roofs);
    CHECK(floors[0].getColor().a == 255);
}


TEST_CASE("A legacy tile with no mounted tiles.lst is simply not drawable", "[tiles][sprites]") {
    UnseenTilesData data;
    std::filesystem::remove(data.root / "art" / "tiles" / "tiles.lst");

    resource::GameResources resources;
    resources.files().addDataPath(data.root);

    CHECK_FALSE(SpriteFactory::drawableTilePath(resources, GRASS).has_value());
}
