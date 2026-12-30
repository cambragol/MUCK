#include <catch2/catch_test_macros.hpp>

#include "project/FissionProtoProject.h"
#include "project/FissionProjectResourcePolicy.h"

#include <algorithm>
#include <string>
#include <vector>
#include <utility>

using namespace geck;
using namespace geck::project;

namespace {

ProjectDescriptor makeDescriptor(TargetProfileId target = TargetProfileId::FissionFallout2)
{
    ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "Prototype Project";
    descriptor.internalName = "prototype_project";
    descriptor.version = "1.0.0";
    descriptor.target = target;
    return descriptor;
}

const FissionProtoProjectFile* findFile(const FissionProtoProjectFiles& files, const std::string& path)
{
    const auto found = std::find_if(files.files.begin(), files.files.end(), [&path](const auto& file) {
        return file.relativePath == path;
    });
    return found == files.files.end() ? nullptr : &*found;
}

} // namespace

TEST_CASE("FISSION prototype project serializes typed lists and paired messages", "[project][fission][proto][serialization]")
{
    FissionProtoProject project;

    FissionProtoDefinition rifle;
    rifle.type = FissionProtoType::Item;
    rifle.protoName = "plasma_rifle";
    rifle.displayName = "Plasma Rifle";
    rifle.description = "A powerful energy weapon.";
    rifle.overrides.fid = 123456;
    rifle.overrides.inventoryFid = 77;
    rifle.overrides.script = 12;
    project.prototypes.push_back(rifle);

    FissionProtoDefinition stimpack;
    stimpack.type = FissionProtoType::Item;
    stimpack.protoName = "stimpak";
    stimpack.displayName = "Stimpak";
    stimpack.description = "A healing chem.";
    project.prototypes.push_back(stimpack);

    FissionProtoDefinition critter;
    critter.type = FissionProtoType::Critter;
    critter.protoName = "mod_deathclaw";
    critter.displayName = "Mutated Deathclaw";
    critter.description = "A dangerous creature.";
    critter.overrides.aiPacket = 4321;
    project.prototypes.push_back(critter);

    std::string error;
    const auto serialized = serializeFissionProtoProject(makeDescriptor(), project, &error);
    REQUIRE(serialized.has_value());
    CHECK(error.empty());
    REQUIRE(serialized->files.size() == 12);

    const auto* itemList = findFile(*serialized, "proto/items/items_prototype_project.lst");
    REQUIRE(itemList != nullptr);
    CHECK(itemList->contents ==
        "plasma_rifle fid=123456 inventory_fid=77 script=12\n"
        "stimpak\n");

    const auto* itemMessages = findFile(*serialized, "text/english/game/pro_item_prototype_project.msg");
    REQUIRE(itemMessages != nullptr);
    CHECK(itemMessages->contents ==
        "{0}{}{Plasma Rifle}\n"
        "{1}{}{A powerful energy weapon.}\n"
        "{2}{}{Stimpak}\n"
        "{3}{}{A healing chem.}\n");

    const auto* critterList = findFile(*serialized, "proto/critters/critters_prototype_project.lst");
    REQUIRE(critterList != nullptr);
    CHECK(critterList->contents == "mod_deathclaw ai=4321\n");

    const auto* critterMessages = findFile(*serialized, "text/english/game/pro_crit_prototype_project.msg");
    REQUIRE(critterMessages != nullptr);
    CHECK(critterMessages->contents ==
        "{0}{}{Mutated Deathclaw}\n"
        "{1}{}{A dangerous creature.}\n");

    CHECK(fissionProtoRelativePath(FissionProtoType::Item, "plasma_rifle")
        == "proto/items/plasma_rifle.pro");
    CHECK(fissionProtoListRelativePath("prototype_project", FissionProtoType::Tile)
        == "proto/tiles/tiles_prototype_project.lst");
    CHECK(fissionProtoMessagesRelativePath("prototype_project", FissionProtoType::Scenery)
        == "text/english/game/pro_scen_prototype_project.msg");
}

