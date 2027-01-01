#include <catch2/catch_test_macros.hpp>

#include "fission/FissionScriptDependencyAnalyzer.h"
#include "util/FileIo.h"

#include <filesystem>
#include <string>
#include <system_error>

#ifndef GECK_TEST_TMP_DIR
#error "GECK_TEST_TMP_DIR must be defined for this test target (see tests/CMakeLists.txt)"
#endif

using geck::fission::FissionScriptDependencyAnalyzer;
using namespace geck;
namespace fs = std::filesystem;
using geck::io::writeFile;

namespace {

const geck::fission::FissionScriptDependencyReference* findDependency(
    const geck::fission::FissionScriptDependencyAnalysis& analysis, const std::string& name)
{
    for (const auto& dependency : analysis.dependencies) {
        if (dependency.symbol == name) return &dependency;
    }
    return nullptr;
}

} // namespace

TEST_CASE("FISSION SSL dependency analysis follows nested includes case-insensitively and extracts resource constants", "[ssl][fission][dependency]")
{
    const fs::path base = fs::path{ GECK_TEST_TMP_DIR } / "fission_ssl_dependency_analysis";
    fs::remove_all(base);
    const fs::path root = base / "BIS_mapper";
    const fs::path source = root / "FS_scripts" / "00_Typical" / "ZIHDisk.SSL";

    writeFile(root / "FS_scripts" / "HEADERS" / "Define.H",
        "#include \"sub/ids.h\"\n"
        "#define BASE_PID 0x01001000\n"
        "#define PID_HOLO_DISK (BASE_PID + 5)\n"
        "#define GVAR_HOLODISK_STAGE 0x1002\n"
        "#define MAP_HOLODISK_SITE (200 + 3)\n"
        "#define SID_HOLODISK_HELPER 41\n"
        "#define SCRIPT_AFCaptan 793\n"
        "#define MSG_HOLODISK_ENTRY 0x2007\n"
        "#define UNUSED_MULTILINE_ALIAS \\\n"
        "    GVAR_FROM_MACRO_CONTINUATION\n"
        "#ifdef FISSION_SONORA\n"
        "#define CONDITIONAL_TEST 1\n"
        "#endif\n");
    writeFile(root / "FS_scripts" / "HEADERS" / "Sub" / "Ids.H",
        "#define MVAR_HOLODISK_STATE 17\n"
        "#define AIPACKET_HOLODISK_GUARD 0x1001\n");
    writeFile(source,
        "#include \"..\\\\headers\\\\define.h\"\n"
        "/*\n"
        "#include \"phantom_missing.h\"\n"
        "*/\n"
        "// PID_COMMENT_ONLY must not be reported\n"
        "procedure start begin\n"
        "    display_msg(PID_HOLO_DISK);\n"
        "    global_var(GVAR_HOLODISK_STAGE);\n"
        "    map_var(MVAR_HOLODISK_STATE);\n"
        "    load_map(MAP_HOLODISK_SITE);\n"
        "    exec_script(SID_HOLODISK_HELPER);\n"
        "    exec_script(SCRIPT_AFCaptan);\n"
        "    message_str(MSG_HOLODISK_ENTRY);\n"
        "    set_ai_packet(AIPACKET_HOLODISK_GUARD);\n"
        "    display_msg(\"GVAR_NOT_A_REFERENCE\");\n"
        "end\n");

    const auto analysis = FissionScriptDependencyAnalyzer::analyze(source, root);
    CHECK(analysis.sourceReadable);
    CHECK(analysis.complete);
    CHECK(analysis.filesVisited == 3);
    REQUIRE(analysis.includes.size() == 2);
    CHECK(analysis.includes[0].status == geck::fission::FissionScriptInclude::Status::Resolved);
    CHECK(analysis.includes[1].status == geck::fission::FissionScriptInclude::Status::Resolved);
    CHECK(analysis.dependencies.size() == 8);
    CHECK(analysis.hasConditionalCompilation);

    const auto* pid = findDependency(analysis, "PID_HOLO_DISK");
    REQUIRE(pid != nullptr);
    REQUIRE(pid->numericValue.has_value());
    CHECK(*pid->numericValue == 0x01001005);
    CHECK(pid->definitionExpression == "(BASE_PID + 5)");
    CHECK(findDependency(analysis, "PID_from_GVAR") == nullptr);

    const auto* script = findDependency(analysis, "SCRIPT_AFCaptan");
    REQUIRE(script != nullptr);
    CHECK(script->kind == geck::fission::FissionScriptDependencyKind::Script);
    REQUIRE(script->numericValue.has_value());
    CHECK(*script->numericValue == 793);

    const auto* gvar = findDependency(analysis, "GVAR_HOLODISK_STAGE");
    REQUIRE(gvar != nullptr);
    REQUIRE(gvar->numericValue.has_value());
    CHECK(*gvar->numericValue == 0x1002);

    const auto* mvar = findDependency(analysis, "MVAR_HOLODISK_STATE");
    REQUIRE(mvar != nullptr);
    REQUIRE(mvar->numericValue.has_value());
    CHECK(*mvar->numericValue == 17);

    CHECK(findDependency(analysis, "PID_COMMENT_ONLY") == nullptr);
    CHECK(findDependency(analysis, "GVAR_NOT_A_REFERENCE") == nullptr);
    CHECK(findDependency(analysis, "GVAR_FROM_MACRO_CONTINUATION") == nullptr);
    fs::remove_all(base);
}

