#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

#include "fission/FissionIds.h"
#include "project/FissionAiProject.h"
#include "project/FissionAiProjectStore.h"
#include "project/Project.h"

namespace fs = std::filesystem;
using namespace geck::project;

namespace {

ProjectDescriptor makeDescriptor()
{
    ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "AI Test Mod";
    descriptor.internalName = "ai_test";
    descriptor.target = TargetProfileId::FissionFallout2;
    return descriptor;
}

FissionAiPacketDefinition makePacket(std::string name)
{
    FissionAiPacketDefinition packet;
    packet.name = std::move(name);
    packet.fields = {
        { "max_dist", "10" }, { "min_to_hit", "20" }, { "min_hp", "30" },
        { "aggression", "4" }, { "secondary_freq", "5" }, { "called_freq", "6" },
        { "font", "101" }, { "color", "2" }, { "outline_color", "3" },
        { "chance", "75" }, { "run_start", "1" }, { "run_end", "2" },
        { "move_start", "3" }, { "move_end", "4" }, { "attack_start", "5" },
        { "attack_end", "6" }, { "miss_start", "7" }, { "miss_end", "8" },
        { "hit_head_start", "9" }, { "hit_head_end", "10" },
        { "hit_left_arm_start", "11" }, { "hit_left_arm_end", "12" },
        { "hit_right_arm_start", "13" }, { "hit_right_arm_end", "14" },
        { "hit_torso_start", "15" }, { "hit_torso_end", "16" },
        { "hit_right_leg_start", "17" }, { "hit_right_leg_end", "18" },
        { "hit_left_leg_start", "19" }, { "hit_left_leg_end", "20" },
        { "hit_eyes_start", "21" }, { "hit_eyes_end", "22" },
        { "hit_groin_start", "23" }, { "hit_groin_end", "24" },
        { "disposition", "aggressive" }, { "run_away_mode", "never" },
        { "area_attack_mode", "sometimes" }, { "best_weapon", "ranged" },
        { "distance", "snipe" }, { "custom_setting", "kept" }
    };
    return packet;
}

} // namespace

TEST_CASE("FISSION AI project serializes complete mod packets without vanilla packet numbers", "[fission][ai][project]")
{
    const ProjectDescriptor descriptor = makeDescriptor();
    FissionAiProject project;
    project.packets.push_back(makePacket("Custom Guard"));

    std::string error;
    const auto files = serializeFissionAiProject(descriptor, project, &error);
    REQUIRE(files.has_value());
    REQUIRE(files->files.size() == 1);
    CHECK(files->files[0].relativePath == "data/ai_ai_test.txt");
    CHECK(files->files[0].contents.find("[Custom Guard]\n") != std::string::npos);
    CHECK(files->files[0].contents.find("max_dist=10") != std::string::npos);
    CHECK(files->files[0].contents.find("custom_setting=kept") != std::string::npos);
    CHECK(files->files[0].contents.find("packet_num=") == std::string::npos);
    CHECK(fissionAiPacketNumber("ai_test", "Custom Guard")
        == geck::fission::makeCombatAiPacketNumber("ai_test", "Custom Guard"));
}

TEST_CASE("FISSION AI project store saves and reloads project-owned packet settings", "[fission][ai][project][store]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "fission_ai_project_store";
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    FissionAiProject source;
    source.packets.push_back(makePacket("Custom Guard"));
    REQUIRE(FissionAiProjectStore::save(project, source, &error));

    const auto path = project.workspace().resolveContentPath("data/ai_ai_test.txt");
    REQUIRE(path.has_value());
    REQUIRE(fs::is_regular_file(*path));

    const auto loaded = FissionAiProjectStore::load(project, &error);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->packets.size() == 1);
    CHECK(loaded->packets[0].name == "Custom Guard");
    CHECK(loaded->packets[0].fields.at("max_dist") == "10");
    CHECK(loaded->packets[0].fields.at("custom_setting") == "kept");
    CHECK_FALSE(loaded->packets[0].fields.contains("packet_num"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION AI project rejects incomplete, duplicate and malformed packets", "[fission][ai][project][validation]")
{
    const ProjectDescriptor descriptor = makeDescriptor();
    FissionAiProject project;
    project.packets.push_back(makePacket("Custom Guard"));

    auto invalid = project;
    invalid.packets[0].fields.erase("attack_start");
    CHECK_FALSE(validateFissionAiProject(descriptor, invalid).empty());

    invalid = project;
    invalid.packets.push_back(makePacket("custom guard"));
    CHECK_FALSE(validateFissionAiProject(descriptor, invalid).empty());

    invalid = project;
    invalid.packets[0].fields["aggression"] = "high";
    CHECK_FALSE(validateFissionAiProject(descriptor, invalid).empty());

    invalid = project;
    invalid.packets[0].fields["packet_num"] = "123";
    CHECK_FALSE(validateFissionAiProject(descriptor, invalid).empty());

    invalid = project;
    invalid.packets[0].name = "Custom; Guard";
    CHECK_FALSE(validateFissionAiProject(descriptor, invalid).empty());

    invalid = project;
    invalid.packets[0].fields["disposition"] = "aggressive; comment";
    CHECK_FALSE(validateFissionAiProject(descriptor, invalid).empty());
}
