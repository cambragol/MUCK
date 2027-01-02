#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionGvarRegistry.h"
#include "fission/FissionIds.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionGvarRegistry;
using geck::fission::makeGvarIndex;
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

TEST_CASE("FISSION GVAR registry preserves vanilla globalVarsRead indices and defaults", "[fission][gvar][vanilla]")
{
    const fs::path root = testRoot("fission_gvars_vanilla");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "vault13.gam",
        "OTHER_SECTION:\n"
        "IGNORED=99;\n"
        "GAME_GLOBAL_VARS:\n"
        "FIRST=10;\n"
        " // leading-space comment is not ignored by FISSION\n"
        "// full-line comment\n"
        "\n"
        "# hash comment is a vanilla slot\n"
        "SECOND := -7; // optional comment\n"
        "NO_EQUALS\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionGvarRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaFileFound);
    CHECK(report.vanillaSectionFound);
    CHECK(report.vanillaCount == 5);
    CHECK(report.entriesLoaded == 5);
    CHECK(report.modFilesScanned == 0);

    const auto* first = registry.findByIndex(0);
    REQUIRE(first != nullptr);
    CHECK(first->vanilla);
    CHECK(first->defaultValue == 10);
    CHECK(first->symbol.empty());

    const auto* whitespaceComment = registry.findByIndex(1);
    REQUIRE(whitespaceComment != nullptr);
    CHECK(whitespaceComment->defaultValue == 0);

    CHECK(registry.findByIndex(2)->defaultValue == 0); // '#' line is not skipped.
    CHECK(registry.findByIndex(3)->defaultValue == -7);
    CHECK(registry.findByIndex(4)->defaultValue == 0); // A line without '=' defaults to zero.

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION GVAR registry finds vault13.gam under a DAT data directory", "[fission][gvar][dat-layout]")
{
    const fs::path root = testRoot("fission_gvars_dat_layout");
    const fs::path masterArchive = root / "master.dat";
    std::error_code ec;
    fs::remove_all(root, ec);

    // Mounting this archive-shaped directory exposes the same VFS path as a
    // DAT entry: data/vault13.gam, rather than a root-level vault13.gam.
    writeFile(masterArchive / "data/vault13.gam",
        "GAME_GLOBAL_VARS:\n"
        "FIRST=10;\n"
        "SECOND=20;\n");

    DataFileSystem files;
    files.addDataPath(masterArchive);

    FissionGvarRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaFileFound);
    CHECK(report.vanillaSectionFound);
    CHECK(report.vanillaCount == 2);
    CHECK(report.entriesLoaded == 2);

    const auto* first = registry.findByIndex(0);
    REQUIRE(first != nullptr);
    CHECK(first->defaultValue == 10);
    CHECK(first->sourcePath == fs::path("data/vault13.gam"));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION GVAR registry parses mod definitions and uses the engine hash", "[fission][gvar][mod]")
{
    const fs::path root = testRoot("fission_gvars_mod");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "vault13.gam", "GAME_GLOBAL_VARS:\nBASE=1;\n");
    writeFile(root / "gvar_ExampleMod.txt",
        "# comment\n"
        "// comment\n"
        "   // indented comment\n"
        "HEALTH_BONUS := 42; optional comment\n"
        "starting_gold = -17;\n"
        "not_a_definition\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionGvarRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaCount == 1);
    CHECK(report.modFilesScanned == 1);
    CHECK(report.modEntriesScanned == 2);
    CHECK(report.malformedModEntries == 1);
    CHECK(report.entriesLoaded == 3);
    CHECK(report.collisions.empty());

    const auto* health = registry.findByIndex(static_cast<int>(makeGvarIndex("ExampleMod", "HEALTH_BONUS")));
    REQUIRE(health != nullptr);
    CHECK_FALSE(health->vanilla);
    CHECK(health->modName == "ExampleMod");
    CHECK(health->symbol == "HEALTH_BONUS");
    CHECK(health->defaultValue == 42);
    CHECK(health->sourcePath == fs::path("gvar_ExampleMod.txt"));

    const auto* gold = registry.findByName("examplemod", "STARTING_GOLD");
    REQUIRE(gold != nullptr);
    CHECK(gold->defaultValue == -17);
    CHECK(gold->index == static_cast<int>(makeGvarIndex("ExampleMod", "starting_gold")));

    // Independent reproduction of FISSION's normalized DJB2 calculation.
    std::uint32_t hash = 5381;
    for (const unsigned char c : std::string("examplemod:health_bonus")) {
        hash = ((hash << 5) + hash) + c;
    }
    CHECK(makeGvarIndex("ExampleMod", "HEALTH_BONUS")
        == geck::fission::MOD_GVAR_BASE + (hash % geck::fission::MOD_GVAR_COUNT));

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION GVAR collisions keep the first definition", "[fission][gvar][collision]")
{
    const fs::path root = testRoot("fission_gvars_collision");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "vault13.gam", "GAME_GLOBAL_VARS:\nBASE=1;\n");
    writeFile(root / "gvar_TestMod.txt",
        "SAME_NAME=11;\n"
        "same_name=99;\n");

    DataFileSystem files;
    files.addDataPath(root);

    FissionGvarRegistry registry;
    const auto report = registry.rebuild(files);

    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().index == static_cast<int>(makeGvarIndex("TestMod", "SAME_NAME")));
    CHECK(report.collisions.front().existingSymbol == "SAME_NAME");
    CHECK(report.collisions.front().rejectedSymbol == "same_name");
    CHECK(report.entriesLoaded == 2);

    const auto* winner = registry.findByName("testmod", "same_name");
    REQUIRE(winner != nullptr);
    CHECK(winner->defaultValue == 11);

    fs::remove_all(root, ec);
}

