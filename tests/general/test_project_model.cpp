#include <catch2/catch_test_macros.hpp>

#include "project/Project.h"

#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using namespace geck::project;

#ifndef GECK_TEST_TMP_DIR
#error "GECK_TEST_TMP_DIR must be defined for this test target (see tests/CMakeLists.txt)"
#endif

TEST_CASE("Project target profiles distinguish FISSION mods from total conversions", "[project][target]")
{
    const auto profiles = targetProfiles();
    REQUIRE(profiles.size() == 6);

    const TargetProfile* fission1 = findTargetProfile("fission-fallout1");
    REQUIRE(fission1 != nullptr);
    CHECK(fission1->game == GameId::Fallout1);
    CHECK(fission1->baseGame == TargetGameId::Fallout1);
    CHECK(fission1->sourceGameKey == "fallout1");
    CHECK(fission1->runtime == RuntimeId::Fission);
    CHECK(fission1->packageKind == PackageKind::FissionMod);
    CHECK(fission1->supportsFissionRegistries);
    CHECK(fission1->supportsIndependentMods);

    const TargetProfile* fission2 = findTargetProfile(TargetProfileId::FissionFallout2);
    REQUIRE(fission2 != nullptr);
    CHECK(fission2->game == GameId::Fallout2);
    CHECK(fission2->baseGame == TargetGameId::Fallout2);
    CHECK(fission2->sourceGameKey == "fallout2");
    CHECK(fission2->runtime == RuntimeId::Fission);
    CHECK(fission2->packageKind == PackageKind::FissionMod);
    CHECK(fission2->supportsIndependentMods);

    const TargetProfile* sonora = findTargetProfile("fission-sonora");
    REQUIRE(sonora != nullptr);
    CHECK(sonora->game == GameId::Fallout2);
    CHECK(sonora->baseGame == TargetGameId::FalloutSonora);
    CHECK(sonora->sourceGameKey == "sonora");
    CHECK(sonora->runtime == RuntimeId::Fission);
    CHECK(sonora->packageKind == PackageKind::FissionMod);
    CHECK(sonora->supportsFissionRegistries);
    CHECK(sonora->supportsIndependentMods);
    CHECK(findTargetProfile(TargetProfileId::FissionSonora) == sonora);

    const TargetProfile* nevada = findTargetProfile("fission-nevada");
    REQUIRE(nevada != nullptr);
    CHECK(nevada->game == GameId::Fallout2);
    CHECK(nevada->baseGame == TargetGameId::FalloutNevada);
    CHECK(nevada->sourceGameKey == "nevada");
    CHECK(nevada->runtime == RuntimeId::Fission);
    CHECK(nevada->packageKind == PackageKind::FissionMod);
    CHECK(nevada->supportsFissionRegistries);
    CHECK(nevada->supportsIndependentMods);
    CHECK(findTargetProfile(TargetProfileId::FissionNevada) == nevada);

    const TargetProfile* fallout2 = findTargetProfile("fallout2");
    REQUIRE(fallout2 != nullptr);
    CHECK(fallout2->baseGame == TargetGameId::Fallout2);
    CHECK(fallout2->sourceGameKey == "fallout2");
    CHECK(fallout2->runtime == RuntimeId::Fallout2);
    CHECK(fallout2->packageKind == PackageKind::TotalConversion);
    CHECK_FALSE(fallout2->supportsFissionRegistries);
    CHECK_FALSE(fallout2->supportsIndependentMods);

    const TargetProfile* fallout2ce = findTargetProfile("fallout2-ce");
    REQUIRE(fallout2ce != nullptr);
    CHECK(fallout2ce->baseGame == TargetGameId::Fallout2);
    CHECK(fallout2ce->sourceGameKey == "fallout2");
    CHECK(fallout2ce->runtime == RuntimeId::Fallout2CE);
    CHECK(fallout2ce->packageKind == PackageKind::TotalConversion);
    CHECK_FALSE(fallout2ce->supportsIndependentMods);

    CHECK(findTargetProfile("future-runtime") == nullptr);
    CHECK(findTargetGame("sonora") != nullptr);
    CHECK(findTargetGame("sonora")->id == TargetGameId::FalloutSonora);
    CHECK(findTargetGame("nevada") != nullptr);
    CHECK(findTargetGame("nevada")->id == TargetGameId::FalloutNevada);
    CHECK(findTargetGame("unknown") == nullptr);
}

