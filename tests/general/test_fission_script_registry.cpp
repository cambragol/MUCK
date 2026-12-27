#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include "fission/FissionIds.h"
#include "fission/FissionScriptRegistry.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"

namespace fs = std::filesystem;
using geck::fission::FissionScriptRegistry;
using geck::fission::makeScriptIndex;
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

TEST_CASE("FISSION script registry preserves vanilla scripts.lst line indices", "[fission][script][registry][vanilla]")
{
    const fs::path root = testRoot("fission_scripts_vanilla");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "scripts/scripts.lst",
        "fallout.int # Player script # local_vars=3\r\n"
        "spatial.int # Spatial script # local_vars=5\r\n"
        "# Reserved line without a program\r\n");
    writeFile(root / "scripts/fallout.int", "compiled");
    writeFile(root / "scripts/english/spatial.int", "localized compiled");

    DataFileSystem files;
    files.addDataPath(root);

    FissionScriptRegistry registry;
    const auto report = registry.rebuild(files, "english");

    CHECK(report.vanillaListFound);
    CHECK(report.vanillaListValid);
    CHECK(report.vanillaScriptCount == 3);
    CHECK(report.entriesLoaded == 2);
    CHECK(report.missingProgramFiles == 0);

    const auto* fallout = registry.findByIndex(0);
    REQUIRE(fallout != nullptr);
    CHECK(fallout->name == "fallout");
    CHECK(fallout->localVarsCount == 3);
    CHECK(fallout->vanilla);
    CHECK(fallout->programPath == fs::path("scripts/fallout.int"));
    CHECK(fallout->programAvailable);

    const auto* spatial = registry.findByName("SPATIAL");
    REQUIRE(spatial != nullptr);
    CHECK(spatial->index == 1);
    CHECK(spatial->localVarsCount == 5);
    CHECK(spatial->programPath == fs::path("scripts/english/spatial.int"));
    CHECK(registry.findByIndex(2) == nullptr); // The reserved line still consumed index 2.

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION script registry prefers localized base lists and localized programs", "[fission][script][registry][localization]")
{
    const fs::path root = testRoot("fission_scripts_localized");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "scripts/scripts.lst", "default_script.int\n");
    writeFile(root / "scripts/french/scripts.lst",
        "localized.int # localized # local_vars=2\n"
        "fallback.int # fallback # local_vars=3\n");
    writeFile(root / "scripts/french/localized.int", "localized compiled");
    writeFile(root / "scripts/fallback.int", "default compiled");

    DataFileSystem files;
    files.addDataPath(root);

    FissionScriptRegistry registry;
    const auto report = registry.rebuild(files, "french");

    CHECK(report.vanillaListPath == fs::path("scripts/french/scripts.lst"));
    CHECK(report.vanillaScriptCount == 2);
    const auto* localized = registry.findByIndex(0);
    REQUIRE(localized != nullptr);
    CHECK(localized->name == "localized");
    CHECK(localized->programPath == fs::path("scripts/french/localized.int"));
    const auto* fallback = registry.findByIndex(1);
    REQUIRE(fallback != nullptr);
    CHECK(fallback->name == "fallback");
    CHECK(fallback->programPath == fs::path("scripts/fallback.int"));
    CHECK(report.missingProgramFiles == 0);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION mod script lists use stable filename-derived indices", "[fission][script][registry][mod]")
{
    const fs::path root = testRoot("fission_scripts_mod");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "scripts/scripts.lst", "base_one.int\nbase_two.int\n");
    writeFile(root / "scripts/scripts_examplemod.lst",
        "my_mod_script.int # custom script # local_vars=7\n"
        "newquest.int # quest script # local_vars=2\n");
    writeFile(root / "scripts/my_mod_script.int", "compiled");

    DataFileSystem files;
    files.addDataPath(root);

    FissionScriptRegistry registry;
    const auto report = registry.rebuild(files);

    CHECK(report.vanillaScriptCount == 2);
    CHECK(report.modListFilesScanned == 1);
    CHECK(report.modEntriesScanned == 2);
    CHECK(report.entriesLoaded == 4);
    CHECK(report.missingProgramFiles == 3); // Two vanilla programs and newquest are absent.
    CHECK(report.collisions.empty());

    const int expectedIndex = makeScriptIndex("my_mod_script", 2);
    const auto* script = registry.findByIndex(expectedIndex);
    REQUIRE(script != nullptr);
    CHECK(script->name == "my_mod_script");
    CHECK(script->modName == "examplemod");
    CHECK(script->localVarsCount == 7);
    CHECK_FALSE(script->vanilla);
    CHECK(script->programPath == fs::path("scripts/my_mod_script.int"));
    CHECK(script->programAvailable);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION script slot collisions keep the first mounted different-name entry", "[fission][script][registry][collision]")
{
    const fs::path root = testRoot("fission_scripts_collision");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "scripts/scripts.lst", "base_one.int\nbase_two.int\n");
    writeFile(root / "scripts/scripts_alpha.lst", "shared_script.int # alpha # local_vars=1\n");
    // The underscore is ignored by FISSION's script hash, so these two
    // different names deliberately collide at the same stable index.
    writeFile(root / "scripts/scripts_zeta.lst", "sharedscript.int # zeta # local_vars=9\n");
    writeFile(root / "scripts/shared_script.int", "compiled");
    writeFile(root / "scripts/sharedscript.int", "compiled");
    REQUIRE(makeScriptIndex("shared_script", 2) == makeScriptIndex("sharedscript", 2));

    DataFileSystem files;
    files.addDataPath(root);

    FissionScriptRegistry registry;
    const auto report = registry.rebuild(files);

    REQUIRE(report.collisions.size() == 1);
    CHECK(report.collisions.front().index == makeScriptIndex("shared_script", 2));
    CHECK(report.collisions.front().existingName == "shared_script");
    CHECK(report.collisions.front().rejectedName == "sharedscript");
    CHECK(report.collisions.front().existingModName == "alpha");
    CHECK(report.collisions.front().rejectedModName == "zeta");

    const auto* winner = registry.findByIndex(report.collisions.front().index);
    REQUIRE(winner != nullptr);
    CHECK(winner->name == "shared_script");
    CHECK(winner->modName == "alpha");
    CHECK(winner->localVarsCount == 1);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION later-mounted same-name script replaces metadata at its stable index", "[fission][script][registry][load-order]")
{
    const fs::path base = testRoot("fission_scripts_override_base");
    const fs::path lower = testRoot("fission_scripts_override_lower");
    const fs::path higher = testRoot("fission_scripts_override_higher");
    std::error_code ec;
    fs::remove_all(base, ec);
    fs::remove_all(lower, ec);
    fs::remove_all(higher, ec);

    writeFile(base / "scripts/scripts.lst", "base_one.int\nbase_two.int\n");
    writeFile(lower / "scripts/scripts_zeta.lst", "shared_script.int # lower # local_vars=1\n");
    writeFile(higher / "scripts/scripts_alpha.lst", "shared_script.int # higher # local_vars=9\n");
    writeFile(base / "scripts/shared_script.int", "compiled");

    DataFileSystem files;
    files.addDataPath(base);
    files.addDataPath(lower);
    files.addDataPath(higher);

    FissionScriptRegistry registry;
    const auto report = registry.rebuild(files);
    const int index = makeScriptIndex("shared_script", 2);

    CHECK(report.modListFilesScanned == 2);
    CHECK(report.modEntriesScanned == 2);
    CHECK(report.collisions.empty());
    const auto* winner = registry.findByIndex(index);
    REQUIRE(winner != nullptr);
    CHECK(winner->name == "shared_script");
    CHECK(winner->modName == "alpha");
    CHECK(winner->localVarsCount == 9);
    CHECK(winner->listPath == fs::path("scripts/scripts_alpha.lst"));
    CHECK(winner->index == index);

    DataFileSystem reversedFiles;
    reversedFiles.addDataPath(base);
    reversedFiles.addDataPath(higher);
    reversedFiles.addDataPath(lower);
    FissionScriptRegistry reversedRegistry;
    const auto reversedReport = reversedRegistry.rebuild(reversedFiles);
    CHECK(reversedReport.collisions.empty());
    const auto* reversedWinner = reversedRegistry.findByIndex(index);
    REQUIRE(reversedWinner != nullptr);
    CHECK(reversedWinner->modName == "zeta");
    CHECK(reversedWinner->localVarsCount == 1);
    CHECK(reversedWinner->index == index);

    fs::remove_all(base, ec);
    fs::remove_all(lower, ec);
    fs::remove_all(higher, ec);
}

