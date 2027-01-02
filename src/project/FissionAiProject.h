#pragma once

#include "project/ProjectDescriptor.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::project {

/// One project-owned FISSION combat AI section. The complete field map is
/// retained so copying an existing packet does not discard engine settings.
struct FissionAiPacketDefinition {
    std::string name;
    std::map<std::string, std::string> fields;
};

struct FissionAiProject {
    std::vector<FissionAiPacketDefinition> packets;
};

struct FissionAiProjectIssue {
    std::string field;
    std::string message;
};

struct FissionAiProjectFile {
    std::string relativePath;
    std::string contents;
};

struct FissionAiProjectFiles {
    std::vector<FissionAiProjectFile> files;
};

/// Runtime packet number assigned by FISSION to this mod's section name.
[[nodiscard]] int fissionAiPacketNumber(
    std::string_view modName,
    std::string_view packetName) noexcept;

/// Canonical runtime path for the project's combat-AI configuration.
[[nodiscard]] std::optional<std::string> fissionAiProjectRelativePath(
    std::string_view modName);

[[nodiscard]] std::vector<FissionAiProjectIssue> validateFissionAiProject(
    const ProjectDescriptor& descriptor,
    const FissionAiProject& aiProject);

[[nodiscard]] std::optional<FissionAiProjectFiles> serializeFissionAiProject(
    const ProjectDescriptor& descriptor,
    const FissionAiProject& aiProject,
    std::string* error = nullptr);

} // namespace geck::project