TEST_CASE("Project descriptor generates and validates a stable project ID", "[project][descriptor]")
{
    const std::string id = generateProjectId();
    CHECK(isValidProjectId(id));
    CHECK(id[14] == '4');
    CHECK((id[19] == '8' || id[19] == '9' || id[19] == 'a' || id[19] == 'b'));
    CHECK_FALSE(isValidProjectId("not-a-uuid"));

    ProjectDescriptor descriptor;
    descriptor.projectId = id;
    descriptor.displayName = "My Mod";
    descriptor.internalName = "My_Mod";
    descriptor.target = TargetProfileId::FissionFallout2;
    CHECK(validateProjectDescriptor(descriptor).empty());

    descriptor.internalName = "My-Mod";
    const auto issues = validateProjectDescriptor(descriptor);
    REQUIRE(issues.size() == 1);
    CHECK(issues.front().code == DescriptorIssueCode::InvalidInternalName);
    CHECK(issues.front().field == "internalName");
}

TEST_CASE("Project creation builds an in-memory model without creating workspace files", "[project][model]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "project_model_create";
    std::error_code ec;
    fs::remove_all(root, ec);

    ProjectDescriptor descriptor;
    descriptor.displayName = "My New Mod";
    descriptor.internalName = "MyNewMod";
    descriptor.target = TargetProfileId::FissionFallout2;

    Project project = Project::create(descriptor, root);
    CHECK(isValidProjectId(project.descriptor().projectId));
    CHECK(project.descriptor().displayName == "My New Mod");
    CHECK(project.descriptor().internalName == "MyNewMod");
    CHECK(project.isFissionMod());
    CHECK_FALSE(project.isTotalConversion());
    CHECK(project.workspace().rootPath() == fs::absolute(root).lexically_normal());
    CHECK(project.workspace().descriptorPath() == fs::absolute(root) / "project.muck");
    CHECK_FALSE(fs::exists(root));
}

TEST_CASE("Project identity can change before use but is locked after allocation", "[project][identity]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "project_model_identity";
    ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "Display Name";
    descriptor.internalName = "OriginalName";

    Project project = Project::create(descriptor, root);
    std::string error;

    CHECK(project.setDisplayName("A Different Display Name", &error));
    CHECK(project.descriptor().displayName == "A Different Display Name");
    CHECK(project.setInternalName("RenamedBeforeUse", &error));
    CHECK(project.descriptor().internalName == "RenamedBeforeUse");
    CHECK(error.empty());

    project.lockInternalName();
    CHECK(project.descriptor().internalNameLocked);
    CHECK_FALSE(project.setInternalName("RenamedAfterUse", &error));
    CHECK(project.descriptor().internalName == "RenamedBeforeUse");
    CHECK_FALSE(error.empty());

    // Reapplying the current value is harmless even after the identity is locked.
    CHECK(project.setInternalName("RenamedBeforeUse", &error));
    CHECK(error.empty());
}

TEST_CASE("Project workspace maps content paths to identical archive paths", "[project][workspace]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "project_model_paths";
    const ProjectWorkspace workspace(root);

    const auto contentPath = workspace.resolveContentPath("data/maps_MyMod.txt");
    REQUIRE(contentPath.has_value());
    CHECK(*contentPath == fs::absolute(root) / "data" / "maps_MyMod.txt");
    CHECK(workspace.archiveRelativePath("data/maps_MyMod.txt") == "data/maps_MyMod.txt");

    // Windows separators are normalized to the canonical archive separator.
    CHECK(workspace.archiveRelativePath("text\\english\\game\\quests_MyMod.msg")
        == "text/english/game/quests_MyMod.msg");

    CHECK(workspace.descriptorPath() == fs::absolute(root) / "project.muck");
    CHECK(workspace.editorDataPath() == fs::absolute(root) / ".muck");
}


