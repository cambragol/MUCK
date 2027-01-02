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

/// A project-owned FISSION Pip-Boy holodisk. The block key is a stable
/// message-block identity; the GVAR controls visibility. Body lines are
/// separated by newlines, with blank lines representing paragraph breaks.
/// MUCK generates the title at message offset 0, body entries from offset 1,
/// and FISSION's required **END-DISK** terminator.
struct FissionHolodiskDefinition {
    std::string blockKey;
    FissionGvarReference gvar;
    std::string title;
    std::string audio;
    std::string body;
};

/// FISSION head registration metadata. The assetName is a base name in
/// art/heads/heads.lst; its component FRMs use FISSION's animation suffixes:
/// the standard transition/phoneme files gn, ng, nb, bn, gp, np and bp.
/// The gv/bv extreme-reaction files are optional. Frame-zero fidget fallbacks
/// are needed only for a reaction group with no numbered fidgets. Dialogue
/// counts refer to consecutive fidget frames 1..3;
/// imports preserve all numbered components supported by FISSION.
/// This record generates the mod-specific heads list.
/// npcScript is a scripts.lst basename, not a path or a compiled filename.
/// backgroundGvar and staticBackground are symbolic authoring references; MUCK
/// resolves them to FISSION's runtime indices when generating the list.
struct FissionHeadDefinition {
    std::string assetName;
    int goodFidgetCount = 0;
    int neutralFidgetCount = 0;
    int badFidgetCount = 0;
    std::string npcScript;
    std::optional<FissionGvarReference> backgroundGvar;
    std::string staticBackground;
};

/// A project-owned background art registration. The asset lives at
/// art/backgrnd/<assetName>.frm and its stable index is derived from its name.
struct FissionBackgroundDefinition {
    std::string assetName;
};

struct FissionGameContentProject {
    std::vector<FissionGvarDefinition> gvars;
    std::vector<FissionQuestDefinition> quests;
    std::vector<FissionHolodiskDefinition> holodisks;
    std::vector<FissionHeadDefinition> heads;
    std::vector<FissionBackgroundDefinition> backgrounds;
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
    /// Returns false when an existing FISSION Pip-Boy message block already
    /// occupies this mod/key hash. Existing blocks owned by this project may
    /// be treated as available so edits can replace their own generated data.
    std::function<bool(std::string_view)> isPipboyBlockAvailable;
    /// Head script basenames must already resolve through FISSION's script registry.
    std::function<bool(std::string_view)> isScriptAvailable;
    /// Resolve a registered background asset name to its stable FISSION art index.
    std::function<std::optional<int>(std::string_view)> resolveBackgroundIndex;
    /// Confirms that a head asset is present in the project or an active mounted layer.
    std::function<bool(std::string_view)> isHeadAssetAvailable;
    /// Confirms that a background asset is present in the project or an active mounted layer.
    std::function<bool(std::string_view)> isBackgroundAssetAvailable;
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
[[nodiscard]] std::optional<std::string> fissionHolodiskProjectRelativePath(std::string_view modName);
[[nodiscard]] std::optional<std::string> fissionHolodiskMessagesProjectRelativePath(
    std::string_view modName, std::string_view blockKey);
[[nodiscard]] std::optional<std::string> fissionHeadListProjectRelativePath(std::string_view modName);
[[nodiscard]] std::optional<std::string> fissionBackgroundListProjectRelativePath(std::string_view modName);
[[nodiscard]] bool isValidFissionArtAssetName(std::string_view assetName) noexcept;

} // namespace geck::project
