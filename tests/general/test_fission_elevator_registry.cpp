#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionElevatorRegistry.h"
#include "fission/FissionIds.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionElevatorRegistry;
using geck::fission::FissionGameVersion;
using geck::fission::makeElevatorId;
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

std::string mapsTxt()
{
    std::string text;
    for (int i = 0; i <= 149; ++i) {
        text += "[Map " + std::to_string(i) + "]\n";
        text += "lookup_name=MAP_" + std::to_string(i) + "\n";
        text += "map_name=map_" + std::to_string(i) + "\n\n";
    }
    return text;
}

std::string definition(int legacyId, const std::string& name, const std::string& map = "MAP_2")
{
    std::string text = "[00]\n";
    if (legacyId >= 0) {
        text += "LegacyId=" + std::to_string(legacyId) + "\n";
    }
    text += "Name=" + name + "\n"
        "BackgroundFrm=148\n"
        "PanelFrm=-1\n"
        "LevelCount=2\n"
        "Level1Key=G\n"
        "Level1Map=" + map + "\n"
        "Level1Elevation=0\n"
        "Level1Tile=12345\n"
        "Level2Key=1\n"
        "Level2Map=MAP_3\n"
        "Level2Elevation=1\n"
        "Level2Tile=23456\n";
    return text;
}

} // namespace

