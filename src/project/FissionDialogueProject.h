#pragma once

#include "project/ProjectDescriptor.h"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::project {

inline constexpr std::size_t kFissionDialogueMaximumNodes = 256;
inline constexpr std::size_t kFissionDialogueMaximumOptionsPerNode = 30;

enum class FissionDialogueReaction {
    Good,
    Neutral,
    Bad,
};

/// One player-visible option in a native FISSION dialogue node.
struct FissionDialogueOption {
    int messageId = -1;
    std::string text;
    /// A node ID, the reserved value "end", or an external SSL procedure.
    std::string target;
    bool targetIsProcedure = false;
    /// 0 is always visible, positive is a normal-intelligence threshold,
    /// negative is the matching low-intelligence threshold (for example -3).
    int intelligence = 4;
    FissionDialogueReaction reaction = FissionDialogueReaction::Neutral;
};

/// What an NPC says at one point in a conversation and the choices it offers.
struct FissionDialogueNode {
    std::string id;
    int replyMessageId = -1;
    std::string replyText;
    std::string replyAudio;
    std::vector<FissionDialogueOption> options;
};

/// Visual dialogue authored for one registered FISSION script.
/// The model is stored as MUCK metadata; runtime output is a .msg file and
/// a separate SSL include. The original scripts/<name>.ssl is never rewritten.
struct FissionDialogueProject {
    std::string scriptName;
    std::string startNode;
    std::vector<FissionDialogueNode> nodes;
};

struct FissionDialogueProjectIssue {
    std::string field;
    std::string message;
};

struct FissionDialogueProjectFile {
    std::string relativePath;
    std::string contents;
};

struct FissionDialogueProjectFiles {
    std::vector<FissionDialogueProjectFile> files;
};

[[nodiscard]] std::vector<FissionDialogueProjectIssue> validateFissionDialogueProject(
    const FissionDialogueProject& dialogue);

/// Generate the native text/english/dialog/<script>.msg and scripts/<script>_dialogue.ssl
/// files. FISSION addresses a script's dialogue message list as its zero-based
/// program index + 1.
[[nodiscard]] std::optional<FissionDialogueProjectFiles> serializeFissionDialogueProject(
    const FissionDialogueProject& dialogue,
    int scriptProgramIndex,
    std::string* error = nullptr);

[[nodiscard]] std::string fissionDialogueTalkProcedureName(std::string_view scriptName);
[[nodiscard]] std::string fissionDialogueIncludeDirective(std::string_view scriptName);

} // namespace geck::project
