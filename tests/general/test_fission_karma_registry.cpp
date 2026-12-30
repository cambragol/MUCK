#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "fission/FissionKarmaRegistry.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionKarmaRegistry;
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

TEST_CASE("FISSION karma registry loads vanilla rows and sorts the full table by GVAR", "[fission][karma][registry][vanilla]")
{
    const fs::path root = testRoot("fission_karma_vanilla");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/karmavar.txt",
        "# GVAR, art_num, name message, description message\n"
        "300, 3, 30, 31\n"
        "100 1 10 11\n"
        "200\t2\t20\t21\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionKarmaRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaFileFound);
    CHECK(report.vanillaEntriesLoaded == 3);
    CHECK(report.modFilesScanned == 0);
    CHECK(report.entriesLoaded == 3);
    REQUIRE(registry.entries().size() == 3);
    CHECK(registry.entries()[0].gvar == 100);
    CHECK(registry.entries()[0].artNum == 1);
    CHECK(registry.entries()[0].nameMessageId == 10);
    CHECK(registry.entries()[0].descriptionMessageId == 11);
    CHECK(registry.entries()[1].gvar == 200);
    CHECK(registry.entries()[2].gvar == 300);
    CHECK(registry.entries()[0].vanilla);
    CHECK(registry.entries()[0].sourcePath == fs::path("data/karmavar.txt"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION karma registry orders files inside a mount and replaces duplicate GVAR rows", "[fission][karma][registry][mod]")
{
    const fs::path root = testRoot("fission_karma_mod");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/karmavar.txt", "300, 3, 30, 31\n");
    // FISSION sorts the files case-insensitively within one mount: alpha is
    // processed first and Zeta later, so Zeta replaces the same GVAR row.
    writeFile(root / "data/karmavar_Zeta.txt", "100, 1, 10, 11\n");
    writeFile(root / "data/karmavar_alpha.txt", "100, 2, 20, 21\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionKarmaRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaEntriesLoaded == 1);
    CHECK(report.modFilesScanned == 2);
    CHECK(report.modEntriesLoaded == 2);
    CHECK(report.entriesLoaded == 2);
    REQUIRE(registry.entries().size() == 2);
    CHECK(registry.entries()[0].gvar == 100);
    CHECK(registry.entries()[0].modName == "Zeta");
    CHECK(registry.entries()[0].artNum == 1);
    CHECK(registry.entries()[0].nameMessageId == 10);
    CHECK(registry.entries()[1].gvar == 300);
    CHECK(registry.entries()[1].vanilla);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION karma registry continues with mod files when karmavar.txt is missing", "[fission][karma][registry][missing-base]")
{
    const fs::path root = testRoot("fission_karma_missing_base");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/karmavar_tools.txt", "4096, 7, 70, 71\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionKarmaRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK_FALSE(report.vanillaFileFound);
    CHECK(report.modFilesScanned == 1);
    CHECK(report.modEntriesLoaded == 1);
    CHECK(report.entriesLoaded == 1);
    REQUIRE(registry.entries().size() == 1);
    CHECK(registry.entries()[0].gvar == 4096);
    CHECK(registry.entries()[0].modName == "tools");
    CHECK_FALSE(registry.entries()[0].vanilla);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION karma registry retains atoi parsing and skips incomplete rows", "[fission][karma][registry][parsing]")
{
    const fs::path root = testRoot("fission_karma_parsing");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/karmavar.txt",
        "   # indented comment\n"
        "\n"
        "1, 2, 3\n"
        "not-a-number, 2suffix, name, description, ignored\n"
        "-5, 6, 7, 8\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionKarmaRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaEntriesLoaded == 2);
    CHECK(report.malformedRowsSkipped == 1);
    REQUIRE(registry.entries().size() == 2);
    CHECK(registry.entries()[0].gvar == -5);
    CHECK(registry.entries()[1].gvar == 0);
    CHECK(registry.entries()[1].artNum == 2);
    CHECK(registry.entries()[1].nameMessageId == 0);
    CHECK(registry.entries()[1].descriptionMessageId == 0);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION karma registry replaces duplicate GVAR rows including vanilla definitions", "[fission][karma][registry][duplicates]")
{
    const fs::path root = testRoot("fission_karma_duplicates");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/karmavar.txt", "50, 1, 10, 11\n50, 2, 20, 21\n");
    writeFile(root / "data/karmavar_mod.txt", "50, 3, 30, 31\n");

    DataFileSystem files;
    files.addDataPath(root);
    FissionKarmaRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaEntriesLoaded == 2);
    CHECK(report.modEntriesLoaded == 1);
    CHECK(report.entriesLoaded == 1);
    REQUIRE(registry.entries().size() == 1);
    CHECK(registry.entries()[0].gvar == 50);
    CHECK(registry.entries()[0].artNum == 3);
    CHECK(registry.entries()[0].nameMessageId == 30);
    CHECK(registry.entries()[0].descriptionMessageId == 31);
    CHECK(registry.entries()[0].vanilla);
    CHECK(registry.entries()[0].modName == "mod");
    CHECK(registry.entries()[0].sourcePath == fs::path("data/karmavar_mod.txt"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION karma registry follows mounted-source order rather than filename order", "[fission][karma][registry][load-order]")
{
    const fs::path root = testRoot("fission_karma_mount_order");
    const fs::path base = root / "base";
    const fs::path lower = root / "lower";
    const fs::path higher = root / "higher";
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(base / "data/karmavar.txt", "600, 0, 0, 0\n");
    writeFile(lower / "data/karmavar_Zeta.txt", "600, 1, 10, 11\n");
    writeFile(higher / "data/karmavar_alpha.txt", "600, 2, 20, 21\n");

    DataFileSystem files;
    files.addDataPath(base);
    files.addDataPath(lower);
    files.addDataPath(higher);
    FissionKarmaRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.modFilesScanned == 2);
    CHECK(report.modEntriesLoaded == 2);
    CHECK(report.entriesLoaded == 1);
    REQUIRE(registry.entries().size() == 1);
    CHECK(registry.entries()[0].artNum == 2);
    CHECK(registry.entries()[0].modName == "alpha");
    CHECK(registry.entries()[0].vanilla);

    DataFileSystem reversedFiles;
    reversedFiles.addDataPath(base);
    reversedFiles.addDataPath(higher);
    reversedFiles.addDataPath(lower);
    FissionKarmaRegistry reversedRegistry;
    const auto reversedReport = reversedRegistry.rebuild(reversedFiles);
    CHECK(reversedReport.entriesLoaded == 1);
    REQUIRE(reversedRegistry.entries().size() == 1);
    CHECK(reversedRegistry.entries()[0].artNum == 1);
    CHECK(reversedRegistry.entries()[0].modName == "Zeta");

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION karma registry skips file loading for Fallout 1", "[fission][karma][registry][fallout1]")
{
    const fs::path root = testRoot("fission_karma_fallout1");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/karmavar.txt", "100, 1, 10, 11\n");
    DataFileSystem files;
    files.addDataPath(root);

    FissionKarmaRegistry registry;
    const auto report = registry.rebuild(files, false);

    CHECK(report.skippedForFallout1);
    CHECK_FALSE(report.vanillaFileFound);
    CHECK(report.entriesLoaded == 0);
    CHECK(registry.entries().empty());

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION karma registry is available through GameResources and rebuilds after cache clearing", "[fission][karma][registry][resolution]")
{
    const fs::path root = testRoot("fission_karma_game_resources");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "data/karmavar.txt", "100, 1, 10, 11\n");
    GameResources resources;
    resources.files().addDataPath(root);

    auto entries = resources.fissionKarmaEntries();
    REQUIRE(entries.size() == 1);
    CHECK(entries[0].gvar == 100);

    writeFile(root / "data/karmavar_tools.txt", "200, 2, 20, 21\n");
    resources.files().refresh();
    resources.clearCaches();

    entries = resources.fissionKarmaEntries();
    REQUIRE(entries.size() == 2);
    CHECK(entries[0].gvar == 100);
    CHECK(entries[1].gvar == 200);

    fs::remove_all(root, ec);
}