TEST_CASE("FISSION elevator registry starts with the compiled Fallout 2 defaults", "[fission][elevators][vanilla]")
{
    const fs::path root = testRoot("fission_elevators_hardcoded_f2");
    std::error_code ec;
    fs::remove_all(root, ec);
    writeFile(root / "maps.txt", mapsTxt());

    DataFileSystem files;
    files.addDataPath(root);

    FissionElevatorRegistry registry;
    const auto report = registry.rebuild(files, FissionGameVersion::Fallout2);

    CHECK(report.hardcodedElevatorsSeeded == 50);
    CHECK_FALSE(report.vanillaFileFound);
    CHECK(registry.entries().size() == 50);

    const auto* elevator = registry.findById(0);
    REQUIRE(elevator != nullptr);
    CHECK(elevator->vanilla);
    CHECK(elevator->hardcodedDefinition);
    CHECK(elevator->backgroundFrmId == 143);
    CHECK(elevator->panelFrmId == -1);
    CHECK(elevator->levelCount == 4);
    CHECK(elevator->levels[0].key == '1');
    CHECK(elevator->levels[0].mapIndex == 14);
    CHECK(elevator->levels[0].mapLookupName == "MAP_14");
    CHECK(elevator->levels[0].tile == 18940);

    const auto* emptySlot = registry.findById(49);
    REQUIRE(emptySlot != nullptr);
    CHECK(emptySlot->vanilla);
    CHECK(emptySlot->levelCount == 0);
    CHECK(emptySlot->backgroundFrmId == 0);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION elevator registry reads Fallout 1 built-ins from the F1 path", "[fission][elevators][fallout1]")
{
    const fs::path root = testRoot("fission_elevators_f1");
    std::error_code ec;
    fs::remove_all(root, ec);
    writeFile(root / "maps.txt", mapsTxt());
    writeFile(root / "fallout1/elevators.txt", definition(8, "Vault 13 lift"));

    DataFileSystem files;
    files.addDataPath(root);

    FissionElevatorRegistry registry;
    const auto report = registry.rebuild(files, FissionGameVersion::Fallout1);

    CHECK(report.hardcodedElevatorsSeeded == 12);
    CHECK(report.vanillaFileFound);
    CHECK(report.vanillaFilePath == fs::path("fallout1/elevators.txt"));
    CHECK(report.vanillaDefinitionsLoaded == 1);

    const auto* elevator = registry.findById(8);
    REQUIRE(elevator != nullptr);
    CHECK(elevator->name == "Vault 13 lift");
    CHECK(elevator->backgroundFrmId == 148);
    CHECK(elevator->levelCount == 2);
    CHECK(elevator->levels[0].mapIndex == 2);
    CHECK(elevator->levels[0].key == 'G');
    CHECK(registry.findById(12) == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION elevator registry loads base definitions and mod additions", "[fission][elevators][mod]")
{
    const fs::path root = testRoot("fission_elevators_mod");
    std::error_code ec;
    fs::remove_all(root, ec);
    writeFile(root / "maps.txt", mapsTxt());
    writeFile(root / "elevators.txt", definition(5, "Base freight lift"));
    writeFile(root / "elevators_TestMod.cfg", definition(-1, "Mod freight lift"));

    DataFileSystem files;
    files.addDataPath(root);

    FissionElevatorRegistry registry;
    const auto report = registry.rebuild(files);
    const int modId = makeElevatorId("TestMod", "00");

    CHECK(report.vanillaDefinitionsLoaded == 1);
    CHECK(report.modFilesScanned == 1);
    CHECK(report.modElevatorsAdded == 1);
    CHECK(report.malformedSections == 0);

    const auto* vanilla = registry.findById(5);
    REQUIRE(vanilla != nullptr);
    CHECK(vanilla->vanilla);
    CHECK(vanilla->name == "Base freight lift");
    CHECK(vanilla->levels[0].mapLookupName == "MAP_2");

    const auto* mod = registry.findById(modId);
    REQUIRE(mod != nullptr);
    CHECK(mod->modAdded);
    CHECK(mod->modName == "TestMod");
    CHECK(mod->sectionName == "00");
    CHECK(mod->name == "Mod freight lift");
    CHECK(mod->levels[1].mapIndex == 3);
    CHECK(registry.findByName("testmod", "00") == mod);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION elevator LegacyId overrides only supplied fields and require an existing target", "[fission][elevators][override]")
{
    const fs::path root = testRoot("fission_elevators_override");
    std::error_code ec;
    fs::remove_all(root, ec);
    writeFile(root / "maps.txt", mapsTxt());
    writeFile(root / "elevators.txt", definition(5, "Base freight lift"));
    writeFile(root / "elevators_OverrideMod.cfg",
        "[05]\nLegacyId=5\nBackgroundFrm=199\nGaugePositionForLevel1=1\n"
        "[06]\nLegacyId=999\nBackgroundFrm=200\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionElevatorRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.modOverridesApplied == 1);
    CHECK(report.missingOverrideTargets == 1);
    const auto* elevator = registry.findById(5);
    REQUIRE(elevator != nullptr);
    CHECK(elevator->name == "Base freight lift");
    CHECK(elevator->backgroundFrmId == 199);
    CHECK(elevator->panelFrmId == -1);
    CHECK(elevator->levels[0].mapLookupName == "MAP_2");
    CHECK(elevator->levels[0].gaugePosition == 1);
    CHECK(elevator->levels[0].hasGaugePosition);
    CHECK(elevator->modOverridden);
    CHECK(elevator->lastOverrideMod == "OverrideMod");
    CHECK(registry.findById(999) == nullptr);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION LegacyId overrides do not need maps.txt unless they change a map", "[fission][elevators][override]")
{
    const fs::path root = testRoot("fission_elevators_override_without_maps");
    std::error_code ec;
    fs::remove_all(root, ec);
    writeFile(root / "elevators_OverrideMod.cfg", "[05]\nLegacyId=5\nBackgroundFrm=177\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionElevatorRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.modOverridesApplied == 1);
    CHECK(report.malformedSections == 0);
    const auto* elevator = registry.findById(5);
    REQUIRE(elevator != nullptr);
    CHECK(elevator->backgroundFrmId == 177);
    CHECK(elevator->levelCount == 2);
    CHECK(elevator->levels[0].mapIndex == 50);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION elevator files use engine field names and validate destinations", "[fission][elevators][validation]")
{
    const fs::path root = testRoot("fission_elevators_validation");
    std::error_code ec;
    fs::remove_all(root, ec);
    writeFile(root / "maps.txt", mapsTxt());
    writeFile(root / "elevators.txt",
        "[01]\nLegacyId=1\nName=Old guide key\nBackgroundFrm=148\nPanelFrm=-1\nLevelCount=1\n"
        "Level1Label=G\nLevel1Map=MAP_2\nLevel1Elevation=0\nLevel1Tile=123\n\n"
        "[02]\nLegacyId=2\nName=Missing map\nBackgroundFrm=148\nPanelFrm=-1\nLevelCount=1\n"
        "Level1Key=G\nLevel1Map=DOES_NOT_EXIST\nLevel1Elevation=0\nLevel1Tile=123\n");
    writeFile(root / "elevators_BadMod.cfg",
        "[00]\nName=Missing key\nBackgroundFrm=148\nPanelFrm=-1\nLevelCount=1\n"
        "Level1Label=G\nLevel1Map=MAP_2\nLevel1Elevation=0\nLevel1Tile=123\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionElevatorRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaDefinitionsLoaded == 0);
    CHECK(report.modElevatorsAdded == 0);
    CHECK(report.malformedSections == 3);
    const auto* original = registry.findById(1);
    REQUIRE(original != nullptr);
    CHECK(original->hardcodedDefinition);
    CHECK(original->backgroundFrmId == 143);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION automatic elevator appearance overrides are case-insensitive", "[fission][elevators][automatic]")
{
    const fs::path root = testRoot("fission_elevators_automatic");
    std::error_code ec;
    fs::remove_all(root, ec);
    writeFile(root / "maps.txt", mapsTxt());
    writeFile(root / "elevators.txt",
        "[AutomaticElevator:velev03]\nBackgroundFrm2Buttons=148\nPanelFrm3Buttons=150\n");
    writeFile(root / "elevators_AutoMod.cfg",
        "[AutomaticElevator:VELEV03]\nBackgroundFrm2Buttons=-1\nPanelFrm4Buttons=152\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionElevatorRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.automaticSectionsLoaded == 2);
    REQUIRE(registry.automaticAppearances().size() == 1);
    const auto& appearance = registry.automaticAppearances().front();
    CHECK(appearance.artworkName == "velev03");
    CHECK(appearance.backgroundFrmIds[0] == -1);
    CHECK(appearance.panelFrmIds[1] == 150);
    CHECK(appearance.panelFrmIds[2] == 152);
    CHECK(appearance.sourcePath == fs::path("elevators_AutoMod.cfg"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION elevator overrides follow deterministic mod file order", "[fission][elevators][ordering]")
{
    const fs::path root = testRoot("fission_elevators_file_order");
    std::error_code ec;
    fs::remove_all(root, ec);
    writeFile(root / "maps.txt", mapsTxt());
    writeFile(root / "elevators.txt", definition(5, "Base lift"));
    writeFile(root / "elevators_First.cfg", "[00]\nLegacyId=5\nBackgroundFrm=201\n");
    writeFile(root / "data/elevators_Second.cfg", "[00]\nLegacyId=5\nBackgroundFrm=202\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionElevatorRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.modFilesScanned == 2);
    CHECK(report.modOverridesApplied == 2);
    const auto* elevator = registry.findById(5);
    REQUIRE(elevator != nullptr);
    CHECK(elevator->backgroundFrmId == 202);
    CHECK(elevator->lastOverrideMod == "Second");
    CHECK(elevator->sourcePath == fs::path("data/elevators_Second.cfg"));

    fs::remove_all(root, ec);
}

TEST_CASE("GameResources exposes Fallout 1 and Fallout 2 elevator registries and rebuilds them", "[fission][elevators][resources]")
{
    const fs::path root = testRoot("fission_elevators_game_resources");
    std::error_code ec;
    fs::remove_all(root, ec);
    writeFile(root / "maps.txt", mapsTxt());
    writeFile(root / "elevators.txt", definition(5, "Resource lift"));
    writeFile(root / "elevators_ResourceMod.cfg", definition(-1, "First mod lift"));
    writeFile(root / "fallout1/elevators.txt", definition(8, "F1 resource lift"));

    GameResources resources;
    resources.files().addDataPath(root);

    const auto f2 = resources.fissionElevator(5);
    REQUIRE(f2.has_value());
    CHECK(f2->name == "Resource lift");
    const auto modId = makeElevatorId("ResourceMod", "00");
    const auto mod = resources.fissionElevator(modId);
    REQUIRE(mod.has_value());
    CHECK(mod->name == "First mod lift");

    const auto f1 = resources.fissionElevator(8, FissionGameVersion::Fallout1);
    REQUIRE(f1.has_value());
    CHECK(f1->name == "F1 resource lift");
    const auto& f1Elevators = resources.fissionElevators(FissionGameVersion::Fallout1);
    CHECK(f1Elevators.size() == 13);
    CHECK(std::count_if(f1Elevators.begin(), f1Elevators.end(), [](const auto& elevator) {
        return elevator.vanilla;
    }) == 12);
    CHECK(std::count_if(f1Elevators.begin(), f1Elevators.end(), [](const auto& elevator) {
        return elevator.modAdded;
    }) == 1);

    writeFile(root / "elevators_ResourceMod.cfg", definition(-1, "Updated mod lift"));
    resources.files().refresh();
    resources.clearCaches();
    const auto updated = resources.fissionElevator(modId, FissionGameVersion::Fallout2);
    REQUIRE(updated.has_value());
    CHECK(updated->name == "Updated mod lift");

    fs::remove_all(root, ec);
}
