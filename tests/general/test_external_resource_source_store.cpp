#include <catch2/catch_test_macros.hpp>

#include "project/ExternalResourceSourceStore.h"

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;
using namespace geck;
using namespace geck::project;

#ifndef GECK_TEST_TMP_DIR
#error "GECK_TEST_TMP_DIR must be defined for this test target (see tests/CMakeLists.txt)"
#endif

namespace {

ProjectDescriptor makeDescriptor()
{
    ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "External Source Store Test";
    descriptor.internalName = "external_source_store_test";
    descriptor.version = "1.0.0";
    descriptor.target = TargetProfileId::FissionFallout2;
    return descriptor;
}

fs::path testRoot(const char* name)
{
    return fs::path(GECK_TEST_TMP_DIR) / name;
}

} // namespace

TEST_CASE("External reference sources persist with the project and restore stable identities", "[project][external-source][store]")
{
    const fs::path root = testRoot("external_source_store_roundtrip");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));
    REQUIRE(error.empty());

    const fs::path sonora = fs::absolute(root.parent_path() / "external sources" / "Sonora").lexically_normal();
    const fs::path restoration = fs::absolute(root.parent_path() / "external sources" / "Restoration Project").lexically_normal();
    const std::vector<ExternalResourceSourceDefinition> definitions{
        { "source-sonora", "Sonora", sonora },
        { "source-restoration", "Restoration Project", restoration }
    };

    REQUIRE(ExternalResourceSourceStore::save(project, definitions, &error));
    CHECK(error.empty());
    CHECK(fs::exists(ExternalResourceSourceStore::metadataPath(project)));

    const auto loaded = ExternalResourceSourceStore::load(project, &error);
    REQUIRE(loaded.has_value());
    CHECK(error.empty());
    REQUIRE(loaded->size() == definitions.size());
    CHECK((*loaded)[0].id == "source-sonora");
    CHECK((*loaded)[0].name == "Sonora");
    CHECK((*loaded)[0].path == sonora);
    CHECK((*loaded)[1].id == "source-restoration");
    CHECK((*loaded)[1].name == "Restoration Project");
    CHECK((*loaded)[1].path == restoration);

    fs::remove_all(root, ec);
}

TEST_CASE("Missing external reference metadata is an empty source list", "[project][external-source][store]")
{
    const fs::path root = testRoot("external_source_store_missing");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const auto loaded = ExternalResourceSourceStore::load(project, &error);
    REQUIRE(loaded.has_value());
    CHECK(loaded->empty());
    CHECK(error.empty());

    fs::remove_all(root, ec);
}

TEST_CASE("External reference metadata rejects duplicate identities and unsafe display names", "[project][external-source][store]")
{
    const fs::path root = testRoot("external_source_store_invalid");
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = Project::create(makeDescriptor(), root);
    std::string error;
    REQUIRE(project.createWorkspace(&error));

    const fs::path sourcePath = fs::absolute(root.parent_path() / "source").lexically_normal();
    const std::vector<ExternalResourceSourceDefinition> duplicateIds{
        { "same-id", "Sonora", sourcePath / "one" },
        { "same-id", "Another", sourcePath / "two" }
    };
    CHECK_FALSE(ExternalResourceSourceStore::save(project, duplicateIds, &error));
    CHECK_FALSE(error.empty());

    const std::vector<ExternalResourceSourceDefinition> unsafeName{
        { "source-one", "../Sonora", sourcePath / "one" }
    };
    CHECK_FALSE(ExternalResourceSourceStore::save(project, unsafeName, &error));
    CHECK_FALSE(error.empty());

    fs::remove_all(root, ec);
}
