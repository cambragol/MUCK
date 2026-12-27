#include <catch2/catch_test_macros.hpp>

#include "project/Project.h"
#include "project/ProjectDescriptorStore.h"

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

ProjectDescriptor validDescriptor(TargetProfileId target = TargetProfileId::FissionFallout2)
{
    ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "A Mod with spaces";
    descriptor.internalName = "A_Mod_01";
    descriptor.author = "Mod Author";
    descriptor.description = "A descriptor round-trip test with UTF-8: café";
    descriptor.version = "1.2.3";
    descriptor.target = target;
    descriptor.internalNameLocked = true;
    return descriptor;
}

fs::path testPath(const char* name)
{
    return fs::path(GECK_TEST_TMP_DIR) / name;
}

} // namespace

TEST_CASE("Project descriptor JSON round-trips all metadata and target profiles", "[project][descriptor][serialization]")
{
    for (const TargetProfile& target : targetProfiles()) {
        const ProjectDescriptor descriptor = validDescriptor(target.id);
        std::string error;
        const auto json = ProjectDescriptorStore::serialize(descriptor, &error);
        REQUIRE(json.has_value());
        CHECK(error.empty());
        CHECK(json->find("\"format\": \"muck-project\"") != std::string::npos);
        CHECK(json->find(target.key) != std::string::npos);

        const auto restored = ProjectDescriptorStore::deserialize(*json, &error);
        REQUIRE(restored.has_value());
        CHECK(error.empty());
        CHECK(restored->schemaVersion == descriptor.schemaVersion);
        CHECK(restored->projectId == descriptor.projectId);
        CHECK(restored->displayName == descriptor.displayName);
        CHECK(restored->internalName == descriptor.internalName);
        CHECK(restored->author == descriptor.author);
        CHECK(restored->description == descriptor.description);
        CHECK(restored->version == descriptor.version);
        CHECK(restored->target == descriptor.target);
        CHECK(restored->internalNameLocked == descriptor.internalNameLocked);
    }
}

TEST_CASE("Project save and open persist descriptor and workspace identity", "[project][descriptor][persistence]")
{
    const fs::path root = testPath("project_descriptor_save_open");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(validDescriptor(TargetProfileId::FissionSonora), root);
    REQUIRE_FALSE(fs::exists(root));

    std::string error;
    REQUIRE(project.save(&error));
    CHECK(error.empty());
    CHECK(fs::is_directory(root));
    CHECK(fs::is_regular_file(root / "project.muck"));
    CHECK_FALSE(fs::exists(root / ".muck"));

    REQUIRE(project.setDisplayName("Renamed Display Only", &error));
    REQUIRE(project.save(&error));

    auto opened = Project::open(root, &error);
    REQUIRE(opened.has_value());
    CHECK(error.empty());
    CHECK(opened->workspace().rootPath() == fs::absolute(root).lexically_normal());
    CHECK(opened->descriptor().displayName == "Renamed Display Only");
    CHECK(opened->descriptor().internalName == "A_Mod_01");
    CHECK(opened->descriptor().target == TargetProfileId::FissionSonora);
    CHECK(opened->descriptor().internalNameLocked);
    CHECK(opened->isFissionMod());

    CHECK_FALSE(opened->setInternalName("ChangedAfterReload", &error));
    CHECK(opened->descriptor().internalName == "A_Mod_01");

    fs::remove_all(root, ec);
}

TEST_CASE("Project descriptor loading rejects malformed JSON and incorrect document shape", "[project][descriptor][validation]")
{
    std::string error;
    CHECK_FALSE(ProjectDescriptorStore::deserialize("{not json", &error).has_value());
    CHECK_FALSE(error.empty());

    CHECK_FALSE(ProjectDescriptorStore::deserialize("[]", &error).has_value());
    CHECK(error.find("object") != std::string::npos);

    CHECK_FALSE(ProjectDescriptorStore::deserialize("{}", &error).has_value());
    CHECK(error.find("format") != std::string::npos);

    CHECK_FALSE(ProjectDescriptorStore::deserialize(
        R"({"format":"some-other-file"})", &error).has_value());
    CHECK(error.find("not a MUCK project") != std::string::npos);
}

TEST_CASE("Project descriptor loading rejects unsupported schemas, targets and field types", "[project][descriptor][validation]")
{
    std::string error;
    auto json = ProjectDescriptorStore::serialize(validDescriptor());
    REQUIRE(json.has_value());

    const std::string futureSchema = R"({
        "format":"muck-project",
        "schemaVersion":99,
        "projectId":"123e4567-e89b-42d3-a456-426614174000",
        "displayName":"Test",
        "internalName":"Test",
        "author":"",
        "description":"",
        "version":"1.0.0",
        "target":"fission-fallout2",
        "internalNameLocked":false
    })";
    CHECK_FALSE(ProjectDescriptorStore::deserialize(futureSchema, &error).has_value());
    CHECK(error.find("schema version") != std::string::npos);

    std::string unsupportedTarget = *json;
    const std::string targetToken = "fission-fallout2";
    const auto targetPosition = unsupportedTarget.find(targetToken);
    REQUIRE(targetPosition != std::string::npos);
    unsupportedTarget.replace(targetPosition, targetToken.size(), "unknown-target");
    CHECK_FALSE(ProjectDescriptorStore::deserialize(unsupportedTarget, &error).has_value());
    CHECK(error.find("Unsupported project target") != std::string::npos);

    std::string wrongBoolean = *json;
    const std::string boolToken = "\"internalNameLocked\": true";
    const auto boolPosition = wrongBoolean.find(boolToken);
    REQUIRE(boolPosition != std::string::npos);
    wrongBoolean.replace(boolPosition, boolToken.size(), "\"internalNameLocked\": \"true\"");
    CHECK_FALSE(ProjectDescriptorStore::deserialize(wrongBoolean, &error).has_value());
    CHECK(error.find("must be a boolean") != std::string::npos);

    std::string wrongName = *json;
    const std::string nameToken = "A_Mod_01";
    const auto namePosition = wrongName.find(nameToken);
    REQUIRE(namePosition != std::string::npos);
    wrongName.replace(namePosition, nameToken.size(), "Bad-Name");
    CHECK_FALSE(ProjectDescriptorStore::deserialize(wrongName, &error).has_value());
    CHECK(error.find("Internal name") != std::string::npos);
}

