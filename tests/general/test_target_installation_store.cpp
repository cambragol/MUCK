#include <catch2/catch_test_macros.hpp>

#include "project/Project.h"
#include "project/TargetInstallation.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>
#include <string>

namespace fs = std::filesystem;
using namespace geck::project;

#ifndef GECK_TEST_TMP_DIR
#error "GECK_TEST_TMP_DIR must be defined for this test target (see tests/CMakeLists.txt)"
#endif

namespace {

Project makeProject(const fs::path& root)
{
    ProjectDescriptor descriptor;
    descriptor.displayName = "Sonora Target Test";
    descriptor.internalName = "SonoraTargetTest";
    descriptor.target = TargetProfileId::FissionSonora;
    Project project = Project::create(std::move(descriptor), root);
    std::string error;
    if (!project.createWorkspace(&error)) {
        throw std::runtime_error(error);
    }
    return project;
}

} // namespace

TEST_CASE("Project target installation is stored locally and round-trips", "[project][target-installation]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "target_installation_store_roundtrip";
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = makeProject(root);
    const fs::path gameRoot = fs::absolute(root.parent_path() / "Fallout Sonora").lexically_normal();
    TargetInstallation installation;
    installation.game = TargetGameId::FalloutSonora;
    installation.rootPath = gameRoot;
    installation.identitySource = TargetInstallationIdentitySource::UserConfirmed;

    std::string error;
    REQUIRE(TargetInstallationStore::save(project.workspace(), installation, &error));
    CHECK(error.empty());
    CHECK(TargetInstallationStore::exists(project.workspace()));
    CHECK(fs::exists(root / ".muck" / "target-installation.json"));

    const auto loaded = TargetInstallationStore::load(project.workspace(), &error);
    REQUIRE(loaded.has_value());
    CHECK(loaded->game == TargetGameId::FalloutSonora);
    CHECK(loaded->rootPath == gameRoot);
    CHECK(loaded->identitySource == TargetInstallationIdentitySource::UserConfirmed);
    CHECK(error.empty());
}

TEST_CASE("Project without a target installation reports that it needs relinking", "[project][target-installation]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "target_installation_store_missing";
    std::error_code ec;
    fs::remove_all(root, ec);

    Project project = makeProject(root);
    std::string error;
    CHECK_FALSE(TargetInstallationStore::exists(project.workspace()));
    const auto loaded = TargetInstallationStore::load(project.workspace(), &error);
    CHECK_FALSE(loaded.has_value());
    CHECK(error.find("no target installation configured") != std::string::npos);
}

TEST_CASE("Project target installation rejects a metadata directory symlink", "[project][target-installation][security]")
{
    const fs::path root = fs::path(GECK_TEST_TMP_DIR) / "target_installation_store_symlink";
    const fs::path outside = fs::path(GECK_TEST_TMP_DIR) / "target_installation_store_outside";
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::remove_all(outside, ec);

    Project project = makeProject(root);
    fs::create_directories(outside);
    fs::remove(project.workspace().editorDataPath(), ec);
    REQUIRE_FALSE(ec);
    fs::create_directory_symlink(outside, project.workspace().editorDataPath(), ec);
    if (ec) {
        SKIP("Directory symlinks are unavailable on this test host: " + ec.message());
    }

    TargetInstallation installation;
    installation.game = TargetGameId::FalloutSonora;
    installation.rootPath = fs::absolute(outside);
    installation.identitySource = TargetInstallationIdentitySource::UserConfirmed;

    std::string error;
    CHECK_FALSE(TargetInstallationStore::save(project.workspace(), installation, &error));
    CHECK(error.find("metadata directory") != std::string::npos);
}