TEST_CASE("FISSION SSL dependency analysis searches configured additional include roots", "[ssl][fission][dependency]")
{
    const fs::path base = fs::path{ GECK_TEST_TMP_DIR } / "fission_ssl_dependency_additional_roots";
    fs::remove_all(base);
    const fs::path sourceRoot = base / "source";
    const fs::path includeRoot = base / "shared_headers";
    const fs::path source = sourceRoot / "main.ssl";
    writeFile(source,
        "#include \"shared_ids.h\"\n"
        "procedure start begin global_var(GVAR_SHARED_STATE); end\n");
    writeFile(includeRoot / "shared_ids.h", "#define GVAR_SHARED_STATE 0x2026\n");

    const auto analysis = FissionScriptDependencyAnalyzer::analyze(source, sourceRoot, { includeRoot });
    CHECK(analysis.sourceReadable);
    CHECK(analysis.complete);
    CHECK(analysis.filesVisited == 2);
    REQUIRE(analysis.includes.size() == 1);
    CHECK(analysis.includes.front().status == geck::fission::FissionScriptInclude::Status::Resolved);
    const auto* dependency = findDependency(analysis, "GVAR_SHARED_STATE");
    REQUIRE(dependency != nullptr);
    REQUIRE(dependency->numericValue.has_value());
    CHECK(*dependency->numericValue == 0x2026);
    fs::remove_all(base);
}

TEST_CASE("FISSION SSL dependency analysis reports missing and ambiguous includes", "[ssl][fission][dependency]")
{
    const fs::path base = fs::path{ GECK_TEST_TMP_DIR } / "fission_ssl_dependency_analysis_errors";
    fs::remove_all(base);
    const fs::path source = base / "source" / "main.ssl";
    const fs::path root = base / "source";

    writeFile(source,
        "#include \"missing.h\"\n"
        "#define PID_TEST 0x01000001\n"
        "procedure start begin display_msg(PID_TEST); end\n");

    const auto missing = FissionScriptDependencyAnalyzer::analyze(source, root);
    CHECK(missing.sourceReadable);
    CHECK_FALSE(missing.complete);
    REQUIRE(missing.includes.size() == 1);
    CHECK(missing.includes.front().status == geck::fission::FissionScriptInclude::Status::Missing);
    REQUIRE(missing.dependencies.size() == 1);
    CHECK(missing.dependencies.front().symbol == "PID_TEST");

    const fs::path firstCasePath = root / "HEADERS" / "Define.H";
    const fs::path secondCasePath = root / "HEADERS" / "define.h";
    writeFile(firstCasePath, "#define GVAR_A 1\n");
    writeFile(secondCasePath, "#define GVAR_A 2\n");
    std::error_code equivalentError;
    const bool filesystemPreservesCaseDistinctFiles =
        !fs::equivalent(firstCasePath, secondCasePath, equivalentError) && !equivalentError;
    if (filesystemPreservesCaseDistinctFiles) {
        const fs::path ambiguousSource = root / "ambiguous.ssl";
        writeFile(ambiguousSource,
            "#include \"headers/define.h\"\n"
            "procedure start begin global_var(GVAR_A); end\n");
        const auto ambiguous = FissionScriptDependencyAnalyzer::analyze(ambiguousSource, root);
        CHECK_FALSE(ambiguous.complete);
        REQUIRE(ambiguous.includes.size() == 1);
        CHECK(ambiguous.includes.front().status == geck::fission::FissionScriptInclude::Status::Ambiguous);
    } else {
        SUCCEED("Case-only duplicate paths cannot be represented on this filesystem.");
    }

    fs::remove_all(base);
}