TEST_CASE("FISSION script registry resolves through GameResources and rebuilds after cache clear", "[fission][script][registry][resolution]")
{
    const fs::path root = testRoot("fission_scripts_game_resources");
    std::error_code ec;
    fs::remove_all(root, ec);

    writeFile(root / "scripts/scripts.lst", "base_one.int\n");
    writeFile(root / "scripts/scripts_editor_mod.lst", "editor_helper.int # Editor helper # local_vars=4\n");
    writeFile(root / "scripts/editor_helper.int", "compiled");

    GameResources resources;
    resources.files().addDataPath(root);

    const int index = makeScriptIndex("editor_helper", 1);
    const auto resolved = resources.fissionScript(index);
    REQUIRE(resolved.has_value());
    CHECK(resolved->name == "editor_helper");
    CHECK(resolved->programAvailable);
    const auto named = resources.fissionScriptByName("EDITOR_HELPER");
    REQUIRE(named.has_value());
    CHECK(named->index == index);

    writeFile(root / "scripts/scripts_editor_mod.lst", "editor_helper.int # Editor helper # local_vars=8\n");
    resources.files().refresh();
    resources.clearCaches();
    const auto rebuilt = resources.fissionScript(index);
    REQUIRE(rebuilt.has_value());
    CHECK(rebuilt->localVarsCount == 8);

    fs::remove_all(root, ec);
}

TEST_CASE("FISSION script registry reports a missing base list and malformed long names", "[fission][script][registry][errors]")
{
    const fs::path missingRoot = testRoot("fission_scripts_missing_base");
    const fs::path malformedRoot = testRoot("fission_scripts_malformed_base");
    std::error_code ec;
    fs::remove_all(missingRoot, ec);
    fs::remove_all(malformedRoot, ec);

    DataFileSystem missingFiles;
    missingFiles.addDataPath(missingRoot);
    FissionScriptRegistry registry;
    const auto missing = registry.rebuild(missingFiles);
    CHECK_FALSE(missing.vanillaListFound);
    CHECK_FALSE(missing.error.empty());
    CHECK(registry.entries().empty());

    writeFile(malformedRoot / "scripts/scripts.lst", "this_script_name_is_too_long.int\n");
    DataFileSystem malformedFiles;
    malformedFiles.addDataPath(malformedRoot);
    const auto malformed = registry.rebuild(malformedFiles);
    CHECK(malformed.vanillaListFound);
    CHECK_FALSE(malformed.vanillaListValid);
    CHECK(malformed.malformedEntries == 1);
    CHECK(registry.entries().empty());

    fs::remove_all(missingRoot, ec);
    fs::remove_all(malformedRoot, ec);
}
