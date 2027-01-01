#pragma once

#include "project/ProjectDescriptor.h"

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::project {

/// A project-owned FISSION GVAR definition. FISSION derives its runtime index
/// from the mod name and symbol; the index is never authored or persisted here.
struct FissionGvarDefinition {
    std::string symbol;
    int initialValue = 0;
    std::string notes;
};

/// A symbolic quest GVAR reference. Vanilla variables are identified by their
/// stable base-game index; mod variables are identified by owning mod + symbol.
struct FissionGvarReference {
    bool vanilla = false;
    int vanillaIndex = -1;
    std::string modName;
    std::string symbol;
};

/// A project-owned Pip-Boy quest. `offset` is the stable 0-99 message-block
/// offset and quest-slot hash input. Area and GVAR identities remain symbolic.
struct FissionQuestDefinition {
    int offset = 0;
    std::string areaName; // Symbolic FISSION area name, resolved to its runtime areaId.
    FissionGvarReference gvar;
    int displayThreshold = 0;
    int completedThreshold = 1;
    std::string description;
    std::string audio;
};

struct FissionGameContentProject {
    std::vector<FissionGvarDefinition> gvars;
    std::vector<FissionQuestDefinition> quests;
};

struct FissionGameContentProjectIssue {
    std::string field;
    std::string message;
};

struct FissionGameContentProjectFile {
    std::string relativePath;
    std::string contents;
};

struct FissionGameContentProjectFiles {
    std::vector<FissionGameContentProjectFile> files;
};

/// Runtime IDs are resolved at generation time from the active FISSION
/// registries. This deliberately keeps hashed numbers out of authoring data.
struct FissionGameContentResolveContext {
    std::function<std::optional<int>(const FissionGvarReference&)> resolveGvarIndex;
    std::function<std::optional<int>(std::string_view)> resolveAreaId;
};

[[nodiscard]] bool isValidFissionGvarSymbol(std::string_view symbol) noexcept;
[[nodiscard]] std::string fissionGvarReferenceKey(const FissionGvarReference& reference);

[[nodiscard]] std::vector<FissionGameContentProjectIssue> validateFissionGameContentProject(
    const ProjectDescriptor& descriptor,
    const FissionGameContentProject& content);

[[nodiscard]] std::optional<FissionGameContentProjectFiles> serializeFissionGameContentProject(
    const ProjectDescriptor& descriptor,
    const FissionGameContentProject& content,
    const FissionGameContentResolveContext& resolver,
    std::string* error = nullptr);

[[nodiscard]] std::optional<std::string> fissionGvarProjectRelativePath(std::string_view modName);
[[nodiscard]] std::optional<std::string> fissionQuestProjectRelativePath(std::string_view modName);
[[nodiscard]] std::optional<std::string> fissionQuestMessagesProjectRelativePath(std::string_view modName);

} // namespace geck::project
