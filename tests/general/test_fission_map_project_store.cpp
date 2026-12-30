#include <catch2/catch_test_macros.hpp>

#include "project/FissionMapProjectStore.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace fs = std::filesystem;
using namespace geck::project;

#ifndef GECK_TEST_TMP_DIR
#error "GECK_TEST_TMP_DIR must be defined for this test target (see tests/CMakeLists.txt)"
#endif

namespace {

ProjectDescriptor makeDescriptor(TargetProfileId target = TargetProfileId::FissionFallout2)
{
    ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "Project Store Test";
    descriptor.internalName = "project_store_test";
    descriptor.author = "Test Author";
    descriptor.description = "FISSION map project store test";
    descriptor.version = "1.0.0";
    descriptor.target = target;
    return descriptor;
}

FissionMapProject makeMapProject()
{
    FissionMapProject result;
    FissionMapDefinition map;
    map.lookupName = "STOREMAP";
    map.mapName = "storemap";
    map.elevationNames = { "Store Map - Surface", "Store Map - Elevation 2", "Store Map - Elevation 3" };
    result.maps.push_back(map);

    FissionWorldmapArea area;
    area.name = "STOREAREA";
    area.displayName = "Store Area";
    area.worldX = 321;
    area.worldY = 222;
    area.startOn = true;
    area.locked = false;
    area.size = FissionAreaSize::Large;
    FissionMapEntrance entrance;
    entrance.lookupName = map.lookupName;
    entrance.townX = 44;
    entrance.townY = 55;
    entrance.label = "Store Area - Main Gate";
    area.entrances.push_back(entrance);
    result.areas.push_back(area);
    return result;
}

std::string readFile(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

fs::path testPath(const char* name)
{
    return fs::path(GECK_TEST_TMP_DIR) / name;
}

} // namespace

TEST_CASE("FISSION map project store persists authoring data and regenerates runtime files", "[project][fission][map][store]")
{
    const fs::path root = testPath("fission_map_project_store_roundtrip");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    REQUIRE(error.empty());

    const FissionMapProject expected = makeMapProject();
    REQUIRE(FissionMapProjectStore::save(project, expected, &error));
    CHECK(error.empty());
    CHECK(fs::is_regular_file(root / ".muck" / "fission_map_project.json"));
    CHECK(readFile(root / "data" / "mod_project_store_test.cfg").find("name = project_store_test") != std::string::npos);
    CHECK(readFile(root / "data" / "maps_project_store_test.txt").find("map_name = storemap") != std::string::npos);
    CHECK(readFile(root / "data" / "city_project_store_test.txt").find("world_pos = 321,222") != std::string::npos);
    CHECK(readFile(root / "text" / "english" / "game" / "map_project_store_test.msg").find("Store Map - Surface") != std::string::npos);
    CHECK(readFile(root / "text" / "english" / "game" / "worldmap_project_store_test.msg").find("Store Area - Main Gate") != std::string::npos);

    const auto loaded = FissionMapProjectStore::load(project, &error);
    REQUIRE(loaded.has_value());
    CHECK(error.empty());
    REQUIRE(loaded->maps.size() == 1);
    REQUIRE(loaded->areas.size() == 1);
    CHECK(loaded->maps.front().lookupName == expected.maps.front().lookupName);
    CHECK(loaded->maps.front().mapName == expected.maps.front().mapName);
    CHECK(loaded->maps.front().elevationNames == expected.maps.front().elevationNames);
    CHECK(loaded->areas.front().name == expected.areas.front().name);
    CHECK(loaded->areas.front().worldX == expected.areas.front().worldX);
    REQUIRE(loaded->areas.front().entrances.size() == 1);
    CHECK(loaded->areas.front().entrances.front().lookupName == "STOREMAP");
    CHECK(loaded->areas.front().entrances.front().rotation == 0);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION map project store starts empty and rejects total-conversion targets", "[project][fission][map][store]")
{
    const fs::path root = testPath("fission_map_project_store_empty");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    const auto empty = FissionMapProjectStore::load(project, &error);
    REQUIRE(empty.has_value());
    CHECK(empty->maps.empty());
    CHECK(empty->areas.empty());

    Project totalConversion = Project::create(makeDescriptor(TargetProfileId::Fallout2), root / "total_conversion");
    CHECK_FALSE(FissionMapProjectStore::load(totalConversion, &error).has_value());
    CHECK(error.find("total-conversion") != std::string::npos);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION map project store rejects corrupt or invalid metadata without changing runtime files", "[project][fission][map][store]")
{
    const fs::path root = testPath("fission_map_project_store_invalid");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    const FissionMapProject valid = makeMapProject();
    REQUIRE(FissionMapProjectStore::save(project, valid, &error));
    const fs::path mapsFile = root / "data" / "maps_project_store_test.txt";
    const std::string oldMaps = readFile(mapsFile);

    FissionMapProject invalid = valid;
    invalid.maps.front().mapName = "invalid-name";
    CHECK_FALSE(FissionMapProjectStore::save(project, invalid, &error));
    CHECK(readFile(mapsFile) == oldMaps);

    {
        std::ofstream output(root / ".muck" / "fission_map_project.json", std::ios::binary | std::ios::trunc);
        output << "{broken";
    }
    CHECK_FALSE(FissionMapProjectStore::load(project, &error).has_value());
    CHECK_FALSE(error.empty());

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION map project store does not overwrite pre-existing registrations without metadata", "[project][fission][map][store]")
{
    const fs::path root = testPath("fission_map_project_store_existing_registrations");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const fs::path mapsFile = root / "data" / "maps_project_store_test.txt";
    const std::string existing = "[Map 0]\nlookup_name = LEGACY\n";
    {
        std::ofstream output(mapsFile, std::ios::binary | std::ios::trunc);
        REQUIRE(output.good());
        output << existing;
    }

    CHECK_FALSE(FissionMapProjectStore::load(project, &error).has_value());
    CHECK(error.find("no MUCK map metadata") != std::string::npos);
    CHECK(readFile(mapsFile) == existing);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION map project store rolls back earlier writes when a runtime output path is a directory", "[project][fission][map][store]")
{
    const fs::path root = testPath("fission_map_project_store_transaction_rollback");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const FissionMapProject original = makeMapProject();
    REQUIRE(FissionMapProjectStore::save(project, original, &error));
    const fs::path sidecar = root / ".muck" / "fission_map_project.json";
    const fs::path config = root / "data" / "mod_project_store_test.cfg";
    const std::string oldSidecar = readFile(sidecar);
    const std::string oldConfig = readFile(config);
    const fs::path mapsFile = root / "data" / "maps_project_store_test.txt";
    fs::remove(mapsFile, ec);
    REQUIRE_FALSE(ec);
    REQUIRE(fs::create_directory(mapsFile));

    FissionMapProject changed = original;
    changed.maps.front().music = "desert_theme";
    CHECK_FALSE(FissionMapProjectStore::save(project, changed, &error));
    CHECK(error.find("directory already occupies") != std::string::npos);
    CHECK(readFile(sidecar) == oldSidecar);
    CHECK(readFile(config) == oldConfig);
    CHECK(fs::is_directory(mapsFile));

    fs::remove_all(root, ec);
}