TEST_CASE("FISSION prototype project validation rejects unsafe names and invalid overrides", "[project][fission][proto][validation]")
{
    const auto descriptor = makeDescriptor();
    FissionProtoProject project;

    FissionProtoDefinition valid;
    valid.type = FissionProtoType::Item;
    valid.protoName = "valid_item";
    valid.displayName = "Valid Item";
    valid.description = "A valid item.";
    project.prototypes.push_back(valid);
    CHECK(validateFissionProtoProject(descriptor, project).empty());

    project.prototypes.front().protoName = "../outside";
    CHECK_FALSE(validateFissionProtoProject(descriptor, project).empty());

    project.prototypes.front().protoName = "valid_item";
    project.prototypes.front().displayName = "Bad } message";
    CHECK_FALSE(validateFissionProtoProject(descriptor, project).empty());

    project.prototypes.front().displayName = "Valid Item";
    project.prototypes.front().description.clear();
    CHECK(validateFissionProtoProject(descriptor, project).empty());
    project.prototypes.front().description = "A valid item.";
    project.prototypes.front().overrides.aiPacket = 17;
    CHECK_FALSE(validateFissionProtoProject(descriptor, project).empty());

    project.prototypes.front().overrides.aiPacket.reset();
    project.prototypes.front().overrides.fid = -1;
    CHECK_FALSE(validateFissionProtoProject(descriptor, project).empty());

    project.prototypes.front().overrides.fid.reset();
    project.prototypes.front().type = FissionProtoType::Misc;
    project.prototypes.front().overrides.script = 3;
    CHECK_FALSE(validateFissionProtoProject(descriptor, project).empty());

    CHECK_FALSE(validateFissionProtoProject(makeDescriptor(TargetProfileId::Fallout2), FissionProtoProject{}).empty());
}

TEST_CASE("FISSION prototype project limits each type to 500 paired message entries", "[project][fission][proto][validation]")
{
    FissionProtoProject project;
    for (int index = 0; index < 501; ++index) {
        FissionProtoDefinition proto;
        proto.type = FissionProtoType::Item;
        proto.protoName = "item_" + std::to_string(index);
        proto.displayName = "Item " + std::to_string(index);
        proto.description = "Prototype description.";
        project.prototypes.push_back(std::move(proto));
    }

    const auto issues = validateFissionProtoProject(makeDescriptor(), project);
    REQUIRE_FALSE(issues.empty());
    CHECK(issues.front().message.find("500 prototypes") != std::string::npos);
}

TEST_CASE("External prototype names preserve valid source filename stems", "[project][fission][proto][naming]")
{
    CHECK(makeFissionProtoName("00000001") == "00000001");
    CHECK(makeFissionProtoName("SonoraScenery") == "SonoraScenery");
    CHECK(makeFissionProtoName("holy-fire door") == "holy_fire_door");
    CHECK(makeFissionProtoName("../") == "imported_object");
    CHECK(makeFissionProtoName(std::string(160, 'x')).size() == 127);
}

TEST_CASE("FISSION managed registry and message paths cannot be generic-imported", "[project][fission][proto][import-policy]")
{
    CHECK(isFissionManagedResourcePath("proto/items/items.lst"));
    CHECK(isFissionManagedResourcePath("PROTO/ITEMS/items_sonora.lst"));
    CHECK(isFissionManagedResourcePath("art/SCENERY/scenery_sonora.lst"));
    CHECK(isFissionManagedResourcePath("scripts/english/scripts.lst"));
    CHECK(isFissionManagedResourcePath("text/english/game/pro_scen_sonora.msg"));

    CHECK_FALSE(isFissionManagedResourcePath("proto/items/00000001.pro"));
    CHECK_FALSE(isFissionManagedResourcePath("art/scenery/muck_1234.frm"));
    CHECK_FALSE(isFissionManagedResourcePath("maps/arroyo.map"));
}

TEST_CASE("FISSION map imports use the canonical MAPS directory", "[project][fission][maps][paths]")
{
    CHECK(canonicalFissionMapResourcePath("maps/arroyo.map") == std::filesystem::path("MAPS/arroyo.map"));
    CHECK(canonicalFissionMapResourcePath("MAPS/arroyo.map") == std::filesystem::path("MAPS/arroyo.map"));
    CHECK(canonicalFissionMapResourcePath("proto/scenery/test.pro") == std::filesystem::path("proto/scenery/test.pro"));
}