TEST_CASE("Project workspace identifies map files inside the project maps directory", "[project][workspace]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "project_root_containing_map";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "MAPS" / "Town");
    std::ofstream(root / "project.muck") << "descriptor";
    const fs::path mapPath = root / "MAPS" / "Town" / "town.map";
    std::ofstream(mapPath, std::ios::binary) << "map";

    fs::path relative;
    const auto foundRoot = ProjectWorkspace::rootContainingMap(mapPath, relative);
    REQUIRE(foundRoot.has_value());
    CHECK(*foundRoot == fs::absolute(root).lexically_normal());
    CHECK(relative == fs::path("MAPS") / "Town" / "town.map");

    fs::path outsideRelative;
    CHECK_FALSE(ProjectWorkspace::rootContainingMap(root / "project.muck", outsideRelative).has_value());
    CHECK_FALSE(ProjectWorkspace::rootContainingMap(root / "unowned.map", outsideRelative).has_value());

    const fs::path external = fs::path(GECK_TEST_TMP_DIR) / "project_root_containing_map_external";
    fs::create_directories(external);
    const fs::path externalMap = external / "outside.map";
    std::ofstream(externalMap, std::ios::binary) << "outside";
    fs::create_directory_symlink(external, root / "MAPS" / "External", ec);
    if (!ec) {
        CHECK_FALSE(ProjectWorkspace::rootContainingMap(root / "MAPS" / "External" / "outside.map", outsideRelative).has_value());
    } else {
        INFO("Directory symlinks are unavailable on this test host: " + ec.message());
    }

    fs::remove_all(root, ec);
    fs::remove_all(external, ec);
}

TEST_CASE("Project workspace accepts canonical paths beneath a symlinked workspace root", "[project][workspace]")
{
    const fs::path realRoot = fs::path(GECK_TEST_TMP_DIR) / "project_model_canonical_root_real";
    const fs::path aliasRoot = fs::path(GECK_TEST_TMP_DIR) / "project_model_canonical_root_alias";
    std::error_code ec;
    fs::remove_all(realRoot, ec);
    fs::remove(aliasRoot, ec);
    fs::create_directories(realRoot / ".muck" / "patterns" / "Custom");

    fs::create_directory_symlink(realRoot, aliasRoot, ec);
    if (ec) {
        INFO("Directory symlinks are unavailable on this test host: " + ec.message());
        fs::remove_all(realRoot, ec);
        return;
    }

    const ProjectWorkspace workspace(aliasRoot);
    const fs::path canonicalCustom = fs::canonical(realRoot / ".muck" / "patterns" / "Custom");
    CHECK(workspace.isSafeContentPath(aliasRoot / ".muck" / "patterns" / "Custom"));
    CHECK(workspace.isSafeContentPath(canonicalCustom));

    const fs::path outside = fs::path(GECK_TEST_TMP_DIR) / "project_model_canonical_root_outside";
    fs::remove_all(outside, ec);
    fs::create_directories(outside);
    CHECK_FALSE(workspace.isSafeContentPath(outside / "outside.txt"));

    fs::remove(aliasRoot, ec);
    fs::remove_all(realRoot, ec);
    fs::remove_all(outside, ec);
}

