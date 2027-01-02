#include <catch2/catch_test_macros.hpp>

#include "project/ProjectTarget.h"
#include "resource/TargetInstallationValidator.h"
#include "resource/ResourcePaths.h"

#include <array>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

#ifndef GECK_TEST_TMP_DIR
#error "GECK_TEST_TMP_DIR must be defined for this test target (see tests/CMakeLists.txt)"
#endif

TEST_CASE("Target installation validation requires a readable base game layout", "[resource][target-installation]")
{
    using namespace geck;
    const auto* sonora = project::findTargetProfile(project::TargetProfileId::FissionSonora);
    REQUIRE(sonora != nullptr);

    const auto empty = resource::validateTargetInstallation({}, *sonora);
    CHECK_FALSE(empty.valid);
    CHECK(empty.error.find("Choose the base game installation folder") != std::string::npos);

    const std::filesystem::path root = std::filesystem::path(GECK_TEST_TMP_DIR) / "target_installation_validator_missing_critter";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    std::filesystem::create_directories(root);
    std::ofstream(root / "master.dat", std::ios::binary) << "not a valid archive";

    const auto missingCritter = resource::validateTargetInstallation(root, *sonora);
    CHECK_FALSE(missingCritter.valid);
    CHECK(missingCritter.error.find("critter.dat") != std::string::npos);
}


TEST_CASE("Target installation validation accepts extracted master and critter resource layers", "[resource][target-installation]")
{
    using namespace geck;
    const auto* sonora = project::findTargetProfile(project::TargetProfileId::FissionSonora);
    REQUIRE(sonora != nullptr);

    const std::filesystem::path root = std::filesystem::path(GECK_TEST_TMP_DIR)
        / "target_installation_validator_extracted_layers";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    for (const std::string_view layer : { "master", "critter", "data" }) {
        std::filesystem::create_directories(root / layer);
    }

    constexpr std::array<std::string_view, 8> requiredLists{{
        ResourcePaths::Lst::ITEMS,
        ResourcePaths::Lst::CRITTERS,
        ResourcePaths::Lst::SCENERY,
        ResourcePaths::Lst::WALLS,
        ResourcePaths::Lst::TILES,
        ResourcePaths::Lst::MISC,
        ResourcePaths::Lst::INTERFACE,
        ResourcePaths::Lst::INVENTORY,
    }};
    for (const std::string_view list : requiredLists) {
        const std::filesystem::path listPath = root / "master" / std::filesystem::path(list);
        std::filesystem::create_directories(listPath.parent_path());
        std::ofstream(listPath, std::ios::binary);
    }
    // A structurally valid Fallout palette is 0x8300 bytes; all-zero entries are valid.
    const std::string palette(0x8300, '\0');
    std::ofstream paletteFile(root / "master" / ResourcePaths::Pal::COLOR, std::ios::binary);
    paletteFile.write(palette.data(), static_cast<std::streamsize>(palette.size()));
    paletteFile.close(); // Flush the fixture before DataFileSystem snapshots the directory.

    // Selecting the loose data folder must resolve back to the installation root and mount
    // the extracted master and critter layers before the loose data directory.
    const auto report = resource::validateTargetInstallation(root / "data", *sonora);
    INFO("Target installation validation failed: " << report.error);
    REQUIRE(report.valid);
    CHECK(report.rootPath == std::filesystem::canonical(root));
    REQUIRE(report.dataPaths.size() == 3);
    CHECK(report.dataPaths[0] == std::filesystem::canonical(root / "master"));
    CHECK(report.dataPaths[1] == std::filesystem::canonical(root / "critter"));
    CHECK(report.dataPaths[2] == std::filesystem::canonical(root / "data"));
}

TEST_CASE("Target installation validation accepts extracted DAT-named resource layers", "[resource][target-installation]")
{
    using namespace geck;
    const auto* sonora = project::findTargetProfile(project::TargetProfileId::FissionSonora);
    REQUIRE(sonora != nullptr);

    const std::filesystem::path root = std::filesystem::path(GECK_TEST_TMP_DIR)
        / "target_installation_validator_dat_named_layers";
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    for (const std::string_view layer : { "master.dat", "critter.dat", "data" }) {
        std::filesystem::create_directories(root / layer);
    }

    constexpr std::array<std::string_view, 8> requiredLists{{
        ResourcePaths::Lst::ITEMS,
        ResourcePaths::Lst::CRITTERS,
        ResourcePaths::Lst::SCENERY,
        ResourcePaths::Lst::WALLS,
        ResourcePaths::Lst::TILES,
        ResourcePaths::Lst::MISC,
        ResourcePaths::Lst::INTERFACE,
        ResourcePaths::Lst::INVENTORY,
    }};
    for (const std::string_view list : requiredLists) {
        const std::filesystem::path listPath = root / "master.dat" / std::filesystem::path(list);
        std::filesystem::create_directories(listPath.parent_path());
        std::ofstream(listPath, std::ios::binary);
    }
    const std::string palette(0x8300, '\0');
    std::ofstream paletteFile(root / "master.dat" / ResourcePaths::Pal::COLOR, std::ios::binary);
    paletteFile.write(palette.data(), static_cast<std::streamsize>(palette.size()));
    paletteFile.close(); // Flush the fixture before DataFileSystem snapshots the directory.

    // Real SoNoRA installs can expose the DAT names as extracted directories. Selecting
    // either extracted layer must normalize back to the common installation root.
    const auto report = resource::validateTargetInstallation(root / "master.dat", *sonora);
    INFO("Target installation validation failed: " << report.error);
    REQUIRE(report.valid);
    CHECK(report.rootPath == std::filesystem::canonical(root));
    REQUIRE(report.dataPaths.size() == 3);
    CHECK(report.dataPaths[0] == std::filesystem::canonical(root / "master.dat"));
    CHECK(report.dataPaths[1] == std::filesystem::canonical(root / "critter.dat"));
    CHECK(report.dataPaths[2] == std::filesystem::canonical(root / "data"));
}
