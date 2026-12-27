#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionCityRegistry.h"
#include "fission/FissionIds.h"
#include "fission/FissionMapRegistry.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionCityRegistry;
using geck::fission::FissionMapRegistry;
using geck::fission::makeAreaSlot;
using geck::fission::makeMessageBlockBaseId;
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

} // namespace

TEST_CASE("FISSION city registry loads contiguous vanilla areas and resolves entrance maps case-insensitively", "[fission][city][registry][vanilla]")
{
    const fs::path root = testRoot("fission_city_vanilla");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps.txt",
        "[Map 000]\n"
        "lookup_name=Arroyo Bridge\n"
        "map_name=ARROYO_BRIDGE\n"
        "[Map 001]\n"
        "lookup_name=Den\n"
        "map_name=DEN\n");
    writeFile(root / "data/city.txt",
        "[Area 00]\n"
        "area_name=Arroyo\n"
        "world_pos=184,133\n"
        "start_state=On\n"
        "size=Medium\n"
        "townmap_art_idx=156\n"
        "entrance_0=On,350,275,arroyo bridge,-1,-1,3\n"
        "[Area 01]\n"
        "area_name=The Den\n"
        "world_pos=308,213\n"
        "start_state=Off\n"
        "size=Large\n"
        "townmap_art_idx=-1\n"
        "entrance_0=On,300,300,DEN,-1,-1,2\n"
        "[Area 03]\n"
        "area_name=AfterGap\n"
        "world_pos=0,0\n"
        "start_state=Off\n"
        "size=Small\n"
        "townmap_art_idx=12\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMapRegistry maps;
    const auto mapReport = maps.rebuild(files);
    REQUIRE(mapReport.vanillaMapsLoaded == 2);

    FissionCityRegistry registry;
    const auto report = registry.rebuild(files, maps);

    CHECK(report.vanillaFileFound);
    CHECK(report.vanillaAreasLoaded == 2);
    CHECK(report.modFilesScanned == 0);
    CHECK(report.unresolvedEntranceMaps == 0);

    const auto* arroyo = registry.findByIndex(0);
    REQUIRE(arroyo != nullptr);
    CHECK(arroyo->vanilla);
    CHECK(arroyo->areaId == 0);
    CHECK(arroyo->area.name == "Arroyo");
    CHECK(arroyo->area.worldX == 184);
    CHECK(arroyo->area.worldY == 133);
    CHECK(arroyo->area.startOn);
    CHECK(arroyo->area.size == "medium");
    CHECK(arroyo->area.townMapArtIndex == 156);
    REQUIRE(arroyo->area.entrances.size() == 1);
    REQUIRE(arroyo->entranceMapIndices.size() == 1);
    CHECK(arroyo->entranceMapIndices[0] == 0);

    const auto* den = registry.findByName("The Den");
    REQUIRE(den != nullptr);
    CHECK(den->area.index == 1);
    CHECK_FALSE(den->area.startOn);
    CHECK(den->entranceMapIndices[0] == 1);
    CHECK(registry.findByIndex(2) == nullptr);
    CHECK(registry.findByName("AfterGap") == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION city mod overrides consume a local entry position before hashing new areas", "[fission][city][registry][mod]")
{
    const fs::path root = testRoot("fission_city_mod");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps.txt",
        "[Map 000]\n"
        "lookup_name=Arroyo Bridge\n"
        "map_name=ARROYO_BRIDGE\n"
        "[Map 001]\n"
        "lookup_name=NewTown Entrance\n"
        "map_name=NEW_TOWN\n");
    writeFile(root / "data/city.txt",
        "[Area 00]\n"
        "area_name=Arroyo\n"
        "world_pos=184,133\n"
        "start_state=On\n"
        "size=Medium\n"
        "townmap_art_idx=156\n"
        "entrance_0=On,350,275,Arroyo Bridge,-1,-1,3\n");
    writeFile(root / "data/city_TestMod.txt",
        "[Area 00]\n"
        "area_name=Arroyo\n"
        "world_pos=190,140\n"
        "townmap_art_idx=160\n"
        "[Area 03]\n"
        "area_name=NewTown\n"
        "world_pos=250,160\n"
        "start_state=On\n"
        "size=Small\n"
        "townmap_art_idx=170\n"
        "entrance_0=On,100,120,newtown entrance,-1,-1,2\n"
        "[Area 04]\n"
        "area_name=SecondNewTown\n"
        "world_pos=270,180\n"
        "start_state=Off\n"
        "size=Large\n"
        "townmap_art_idx=171\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionMapRegistry maps;
    REQUIRE(maps.rebuild(files).vanillaMapsLoaded == 2);

    FissionCityRegistry registry;
    const auto report = registry.rebuild(files, maps);

    CHECK(report.vanillaAreasLoaded == 1);
    CHECK(report.modFilesScanned == 1);
    CHECK(report.modEntriesScanned == 3);
    CHECK(report.baseAreasOverridden == 1);
    CHECK(report.modAreasAdded == 2);
    CHECK(report.collisions.empty());

    const auto* arroyo = registry.findByIndex(0);
    REQUIRE(arroyo != nullptr);
    CHECK(arroyo->area.worldX == 190);
    CHECK(arroyo->area.worldY == 140);
    CHECK(arroyo->area.townMapArtIndex == 160);
    CHECK(arroyo->area.entrances.empty()); // An override without entrance_0 clears the old list.
    CHECK(arroyo->entranceMessageOffset == -1);

    const uint32_t nameSpace = makeWorldMapModNamespace("city_TestMod.txt");
    const int newTownSlot = makeAreaSlot("NewTown", nameSpace, 1);
    const int secondSlot = makeAreaSlot("SecondNewTown", nameSpace, 2);
    const auto* newTown = registry.findByIndex(newTownSlot);
    REQUIRE(newTown != nullptr);
    CHECK(newTown->area.name == "NewTown");
    CHECK(newTown->localIndexInMod == 1);
    CHECK(newTown->areaId == static_cast<int>(makeMessageBlockBaseId(
        MessageBlockType::AREA, "TestMod", "areas") + 1));
    CHECK(newTown->entranceMessageOffset == 0);
    REQUIRE(newTown->entranceMapIndices.size() == 1);
    CHECK(newTown->entranceMapIndices[0] == 1);

    const auto* secondTown = registry.findByIndex(secondSlot);
    REQUIRE(secondTown != nullptr);
    CHECK(secondTown->localIndexInMod == 2);
    CHECK(secondTown->entranceMessageOffset == 1);
    CHECK(registry.findByIndex(makeAreaSlot("NewTown", nameSpace, 0)) == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION city registry matches vanilla area names exactly", "[fission][city][registry][case]")
{
    const fs::path root = testRoot("fission_city_case");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps.txt", "[Map 000]\nlookup_name=Map\nmap_name=MAP\n");
    writeFile(root / "data/city.txt",
        "[Area 00]\n"
        "area_name=Arroyo\n"
        "world_pos=1,2\n"
        "start_state=On\n"
        "size=Large\n"
        "townmap_art_idx=1\n");
    writeFile(root / "data/city_CaseMod.txt",
        "[Area 00]\n"
        "area_name=arroyo\n"
        "world_pos=3,4\n"
        "start_state=Off\n"
        "size=Small\n"
        "townmap_art_idx=2\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionMapRegistry maps;
    REQUIRE(maps.rebuild(files).vanillaMapsLoaded == 1);

    FissionCityRegistry registry;
    const auto report = registry.rebuild(files, maps);

    CHECK(report.baseAreasOverridden == 0);
    CHECK(report.modAreasAdded == 1);
    CHECK(registry.findByIndex(0)->area.name == "Arroyo");
    const auto* modArea = registry.findByName("arroyo");
    REQUIRE(modArea != nullptr);
    CHECK_FALSE(modArea->vanilla);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION city definitions and map references follow mounted mod order", "[fission][city][registry][load-order]")
{
    const fs::path root = testRoot("fission_city_load_order");
    const fs::path baseRoot = root / "base";
    const fs::path alphaRoot = root / "alpha";
    const fs::path zetaRoot = root / "zeta";
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(baseRoot / "data/maps.txt",
        "[Map 000]\nlookup_name=SharedMap\nmap_name=BASE_MAP\n");
    writeFile(baseRoot / "data/city.txt",
        "[Area 00]\n"
        "area_name=BaseTown\n"
        "world_pos=1,1\n"
        "townmap_art_idx=1\n"
        "entrance_0=On,10,10,SharedMap,-1,-1,0\n");
    writeFile(alphaRoot / "data/maps_alpha.txt",
        "[Map 0]\nlookup_name=SharedMap\nmap_name=ALPHA_MAP\n");
    writeFile(alphaRoot / "data/city_alpha.txt",
        "[Area 00]\n"
        "area_name=BaseTown\n"
        "world_pos=11,11\n"
        "townmap_art_idx=11\n"
        "entrance_0=On,11,11,SharedMap,-1,-1,0\n"
        "[Area 01]\n"
        "area_name=SharedTown\n"
        "world_pos=12,12\n"
        "townmap_art_idx=12\n"
        "entrance_0=On,12,12,SharedMap,-1,-1,0\n");
    writeFile(zetaRoot / "data/maps_zeta.txt",
        "[Map 0]\nlookup_name=SharedMap\nmap_name=ZETA_MAP\n");
    writeFile(zetaRoot / "data/city_zeta.txt",
        "[Area 00]\n"
        "area_name=BaseTown\n"
        "world_pos=21,21\n"
        "townmap_art_idx=21\n"
        "entrance_0=On,21,21,SharedMap,-1,-1,0\n"
        "[Area 01]\n"
        "area_name=SharedTown\n"
        "world_pos=22,22\n"
        "townmap_art_idx=22\n"
        "entrance_0=On,22,22,SharedMap,-1,-1,0\n");

    DataFileSystem files;
    FissionMapRegistry maps;
    FissionCityRegistry registry;
    files.addDataPath(baseRoot);
    files.addDataPath(alphaRoot);
    files.addDataPath(zetaRoot);

    REQUIRE(maps.rebuild(files).modListFilesScanned == 2);
    const auto report = registry.rebuild(files, maps);
    CHECK(report.modFilesScanned == 2);

    const auto* baseTown = registry.findByName("BaseTown");
    REQUIRE(baseTown != nullptr);
    CHECK(baseTown->vanilla);
    CHECK(baseTown->area.index == 0);
    CHECK(baseTown->area.townMapArtIndex == 21);
    CHECK(baseTown->overridePath == fs::path("data/city_zeta.txt"));

    const auto* sharedTown = registry.findByName("SharedTown");
    REQUIRE(sharedTown != nullptr);
    CHECK(sharedTown->modName == "zeta");
    CHECK(sharedTown->area.worldX == 22);
    REQUIRE(sharedTown->entranceMapIndices.size() == 1);
    const auto* latestMap = maps.findByLookupNameCaseInsensitive("SharedMap");
    REQUIRE(latestMap != nullptr);
    CHECK(latestMap->mapFileName == "zeta_map");
    CHECK(sharedTown->entranceMapIndices[0] == latestMap->index);

    files.clear();
    files.addDataPath(baseRoot);
    files.addDataPath(zetaRoot);
    files.addDataPath(alphaRoot);
    REQUIRE(maps.rebuild(files).modListFilesScanned == 2);
    const auto reversedReport = registry.rebuild(files, maps);
    CHECK(reversedReport.modFilesScanned == 2);

    baseTown = registry.findByName("BaseTown");
    REQUIRE(baseTown != nullptr);
    CHECK(baseTown->vanilla);
    CHECK(baseTown->area.townMapArtIndex == 11);
    CHECK(baseTown->overridePath == fs::path("data/city_alpha.txt"));

    sharedTown = registry.findByName("SharedTown");
    REQUIRE(sharedTown != nullptr);
    CHECK(sharedTown->modName == "alpha");
    CHECK(sharedTown->area.worldX == 12);
    latestMap = maps.findByLookupNameCaseInsensitive("SharedMap");
    REQUIRE(latestMap != nullptr);
    CHECK(latestMap->mapFileName == "alpha_map");
    REQUIRE(sharedTown->entranceMapIndices.size() == 1);
    CHECK(sharedTown->entranceMapIndices[0] == latestMap->index);

    fs::remove_all(root, ec);
}

TEST_CASE("GameResources lazily rebuilds the FISSION city registry with its map registry", "[fission][city][registry][resources]")
{
    const fs::path root = testRoot("fission_city_resources");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/maps.txt", "[Map 000]\nlookup_name=Map\nmap_name=MAP\n");
    writeFile(root / "data/city.txt",
        "[Area 00]\n"
        "area_name=Arroyo\n"
        "world_pos=1,2\n"
        "start_state=On\n"
        "size=Large\n"
        "townmap_art_idx=1\n"
        "entrance_0=On,10,20,map,-1,-1,0\n");

    GameResources resources;
    resources.files().addDataPath(root);
    const auto city = resources.fissionCityByName("Arroyo");
    REQUIRE(city.has_value());
    REQUIRE(city->entranceMapIndices.size() == 1);
    CHECK(city->entranceMapIndices[0] == 0);

    fs::remove_all(root, ec);
}
