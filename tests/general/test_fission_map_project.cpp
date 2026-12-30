#include <catch2/catch_test_macros.hpp>

#include "project/FissionMapProject.h"

#include <string>

using namespace geck::project;

namespace {

ProjectDescriptor makeDescriptor(TargetProfileId target = TargetProfileId::FissionFallout2)
{
    ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "The Quick Start Town";
    descriptor.internalName = "mytown";
    descriptor.author = "Mod Author";
    descriptor.description = "Adds a new settlement called My Town";
    descriptor.version = "1.0.0";
    descriptor.target = target;
    descriptor.dependencies = { "anothermod", "thirdmod" };
    return descriptor;
}

FissionMapProject makeMapProject()
{
    FissionMapProject project;

    FissionMapDefinition map;
    map.lookupName = "MYMAP";
    map.mapName = "mytown1";
    map.saved = true;
    map.automap = true;
    map.music = "fs_grand";
    map.elevationNames = { "Town Gate", "Town Interior", "Town Basement" };
    project.maps.push_back(map);

    FissionWorldmapArea area;
    area.name = "MYTOWN";
    area.displayName = "My Town";
    area.worldX = 400;
    area.worldY = 300;
    area.startOn = true;
    area.size = FissionAreaSize::Medium;

    FissionMapEntrance entrance;
    entrance.enabled = true;
    entrance.townX = 100;
    entrance.townY = 200;
    entrance.lookupName = "MYMAP";
    entrance.elevation = -1;
    entrance.tile = -1;
    entrance.rotation = 0;
    entrance.label = "My Town - Main Gate";
    area.entrances.push_back(entrance);
    project.areas.push_back(area);

    return project;
}

} // namespace

TEST_CASE("FISSION mod metadata serializes to the documented mod_info format", "[project][fission][map]")
{
    const auto descriptor = makeDescriptor();
    std::string error;
    const auto config = serializeFissionModConfig(descriptor, &error);

    REQUIRE(config.has_value());
    CHECK(error.empty());
    CHECK(*config ==
        "[mod_info]\n"
        "display_name = The Quick Start Town\n"
        "name = mytown\n"
        "description = Adds a new settlement called My Town\n"
        "author = Mod Author\n"
        "dependencies = anothermod, thirdmod\n");
}

TEST_CASE("FISSION map and world-map registrations serialize in stable definition order", "[project][fission][map][serialization]")
{
    const auto descriptor = makeDescriptor();
    const auto mapProject = makeMapProject();
    std::string error;
    const auto files = serializeFissionMapProject(descriptor, mapProject, &error);

    REQUIRE(files.has_value());
    CHECK(error.empty());
    CHECK(files->modConfig.find("name = mytown\n") != std::string::npos);
    CHECK(files->maps ==
        "[Map 0]\n"
        "lookup_name = MYMAP\n"
        "map_name = mytown1\n"
        "saved = yes\n"
        "automap = yes\n"
        "music = fs_grand\n\n");
    CHECK(files->city ==
        "[Area 0]\n"
        "area_name = MYTOWN\n"
        "world_pos = 400,300\n"
        "start_state = On\n"
        "lock_state = Off\n"
        "size = medium\n"
        "entrance_0 = On,100,200,MYMAP,-1,-1,0\n\n");
    CHECK(files->mapMessages ==
        "{0}{}{Town Gate}\n"
        "{1}{}{Town Interior}\n"
        "{2}{}{Town Basement}\n"
        "{1500}{}{My Town}\n");
    CHECK(files->worldmapMessages == "{0}{}{My Town - Main Gate}\n");
}

