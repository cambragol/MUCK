#include "project/FissionScriptProject.h"

#include "fission/FissionIds.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace geck::project {
namespace {

bool isAsciiScriptNameCharacter(char value) noexcept
{
    const unsigned char c = static_cast<unsigned char>(value);
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
        || (c >= '0' && c <= '9') || c == '_';
}

bool validScriptName(std::string_view value) noexcept
{
    return !value.empty() && value.size() <= 13
        && std::all_of(value.begin(), value.end(), isAsciiScriptNameCharacter);
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (unsigned char c : value) {
        if (c >= 'A' && c <= 'Z') {
            c += 'a' - 'A';
        }
        result.push_back(static_cast<char>(c));
    }
    return result;
}

void setError(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
}

void addIssue(
    std::vector<FissionScriptProjectIssue>& issues,
    std::string field,
    std::string message)
{
    issues.push_back({ FissionScriptProjectIssue::Severity::Error, std::move(field), std::move(message) });
}

} // namespace

std::optional<int> fissionScriptIndex(
    std::string_view scriptName,
    int vanillaScriptCount) noexcept
{
    if (!validScriptName(scriptName)
        || vanillaScriptCount < 0
        || vanillaScriptCount >= fission::MOD_SCRIPT_MAX) {
        return std::nullopt;
    }

    try {
        return fission::makeScriptIndex(scriptName, vanillaScriptCount);
    } catch (...) {
        return std::nullopt;
    }
}

std::optional<int> fissionScriptProgramIndexFromProtoSid(std::uint32_t sid) noexcept
{
    if (sid == 0xFFFFFFFFu || sid >= static_cast<std::uint32_t>(fission::MOD_SCRIPT_MAX)) {
        return std::nullopt;
    }
    return static_cast<int>(sid);
}

std::optional<std::string> fissionScriptSourceRelativePath(std::string_view scriptName)
{
    if (!validScriptName(scriptName)) {
        return std::nullopt;
    }
    return "scripts/" + std::string(scriptName) + ".ssl";
}

std::optional<std::string> fissionScriptProgramRelativePath(std::string_view scriptName)
{
    if (!validScriptName(scriptName)) {
        return std::nullopt;
    }
    return "scripts/" + std::string(scriptName) + ".int";
}

std::optional<std::string> fissionScriptListRelativePath(std::string_view modName)
{
    if (!isValidFissionModName(modName)) {
        return std::nullopt;
    }
    return "scripts/scripts_" + std::string(modName) + ".lst";
}

std::vector<FissionScriptProjectIssue> validateFissionScriptProject(
    const ProjectDescriptor& descriptor,
    const FissionScriptProject& scriptProject,
    std::optional<int> vanillaScriptCount)
{
    std::vector<FissionScriptProjectIssue> issues;
    const auto descriptorIssues = validateProjectDescriptor(descriptor);
    if (!descriptorIssues.empty()) {
        for (const auto& issue : descriptorIssues) {
            addIssue(issues, issue.field, issue.message);
        }
        return issues;
    }

    const TargetProfile* profile = findTargetProfile(descriptor.target);
    if (profile == nullptr || !profile->supportsFissionRegistries) {
        addIssue(issues, "target", "Script registration is only supported by FISSION project targets");
        return issues;
    }
    if (!isValidFissionModName(descriptor.internalName)) {
        addIssue(issues, "internalName", "FISSION mod names must contain 1-63 ASCII letters, digits or underscores");
    }

    if (vanillaScriptCount && (*vanillaScriptCount < 0 || *vanillaScriptCount >= fission::MOD_SCRIPT_MAX)) {
        addIssue(issues, "vanillaScriptCount", "The target scripts.lst must leave at least one of FISSION's 4096 script slots for mod scripts");
        vanillaScriptCount.reset();
    }

    if (scriptProject.scripts.size() > static_cast<std::size_t>(fission::MOD_SCRIPT_MAX)) {
        addIssue(issues, "scripts", "A FISSION script project cannot contain more than 4096 registered scripts");
    }

    if (vanillaScriptCount) {
        const std::size_t available = static_cast<std::size_t>(fission::MOD_SCRIPT_MAX - *vanillaScriptCount);
        if (scriptProject.scripts.size() > available) {
            addIssue(issues, "scripts", "The project defines more scripts than the target's remaining FISSION script slots");
        }
    }

    std::unordered_set<std::string> names;
    std::unordered_map<int, std::string> indices;
    for (std::size_t index = 0; index < scriptProject.scripts.size(); ++index) {
        const FissionScriptDefinition& script = scriptProject.scripts[index];
        const std::string field = "scripts[" + std::to_string(index) + "]";

        if (!validScriptName(script.name)) {
            addIssue(issues, field + ".name", "Script name must contain 1-13 ASCII letters, digits or underscores, without an extension");
        } else {
            const std::string normalizedName = lowerAscii(script.name);
            if (!names.emplace(normalizedName).second) {
                addIssue(issues, field + ".name", "Script names must be unique within the project, ignoring case");
            }

            if (vanillaScriptCount) {
                const auto runtimeIndex = fissionScriptIndex(script.name, *vanillaScriptCount);
                if (runtimeIndex) {
                    const auto [existing, inserted] = indices.emplace(*runtimeIndex, script.name);
                    if (!inserted && lowerAscii(existing->second) != normalizedName) {
                        addIssue(issues, field + ".name",
                            "This script hashes to the same FISSION runtime slot as '" + existing->second + "'");
                    }
                }
            }
        }

        if (script.description.size() >= 1024
            || script.description.find_first_of("\r\n") != std::string::npos
            || script.description.find('\0') != std::string::npos
            || script.description.find("local_vars=") != std::string::npos) {
            addIssue(issues, field + ".description",
                "Script description must be shorter than 1024 characters, stay on one line and not contain 'local_vars='");
        }
        if (script.localVarsCount < 0) {
            addIssue(issues, field + ".localVarsCount", "Local variable count cannot be negative");
        }

        const bool validSourceKey = script.sourceKey.size() == 16
            && std::all_of(script.sourceKey.begin(), script.sourceKey.end(), [](unsigned char c) {
                return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
            });
        if (script.sourceAvailable && !script.sourceKey.empty()) {
            addIssue(issues, field + ".sourceKey", "Editable SSL scripts cannot have an imported source identity");
        } else if (!script.sourceAvailable && !validSourceKey) {
            addIssue(issues, field + ".sourceKey", "Compiled-only scripts require a 16-character lowercase hexadecimal source identity");
        }
    }

    return issues;
}

std::optional<FissionScriptProjectFiles> serializeFissionScriptProject(
    const ProjectDescriptor& descriptor,
    const FissionScriptProject& scriptProject,
    std::string* error)
{
    const auto issues = validateFissionScriptProject(descriptor, scriptProject);
    if (!issues.empty()) {
        setError(error, issues.front().field + ": " + issues.front().message);
        return std::nullopt;
    }

    const auto listPath = fissionScriptListRelativePath(descriptor.internalName);
    if (!listPath) {
        setError(error, "Could not determine the FISSION script-list output path");
        return std::nullopt;
    }

    std::ostringstream list;
    for (const FissionScriptDefinition& script : scriptProject.scripts) {
        list << script.name << ".int # " << script.description
             << " # local_vars=" << script.localVarsCount << '\n';
    }

    FissionScriptProjectFiles result;
    result.files.push_back({ *listPath, list.str() });
    if (error != nullptr) {
        error->clear();
    }
    return result;
}

} // namespace geck::project
