#pragma once

#include "project/ProjectDescriptor.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::project {

/// One project-owned FISSION script registration. Editable scripts have
/// scripts/<name>.ssl source; imported compiled-only entries have only the
/// opaque scripts/<name>.int program that FISSION loads.
struct FissionScriptDefinition {
    std::string name;
    std::string description;
    int localVarsCount = 0;
    // Imported compiled-only dependencies have no editable SSL source. They are
    // still registered with FISSION through their opaque .int program.
    bool sourceAvailable = true;
    // Stable identity of the external compiled program, used to deduplicate imports.
    std::string sourceKey;
};

/// Ordered scripts authored by one FISSION mod. Order is preserved in the
/// generated scripts_<mod>.lst file and therefore determines the winner if
/// two entries inside that file hash to the same runtime slot.
struct FissionScriptProject {
    std::vector<FissionScriptDefinition> scripts;
};

struct FissionScriptProjectIssue {
    enum class Severity {
        Error,
        Warning,
    };

    Severity severity = Severity::Error;
    std::string field;
    std::string message;
};

struct FissionScriptProjectFile {
    std::string relativePath;
    std::string contents;
};

struct FissionScriptProjectFiles {
    std::vector<FissionScriptProjectFile> files;
};

/// Validate script definitions and, when the target's vanilla scripts.lst
/// line count is known, detect the same hashed-slot collisions as FISSION.
/// Pass nullopt when validating project data without mounted target resources.
[[nodiscard]] std::vector<FissionScriptProjectIssue> validateFissionScriptProject(
    const ProjectDescriptor& descriptor,
    const FissionScriptProject& scriptProject,
    std::optional<int> vanillaScriptCount = std::nullopt);

/// Resolve a mod script's runtime program index using FISSION's own algorithm.
/// Returns nullopt for an invalid name or an unavailable vanilla slot count.
[[nodiscard]] std::optional<int> fissionScriptIndex(
    std::string_view scriptName,
    int vanillaScriptCount) noexcept;

/// Resolve the raw native PRO SID field used by FISSION for Critter dialogue.
/// PRO SIDs contain the zero-based program index directly (not a packed map SID);
/// 0xFFFFFFFF is the no-script sentinel and values outside FISSION's 4096 slots are invalid.
[[nodiscard]] std::optional<int> fissionScriptProgramIndexFromProtoSid(std::uint32_t sid) noexcept;

/// Generate the mod's scripts/scripts_<internalName>.lst registration file.
/// Source and compiled program files are intentionally not generated here.
[[nodiscard]] std::optional<FissionScriptProjectFiles> serializeFissionScriptProject(
    const ProjectDescriptor& descriptor,
    const FissionScriptProject& scriptProject,
    std::string* error = nullptr);

/// Canonical project-relative paths for a script source, compiled program,
/// and the mod's generated registration list.
[[nodiscard]] std::optional<std::string> fissionScriptSourceRelativePath(std::string_view scriptName);
[[nodiscard]] std::optional<std::string> fissionScriptProgramRelativePath(std::string_view scriptName);
[[nodiscard]] std::optional<std::string> fissionScriptListRelativePath(std::string_view modName);

} // namespace geck::project
