#include <catch2/catch_test_macros.hpp>

#include "fission/FissionIds.h"
#include "project/FissionScriptProject.h"

#include <algorithm>
#include <string>

using namespace geck;
using namespace geck::project;

namespace {

ProjectDescriptor makeDescriptor(TargetProfileId target = TargetProfileId::FissionFallout2)
{
    ProjectDescriptor descriptor;
    descriptor.projectId = "123e4567-e89b-42d3-a456-426614174000";
    descriptor.displayName = "Script Project";
    descriptor.internalName = "script_project";
    descriptor.version = "1.0.0";
    descriptor.target = target;
    return descriptor;
}

const FissionScriptProjectFile* findFile(const FissionScriptProjectFiles& files, const std::string& path)
{
    const auto found = std::find_if(files.files.begin(), files.files.end(), [&path](const auto& file) {
        return file.relativePath == path;
    });
    return found == files.files.end() ? nullptr : &*found;
}

} // namespace

TEST_CASE("FISSION script project serializes ordered mod registration entries", "[project][fission][script][serialization]")
{
    FissionScriptProject project;
    project.scripts.push_back({ "townstart", "Initializes the settlement", 4 });
    project.scripts.push_back({ "guardtalk", "Town guard dialogue", 2 });

    std::string error;
    const auto serialized = serializeFissionScriptProject(makeDescriptor(), project, &error);
    REQUIRE(serialized.has_value());
    CHECK(error.empty());
    REQUIRE(serialized->files.size() == 1);

    const auto* list = findFile(*serialized, "scripts/scripts_script_project.lst");
    REQUIRE(list != nullptr);
    CHECK(list->contents ==
        "townstart.int # Initializes the settlement # local_vars=4\n"
        "guardtalk.int # Town guard dialogue # local_vars=2\n");

    CHECK(fissionScriptSourceRelativePath("townstart") == "scripts/townstart.ssl");
    CHECK(fissionScriptProgramRelativePath("townstart") == "scripts/townstart.int");
    CHECK(fissionScriptListRelativePath("script_project") == "scripts/scripts_script_project.lst");
}

TEST_CASE("FISSION script project derives indices from the runtime's base-36 algorithm", "[project][fission][script][index]")
{
    constexpr int vanillaCount = 128;
    const auto actual = fissionScriptIndex("townstart", vanillaCount);
    REQUIRE(actual.has_value());
    CHECK(*actual == fission::makeScriptIndex("townstart", vanillaCount));
    CHECK(*actual >= vanillaCount);
    CHECK(*actual < fission::MOD_SCRIPT_MAX);

    CHECK_FALSE(fissionScriptIndex("../escape", vanillaCount).has_value());
    CHECK_FALSE(fissionScriptIndex("script_name_too_long", vanillaCount).has_value());
    CHECK_FALSE(fissionScriptIndex("valid", fission::MOD_SCRIPT_MAX).has_value());
}

TEST_CASE("FISSION Critter PRO script SID resolves to a zero-based program index", "[project][fission][script][proto-sid]")
{
    CHECK(fissionScriptProgramIndexFromProtoSid(0) == 0);
    CHECK(fissionScriptProgramIndexFromProtoSid(127) == 127);
    CHECK(fissionScriptProgramIndexFromProtoSid(fission::MOD_SCRIPT_MAX - 1) == fission::MOD_SCRIPT_MAX - 1);
    CHECK_FALSE(fissionScriptProgramIndexFromProtoSid(0xFFFFFFFFu).has_value());
    CHECK_FALSE(fissionScriptProgramIndexFromProtoSid(fission::MOD_SCRIPT_MAX).has_value());
}

TEST_CASE("FISSION script project validation rejects unsafe fields and duplicate names", "[project][fission][script][validation]")
{
    const auto descriptor = makeDescriptor();
    FissionScriptProject project;
    project.scripts.push_back({ "valid_script", "A valid script", 3 });
    CHECK(validateFissionScriptProject(descriptor, project).empty());

    project.scripts.front().name = "../escape";
    CHECK_FALSE(validateFissionScriptProject(descriptor, project).empty());

    project.scripts.front().name = "valid_script";
    project.scripts.front().description = "Two lines\nnot allowed";
    CHECK_FALSE(validateFissionScriptProject(descriptor, project).empty());

    project.scripts.front().description = "Contains local_vars= in prose";
    CHECK_FALSE(validateFissionScriptProject(descriptor, project).empty());

    project.scripts.front().description = "Valid again";
    project.scripts.front().localVarsCount = -1;
    CHECK_FALSE(validateFissionScriptProject(descriptor, project).empty());

    project.scripts.front().localVarsCount = 0;
    project.scripts.push_back({ "VALID_SCRIPT", "Case variant", 0 });
    CHECK_FALSE(validateFissionScriptProject(descriptor, project).empty());

    CHECK_FALSE(validateFissionScriptProject(makeDescriptor(TargetProfileId::Fallout2), FissionScriptProject{}).empty());
}

TEST_CASE("FISSION script project validation detects distinct names that hash to one slot", "[project][fission][script][collision]")
{
    FissionScriptProject project;
    project.scripts.push_back({ "shared_script", "First script", 1 });
    project.scripts.push_back({ "sharedscript", "Second script", 2 });

    REQUIRE(fissionScriptIndex("shared_script", 2) == fissionScriptIndex("sharedscript", 2));
    const auto issues = validateFissionScriptProject(makeDescriptor(), project, 2);
    REQUIRE_FALSE(issues.empty());
    CHECK(issues.back().field == "scripts[1].name");
    CHECK(issues.back().message.find("same FISSION runtime slot") != std::string::npos);
}

TEST_CASE("FISSION script project validation respects the remaining runtime slot range", "[project][fission][script][capacity]")
{
    FissionScriptProject project;
    project.scripts.push_back({ "first", "First", 0 });
    project.scripts.push_back({ "second", "Second", 0 });

    const auto issues = validateFissionScriptProject(makeDescriptor(), project, fission::MOD_SCRIPT_MAX - 1);
    REQUIRE_FALSE(issues.empty());
    CHECK(issues.front().message.find("remaining FISSION script slots") != std::string::npos);
}
