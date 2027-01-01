#include <catch2/catch_test_macros.hpp>

#include "project/FissionProtoProjectStore.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace fs = std::filesystem;
using namespace geck;
using namespace geck::project;

#ifndef GECK_TEST_TMP_DIR
#error "GECK_TEST_TMP_DIR must be defined for this test target (see tests/CMakeLists.txt)"
#endif

namespace {

ProjectDescriptor makeDescriptor(TargetProfileId target = TargetProfileId::FissionFallout2)
{
    ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "Prototype Store Test";
    descriptor.internalName = "prototype_store_test";
    descriptor.author = "Test Author";
    descriptor.description = "FISSION prototype store test";
    descriptor.version = "1.0.0";
    descriptor.target = target;
    return descriptor;
}

void writeFile(const fs::path& path, const std::string& contents)
{
    fs::create_directories(path.parent_path());
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    REQUIRE(output.is_open());
    output << contents;
    REQUIRE(output.good());
}

std::string readFile(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary);
    REQUIRE(input.is_open());
    return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
}

FissionProtoProject makeProtoProject()
{
    FissionProtoProject result;
    FissionProtoDefinition item;
    item.type = FissionProtoType::Item;
    item.protoName = "test_item";
    item.displayName = "Test Item";
    item.description = "An item used by the store test.";
    result.prototypes.push_back(item);
    return result;
}

fs::path testRoot(const char* name)
{
    return fs::path(GECK_TEST_TMP_DIR) / name;
}

} // namespace

TEST_CASE("FISSION prototype project store saves and reloads editor data and runtime files", "[project][fission][proto][store]")
{
    const fs::path root = testRoot("fission_proto_project_store");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    REQUIRE(error.empty());

    const fs::path protoPath = root / "proto/items/test_item.pro";
    writeFile(protoPath, "fixture PRO file");

    FissionProtoProject protoProject = makeProtoProject();
    protoProject.prototypes.front().sourceKey = "0123456789abcdef";
    protoProject.prototypes.front().omittedScript = FissionProtoScriptOmission{
        47, "mcrat", true, "SSL source found, but resource references were not remapped." };
    REQUIRE(FissionProtoProjectStore::save(project, protoProject, &error));
    CHECK(error.empty());
    CHECK(fs::exists(root / ".muck/fission_proto_project.json"));
    const std::string metadata = readFile(root / ".muck/fission_proto_project.json");
    CHECK(metadata.find("\"schemaVersion\": 4") != std::string::npos);
    CHECK(metadata.find("\"overrides\"") == std::string::npos);
    CHECK(readFile(root / "proto/items/items_prototype_store_test.lst") == "test_item\n");
    CHECK(readFile(root / "text/english/game/pro_item_prototype_store_test.msg") ==
        "{0}{}{Test Item}\n"
        "{1}{}{An item used by the store test.}\n");
    CHECK(readFile(protoPath) == "fixture PRO file");

    const auto loaded = FissionProtoProjectStore::load(project, &error);
    REQUIRE(loaded.has_value());
    CHECK(error.empty());
    REQUIRE(loaded->prototypes.size() == 1);
    CHECK_FALSE(loaded->needsLegacyMigration);
    CHECK(loaded->prototypes.front().type == FissionProtoType::Item);
    CHECK(loaded->prototypes.front().protoName == "test_item");
    CHECK(loaded->prototypes.front().displayName == "Test Item");
    CHECK(loaded->prototypes.front().description == "An item used by the store test.");
    CHECK(loaded->prototypes.front().sourceKey == "0123456789abcdef");
    REQUIRE(loaded->prototypes.front().omittedScript.has_value());
    CHECK(loaded->prototypes.front().omittedScript->sourceIndex == 47);
    CHECK(loaded->prototypes.front().omittedScript->sourceName == "mcrat");
    CHECK(loaded->prototypes.front().omittedScript->sourceAvailable);
    CHECK(loaded->prototypes.front().omittedScript->reason
        == "SSL source found, but resource references were not remapped.");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION prototype project store remains compatible with schema version 1", "[project][fission][proto][store]")
{
    const fs::path root = testRoot("fission_proto_project_store_schema_v1");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    writeFile(root / ".muck/fission_proto_project.json",
        R"({"format":"muck-fission-proto-project","schemaVersion":1,"prototypes":[{"type":0,"protoName":"legacy_item","displayName":"Legacy Item","description":"","overrides":{"fid":null,"inventoryFid":null,"aiPacket":null,"script":null,"maleFid":null,"femaleFid":null}}]})");

    const auto loaded = FissionProtoProjectStore::load(project, &error);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->prototypes.size() == 1);
    CHECK(loaded->prototypes.front().protoName == "legacy_item");
    CHECK(loaded->prototypes.front().sourceKey.empty());
    CHECK(loaded->needsLegacyMigration);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION prototype project store remains compatible with schema version 2", "[project][fission][proto][store]")
{
    const fs::path root = testRoot("fission_proto_project_store_schema_v2");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    writeFile(root / ".muck/fission_proto_project.json",
        R"({"format":"muck-fission-proto-project","schemaVersion":2,"prototypes":[{"type":0,"protoName":"legacy_v2_item","displayName":"Legacy V2 Item","description":"","sourceKey":"0123456789abcdef","overrides":{"fid":null,"inventoryFid":null,"aiPacket":null,"script":null,"maleFid":null,"femaleFid":null}}]})");

    const auto loaded = FissionProtoProjectStore::load(project, &error);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->prototypes.size() == 1);
    CHECK(loaded->prototypes.front().protoName == "legacy_v2_item");
    CHECK(loaded->prototypes.front().sourceKey == "0123456789abcdef");
    CHECK_FALSE(loaded->prototypes.front().omittedScript.has_value());
    CHECK(loaded->needsLegacyMigration);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION prototype project store refuses unmanaged existing registration files", "[project][fission][proto][store]")
{
    const fs::path root = testRoot("fission_proto_project_existing_files");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    writeFile(root / "proto/items/items_prototype_store_test.lst", "hand_authored_item\n");

    const auto loaded = FissionProtoProjectStore::load(project, &error);
    CHECK_FALSE(loaded.has_value());
    CHECK(error.find("no MUCK prototype metadata") != std::string::npos);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION prototype project store rejects prototype output escaping through a symlink", "[project][fission][proto][store][safety]")
{
    const fs::path root = testRoot("fission_proto_project_symlink");
    const fs::path outside = testRoot("fission_proto_project_symlink_outside");
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::remove_all(outside, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    fs::create_directories(outside / "items");
    fs::remove(root / "proto", ec);
    fs::create_directory_symlink(outside, root / "proto", ec);
    if (ec) {
        fs::remove_all(root, ec);
        fs::remove_all(outside, ec);
        SUCCEED("Directory symlinks are not available on this test platform");
        return;
    }

    const FissionProtoProject protoProject = makeProtoProject();
    CHECK_FALSE(FissionProtoProjectStore::save(project, protoProject, &error));
    CHECK(error.find("not safe inside the project workspace") != std::string::npos);
    CHECK_FALSE(fs::exists(outside / "items/test_item.pro"));

    fs::remove_all(root, ec);
    fs::remove_all(outside, ec);
}
