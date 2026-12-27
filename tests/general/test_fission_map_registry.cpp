#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionIds.h"
#include "fission/FissionMapRegistry.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionMapRegistry;
using geck::fission::makeWorldMapModNamespace;
using geck::fission::makeWorldMapSlot;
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

} // namespace

TEST_CASE("FISSION map registry loads contiguous vanilla maps and stops at the first gap", "[fission][map][registry][vanilla]")
{
    const fs::path root = testRoot("fission_maps_vanilla");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps.txt",
        "[Map 000]\n"
        "lookup_name=Arroyo\n"
        "map_name=ARROYO\n"
        "music=desert\n"
        "[Map 001]\n"
        "lookup_name=Den\n"
        "map_name=DEN\n"
        "[Map 003]\n"
        "lookup_name=MapAfterGap\n"
        "map_name=UNREACHABLE\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMapRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaListFound);
    CHECK(report.vanillaMapsLoaded == 2);
    CHECK(report.modListFilesScanned == 0);
    CHECK(report.missingMapNames == 0);

    const auto* arroyo = registry.findByIndex(0);
    REQUIRE(arroyo != nullptr);
    CHECK(arroyo->lookupName == "Arroyo");
    CHECK(arroyo->mapFileName == "arroyo");
    CHECK(arroyo->vanilla);
    CHECK(arroyo->fields.at("music") == "desert");
    CHECK(arroyo->sourcePath == fs::path("data/maps.txt"));

    const auto* den = registry.findByLookupName("Den");
    REQUIRE(den != nullptr);
    CHECK(den->index == 1);
    CHECK(registry.findByLookupName("den") == nullptr); // FISSION's lookup_name comparison is case-sensitive.
    CHECK(registry.findByIndex(2) == nullptr);
    CHECK(registry.findByLookupName("MapAfterGap") == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION map initialization ignores optional fields when map_name is missing", "[fission][map][registry][missing-map-name]")
{
    const fs::path root = testRoot("fission_maps_missing_map_name");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps.txt",
        "[Map 000]\n"
        "lookup_name=IncompleteMap\n"
        "music=must_not_load\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMapRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaMapsLoaded == 1);
    CHECK(report.missingMapNames == 1);
    const auto* entry = registry.findByIndex(0);
    REQUIRE(entry != nullptr);
    CHECK(entry->mapFileName.empty());
    CHECK(entry->fields.find("music") == entry->fields.end());

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION map config section and key lookup is case-insensitive", "[fission][map][registry][config]")
{
    const fs::path root = testRoot("fission_maps_config_case");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps.txt",
        "[mAp 000]\n"
        "LOOKUP_NAME=MixedCaseMap\n"
        "MAP_NAME=MIXED\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMapRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaMapsLoaded == 1);
    const auto* entry = registry.findByLookupName("MixedCaseMap");
    REQUIRE(entry != nullptr);
    CHECK(entry->mapFileName == "mixed");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION mod maps hash slots and reserve message offsets after vanilla overrides", "[fission][map][registry][mod]")
{
    const fs::path root = testRoot("fission_maps_mod");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps.txt",
        "[Map 000]\n"
        "lookup_name=Arroyo\n"
        "map_name=ARROYO\n"
        "music=base_music\n"
        "saved=No\n"
        "random_start_point_0=elev:0, tile_num:100\n"
        "random_start_point_1=elev:1, tile_num:200\n");
    writeFile(root / "data/maps_examplemod.txt",
        "[Map 000]\n"
        "lookup_name=Arroyo\n"
        "map_name=ARROYO2\n"
        "music=mod_music\n"
        "random_start_point_0=elev:2, tile_num:300\n"
        "[Map 001]\n"
        "lookup_name=NewCave\n"
        "map_name=NEWCAVE\n"
        "music=cave_music\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMapRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaMapsLoaded == 1);
    CHECK(report.modListFilesScanned == 1);
    CHECK(report.modEntriesScanned == 2);
    CHECK(report.baseMapsOverridden == 1);
    CHECK(report.modMapsAdded == 1);
    CHECK(report.collisions.empty());

    const auto* arroyo = registry.findByIndex(0);
    REQUIRE(arroyo != nullptr);
    CHECK(arroyo->vanilla);
    CHECK(arroyo->lookupName == "Arroyo");
    CHECK(arroyo->mapFileName == "arroyo2");
    CHECK(arroyo->fields.at("music") == "mod_music");
    CHECK(arroyo->fields.at("saved") == "No"); // An absent override field preserves the base value.
    CHECK(arroyo->fields.at("random_start_point_0") == "elev:2, tile_num:300");
    CHECK(arroyo->fields.find("random_start_point_1") == arroyo->fields.end()); // _0 replaces the full list.
    CHECK(arroyo->overridePath == fs::path("data/maps_examplemod.txt"));
    CHECK(arroyo->overrideModName == "examplemod");
    CHECK(arroyo->nameMessageOffset == -1); // Vanilla overrides do not receive mod map-name IDs.

    const int expectedSlot = makeWorldMapSlot(
        "NewCave", makeWorldMapModNamespace("maps_examplemod.txt"), 1);
    const auto* cave = registry.findByIndex(expectedSlot);
    REQUIRE(cave != nullptr);
    CHECK(cave->lookupName == "NewCave");
    CHECK(cave->mapFileName == "newcave");
    CHECK_FALSE(cave->vanilla);
    CHECK(cave->modName == "examplemod");
    CHECK(cave->localIndexInMod == 1);
    CHECK(cave->nameMessageOffset == 3); // The preceding vanilla override consumed local index 0.
    CHECK(cave->sourcePath == fs::path("data/maps_examplemod.txt"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION map slot collisions keep the first mounted mod file", "[fission][map][registry][collision]")
{
    const fs::path root = testRoot("fission_maps_collision");
    const fs::path baseRoot = root / "base";
    const fs::path alphaRoot = root / "alpha";
    const fs::path zetaRoot = root / "zeta";
    std::error_code ec;
    fs::remove_all(root, ec);

    const uint32_t alphaNamespace = makeWorldMapModNamespace("maps_alpha.txt");
    const uint32_t zetaNamespace = makeWorldMapModNamespace("maps_zeta.txt");
    const std::string firstLookupName = "AlphaMap";
    const int wantedSlot = makeWorldMapSlot(firstLookupName, alphaNamespace, 0);

    std::string collidingLookupName;
    for (int i = 0; i < 100000; ++i) {
        const std::string candidate = "ZetaMap" + std::to_string(i);
        if (makeWorldMapSlot(candidate, zetaNamespace, 1) == wantedSlot) {
            collidingLookupName = candidate;
            break;
        }
    }
    REQUIRE_FALSE(collidingLookupName.empty());

    std::string zetaFirstMapName;
    for (int i = 0; i < 100; ++i) {
        const std::string candidate = "ZetaFirst" + std::to_string(i);
        if (makeWorldMapSlot(candidate, zetaNamespace, 0) != wantedSlot) {
            zetaFirstMapName = candidate;
            break;
        }
    }
    REQUIRE_FALSE(zetaFirstMapName.empty());

    writeFile(baseRoot / "data/maps.txt", "[Map 000]\nlookup_name=Vanilla\nmap_name=VANILLA\n");
    writeFile(zetaRoot / "data/maps_zeta.txt",
        "[Map 0]\nlookup_name=" + zetaFirstMapName + "\nmap_name=ZETAFIRST\n"
        "[Map 1]\nlookup_name=" + collidingLookupName + "\nmap_name=ZETA\n");
    writeFile(alphaRoot / "data/maps_alpha.txt",
        "[Map 0]\nlookup_name=" + firstLookupName + "\nmap_name=ALPHA\n");

    DataFileSystem files;
    files.addDataPath(baseRoot);
    files.addDataPath(alphaRoot);
    files.addDataPath(zetaRoot);

    FissionMapRegistry registry;
    const auto report = registry.rebuild(files);

    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().index == wantedSlot);
    CHECK(report.collisions.front().existingLookupName == firstLookupName);
    CHECK(report.collisions.front().existingModName == "alpha");
    CHECK(report.collisions.front().rejectedLookupName == collidingLookupName);
    CHECK(report.collisions.front().rejectedModName == "zeta");

    const auto* winner = registry.findByIndex(wantedSlot);
    REQUIRE(winner != nullptr);
    CHECK(winner->lookupName == firstLookupName);
    CHECK(winner->mapFileName == "alpha");
    CHECK(winner->nameMessageOffset == 3); // The later collision still writes its message offset.
    CHECK(registry.findByLookupName(collidingLookupName) == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION map name resolution and vanilla overrides follow mounted mod order", "[fission][map][registry][load-order]")
{
    const fs::path root = testRoot("fission_maps_load_order");
    const fs::path baseRoot = root / "base";
    const fs::path alphaRoot = root / "alpha";
    const fs::path zetaRoot = root / "zeta";
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(baseRoot / "data/maps.txt",
        "[Map 000]\nlookup_name=VanillaMap\nmap_name=VANILLA\n");
    writeFile(alphaRoot / "data/maps_alpha.txt",
        "[Map 0]\nlookup_name=SharedMap\nmap_name=ALPHA_SHARED\n"
        "[Map 1]\nlookup_name=VanillaMap\nmap_name=ALPHA_VANILLA\n");
    writeFile(zetaRoot / "data/maps_zeta.txt",
        "[Map 0]\nlookup_name=SharedMap\nmap_name=ZETA_SHARED\n"
        "[Map 1]\nlookup_name=VanillaMap\nmap_name=ZETA_VANILLA\n");

    DataFileSystem files;
    FissionMapRegistry registry;
    files.addDataPath(baseRoot);
    files.addDataPath(alphaRoot);
    files.addDataPath(zetaRoot);

    auto report = registry.rebuild(files);
    CHECK(report.modListFilesScanned == 2);
    const auto* shared = registry.findByLookupName("SharedMap");
    REQUIRE(shared != nullptr);
    CHECK(shared->mapFileName == "zeta_shared");
    CHECK(shared->sourcePath == fs::path("data/maps_zeta.txt"));
    const auto* vanilla = registry.findByLookupName("VanillaMap");
    REQUIRE(vanilla != nullptr);
    CHECK(vanilla->vanilla);
    CHECK(vanilla->index == 0);
    CHECK(vanilla->mapFileName == "zeta_vanilla");
    CHECK(vanilla->overrideModName == "zeta");

    files.clear();
    files.addDataPath(baseRoot);
    files.addDataPath(zetaRoot);
    files.addDataPath(alphaRoot);
    report = registry.rebuild(files);
    CHECK(report.modListFilesScanned == 2);
    shared = registry.findByLookupName("SharedMap");
    REQUIRE(shared != nullptr);
    CHECK(shared->mapFileName == "alpha_shared");
    CHECK(shared->sourcePath == fs::path("data/maps_alpha.txt"));
    vanilla = registry.findByLookupName("VanillaMap");
    REQUIRE(vanilla != nullptr);
    CHECK(vanilla->vanilla);
    CHECK(vanilla->index == 0);
    CHECK(vanilla->mapFileName == "alpha_vanilla");
    CHECK(vanilla->overrideModName == "alpha");

    fs::remove_all(root, ec);
}

TEST_CASE("GameResources resolves FISSION map slots lazily and rebuilds after cache clear", "[fission][map][registry][resources]")
{
    const fs::path root = testRoot("fission_maps_game_resources");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps.txt", "[Map 000]\nlookup_name=Vault\nmap_name=VAULT\n");
    writeFile(root / "data/maps_editor.txt",
        "[Map 0]\nlookup_name=EditorMap\nmap_name=EDITMAP\n");

    GameResources resources;
    resources.files().addDataPath(root);

    const auto resolved = resources.fissionMapByLookupName("EditorMap");
    REQUIRE(resolved.has_value());
    CHECK(resolved->mapFileName == "editmap");
    CHECK_FALSE(resolved->vanilla);

    writeFile(root / "data/maps_editor.txt",
        "[Map 0]\nlookup_name=EditorMap\nmap_name=EDITMAP2\n");
    resources.files().refresh();
    resources.clearCaches();

    const auto rebuilt = resources.fissionMapByLookupName("EditorMap");
    REQUIRE(rebuilt.has_value());
    CHECK(rebuilt->mapFileName == "editmap2");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION mod maps are loaded even when the base maps.txt is absent", "[fission][map][registry][missing-base]")
{
    const fs::path root = testRoot("fission_maps_missing_base");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps_fallback.txt",
        "[Map 0]\nlookup_name=FallbackMap\nmap_name=FALLBACK\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMapRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK_FALSE(report.vanillaListFound);
    CHECK(report.vanillaMapsLoaded == 0);
    CHECK(report.modListFilesScanned == 1);
    CHECK(report.modMapsAdded == 1);
    CHECK(registry.findByLookupName("FallbackMap") != nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION map registry finds mod lists in an installed loose data root", "[fission][map][registry][data-root]")
{
    const fs::path root = testRoot("fission_maps_loose_data_root");
    const fs::path base = root / "base";
    const fs::path mod = root / "mod";
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(base / "data/maps.txt",
        "[Map 000]\n"
        "lookup_name=Vanilla\n"
        "map_name=VANILLA\n");
    writeFile(mod / "master.dat", ""); // The installed game's loose data directory is mounted as the VFS root.
    writeFile(mod / "data/maps_LooseMod.txt",
        "[Map 0]\n"
        "lookup_name=LooseModMap\n"
        "map_name=LOOSEMOD\n");

    DataFileSystem files;
    files.addDataPath(base);
    files.addDataPath(mod);

    FissionMapRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaMapsLoaded == 1);
    CHECK(report.modListFilesScanned == 1);
    CHECK(report.modMapsAdded == 1);
    const auto* entry = registry.findByLookupName("LooseModMap");
    REQUIRE(entry != nullptr);
    CHECK(entry->modName == "LooseMod");
    CHECK(entry->sourcePath == fs::path("maps_LooseMod.txt"));

    fs::remove_all(root, ec);
}