TEST_CASE("Failed project saves do not overwrite an existing valid descriptor", "[project][descriptor][persistence]")
{
    const fs::path root = testPath("project_descriptor_preserve_existing");
    std::error_code ec;
    fs::remove_all(root, ec);

    ProjectDescriptor original = validDescriptor();
    REQUIRE(ProjectDescriptorStore::save(original, root / "project.muck"));
    std::ifstream beforeStream(root / "project.muck", std::ios::binary);
    const std::string before((std::istreambuf_iterator<char>(beforeStream)), std::istreambuf_iterator<char>());

    ProjectDescriptor invalid = original;
    invalid.internalName = "Invalid-Name";
    std::string error;
    CHECK_FALSE(ProjectDescriptorStore::save(invalid, root / "project.muck", &error));
    CHECK_FALSE(error.empty());

    std::ifstream afterStream(root / "project.muck", std::ios::binary);
    const std::string after((std::istreambuf_iterator<char>(afterStream)), std::istreambuf_iterator<char>());
    CHECK(after == before);

    fs::remove_all(root, ec);
}

TEST_CASE("Project open reports missing and oversized descriptors", "[project][descriptor][persistence]")
{
    const fs::path root = testPath("project_descriptor_load_errors");
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);

    std::string error;
    CHECK_FALSE(Project::open(root, &error).has_value());
    CHECK_FALSE(error.empty());

    {
        std::ofstream stream(root / "project.muck", std::ios::binary | std::ios::trunc);
        REQUIRE(stream.is_open());
        std::string oversized(static_cast<std::size_t>(ProjectDescriptorStore::kMaximumDescriptorSize + 1), ' ');
        stream.write(oversized.data(), static_cast<std::streamsize>(oversized.size()));
        REQUIRE(stream.good());
    }

    CHECK_FALSE(Project::open(root, &error).has_value());
    CHECK(error.find("1 MiB") != std::string::npos);

    fs::remove_all(root, ec);
}

TEST_CASE("Project workspace creation builds target resource folders and editor metadata", "[project][workspace][creation]")
{
    for (const TargetProfile& target : targetProfiles()) {
        const fs::path root = testPath(("workspace_create_" + std::string(target.key)).c_str());
        std::error_code ec;
        fs::remove_all(root, ec);

        Project project = Project::create(validDescriptor(target.id), root);
        std::string error;
        REQUIRE(project.createWorkspace(&error));
        CHECK(error.empty());
        CHECK(fs::is_directory(root));
        CHECK(fs::is_regular_file(root / "project.muck"));
        CHECK(fs::is_directory(root / ".muck"));

        for (const std::string_view directory : target.workspaceDirectories) {
            CHECK(fs::is_directory(root / fs::path(directory)));
            CHECK(project.workspace().archiveRelativePath(std::string(directory) + "/placeholder").has_value());
        }
        CHECK_FALSE(project.workspace().archiveRelativePath("project.muck").has_value());
        CHECK_FALSE(project.workspace().archiveRelativePath(".muck/session.json").has_value());

        const auto reopened = Project::open(root, &error);
        REQUIRE(reopened.has_value());
        CHECK(reopened->descriptor().target == target.id);
        fs::remove_all(root, ec);
    }
}

TEST_CASE("Project workspace creation refuses existing destinations without changing them", "[project][workspace][creation]")
{
    const fs::path emptyRoot = testPath("workspace_create_existing_empty");
    const fs::path populatedRoot = testPath("workspace_create_existing_populated");
    std::error_code ec;
    fs::remove_all(emptyRoot, ec);
    fs::remove_all(populatedRoot, ec);
    fs::create_directories(emptyRoot, ec);
    fs::create_directories(populatedRoot, ec);
    REQUIRE_FALSE(ec);
    {
        std::ofstream sentinel(populatedRoot / "keep.txt");
        REQUIRE(sentinel.is_open());
        sentinel << "preserve";
    }

    std::string error;
    Project emptyProject = Project::create(validDescriptor(), emptyRoot);
    CHECK_FALSE(emptyProject.createWorkspace(&error));
    CHECK_FALSE(error.empty());
    CHECK(fs::is_directory(emptyRoot));
    CHECK_FALSE(fs::exists(emptyRoot / "project.muck"));

    Project populatedProject = Project::create(validDescriptor(), populatedRoot);
    CHECK_FALSE(populatedProject.createWorkspace(&error));
    CHECK(fs::is_regular_file(populatedRoot / "keep.txt"));

    fs::remove_all(emptyRoot, ec);
    fs::remove_all(populatedRoot, ec);
}
