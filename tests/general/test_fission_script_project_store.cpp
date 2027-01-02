#include <catch2/catch_test_macros.hpp>

#include "project/FissionScriptProjectStore.h"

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
    descriptor.displayName = "Script Store Test";
    descriptor.internalName = "script_store_test";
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

FissionScriptProject makeScriptProject()
{
    FissionScriptProject result;
    result.scripts.push_back({ "townstart", "Initializes the town", 4 });
    result.scripts.push_back({ "guardtalk", "Town guard conversation", 2 });
    return result;
}

fs::path testRoot(const char* name)
{
    return fs::path(GECK_TEST_TMP_DIR) / name;
}

} // namespace

TEST_CASE("FISSION script project store saves and reloads project data and generated list", "[project][fission][script][store]")
{
    const fs::path root = testRoot("fission_script_project_store");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    writeFile(root / "scripts/townstart.ssl", "procedure start begin end\n");
    writeFile(root / "scripts/guardtalk.ssl", "procedure start begin end\n");

    const FissionScriptProject scriptProject = makeScriptProject();
    REQUIRE(FissionScriptProjectStore::save(project, scriptProject, &error));
    CHECK(error.empty());
    CHECK(fs::exists(root / ".muck/fission_script_project.json"));
    CHECK(readFile(root / "scripts/scripts_script_store_test.lst") ==
        "townstart.int # Initializes the town # local_vars=4\n"
        "guardtalk.int # Town guard conversation # local_vars=2\n");
    CHECK(readFile(root / "scripts/townstart.ssl") == "procedure start begin end\n");
    CHECK_FALSE(fs::exists(root / "scripts/townstart.int"));

    const auto loaded = FissionScriptProjectStore::load(project, &error);
    REQUIRE(loaded.has_value());
    CHECK(error.empty());
    REQUIRE(loaded->scripts.size() == 2);
    CHECK(loaded->scripts[0].name == "townstart");
    CHECK(loaded->scripts[0].description == "Initializes the town");
    CHECK(loaded->scripts[0].localVarsCount == 4);
    CHECK(loaded->scripts[1].name == "guardtalk");

    fs::remove_all(root, ec);
}


TEST_CASE("FISSION script project store persists compiled-only dependencies without SSL source", "[project][fission][script][store][binary-only]")
{
    const fs::path root = testRoot("fission_script_project_binary_only");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    writeFile(root / "scripts/importeddep.int", std::string("\x01\x02\0\xFE", 4));

    FissionScriptProject scriptProject;
    FissionScriptDefinition imported;
    imported.name = "importeddep";
    imported.description = "Imported compiled dependency";
    imported.localVarsCount = 6;
    imported.sourceAvailable = false;
    imported.sourceKey = "0123456789abcdef";
    scriptProject.scripts.push_back(imported);

    REQUIRE(FissionScriptProjectStore::save(project, scriptProject, &error));
    CHECK(error.empty());
    CHECK_FALSE(fs::exists(root / "scripts/importeddep.ssl"));
    CHECK(readFile(root / "scripts/scripts_script_store_test.lst")
        == "importeddep.int # Imported compiled dependency # local_vars=6\n");

    const auto loaded = FissionScriptProjectStore::load(project, &error);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->scripts.size() == 1);
    CHECK_FALSE(loaded->scripts.front().sourceAvailable);
    CHECK(loaded->scripts.front().sourceKey == "0123456789abcdef");
    CHECK(loaded->scripts.front().localVarsCount == 6);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION script project store still loads schema one metadata", "[project][fission][script][store][migration]")
{
    const fs::path root = testRoot("fission_script_project_schema_one");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    writeFile(root / ".muck/fission_script_project.json",
        "{\"format\":\"muck-fission-script-project\",\"schemaVersion\":1,"
        "\"scripts\":[{\"name\":\"legacy_script\","
        "\"description\":\"Existing editable script\",\"localVarsCount\":2}]}\n");

    const auto loaded = FissionScriptProjectStore::load(project, &error);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->scripts.size() == 1);
    CHECK(loaded->scripts.front().sourceAvailable);
    CHECK(loaded->scripts.front().sourceKey.empty());

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION script project store refuses unmanaged existing registration lists", "[project][fission][script][store]")
{
    const fs::path root = testRoot("fission_script_project_existing_list");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    writeFile(root / "scripts/scripts_script_store_test.lst", "manual.int # manual # local_vars=0\n");

    const auto loaded = FissionScriptProjectStore::load(project, &error);
    CHECK_FALSE(loaded.has_value());
    CHECK(error.find("no MUCK script metadata") != std::string::npos);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION script project store requires every registered SSL source", "[project][fission][script][store]")
{
    const fs::path root = testRoot("fission_script_project_missing_source");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    CHECK_FALSE(FissionScriptProjectStore::save(project, makeScriptProject(), &error));
    CHECK(error.find("source is missing") != std::string::npos);
    CHECK_FALSE(fs::exists(root / "scripts/scripts_script_store_test.lst"));
    CHECK_FALSE(fs::exists(root / ".muck/fission_script_project.json"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION script project store rejects script sources escaping through a symlink", "[project][fission][script][store][safety]")
{
    const fs::path root = testRoot("fission_script_project_symlink");
    const fs::path outside = testRoot("fission_script_project_symlink_outside");
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::remove_all(outside, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    fs::create_directories(outside);
    fs::remove(root / "scripts", ec);
    fs::create_directory_symlink(outside, root / "scripts", ec);
    if (ec) {
        fs::remove_all(root, ec);
        fs::remove_all(outside, ec);
        SUCCEED("Directory symlinks are not available on this test platform");
        return;
    }
    writeFile(outside / "townstart.ssl", "outside source\n");
    writeFile(outside / "guardtalk.ssl", "outside source\n");

    CHECK_FALSE(FissionScriptProjectStore::save(project, makeScriptProject(), &error));
    CHECK(error.find("not safe inside the project workspace") != std::string::npos);
    CHECK_FALSE(fs::exists(root / ".muck/fission_script_project.json"));

    fs::remove_all(root, ec);
    fs::remove_all(outside, ec);
}