TEST_CASE("FISSION SSL dependency analysis marks duplicate macro definitions as ambiguous rewrite sites", "[ssl][fission][dependency]")
{
    const fs::path base = fs::path{ GECK_TEST_TMP_DIR } / "fission_ssl_dependency_duplicate_definitions";
    fs::remove_all(base);
    const fs::path root = base / "source";
    const fs::path source = root / "main.ssl";
    writeFile(root / "first.h", "#define GVAR_DUPLICATE 123\n");
    writeFile(root / "second.h", "#define GVAR_DUPLICATE 123\n");
    writeFile(source,
        "#include \"first.h\"\n"
        "#include \"second.h\"\n"
        "procedure start begin global_var(GVAR_DUPLICATE); end\n");

    const auto analysis = FissionScriptDependencyAnalyzer::analyze(source, root);
    CHECK(analysis.complete);
    const auto* dependency = findDependency(analysis, "GVAR_DUPLICATE");
    REQUIRE(dependency != nullptr);
    CHECK(dependency->numericValue == 123);
    CHECK(dependency->definitionLocationAmbiguous);

    fs::remove_all(base);
}

TEST_CASE("FISSION SSL dependency analysis filters inactive code and uses compiler macro values", "[ssl][fission][dependency][preprocessed]")
{
    const fs::path base = fs::path{ GECK_TEST_TMP_DIR } / "fission_ssl_dependency_preprocessed";
    fs::remove_all(base);
    const fs::path root = base / "source";
    const fs::path source = root / "main.ssl";
    const fs::path header = root / "headers" / "ids.h";

    writeFile(header,
        "#define GVAR_ACTIVE 42\n"
        "#define GVAR_INACTIVE 99\n"
        "#define GVAR_UNUSED 77\n");
    writeFile(source,
        "#define ENABLED 1\n"
        "#include \"headers/ids.h\"\n"
        "#ifdef ENABLED\n"
        "procedure start begin\n"
        "    global_var(GVAR_ACTIVE);\n"
        "    helper(PID_from_GVAR);\n"
        "end\n"
        "#else\n"
        "procedure start begin\n"
        "    global_var(GVAR_INACTIVE);\n"
        "end\n"
        "#endif\n");

    const std::vector<std::string> probes{
        "GVAR_ACTIVE", "GVAR_INACTIVE", "GVAR_UNUSED"
    };
    const std::string preprocessed =
        "#line 1 \"dependency_scan.ssl\"\n"
        "#line 1 \"" + source.generic_string() + "\"\n"
        "#line 2 \"" + source.generic_string() + "\"\n"
        "#line 1 \"" + header.generic_string() + "\"\n"
        "#line 3 \"" + source.generic_string() + "\"\n"
        "#line 4 \"" + source.generic_string() + "\"\n"
        "procedure start begin\n"
        "global_var( 42 );\n"
        "helper(PID_from_GVAR);\n"
        "end\n"
        "#line 2 \"dependency_scan.ssl\"\n"
        "__MUCK_DEPENDENCY_VALUE_0__ 42\n"
        "__MUCK_DEPENDENCY_VALUE_1__ 99\n"
        "__MUCK_DEPENDENCY_VALUE_2__ 77\n";

    const auto analysis = FissionScriptDependencyAnalyzer::analyzePreprocessed(
        source, root, {}, probes, preprocessed);
    CHECK(analysis.sourceReadable);
    CHECK(analysis.preprocessingSucceeded);
    CHECK(analysis.conditionalCompilationEvaluated);
    CHECK(analysis.hasConditionalCompilation);
    CHECK(analysis.complete);
    REQUIRE(analysis.includes.size() == 1);
    CHECK(analysis.includes.front().activityKnown);
    CHECK(analysis.includes.front().active);
    REQUIRE(analysis.dependencies.size() == 1);
    CHECK(analysis.dependencies.front().symbol == "GVAR_ACTIVE");
    REQUIRE(analysis.dependencies.front().numericValue.has_value());
    CHECK(*analysis.dependencies.front().numericValue == 42);
    CHECK(analysis.dependencies.front().locations.size() == 1);
    CHECK(analysis.dependencies.front().locations.front().line == 5);
    fs::remove_all(base);
}
