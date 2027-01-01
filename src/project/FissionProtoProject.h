#pragma once

#include "project/ProjectDescriptor.h"

#include <cstdint>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::project {

/// Legacy values read from older MUCK project metadata. They are materialized
/// into the project-owned .pro file when the project object manager opens.
/// New authoring never writes or emits FISSION prototype-list overrides.
struct FissionProtoLegacyProperties {
    std::optional<int> fid;
    std::optional<int> inventoryFid;
    std::optional<int> aiPacket;
    std::optional<int> script;
    std::optional<int> maleFid;
    std::optional<int> femaleFid;
};

/// Object category in the FISSION project model. Values correspond to the
/// six categories used by the runtime, without depending on the PRO reader.
enum class FissionProtoType : std::uint8_t {
    Item,
    Critter,
    Scenery,
    Wall,
    Tile,
    Misc,
};

/// One prototype used by a FISSION mod. protoName is the stable filename stem
/// and input to FISSION's generated PID; displayName and description are the
/// user-facing text supplied through the mod's prototype message file.
struct FissionProtoScriptOmission {
    /// Zero-based source FISSION scripts.lst index from the external prototype.
    std::uint32_t sourceIndex = 0;
    /// Registered source script basename, empty when the source registry could not resolve it.
    std::string sourceName;
    /// True when exactly one readable SSL source was found, even though it was not imported.
    bool sourceAvailable = false;
    /// Why the source script was omitted from the adopted prototype.
    std::string reason;
};

struct FissionProtoDefinition {
    FissionProtoType type = FissionProtoType::Item;
    std::string protoName;
    std::string displayName;
    std::string description;
    /// Stable MUCK-only identity for an adopted external source. Empty for hand-authored protos.
    std::string sourceKey;
    /// Present when the source prototype's script was deliberately omitted during adoption.
    std::optional<FissionProtoScriptOmission> omittedScript;
    FissionProtoLegacyProperties legacyProperties; // Read only from pre-v4 metadata during migration.
};

/// Ordered prototype definitions for one FISSION project. Order within each
/// object type determines the prototype's paired name/description message IDs.
struct FissionProtoProject {
    std::vector<FissionProtoDefinition> prototypes;
    /// True when loaded from a pre-v4 MUCK metadata file. Not serialized.
    bool needsLegacyMigration = false;
};

struct FissionProtoProjectIssue {
    enum class Severity {
        Error,
        Warning,
    };

    Severity severity = Severity::Error;
    std::string field;
    std::string message;
};

struct FissionProtoProjectFile {
    std::string relativePath;
    std::string contents;
};

struct FissionProtoProjectFiles {
    std::vector<FissionProtoProjectFile> files;
};

/// Validate prototype names, message text, FISSION's per-type message capacity
/// and project-owned prototype definitions.
[[nodiscard]] std::vector<FissionProtoProjectIssue> validateFissionProtoProject(
    const ProjectDescriptor& descriptor,
    const FissionProtoProject& protoProject);

/// Generate all six FISSION prototype lists and their six message files.
/// Empty type lists are emitted too, so deleting the last prototype of a type
/// cleanly removes stale registrations on the next save.
[[nodiscard]] std::optional<FissionProtoProjectFiles> serializeFissionProtoProject(
    const ProjectDescriptor& descriptor,
    const FissionProtoProject& protoProject,
    std::string* error = nullptr);

/// Canonical project-relative paths for a prototype and its type-specific list
/// and message files. Names are validated by the corresponding project validator.
[[nodiscard]] std::optional<std::string> fissionProtoRelativePath(
    FissionProtoType type,
    std::string_view protoName);

/// Convert a source .pro filename stem into a valid FISSION prototype name.
/// Valid original names are preserved exactly; unsupported characters become underscores.
[[nodiscard]] std::string makeFissionProtoName(std::string_view sourceStem);
[[nodiscard]] std::optional<std::string> fissionProtoListRelativePath(
    std::string_view modName,
    FissionProtoType type);
[[nodiscard]] std::optional<std::string> fissionProtoMessagesRelativePath(
    std::string_view modName,
    FissionProtoType type);

} // namespace geck::project