TEST_CASE("GameResources exposes the FISSION GVAR registry and rebuilds it after cache clearing", "[fission][gvar][resources]")
{
    const fs::path root = testRoot("fission_gvars_game_resources");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "vault13.gam", "GAME_GLOBAL_VARS:\nBASE=3;\n");
    writeFile(root / "gvar_MyMod.txt", "MY_VALUE=123;\n");

    GameResources resources;
    resources.files().addDataPath(root);

    const auto report = resources.rebuildFissionGvarRegistry();
    CHECK(report.entriesLoaded == 2);

    const auto value = resources.fissionGvarByName("mymod", "my_value");
    REQUIRE(value.has_value());
    CHECK(value->defaultValue == 123);

    resources.clearCaches();
    const auto vanilla = resources.fissionGvar(0);
    REQUIRE(vanilla.has_value());
    CHECK(vanilla->defaultValue == 3);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION GVAR registry reports a missing vanilla file", "[fission][gvar][missing]")
{
    const fs::path root = testRoot("fission_gvars_missing");
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root);

    DataFileSystem files;
    files.addDataPath(root);

    FissionGvarRegistry registry;
    const auto report = registry.rebuild(files);
    CHECK_FALSE(report.vanillaFileFound);
    CHECK_FALSE(report.error.empty());
    CHECK(report.entriesLoaded == 0);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION GVAR hash collisions follow mounted-source order", "[fission][gvar][mount-order]")
{
    const fs::path root = testRoot("fission_gvars_mount_order");
    const fs::path base = root / "base";
    const fs::path lowerPriority = root / "lower";
    const fs::path higherPriority = root / "higher";
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(base / "master.dat", ""); // Marks base as an installed game with a loose data directory.
    writeFile(base / "data/vault13.gam", "GAME_GLOBAL_VARS:\nBASE=1;\n");
    // These different identities intentionally hash to the same GVAR index.
    // Alphabetically, Mod100 sorts before Mod89; mount priority must win instead.
    writeFile(lowerPriority / "gvar_Mod89.txt", "SHARED_NAME=89;\n");
    writeFile(higherPriority / "data/gvar_Mod100.txt", "SHARED_NAME=100;\n");
    const int sharedIndex = static_cast<int>(makeGvarIndex("Mod89", "SHARED_NAME"));
    REQUIRE(sharedIndex == static_cast<int>(makeGvarIndex("Mod100", "SHARED_NAME")));

    {
        DataFileSystem files;
        files.addDataPath(base);
        files.addDataPath(lowerPriority);
        files.addDataPath(higherPriority);

        FissionGvarRegistry registry;
        const auto report = registry.rebuild(files);
        REQUIRE(report.collisions.size() == 1);
        CHECK(report.collisions.front().existingModName == "Mod89");
        CHECK(report.collisions.front().rejectedModName == "Mod100");
        const auto* winner = registry.findByIndex(sharedIndex);
        REQUIRE(winner != nullptr);
        CHECK(winner->modName == "Mod89");
        CHECK(winner->defaultValue == 89);
    }

    {
        DataFileSystem files;
        files.addDataPath(base);
        files.addDataPath(higherPriority);
        files.addDataPath(lowerPriority);

        FissionGvarRegistry registry;
        const auto report = registry.rebuild(files);
        REQUIRE(report.collisions.size() == 1);
        CHECK(report.collisions.front().existingModName == "Mod100");
        CHECK(report.collisions.front().rejectedModName == "Mod89");
        const auto* winner = registry.findByIndex(sharedIndex);
        REQUIRE(winner != nullptr);
        CHECK(winner->modName == "Mod100");
        CHECK(winner->defaultValue == 100);
    }

    fs::remove_all(root, ec);
}
