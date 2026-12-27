#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionIds.h"
#include "fission/FissionMapRegistry.h"
#include "fission/FissionMessageRegistry.h"
#include "fission/FissionWorldmapRegistry.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionMapRegistry;
using geck::fission::FissionMessageList;
using geck::fission::FissionMessageRegistry;
using geck::fission::FissionWorldmapCollisionKind;
using geck::fission::FissionWorldmapRegistry;
using geck::fission::ENCOUNTER_TABLE_MESSAGE_OFFSET;
using geck::fission::makeEncounterTableSlot;
using geck::fission::makeMessageBlockBaseId;
using geck::fission::makeNamedEncounterLookupSlot;
using geck::fission::makeNamedEncounterSlot;
using geck::fission::makeWorldMapModNamespace;
using geck::fission::MessageBlockType;
using geck::resource::DataFileSystem;
using geck::resource::GameResources;

namespace {

void writeFile(const fs::path& path, const std::string& contents)
{
    fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    REQUIRE(stream.is_open());
    stream << contents;
    REQUIRE(stream.good());
}

fs::path testRoot(const char* name)
{
    return fs::path(GECK_TEST_TMP_DIR) / name;
}

const std::string vanillaWorldmap =
    "[Encounter Table 0]\n"
    "lookup_name=VANILLA_ZONE\n"
    "maps=MapAlpha, MissingMap, MapBeta\n"
    "enc_00=chance:50, enc:VanillaGuard, map:MapBeta\n"
    "[Encounter Table 2]\n"
    "lookup_name=AfterGap\n"
    "[Tile Data]\n"
    "num_horizontal_tiles=2\n"
    "[Tile 0]\n"
    "art_idx=100\n"
    "walk_mask_name=base_mask\n"
    "encounter_difficulty=2\n"
    "0_0=Desert, 1, 50\n"
    "[Tile 1]\n"
    "art_idx=101\n"
    "0_0=Mountain, 1, 50\n"
    "[Tile 3]\n"
    "art_idx=103\n"
    "[Encounter: VanillaGuard]\n"
    "type_00=Ratio:100%, pid:16777220, Script:20\n"
    "[Encounter: AardvarkUnreferenced]\n"
    "type_00=Ratio:100%, pid:16777220\n";

const std::string mapsTxt =
    "[Map 000]\n"
    "lookup_name=MapAlpha\n"
    "map_name=MAP_ALPHA\n"
    "[Map 001]\n"
    "lookup_name=MapBeta\n"
    "map_name=MAP_BETA\n";

} // namespace

