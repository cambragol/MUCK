#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "fission/FissionEndingRegistry.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionEndingRegistry;
using geck::resource::DataFileSystem;
using geck::resource::GameResources;

namespace {

void writeFile(const fs::path& path, const std::string& contents)
{
    fs::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary);
    REQUIRE(stream.is_open());
    stream << contents;
    REQUIRE(stream.good());
}

fs::path testRoot(const char* name)
{
    return fs::path(GECK_TEST_TMP_DIR) / name;
}

} // namespace

TEST_CASE("FISSION ending registry loads both vanilla tables and preserves FISSION defaults", "[fission][ending][registry][vanilla]")
{
    const fs::path root = testRoot("fission_ending_vanilla");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/endgame.txt",
        "# gvar, value, art_num, narrator [, direction]\n"
        "300, 1, 440, nar_ar1\n"
        "200 2 327 nar_10, -1\n");
    writeFile(root / "data/enddeath.txt",
        "# gvar, value, known, unknown, min level, percentage, narrator\n"
        "500, 1, 2, 3, 4, 50, nar_5\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionEndingRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.endgameVanillaFileFound);
    CHECK(report.enddeathVanillaFileFound);
    CHECK(report.endgameVanillaEntriesLoaded == 2);
    CHECK(report.enddeathVanillaEntriesLoaded == 1);
    CHECK(report.endgameModFilesScanned == 0);
    CHECK(report.enddeathModFilesScanned == 0);
    REQUIRE(registry.endgameEntries().size() == 2);
    CHECK(registry.endgameEntries()[0].gvar == 300);
    CHECK(registry.endgameEntries()[0].artNum == 440);
    CHECK(registry.endgameEntries()[0].voiceOverBaseName == "nar_ar1");
    CHECK(registry.endgameEntries()[0].direction == 0);
    CHECK(registry.endgameEntries()[0].vanilla);
    CHECK(registry.endgameEntries()[1].gvar == 200);
    CHECK(registry.endgameEntries()[1].direction == -1);
    REQUIRE(registry.enddeathEntries().size() == 1);
    CHECK(registry.enddeathEntries()[0].gvar == 500);
    CHECK(registry.enddeathEntries()[0].worldAreaKnown == 2);
    CHECK(registry.enddeathEntries()[0].worldAreaNotKnown == 3);
    CHECK(registry.enddeathEntries()[0].minLevel == 4);
    CHECK(registry.enddeathEntries()[0].percentage == 50);
    CHECK(registry.enddeathEntries()[0].voiceOverBaseName == "nar_5");
    CHECK_FALSE(registry.enddeathEntries()[0].enabled);
    CHECK_FALSE(report.usesFallout1DefaultSlideshow);
    CHECK_FALSE(report.usesFallout1DefaultDeathNarrators);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION ending registry processes files alphabetically within a mount", "[fission][ending][registry][mod]")
{
    const fs::path root = testRoot("fission_ending_mod");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/endgame.txt", "1, 1, 10, base\n");
    writeFile(root / "data/endgame_Zeta.txt", "1, 2, 20, zeta\n");
    writeFile(root / "data/endgame_alpha.txt", "1, 3, 30, alpha\n");
    writeFile(root / "data/enddeath.txt", "10, 1, 2, 3, 4, 50, base_death\n");
    writeFile(root / "data/enddeath_Zeta.txt", "10, 2, 3, 4, 5, 60, zeta_death\n");
    writeFile(root / "data/enddeath_alpha.txt", "10, 3, 4, 5, 6, 70, alpha_death\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionEndingRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.endgameModFilesScanned == 2);
    CHECK(report.enddeathModFilesScanned == 2);
    CHECK(report.endgameModEntriesLoaded == 2);
    CHECK(report.enddeathModEntriesLoaded == 2);
    REQUIRE(registry.endgameEntries().size() == 3);
    CHECK(registry.endgameEntries()[0].vanilla);
    CHECK(registry.endgameEntries()[1].modName == "alpha");
    CHECK(registry.endgameEntries()[2].modName == "Zeta");
    CHECK(registry.endgameEntries()[0].gvar == registry.endgameEntries()[1].gvar);
    CHECK(registry.endgameEntries()[1].gvar == registry.endgameEntries()[2].gvar);
    REQUIRE(registry.enddeathEntries().size() == 3);
    CHECK(registry.enddeathEntries()[0].vanilla);
    CHECK(registry.enddeathEntries()[1].modName == "alpha");
    CHECK(registry.enddeathEntries()[2].modName == "Zeta");
    CHECK(registry.enddeathEntries()[0].gvar == registry.enddeathEntries()[1].gvar);
    CHECK(registry.enddeathEntries()[1].gvar == registry.enddeathEntries()[2].gvar);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION ending registry replaces matching vanilla and mod keys in mount order", "[fission][ending][registry][load-order]")
{
    const fs::path root = testRoot("fission_ending_mount_order");
    const fs::path base = root / "base";
    const fs::path lower = root / "lower";
    const fs::path higher = root / "higher";
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(base / "data/endgame.txt", "1, 1, 10, base_slide\n");
    writeFile(lower / "data/endgame_Zeta.txt",
        "1, 1, 20, zeta_slide\n"
        "1, 2, 21, zeta_distinct\n");
    writeFile(higher / "data/endgame_alpha.txt", "1, 1, 30, alpha_slide\n");

    writeFile(base / "data/enddeath.txt", "10, 1, 2, 3, 4, 50, base_death\n");
    writeFile(lower / "data/enddeath_Zeta.txt", "10, 1, 2, 3, 4, 60, zeta_death\n");
    writeFile(higher / "data/enddeath_alpha.txt",
        "10, 1, 2, 3, 4, 70, alpha_death\n"
        "10, 1, 2, 3, 5, 80, alpha_distinct\n");

    DataFileSystem files;
    files.addDataPath(base);
    files.addDataPath(lower);
    files.addDataPath(higher);
    FissionEndingRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.endgameModFilesScanned == 2);
    CHECK(report.enddeathModFilesScanned == 2);
    // Count valid rows processed, including definitions that replace an
    // existing vanilla or lower-priority entry. Each table has three mod rows.
    CHECK(report.endgameModEntriesLoaded == 3);
    CHECK(report.enddeathModEntriesLoaded == 3);
    REQUIRE(registry.endgameEntries().size() == 2);
    const auto endgameOverride = std::find_if(
        registry.endgameEntries().begin(), registry.endgameEntries().end(), [](const auto& entry) {
            return entry.gvar == 1 && entry.value == 1;
        });
    REQUIRE(endgameOverride != registry.endgameEntries().end());
    CHECK(endgameOverride->artNum == 30);
    CHECK(endgameOverride->voiceOverBaseName == "alpha_slide");
    CHECK(endgameOverride->vanilla);
    CHECK(endgameOverride->modName == "alpha");

    const auto endgameDistinct = std::find_if(
        registry.endgameEntries().begin(), registry.endgameEntries().end(), [](const auto& entry) {
            return entry.gvar == 1 && entry.value == 2;
        });
    REQUIRE(endgameDistinct != registry.endgameEntries().end());
    CHECK(endgameDistinct->artNum == 21);
    CHECK(endgameDistinct->modName == "Zeta");

    REQUIRE(registry.enddeathEntries().size() == 2);
    const auto enddeathOverride = std::find_if(
        registry.enddeathEntries().begin(), registry.enddeathEntries().end(), [](const auto& entry) {
            return entry.gvar == 10 && entry.value == 1 && entry.minLevel == 4;
        });
    REQUIRE(enddeathOverride != registry.enddeathEntries().end());
    CHECK(enddeathOverride->percentage == 70);
    CHECK(enddeathOverride->voiceOverBaseName == "alpha_death");
    CHECK(enddeathOverride->vanilla);
    CHECK(enddeathOverride->modName == "alpha");

    const auto enddeathDistinct = std::find_if(
        registry.enddeathEntries().begin(), registry.enddeathEntries().end(), [](const auto& entry) {
            return entry.gvar == 10 && entry.value == 1 && entry.minLevel == 5;
        });
    REQUIRE(enddeathDistinct != registry.enddeathEntries().end());
    CHECK(enddeathDistinct->percentage == 80);
    CHECK(enddeathDistinct->modName == "alpha");

    DataFileSystem reversedFiles;
    reversedFiles.addDataPath(base);
    reversedFiles.addDataPath(higher);
    reversedFiles.addDataPath(lower);
    FissionEndingRegistry reversedRegistry;
    const auto reversedReport = reversedRegistry.rebuild(reversedFiles);
    CHECK(reversedReport.endgameModEntriesLoaded == 3);
    CHECK(reversedReport.enddeathModEntriesLoaded == 3);

    const auto reversedEndgameOverride = std::find_if(
        reversedRegistry.endgameEntries().begin(), reversedRegistry.endgameEntries().end(), [](const auto& entry) {
            return entry.gvar == 1 && entry.value == 1;
        });
    REQUIRE(reversedEndgameOverride != reversedRegistry.endgameEntries().end());
    CHECK(reversedEndgameOverride->artNum == 20);
    CHECK(reversedEndgameOverride->modName == "Zeta");

    const auto reversedEnddeathOverride = std::find_if(
        reversedRegistry.enddeathEntries().begin(), reversedRegistry.enddeathEntries().end(), [](const auto& entry) {
            return entry.gvar == 10 && entry.value == 1 && entry.minLevel == 4;
        });
    REQUIRE(reversedEnddeathOverride != reversedRegistry.enddeathEntries().end());
    CHECK(reversedEnddeathOverride->percentage == 60);
    CHECK(reversedEnddeathOverride->modName == "Zeta");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION ending registry preserves permissive atoi parsing and fixed narrator capacities", "[fission][ending][registry][parsing]")
{
    const fs::path root = testRoot("fission_ending_parsing");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/endgame.txt",
        "  # indented comment\n"
        "bad, 2suffix, 3, narrator_name_too_long, -1\n"
        "1, 2, 3\n");
    writeFile(root / "data/enddeath.txt",
        "nonnumeric, 2tail, 3, 4, 5, 6, narrator_name_too_long_here\n"
        "1, 2, 3\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionEndingRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.endgameVanillaEntriesLoaded == 1);
    CHECK(report.endgameMalformedRowsSkipped == 1);
    CHECK(report.enddeathVanillaEntriesLoaded == 1);
    CHECK(report.enddeathMalformedRowsSkipped == 1);
    REQUIRE(registry.endgameEntries().size() == 1);
    CHECK(registry.endgameEntries()[0].gvar == 0);
    CHECK(registry.endgameEntries()[0].value == 2);
    CHECK(registry.endgameEntries()[0].voiceOverBaseName == "narrator_na");
    CHECK(registry.endgameEntries()[0].direction == -1);
    REQUIRE(registry.enddeathEntries().size() == 1);
    CHECK(registry.enddeathEntries()[0].gvar == 0);
    CHECK(registry.enddeathEntries()[0].value == 2);
    CHECK(registry.enddeathEntries()[0].voiceOverBaseName == "narrator_name_t");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION ending registry keeps Fallout 1 hardcoded fallbacks when data tables are empty", "[fission][ending][registry][fallout1]")
{
    const fs::path root = testRoot("fission_ending_fallout1_defaults");
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);

    DataFileSystem files;
    files.addDataPath(root);
    FissionEndingRegistry registry;
    const auto report = registry.rebuild(files, true);

    CHECK_FALSE(report.endgameVanillaFileFound);
    CHECK_FALSE(report.enddeathVanillaFileFound);
    CHECK(report.usesFallout1DefaultSlideshow);
    CHECK(report.usesFallout1DefaultDeathNarrators);
    CHECK(registry.usesFallout1DefaultSlideshow());
    CHECK(registry.usesFallout1DefaultDeathNarrators());
    CHECK(registry.endgameEntries().empty());
    CHECK(registry.enddeathEntries().empty());

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION mod ending files independently replace the Fallout 1 default paths", "[fission][ending][registry][fallout1-override]")
{
    const fs::path root = testRoot("fission_ending_fallout1_override");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/endgame_f1.txt", "42, 1, 311, nar_11\n");
    writeFile(root / "data/enddeath_custom.txt", "43, 1, 2, 3, 4, 20, nar_4\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionEndingRegistry registry;
    const auto report = registry.rebuild(files, true);

    CHECK_FALSE(report.usesFallout1DefaultSlideshow);
    CHECK_FALSE(report.usesFallout1DefaultDeathNarrators);
    REQUIRE(registry.endgameEntries().size() == 1);
    CHECK(registry.endgameEntries()[0].modName == "f1");
    REQUIRE(registry.enddeathEntries().size() == 1);
    CHECK(registry.enddeathEntries()[0].modName == "custom");

    fs::remove_all(root, ec);
}


TEST_CASE("FISSION Fallout 1 slideshow and death overrides are independent", "[fission][ending][registry][fallout1-override]")
{
    const fs::path root = testRoot("fission_ending_fallout1_independent");
    std::error_code ec;
    fs::remove_all(root, ec);

    const fs::path slideshowRoot = root / "slideshow";
    writeFile(slideshowRoot / "data/endgame_f1.txt", "42, 1, 311, nar_11\n");
    DataFileSystem slideshowFiles;
    slideshowFiles.addDataPath(slideshowRoot);
    FissionEndingRegistry slideshowRegistry;
    const auto slideshowReport = slideshowRegistry.rebuild(slideshowFiles, true);
    CHECK_FALSE(slideshowReport.usesFallout1DefaultSlideshow);
    CHECK(slideshowReport.usesFallout1DefaultDeathNarrators);

    const fs::path deathRoot = root / "death";
    writeFile(deathRoot / "data/enddeath_f1.txt", "43, 1, 2, 3, 4, 20, nar_4\n");
    DataFileSystem deathFiles;
    deathFiles.addDataPath(deathRoot);
    FissionEndingRegistry deathRegistry;
    const auto deathReport = deathRegistry.rebuild(deathFiles, true);
    CHECK(deathReport.usesFallout1DefaultSlideshow);
    CHECK_FALSE(deathReport.usesFallout1DefaultDeathNarrators);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION ending registry also reads data tables at the mounted data root", "[fission][ending][registry][root-path]")
{
    const fs::path root = testRoot("fission_ending_root_path");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "endgame.txt", "1, 1, 10, root_slide\n");
    writeFile(root / "endgame_mod.txt", "2, 1, 11, mod_slide\n");
    writeFile(root / "enddeath.txt", "3, 1, 2, 3, 4, 5, root_death\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionEndingRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.endgameDataDirectory.empty());
    CHECK(report.enddeathDataDirectory.empty());
    CHECK(report.endgameVanillaFileFound);
    CHECK(report.enddeathVanillaFileFound);
    CHECK(report.endgameModEntriesLoaded == 1);
    REQUIRE(registry.endgameEntries().size() == 2);
    CHECK(registry.endgameEntries()[0].sourcePath == fs::path("endgame.txt"));
    CHECK(registry.endgameEntries()[1].sourcePath == fs::path("endgame_mod.txt"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION ending registry loads mod tables without their vanilla base files", "[fission][ending][registry][missing-base]")
{
    const fs::path root = testRoot("fission_ending_missing_base");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/endgame_mod.txt", "7, 1, 100, mod_slide\n");
    writeFile(root / "data/enddeath_mod.txt", "8, 1, 2, 3, 4, 5, mod_death\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionEndingRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK_FALSE(report.endgameVanillaFileFound);
    CHECK_FALSE(report.enddeathVanillaFileFound);
    CHECK(report.endgameModEntriesLoaded == 1);
    CHECK(report.enddeathModEntriesLoaded == 1);
    REQUIRE(registry.endgameEntries().size() == 1);
    REQUIRE(registry.enddeathEntries().size() == 1);
    CHECK(registry.endgameEntries()[0].gvar == 7);
    CHECK(registry.enddeathEntries()[0].gvar == 8);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION ending registry is available through GameResources and rebuilds after cache clearing", "[fission][ending][registry][resolution]")
{
    const fs::path root = testRoot("fission_ending_game_resources");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/endgame.txt", "100, 1, 440, nar_1\n");
    writeFile(root / "data/enddeath.txt", "200, 1, 2, 3, 4, 50, nar_2\n");
    GameResources resources;
    resources.files().addDataPath(root);

    auto endgame = resources.fissionEndgameEntries();
    auto enddeath = resources.fissionEnddeathEntries();
    REQUIRE(endgame.size() == 1);
    REQUIRE(enddeath.size() == 1);
    CHECK(endgame[0].gvar == 100);
    CHECK(enddeath[0].gvar == 200);

    writeFile(root / "data/endgame_tools.txt", "300, 1, 441, nar_3\n");
    resources.files().refresh();
    resources.clearCaches();

    endgame = resources.fissionEndgameEntries();
    REQUIRE(endgame.size() == 2);
    CHECK(endgame[1].gvar == 300);

    CHECK(resources.fissionUsesFallout1DefaultSlideshow(geck::fission::FissionGameVersion::Fallout1) == false);

    fs::remove_all(root, ec);
}
