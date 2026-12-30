#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>

#include "format/map/Map.h"
#include "format/map/Tile.h"
#include "format/pro/Pro.h"
#include "reader/map/MapReader.h"
#include "writer/map/MapWriter.h"
#include "support/TempFile.h"

using namespace geck;
using namespace geck::test;

TEST_CASE("FISSION tile words decode and encode extended art indices", "[fission][map][tile]") {
    Tile tile{ 0x7123, 0x6234 };

    CHECK(tile.getFloor() == 0x0123);
    CHECK(tile.getRoof() == 0x0234);
    CHECK(tile.getFloorWord() == 0x7123);
    CHECK(tile.getRoofWord() == 0x6234);
    CHECK_FALSE(tile.hasExtendedArt());

    tile.setFloor(4097);
    tile.setRoof(8191);

    CHECK(tile.getFloor() == 4097);
    CHECK(tile.getRoof() == 8191);
    CHECK(tile.getFloorWord() == 0xF001);
    CHECK(tile.getRoofWord() == 0xEFFF);
    CHECK(tile.hasExtendedArt());

    tile.setFloor(2048);
    CHECK(tile.getFloor() == 2048);
    CHECK(tile.getFloorWord() == 0x7800);
    CHECK(tile.getRoof() == 8191);
}

TEST_CASE("FISSION MAP v21 round-trips extended floor and roof tile words", "[fission][map][tile][roundtrip]") {
    auto original = Map::createEmptyMapFile();
    auto& tiles = original.tiles.at(0);
    tiles[0].setFloor(4096);
    tiles[0].setRoof(8191);
    tiles[1] = Tile{ 0x5123, 0x4234 };

    TempFile mapFile{ "fission_extended_tile_words", ".map" };
    {
        MapWriter writer{ [](int32_t) -> Pro* { return nullptr; } };
        writer.openFile(mapFile.path());
        REQUIRE(writer.write(original));
    }

    MapReader reader{ [](uint32_t) -> Pro* { return nullptr; } };
    auto reloaded = reader.openFile(mapFile.path());
    REQUIRE(reloaded != nullptr);

    const auto& result = reloaded->getMapFile();
    CHECK(result.header.version == Map::FISSION_EXTENDED_TILE_MAP_VERSION);
    REQUIRE(result.tiles.count(0) == 1);
    CHECK(result.tiles.at(0)[0].getFloor() == 4096);
    CHECK(result.tiles.at(0)[0].getRoof() == 8191);
    CHECK(result.tiles.at(0)[0].getFloorWord() == 0x8000);
    CHECK(result.tiles.at(0)[0].getRoofWord() == 0x8FFF);
    CHECK(result.tiles.at(0)[1].getFloorWord() == 0x5123);
    CHECK(result.tiles.at(0)[1].getRoofWord() == 0x4234);
}

TEST_CASE("Ordinary MAP versions remain unchanged when tiles use the legacy range", "[fission][map][tile][compat]") {
    auto original = Map::createEmptyMapFile();
    original.header.version = 19;
    original.tiles.at(0)[0] = Tile{ 0x7123, 0x6234 };

    TempFile mapFile{ "fission_legacy_tile_words", ".map" };
    {
        MapWriter writer{ [](int32_t) -> Pro* { return nullptr; } };
        writer.openFile(mapFile.path());
        REQUIRE(writer.write(original));
    }

    MapReader reader{ [](uint32_t) -> Pro* { return nullptr; } };
    auto reloaded = reader.openFile(mapFile.path());
    REQUIRE(reloaded != nullptr);
    CHECK(reloaded->getMapFile().header.version == 19);
    CHECK(reloaded->getMapFile().tiles.at(0)[0].getFloorWord() == 0x7123);
    CHECK(reloaded->getMapFile().tiles.at(0)[0].getRoofWord() == 0x6234);
}
