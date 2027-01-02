#include <catch2/catch_test_macros.hpp>

#include "resource/DataFileSystem.h"
#include "resource/ScriptSourceLocator.h"
#include "util/FileIo.h"

#include <filesystem>

#ifndef GECK_TEST_TMP_DIR
#error "GECK_TEST_TMP_DIR must be defined for this test target (see tests/CMakeLists.txt)"
#endif

using namespace geck;
using geck::io::writeFile;
namespace fs = std::filesystem;

TEST_CASE("scriptBaseName strips extension, whitespace and comments and lowercases", "[ssl]") {
    CHECK(resource::scriptBaseName("ARTEMPLE.INT") == "artemple");
    CHECK(resource::scriptBaseName("  obj_dude.int \r") == "obj_dude");
    CHECK(resource::scriptBaseName("ACBRAHMN.int ; brahmin in Arroyo") == "acbrahmn");
    CHECK(resource::scriptBaseName("noext") == "noext");
    CHECK(resource::scriptBaseName("   ") == "");
}

TEST_CASE("locateScriptSource resolves loose files to disk paths", "[ssl]") {
    const fs::path base = fs::path{ GECK_TEST_TMP_DIR } / "ssl_locator";
    fs::remove_all(base);
    const fs::path dataRoot = base / "mod";
    writeFile(dataRoot / "scripts" / "test1.ssl", "procedure start begin end");
    writeFile(dataRoot / "scripts" / "source" / "test2.ssl", "procedure start begin end");

    resource::DataFileSystem files;
    files.addDataPath(dataRoot.string());

    SECTION("scripts/<base>.ssl wins and reports its native path") {
        const auto location = resource::locateScriptSource(files, "test1");
        REQUIRE(location.has_value());
        CHECK(location->vfsPath.generic_string() == "scripts/test1.ssl");
        CHECK_FALSE(location->insideDat);
        CHECK(fs::equivalent(location->diskPath, dataRoot / "scripts" / "test1.ssl"));
    }

    SECTION("scripts/source/<base>.ssl is the fallback probe") {
        const auto location = resource::locateScriptSource(files, "test2");
        REQUIRE(location.has_value());
        CHECK(location->vfsPath.generic_string() == "scripts/source/test2.ssl");
        CHECK(fs::equivalent(location->diskPath, dataRoot / "scripts" / "source" / "test2.ssl"));
    }

    SECTION("missing source reports nullopt") {
        CHECK_FALSE(resource::locateScriptSource(files, "test3").has_value());
        CHECK_FALSE(resource::locateScriptSource(files, "").has_value());
    }

    fs::remove_all(base);
}

TEST_CASE("findScriptSourceInRoots matches by stem across an RP-style area tree", "[ssl]") {
    const fs::path base = fs::path{ GECK_TEST_TMP_DIR } / "ssl_source_roots";
    fs::remove_all(base);
    const fs::path root = base / "scripts_src";
    // RP layout: sources grouped by area, compiled .int are flat elsewhere. Base name is the key.
    writeFile(root / "modoc" / "mcrat.ssl", "procedure start begin end");
    writeFile(root / "newreno" / "NcProsti.ssl", "procedure start begin end"); // mixed case on disk
    writeFile(root / "newreno" / "ncprosti.ssl.tmp", "preprocessor artefact"); // must be ignored
    writeFile(root / "headers" / "define.h", "#define FOO 1");                 // not a script

    SECTION("finds a source in an area subdir and reports the marked root as workspace") {
        const auto match = resource::findScriptSourceInRoots({ root }, "mcrat");
        REQUIRE(match.has_value());
        CHECK(fs::equivalent(match->sourceRoot, root));
        CHECK(fs::equivalent(match->file, root / "modoc" / "mcrat.ssl"));
    }

    SECTION("base-name match is case-insensitive and ignores .ssl.tmp") {
        const auto match = resource::findScriptSourceInRoots({ root }, "ncprosti");
        REQUIRE(match.has_value());
        CHECK(fs::equivalent(match->file, root / "newreno" / "NcProsti.ssl"));
    }

    SECTION("a stem with no source returns nullopt") {
        CHECK_FALSE(resource::findScriptSourceInRoots({ root }, "nosuch").has_value());
        CHECK_FALSE(resource::findScriptSourceInRoots({ root }, "").has_value());
        CHECK_FALSE(resource::findScriptSourceInRoots({}, "mcrat").has_value());
    }

    SECTION("a duplicate stem resolves deterministically and flags ambiguity") {
        writeFile(root / "vault13" / "waypnt.ssl", "a");
        writeFile(root / "ncr" / "waypnt.ssl", "b");
        bool ambiguous = false;
        const auto match = resource::findScriptSourceInRoots({ root }, "waypnt", &ambiguous);
        REQUIRE(match.has_value());
        CHECK(ambiguous);
        // Lexicographically smallest path wins → ncr/ before vault13/.
        CHECK(fs::equivalent(match->file, root / "ncr" / "waypnt.ssl"));
    }

    SECTION("roots are searched in order; an earlier root wins") {
        const fs::path root2 = base / "other_src";
        writeFile(root2 / "mcrat.ssl", "override");
        const auto match = resource::findScriptSourceInRoots({ root2, root }, "mcrat");
        REQUIRE(match.has_value());
        CHECK(fs::equivalent(match->sourceRoot, root2));
    }

    fs::remove_all(base);
}

