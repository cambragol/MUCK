#include <catch2/catch_test_macros.hpp>

#include "project/FissionDialogueProjectStore.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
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
    descriptor.displayName = "Dialogue Store Test";
    descriptor.internalName = "dialogue_store_test";
    descriptor.version = "1.0.0";
    descriptor.target = target;
    return descriptor;
}

FissionDialogueProject makeDialogue()
{
    FissionDialogueProject result;
    result.scriptName = "guardtalk";
    result.startNode = "start";
    FissionDialogueNode node;
    node.id = "start";
    node.replyMessageId = 100;
    node.replyText = "Hello there.";
    node.options.push_back({ 101, "Goodbye.", "end", false, 4, FissionDialogueReaction::Neutral });
    result.nodes.push_back(std::move(node));
    return result;
}


} // namespace

TEST_CASE("FISSION dialogue project store saves and reloads a script's visual dialogue graph",
    "[project][fission][dialogue][store]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "fission_dialogue_project_store";
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const auto empty = FissionDialogueProjectStore::load(project, "guardtalk", &error);
    REQUIRE(empty.has_value());
    CHECK(empty->scriptName == "guardtalk");
    CHECK(empty->nodes.empty());

    const FissionDialogueProject dialogue = makeDialogue();
    REQUIRE(FissionDialogueProjectStore::save(project, dialogue, &error));
    CHECK(error.empty());
    CHECK(fs::exists(root / ".muck/fission_dialogue/guardtalk.json"));

    const auto loaded = FissionDialogueProjectStore::load(project, "guardtalk", &error);
    REQUIRE(loaded.has_value());
    CHECK(error.empty());
    REQUIRE(loaded->nodes.size() == 1);
    CHECK(loaded->scriptName == "guardtalk");
    CHECK(loaded->startNode == "start");
    CHECK(loaded->nodes.front().replyText == "Hello there.");
    REQUIRE(loaded->nodes.front().options.size() == 1);
    CHECK(loaded->nodes.front().options.front().target == "end");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION dialogue project store rejects tampered and non-FISSION metadata",
    "[project][fission][dialogue][store]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "fission_dialogue_project_store_invalid";
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    REQUIRE(FissionDialogueProjectStore::save(project, makeDialogue(), &error));

    {
        std::ofstream output(root / ".muck/fission_dialogue/guardtalk.json", std::ios::binary | std::ios::trunc);
        REQUIRE(output.is_open());
        output << "{not valid json";
    }
    CHECK_FALSE(FissionDialogueProjectStore::load(project, "guardtalk", &error).has_value());

    Project vanillaProject = Project::create(makeDescriptor(TargetProfileId::Fallout2), root / "Vanilla");
    REQUIRE(vanillaProject.createWorkspace(&error));
    CHECK_FALSE(FissionDialogueProjectStore::load(vanillaProject, "guardtalk", &error).has_value());

    fs::remove_all(root, ec);
}