TEST_CASE("FISSION map and entrance message offsets follow definition order", "[project][fission][map][ids]")
{
    auto mapProject = makeMapProject();
    auto secondMap = mapProject.maps.front();
    secondMap.lookupName = "MYMAP2";
    secondMap.mapName = "mytown2";
    secondMap.elevationNames = { "Second 0", "Second 1", "Second 2" };
    mapProject.maps.push_back(secondMap);

    auto secondEntrance = mapProject.areas.front().entrances.front();
    secondEntrance.lookupName = "MYMAP2";
    secondEntrance.label = "My Town - Lower Gate";
    mapProject.areas.front().entrances.push_back(secondEntrance);

    const auto files = serializeFissionMapProject(makeDescriptor(), mapProject);
    REQUIRE(files.has_value());
    CHECK(files->mapMessages.find("{3}{}{Second 0}\n") != std::string::npos);
    CHECK(files->mapMessages.find("{5}{}{Second 2}\n") != std::string::npos);
    CHECK(files->worldmapMessages ==
        "{0}{}{My Town - Main Gate}\n"
        "{1}{}{My Town - Lower Gate}\n");
}

TEST_CASE("FISSION map resources use the project-root MAPS directory", "[project][fission][map][paths]")
{
    CHECK(fissionModConfigRelativePath("mytown") == "data/mod_mytown.cfg");
    CHECK(fissionMapsRelativePath("mytown") == "data/maps_mytown.txt");
    CHECK(fissionCityRelativePath("mytown") == "data/city_mytown.txt");
    CHECK(fissionMapMessagesRelativePath("mytown") == "text/english/game/map_mytown.msg");
    CHECK(fissionWorldmapMessagesRelativePath("mytown") == "text/english/game/worldmap_mytown.msg");
    CHECK(fissionMapRelativePath("mytown1") == "MAPS/mytown1.map");
    CHECK(fissionGamRelativePath("mytown1") == "MAPS/mytown1.gam");
    CHECK_FALSE(fissionMapsRelativePath("bad-name").has_value());
    CHECK(fissionMapRelativePath("TOO_LONG_1") == std::nullopt);
    CHECK(fissionMapRelativePath("bad-name") == std::nullopt);
    CHECK(fissionMapRelativePath("../escape") == std::nullopt);
}

TEST_CASE("FISSION map project validation catches runtime format violations", "[project][fission][map][validation]")
{
    const auto descriptor = makeDescriptor();
    auto mapProject = makeMapProject();
    CHECK(validateFissionMapProject(descriptor, mapProject).empty());

    mapProject.maps.front().mapName = "map_filename_too_long";
    CHECK_FALSE(validateFissionMapProject(descriptor, mapProject).empty());

    mapProject = makeMapProject();
    mapProject.areas.front().entrances.front().rotation = 3;
    CHECK_FALSE(validateFissionMapProject(descriptor, mapProject).empty());

    mapProject = makeMapProject();
    mapProject.areas.front().entrances.clear();
    CHECK_FALSE(validateFissionMapProject(descriptor, mapProject).empty());

    mapProject = makeMapProject();
    CHECK_FALSE(validateFissionMapProject(makeDescriptor(TargetProfileId::Fallout2), mapProject).empty());
}

TEST_CASE("FISSION world-map entrances must reference a map in the same project", "[project][fission][map][validation]")
{
    auto mapProject = makeMapProject();
    mapProject.areas.front().entrances.front().lookupName = "UNKNOWN";
    const auto issues = validateFissionMapProject(makeDescriptor(), mapProject);
    REQUIRE_FALSE(issues.empty());
    CHECK(issues.front().field == "areas[0].entrances[0].lookupName");
    CHECK(issues.front().message == "Entrance must refer to a map defined in this project");
}

TEST_CASE("FISSION serializers reject values that would break config or message syntax", "[project][fission][map][validation]")
{
    auto descriptor = makeDescriptor();
    descriptor.displayName = "Bad;Name";
    std::string error;
    CHECK_FALSE(serializeFissionModConfig(descriptor, &error).has_value());
    CHECK_FALSE(error.empty());

    descriptor = makeDescriptor();
    auto mapProject = makeMapProject();
    mapProject.maps.front().elevationNames[0] = "Bad}Label";
    CHECK_FALSE(serializeFissionMapProject(descriptor, mapProject, &error).has_value());
}