TEST_CASE("findScriptSources searches mounted source-tree layouts and reports every match", "[ssl]") {
    const fs::path base = fs::path{ GECK_TEST_TMP_DIR } / "ssl_source_vfs_search";
    fs::remove_all(base);
    const fs::path dataRoot = base / "source";
    writeFile(dataRoot / "BIS_mapper" / "scripts" / "sonora_test.ssl", "procedure start begin end");
    writeFile(dataRoot / "scripts_src" / "newreno" / "Sonora_Test.SSL", "procedure start begin end");
    writeFile(dataRoot / "BIS_mapper" / "scripts" / "sonora_test.ssl.tmp", "temporary output");
    writeFile(dataRoot / "scripts" / "sonora_test.int", "compiled program");

    resource::DataFileSystem files;
    files.addDataPath(dataRoot);

    const auto matches = resource::findScriptSources(files, "SONORA_TEST");
    REQUIRE(matches.size() == 2);
    const auto indexed = resource::indexScriptSources(files, {"SONORA_TEST", "missing_script"});
    REQUIRE(indexed.contains("sonora_test"));
    CHECK(indexed.at("sonora_test").size() == 2);
    CHECK_FALSE(indexed.contains("missing_script"));
    CHECK(matches[0].vfsPath.generic_string() == "BIS_mapper/scripts/sonora_test.ssl");
    CHECK(matches[1].vfsPath.generic_string() == "scripts_src/newreno/Sonora_Test.SSL");
    CHECK_FALSE(matches[0].insideDat);
    CHECK(fs::equivalent(matches[0].sourceRoot, dataRoot));
    CHECK(fs::equivalent(matches[0].diskPath, dataRoot / "BIS_mapper" / "scripts" / "sonora_test.ssl"));
    CHECK(resource::findScriptSources(files, "missing_script").empty());

    fs::remove_all(base);
}

TEST_CASE("findScriptSourceInExternalRoot searches source trees beside the mounted data layer", "[ssl]") {
    const fs::path base = fs::path{ GECK_TEST_TMP_DIR } / "ssl_external_install_root";
    fs::remove_all(base);
    const fs::path sourceRoot = base / "BIS_mapper";
    const fs::path script = sourceRoot / "scripts" / "newreno" / "ZIHDisk.ssl";
    writeFile(script, "procedure start begin end");

    // The external install mounts data/ into its resource VFS. BIS_mapper/ sits
    // beside data/ and therefore must be searched through the external root.
    writeFile(base / "data" / "proto" / "items" / "test.pro", "fixture");

    bool ambiguous = false;
    const auto match = resource::findScriptSourceInExternalRoot(base, "zihdisk", &ambiguous);
    REQUIRE(match.has_value());
    const auto indexed = resource::indexScriptSourcesInExternalRoot(base, {"zihdisk", "missing_script"});
    REQUIRE(indexed.contains("zihdisk"));
    CHECK(indexed.at("zihdisk").size() == 1);
    CHECK_FALSE(indexed.contains("missing_script"));
    CHECK_FALSE(ambiguous);
    CHECK(fs::equivalent(match->sourceRoot, sourceRoot));
    CHECK(fs::equivalent(match->file, script));

    // A duplicate source in another known source tree must not be selected silently.
    const fs::path duplicate = base / "scripts_src" / "area" / "ZIHDisk.ssl";
    writeFile(duplicate, "procedure start begin end");
    const auto ambiguousMatch = resource::findScriptSourceInExternalRoot(base, "ZIHDisk", &ambiguous);
    CHECK_FALSE(ambiguousMatch.has_value());
    CHECK(ambiguous);
    const auto ambiguousIndex = resource::indexScriptSourcesInExternalRoot(base, {"ZIHDisk"});
    REQUIRE(ambiguousIndex.contains("zihdisk"));
    CHECK(ambiguousIndex.at("zihdisk").size() == 2);

    fs::remove_all(base);
}