TEST_CASE("FISSION worldmap registry requires the base worldmap file and loads contiguous vanilla tables and tiles", "[fission][worldmap][registry][vanilla]")
{
    const fs::path root = testRoot("fission_worldmap_vanilla");
    std::error_code ec;
    fs::remove_all(root, ec);
    writeFile(root / "data/worldmap_alpha.txt", "[Encounter Table 0]\nlookup_name=Ignored\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionMapRegistry maps;
    REQUIRE(maps.rebuild(files).vanillaMapsLoaded == 0);

    FissionWorldmapRegistry registry;
    const auto missingReport = registry.rebuild(files, maps);
    CHECK_FALSE(missingReport.vanillaFileFound);
    CHECK(missingReport.modFilesScanned == 0);
    CHECK(registry.encounterTables().empty());

    writeFile(root / "data/maps.txt", mapsTxt);
    writeFile(root / "data/worldmap.txt", vanillaWorldmap);
    files.refresh();
    REQUIRE(maps.rebuild(files).vanillaMapsLoaded == 2);

    const auto report = registry.rebuild(files, maps);
    CHECK(report.vanillaFileFound);
    CHECK(report.vanillaEncounterTablesLoaded == 1);
    CHECK(report.modFilesScanned == 1);
    CHECK(report.modEncounterTablesAdded == 1);
    CHECK(registry.vanillaEncounterTableCount() == 1);
    CHECK(registry.vanillaTileCount() == 2);
    CHECK(registry.numHorizontalTiles() == 2);

    const auto* table = registry.findEncounterTable(0);
    REQUIRE(table != nullptr);
    CHECK(table->vanilla);
    CHECK(table->lookupName == "VANILLA_ZONE");
    REQUIRE(table->mapIndices.size() == 1);
    CHECK(table->mapIndices[0] == 0);
    CHECK(report.unresolvedMapNames == 1);
    REQUIRE(table->entries.size() == 1);
    CHECK(table->entries[0].messageId == 3000);
    CHECK(table->entries[0].mapIndex == 1);
    CHECK(table->entries[0].namedEncounterNames == std::vector<std::string>{"VanillaGuard"});
    const auto* vanillaGuard = registry.findNamedEncounterByName("VanillaGuard");
    REQUIRE(vanillaGuard != nullptr);
    CHECK(vanillaGuard->index == 0); // First referenced vanilla encounter receives slot zero.
    CHECK(registry.findNamedEncounterByName("AardvarkUnreferenced") == nullptr);
    CHECK(registry.findEncounterTable(1) == nullptr);
    CHECK(registry.findEncounterTable(2) == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION mod worldmap tables and named encounters use namespaced slots and worldmap message IDs", "[fission][worldmap][registry][mod]")
{
    const fs::path root = testRoot("fission_worldmap_mod");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps.txt", mapsTxt);
    writeFile(root / "data/worldmap.txt", vanillaWorldmap);
    writeFile(root / "data/worldmap_alpha.txt",
        "[Encounter Table 0]\n"
        "lookup_name=ALPHA_ZONE\n"
        "maps=mapalpha, MAPBETA, MissingMap\n"
        "enc_00=chance:25, enc:BanditSquad, map:MapBeta, scenery:Buildings\n"
        "[Encounter: A_Invalid]\n"
        "team_num=2\n"
        "[Encounter: BanditSquad]\n"
        "type_00=Ratio:100%, pid:16777220, Script:77\n"
        "team_num=2\n"
        "position=Column, spacing:1, distance:2\n"
        "[Tile 0]\n"
        "art_idx=200\n"
        "walk_mask_name=alpha_mask\n"
        "0_0=Forest, 2, 35\n");
    writeFile(root / "text/english/game/worldmap_alpha.msg", "{100}{}{Alpha encounter entry}\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionMapRegistry maps;
    REQUIRE(maps.rebuild(files).vanillaMapsLoaded == 2);

    FissionWorldmapRegistry registry;
    const auto report = registry.rebuild(files, maps);
    CHECK(report.modFilesScanned == 1);
    CHECK(report.modEncounterTablesAdded == 1);
    CHECK(report.modNamedEncountersAdded == 1);
    CHECK(report.unresolvedMapNames == 2);
    CHECK(report.collisions.empty());

    const uint32_t modNamespace = makeWorldMapModNamespace("worldmap_alpha.txt");
    const int tableSlot = makeEncounterTableSlot("ALPHA_ZONE", modNamespace, 0);
    const auto* table = registry.findEncounterTable(tableSlot);
    REQUIRE(table != nullptr);
    CHECK_FALSE(table->vanilla);
    CHECK(table->modName == "alpha");
    CHECK(table->localIndexInMod == 0);
    CHECK(table->messageBlockBaseId == makeMessageBlockBaseId(MessageBlockType::WORLD_MAP, "alpha", "worldmap"));
    REQUIRE(table->mapIndices.size() == 2);
    CHECK(table->mapIndices[0] == 0);
    CHECK(table->mapIndices[1] == 1);
    REQUIRE(table->entries.size() == 1);
    CHECK(table->entries[0].definition == "chance:25, enc:BanditSquad, map:MapBeta, scenery:Buildings");
    CHECK(table->entries[0].mapLookupName == "MapBeta");
    CHECK(table->entries[0].mapIndex == 1);
    CHECK(table->entries[0].namedEncounterNames == std::vector<std::string>{"BanditSquad"});
    const int entryMessageId = static_cast<int>(table->messageBlockBaseId) + 100;
    CHECK(table->messageIdForEntry(0) == entryMessageId);

    const int namedSlot = makeNamedEncounterSlot("BanditSquad", modNamespace, 1);
    const auto* named = registry.findNamedEncounter(namedSlot);
    REQUIRE(named != nullptr);
    CHECK(named->name == "BanditSquad");
    CHECK(named->localIndexInMod == 1); // The preceding Encounter section consumes a local slot.
    CHECK(named->sectionIndex == 2);
    CHECK(named->lazyLookupIndex == makeNamedEncounterLookupSlot("BanditSquad", modNamespace));
    CHECK(named->encounter.name == "BanditSquad");
    REQUIRE(named->encounter.entries.size() == 1);
    CHECK(named->encounter.entries[0].pid == 16777220);
    CHECK(named->fields.at("team_num") == "2");
    CHECK(named->fields.at("position") == "Column, spacing:1, distance:2");

    FissionMessageRegistry messages;
    const auto messageReport = messages.rebuild(files);
    CHECK(messageReport.messageFilesLoaded == 1);
    const auto message = messages.find(FissionMessageList::WORLD_MAP, entryMessageId);
    REQUIRE(message.has_value());
    CHECK(message->text == "Alpha encounter entry");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION named encounters expose eager and lazy slots and truncate long names like the engine", "[fission][worldmap][registry][named]")
{
    const fs::path root = testRoot("fission_worldmap_named_slots");
    std::error_code ec;
    fs::remove_all(root, ec);

    const std::string fullName = "NamedEncounterWithANameLongerThanSixtyThreeCharacters_0123456789";
    const std::string fissionName = fullName.substr(0, 63);
    writeFile(root / "data/maps.txt", mapsTxt);
    writeFile(root / "data/worldmap.txt", "[Tile Data]\nnum_horizontal_tiles=1\n[Tile 0]\nart_idx=1\n");
    writeFile(root / "data/worldmap_named.txt",
        "[Encounter: " + fullName + "]\n"
        "type_00=Ratio:100%, pid:16777220\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionMapRegistry maps;
    REQUIRE(maps.rebuild(files).vanillaMapsLoaded == 2);

    FissionWorldmapRegistry registry;
    const auto report = registry.rebuild(files, maps);
    REQUIRE(report.modNamedEncountersAdded == 1);

    const uint32_t modNamespace = makeWorldMapModNamespace("worldmap_named.txt");
    const int eagerSlot = makeNamedEncounterSlot(fissionName, modNamespace, 0);
    const int lazySlot = makeNamedEncounterLookupSlot(fissionName, modNamespace);
    const auto* eager = registry.findNamedEncounter(eagerSlot);
    REQUIRE(eager != nullptr);
    CHECK(eager->name == fissionName.substr(0, 39));
    CHECK(eager->encounter.name == fissionName.substr(0, 39));
    CHECK(eager->lazyLookupIndex == lazySlot);
    CHECK(registry.findNamedEncounterByLazyLookupIndex(lazySlot) == eager);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION worldmap tile overrides merge individual fields in mounted mod order", "[fission][worldmap][registry][tiles]")
{
    const fs::path root = testRoot("fission_worldmap_tiles");
    const fs::path baseRoot = root / "base";
    const fs::path zetaRoot = root / "zeta";
    const fs::path alphaRoot = root / "alpha";
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(baseRoot / "data/maps.txt", mapsTxt);
    writeFile(baseRoot / "data/worldmap.txt", vanillaWorldmap);
    writeFile(alphaRoot / "data/worldmap_alpha.txt",
        "[Tile 0]\n"
        "art_idx=200\n"
        "walk_mask_name=alpha_mask\n"
        "0_0=Forest, 2, 35\n");
    writeFile(zetaRoot / "data/worldmap_zeta.txt",
        "[Tile 0]\n"
        "art_idx=201\n"
        "encounter_difficulty=7\n"
        "1_0=Mountain, 3, 45\n"
        "[Tile 5]\n"
        "art_idx=205\n"
        "[tile 1]\n"
        "art_idx=999\n");

    DataFileSystem files;
    files.addDataPath(baseRoot);
    files.addDataPath(zetaRoot); // Lower priority, despite the later filename.
    files.addDataPath(alphaRoot); // Higher priority and therefore the winner.
    FissionMapRegistry maps;
    REQUIRE(maps.rebuild(files).vanillaMapsLoaded == 2);

    FissionWorldmapRegistry registry;
    const auto report = registry.rebuild(files, maps);
    CHECK(report.modFilesScanned == 2);
    CHECK(report.modTileSectionsScanned == 3);
    CHECK(report.modTileFieldsRecorded == 6);
    CHECK(report.invalidTileSections == 1);

    const auto* tile = registry.findTileOverride(0);
    REQUIRE(tile != nullptr);
    CHECK(tile->fields.at("art_idx").value == "200");
    CHECK(tile->fields.at("art_idx").modName == "alpha");
    CHECK(tile->fields.at("walk_mask_name").value == "alpha_mask");
    CHECK(tile->fields.at("walk_mask_name").modName == "alpha");
    CHECK(tile->fields.at("encounter_difficulty").value == "7");
    CHECK(tile->fields.at("0_0").value == "Forest, 2, 35");
    CHECK(tile->fields.at("1_0").value == "Mountain, 3, 45");
    CHECK(registry.findTileOverride(1) == nullptr);
    CHECK(registry.findTileOverride(5) == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION encounter-table collisions retain mount order and consume the local table index", "[fission][worldmap][registry][collision]")
{
    const fs::path root = testRoot("fission_worldmap_collision");
    const fs::path baseRoot = root / "base";
    const fs::path alphaRoot = root / "alpha";
    const fs::path zetaRoot = root / "zeta";
    std::error_code ec;
    fs::remove_all(root, ec);

    const uint32_t alphaNamespace = makeWorldMapModNamespace("worldmap_alpha.txt");
    const uint32_t zetaNamespace = makeWorldMapModNamespace("worldmap_zeta.txt");
    const std::string firstName = "AlphaTable";
    const int occupiedSlot = makeEncounterTableSlot(firstName, alphaNamespace, 0);

    std::string collidingName;
    for (int i = 0; i < 100000; ++i) {
        const std::string candidate = "ZetaCollision" + std::to_string(i);
        if (makeEncounterTableSlot(candidate, zetaNamespace, 0) == occupiedSlot) {
            collidingName = candidate;
            break;
        }
    }
    REQUIRE_FALSE(collidingName.empty());

    writeFile(baseRoot / "data/maps.txt", mapsTxt);
    writeFile(baseRoot / "data/worldmap.txt", "[Tile Data]\nnum_horizontal_tiles=1\n[Tile 0]\nart_idx=1\n");
    writeFile(alphaRoot / "data/worldmap_alpha.txt",
        "[Encounter Table 0]\nlookup_name=AlphaTable\n");
    writeFile(zetaRoot / "data/worldmap_zeta.txt",
        "[Encounter Table 0]\n"
        "lookup_name=" + collidingName + "\n"
        "[Encounter Table 1]\n"
        "lookup_name=ZetaAfterCollision\n");

    DataFileSystem files;
    files.addDataPath(baseRoot);
    files.addDataPath(alphaRoot);
    files.addDataPath(zetaRoot);
    FissionMapRegistry maps;
    REQUIRE(maps.rebuild(files).vanillaMapsLoaded == 2);

    FissionWorldmapRegistry registry;
    const auto report = registry.rebuild(files, maps);
    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().kind == FissionWorldmapCollisionKind::EncounterTable);
    CHECK(report.collisions.front().existingName == firstName);
    CHECK(report.collisions.front().rejectedName == collidingName);

    const int afterCollisionSlot = makeEncounterTableSlot("ZetaAfterCollision", zetaNamespace, 1);
    const auto* afterCollision = registry.findEncounterTable(afterCollisionSlot);
    REQUIRE(afterCollision != nullptr);
    CHECK(afterCollision->localIndexInMod == 1);
    CHECK(registry.findEncounterTable(makeEncounterTableSlot("ZetaAfterCollision", zetaNamespace, 0)) == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION worldmap logical definitions and vanilla overrides follow mounted mod order", "[fission][worldmap][registry][load-order]")
{
    const fs::path root = testRoot("fission_worldmap_load_order");
    const fs::path baseRoot = root / "base";
    const fs::path alphaRoot = root / "alpha";
    const fs::path zetaRoot = root / "zeta";
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(baseRoot / "data/maps.txt",
        "[Map 000]\nlookup_name=MapA\nmap_name=MAP_A\n"
        "[Map 001]\nlookup_name=MapB\nmap_name=MAP_B\n");
    writeFile(baseRoot / "data/worldmap.txt",
        "[Encounter Table 0]\n"
        "lookup_name=BaseTable\n"
        "maps=MapA\n"
        "enc_00=chance:50, enc:Raiders\n"
        "[Tile Data]\nnum_horizontal_tiles=1\n"
        "[Tile 0]\nart_idx=100\n"
        "[Encounter: Raiders]\n"
        "type_00=Ratio:35%, pid:16777220\n");
    writeFile(alphaRoot / "data/worldmap_alpha.txt",
        "[Encounter Table 0]\n"
        "lookup_name=BaseTable\n"
        "maps=MapA\n"
        "enc_00=chance:71\n"
        "[Encounter Table 1]\n"
        "lookup_name=SharedTable\n"
        "maps=MapA\n"
        "[Encounter: Raiders]\n"
        "type_00=Ratio:71%, pid:16777220\n"
        "[Encounter: SharedSquad]\n"
        "type_00=Ratio:11%, pid:16777220\n"
        "[Tile 0]\n"
        "art_idx=200\n"
        "walk_mask_name=alpha_mask\n");
    writeFile(zetaRoot / "data/worldmap_zeta.txt",
        "[Encounter Table 0]\n"
        "lookup_name=BaseTable\n"
        "maps=MapB\n"
        "enc_00=chance:72\n"
        "[Encounter Table 1]\n"
        "lookup_name=SharedTable\n"
        "maps=MapB\n"
        "[Encounter: Raiders]\n"
        "type_00=Ratio:72%, pid:16777220\n"
        "[Encounter: SharedSquad]\n"
        "type_00=Ratio:22%, pid:16777220\n"
        "[Tile 0]\n"
        "art_idx=300\n"
        "encounter_difficulty=7\n");

    DataFileSystem files;
    FissionMapRegistry maps;
    FissionWorldmapRegistry registry;
    files.addDataPath(baseRoot);
    files.addDataPath(alphaRoot);
    files.addDataPath(zetaRoot);

    REQUIRE(maps.rebuild(files).vanillaMapsLoaded == 2);
    auto report = registry.rebuild(files, maps);
    CHECK(report.vanillaNamedEncountersLoaded == 1);
    CHECK(report.modEncounterTablesAdded == 1);
    CHECK(report.modEncounterTablesOverridden == 3);
    CHECK(report.modNamedEncountersAdded == 1);
    CHECK(report.modNamedEncountersOverridden == 3);

    const auto* baseTable = registry.findEncounterTableByName("BaseTable");
    REQUIRE(baseTable != nullptr);
    CHECK(baseTable->vanilla);
    CHECK(baseTable->index == 0);
    REQUIRE(baseTable->mapLookupNames.size() == 1);
    CHECK(baseTable->mapLookupNames[0] == "MapB");
    REQUIRE(baseTable->mapIndices.size() == 1);
    CHECK(baseTable->mapIndices[0] == 1);
    REQUIRE(baseTable->entries.size() == 1);
    CHECK(baseTable->entries[0].definition == "chance:72");
    CHECK(baseTable->entries[0].messageId == static_cast<int>(
        makeMessageBlockBaseId(MessageBlockType::WORLD_MAP, "zeta", "worldmap")
        + ENCOUNTER_TABLE_MESSAGE_OFFSET));

    const int sharedTableSlot = makeEncounterTableSlot(
        "SharedTable", makeWorldMapModNamespace("worldmap_alpha.txt"), 1);
    const auto* sharedTable = registry.findEncounterTable(sharedTableSlot);
    REQUIRE(sharedTable != nullptr);
    CHECK(sharedTable->mapLookupNames[0] == "MapB");

    const auto* raiders = registry.findNamedEncounterByName("Raiders");
    REQUIRE(raiders != nullptr);
    CHECK(raiders->vanilla);
    CHECK(raiders->index == 0);
    REQUIRE(raiders->encounter.entries.size() == 1);
    CHECK(raiders->encounter.entries[0].ratioPercent == 72);

    const int sharedNamedSlot = makeNamedEncounterSlot(
        "SharedSquad", makeWorldMapModNamespace("worldmap_alpha.txt"), 1);
    const auto* sharedNamed = registry.findNamedEncounter(sharedNamedSlot);
    REQUIRE(sharedNamed != nullptr);
    REQUIRE(sharedNamed->encounter.entries.size() == 1);
    CHECK(sharedNamed->encounter.entries[0].ratioPercent == 22);

    const auto* tile = registry.findTileOverride(0);
    REQUIRE(tile != nullptr);
    CHECK(tile->fields.at("art_idx").value == "300");
    CHECK(tile->fields.at("art_idx").modName == "zeta");
    CHECK(tile->fields.at("walk_mask_name").value == "alpha_mask");
    CHECK(tile->fields.at("encounter_difficulty").value == "7");

    files.clear();
    files.addDataPath(baseRoot);
    files.addDataPath(zetaRoot);
    files.addDataPath(alphaRoot);
    REQUIRE(maps.rebuild(files).vanillaMapsLoaded == 2);
    report = registry.rebuild(files, maps);
    CHECK(report.vanillaNamedEncountersLoaded == 1);

    baseTable = registry.findEncounterTableByName("BaseTable");
    REQUIRE(baseTable != nullptr);
    CHECK(baseTable->vanilla);
    CHECK(baseTable->mapLookupNames[0] == "MapA");
    CHECK(baseTable->entries[0].definition == "chance:71");
    raiders = registry.findNamedEncounterByName("Raiders");
    REQUIRE(raiders != nullptr);
    CHECK(raiders->vanilla);
    CHECK(raiders->encounter.entries[0].ratioPercent == 71);
    tile = registry.findTileOverride(0);
    REQUIRE(tile != nullptr);
    CHECK(tile->fields.at("art_idx").value == "200");
    CHECK(tile->fields.at("art_idx").modName == "alpha");

    fs::remove_all(root, ec);
}

TEST_CASE("GameResources lazily rebuilds FISSION worldmap data and invalidates it when maps rebuild", "[fission][worldmap][registry][resources]")
{
    const fs::path root = testRoot("fission_worldmap_resources");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps.txt",
        "[Map 000]\nlookup_name=MapOne\nmap_name=MAP_ONE\n");
    writeFile(root / "data/worldmap.txt",
        "[Encounter Table 0]\nlookup_name=RESOURCE_BASE\n"
        "[Tile Data]\nnum_horizontal_tiles=1\n[Tile 0]\nart_idx=1\n");
    writeFile(root / "data/worldmap_resource.txt",
        "[Encounter Table 0]\nlookup_name=RESOURCE_MOD\n");

    GameResources resources;
    resources.files().addDataPath(root);

    const int modSlot = makeEncounterTableSlot(
        "RESOURCE_MOD", makeWorldMapModNamespace("worldmap_resource.txt"), 0);
    const auto table = resources.fissionWorldmapEncounterTable(modSlot);
    REQUIRE(table.has_value());
    CHECK(table->lookupName == "RESOURCE_MOD");
    CHECK(resources.fissionWorldmapVanillaEncounterTableCount() == 1);
    CHECK(resources.fissionWorldmapVanillaTileCount() == 1);

    const auto rebuildReport = resources.rebuildFissionMapRegistry();
    CHECK(rebuildReport.vanillaMapsLoaded == 1);
    CHECK(resources.fissionWorldmapEncounterTable(modSlot).has_value());

    resources.clearAllDataPaths();
    fs::remove_all(root, ec);
}