TEST_CASE("Project workspace rejects content paths whose parent escapes through a symlink", "[project][workspace]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "project_model_symlink_safety";
    const fs::path outside = fs::path(GECK_TEST_TMP_DIR) / "project_model_symlink_outside";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::remove_all(outside, ec);
    fs::create_directories(root / "data");
    fs::create_directories(outside);

    const ProjectWorkspace workspace(root);
    CHECK(workspace.isSafeContentPath(root / "data" / "new.map"));
    CHECK_FALSE(workspace.isSafeContentPath(outside / "new.map"));

    fs::create_directory_symlink(outside, root / "linked", ec);
    if (!ec) {
        CHECK_FALSE(workspace.isSafeContentPath(root / "linked" / "new.map"));
    }

    fs::remove_all(root, ec);
    fs::remove_all(outside, ec);
}

TEST_CASE("Project workspace rejects traversal, absolute paths and editor metadata from packaging", "[project][workspace]")
{
    const ProjectWorkspace workspace(fs::path(GECK_TEST_TMP_DIR) / "project_model_safety");

    CHECK_FALSE(workspace.resolveContentPath("../outside/file.txt").has_value());
    CHECK_FALSE(workspace.resolveContentPath("data/../../outside/file.txt").has_value());
    CHECK_FALSE(workspace.resolveContentPath("/absolute/file.txt").has_value());
    CHECK_FALSE(workspace.resolveContentPath("C:\\outside\\file.txt").has_value());
    CHECK_FALSE(workspace.resolveContentPath("").has_value());

    CHECK_FALSE(workspace.archiveRelativePath("project.muck").has_value());
    CHECK_FALSE(workspace.archiveRelativePath(".muck/cache/index.json").has_value());
    CHECK_FALSE(workspace.archiveRelativePath(".MUCK/settings.json").has_value());
    CHECK_FALSE(workspace.archiveRelativePath("project.muck.tmp.123").has_value());
    CHECK_FALSE(workspace.archiveRelativePath("project.muck.bak.123").has_value());
    CHECK(workspace.archiveRelativePath("data/worldmap_MyMod.txt").has_value());

    CHECK(ProjectWorkspace::isEditorOnlyPath("project.muck"));
    CHECK(ProjectWorkspace::isEditorOnlyPath(".muck/session.json"));
    CHECK_FALSE(ProjectWorkspace::isEditorOnlyPath("data/project.muck"));
}

TEST_CASE("Project creation rejects invalid descriptors and empty workspace roots", "[project][validation]")
{
    ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "Valid";
    descriptor.internalName = "ValidName";

    ProjectDescriptor invalid = descriptor;
    invalid.displayName = "   ";
    CHECK_FALSE(validateProjectDescriptor(invalid).empty());
    CHECK_THROWS(Project::create(invalid, fs::path(GECK_TEST_TMP_DIR) / "invalid_project"));

    invalid = descriptor;
    invalid.schemaVersion = kCurrentProjectSchemaVersion + 1;
    CHECK_FALSE(validateProjectDescriptor(invalid).empty());

    CHECK_THROWS(ProjectWorkspace(fs::path{}));
}


TEST_CASE("Project exposes target resource directories", "[project]")
{
    ProjectDescriptor descriptor;
    descriptor.displayName = "Resource Paths";
    descriptor.internalName = "resource_paths";
    descriptor.target = TargetProfileId::FissionFallout2;
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "project_resource_paths";
    const Project project = Project::create(descriptor, root);

    const auto paths = project.resourceDirectories();
    REQUIRE(paths.size() == 7);
    CHECK(paths[0] == fs::absolute(root / "art").lexically_normal());
    CHECK(paths[1] == fs::absolute(root / "data").lexically_normal());
    CHECK(paths[2] == fs::absolute(root / "MAPS").lexically_normal());
    CHECK(paths[3] == fs::absolute(root / "proto").lexically_normal());
    CHECK(paths[4] == fs::absolute(root / "scripts").lexically_normal());
    CHECK(paths[5] == fs::absolute(root / "sound").lexically_normal());
    CHECK(paths[6] == fs::absolute(root / "text").lexically_normal());
}
