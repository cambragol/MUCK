#include "project/FissionDialogueProject.h"

#include "format/msg/Msg.h"
#include "fission/FissionIds.h"
#include "project/FissionScriptProject.h"
#include "writer/msg/MsgSerializer.h"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <string_view>
#include <utility>

namespace geck::project {
namespace {

bool validIdentifier(std::string_view value, std::size_t maximumLength)
{
    if (value.empty() || value.size() > maximumLength) {
        return false;
    }
    const auto first = static_cast<unsigned char>(value.front());
    if (!((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z') || first == '_')) {
        return false;
    }
    return std::all_of(value.begin() + 1, value.end(), [](unsigned char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')
            || (ch >= '0' && ch <= '9') || ch == '_';
    });
}

bool validMessageField(std::string_view value, std::size_t maximumBytes, bool allowEmpty)
{
    if ((!allowEmpty && value.empty()) || value.size() > maximumBytes) {
        return false;
    }
    return value.find_first_of("{}\r\n") == std::string_view::npos
        && value.find('\0') == std::string_view::npos;
}

void addIssue(std::vector<FissionDialogueProjectIssue>& issues, std::string field, std::string message)
{
    issues.push_back({ std::move(field), std::move(message) });
}

int reactionValue(FissionDialogueReaction reaction)
{
    switch (reaction) {
    case FissionDialogueReaction::Good: return 49;
    case FissionDialogueReaction::Neutral: return 50;
    case FissionDialogueReaction::Bad: return 51;
    }
    return 50;
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (unsigned char ch : value) {
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        result.push_back(static_cast<char>(ch));
    }
    return result;
}

bool isEndTarget(std::string_view target)
{
    return lowerAscii(target) == "end";
}

bool validReaction(FissionDialogueReaction reaction)
{
    return reaction == FissionDialogueReaction::Good
        || reaction == FissionDialogueReaction::Neutral
        || reaction == FissionDialogueReaction::Bad;
}

std::string nodeProcedureName(std::string_view scriptName, std::string_view nodeId)
{
    return "muck_dialogue_" + std::string(scriptName) + "_" + std::string(nodeId);
}

std::string endProcedureName(std::string_view scriptName)
{
    return "muck_dialogue_" + std::string(scriptName) + "_end";
}

} // namespace

std::vector<FissionDialogueProjectIssue> validateFissionDialogueProject(
    const FissionDialogueProject& dialogue)
{
    std::vector<FissionDialogueProjectIssue> issues;
    if (!fissionScriptSourceRelativePath(dialogue.scriptName)) {
        addIssue(issues, "scriptName", "Dialogue must belong to a valid registered FISSION script name");
    }
    if (!validIdentifier(dialogue.startNode, 24)) {
        addIssue(issues, "startNode", "The start node must be a valid SSL identifier of at most 24 characters");
    }
    if (dialogue.nodes.empty()) {
        addIssue(issues, "nodes", "A dialogue needs at least one reply node");
        return issues;
    }
    if (dialogue.nodes.size() > kFissionDialogueMaximumNodes) {
        addIssue(issues, "nodes", "A dialogue cannot contain more than 256 reply nodes");
    }

    std::set<std::string> nodeIds;
    std::set<int> messageIds;
    for (std::size_t nodeIndex = 0; nodeIndex < dialogue.nodes.size(); ++nodeIndex) {
        const FissionDialogueNode& node = dialogue.nodes[nodeIndex];
        const std::string field = "nodes[" + std::to_string(nodeIndex) + "]";
        if (!validIdentifier(node.id, 24) || isEndTarget(node.id)) {
            addIssue(issues, field + ".id", "Node IDs must be valid SSL identifiers of at most 24 characters; 'end' is reserved");
        } else if (!nodeIds.emplace(lowerAscii(node.id)).second) {
            addIssue(issues, field + ".id", "Dialogue node IDs must be unique, ignoring case");
        }
        if (node.replyMessageId < 0 || !messageIds.emplace(node.replyMessageId).second) {
            addIssue(issues, field + ".replyMessageId", "Reply message IDs must be unique non-negative integers");
        }
        if (!validMessageField(node.replyText, 1023, false)) {
            addIssue(issues, field + ".replyText", "Reply text must be 1-1023 bytes on one line and cannot contain braces");
        }
        if (!validMessageField(node.replyAudio, 255, true)) {
            addIssue(issues, field + ".replyAudio", "Voice asset names must be at most 255 bytes and cannot contain braces or line breaks");
        }
        if (node.options.size() > kFissionDialogueMaximumOptionsPerNode) {
            addIssue(issues, field + ".options", "A reply node cannot contain more than FISSION's 30 dialogue options");
        }
        for (std::size_t optionIndex = 0; optionIndex < node.options.size(); ++optionIndex) {
            const FissionDialogueOption& option = node.options[optionIndex];
            const std::string optionField = field + ".options[" + std::to_string(optionIndex) + "]";
            if (option.messageId < 0 || !messageIds.emplace(option.messageId).second) {
                addIssue(issues, optionField + ".messageId", "Option message IDs must be unique non-negative integers");
            }
            if (!validMessageField(option.text, 1023, false)) {
                addIssue(issues, optionField + ".text", "Option text must be 1-1023 bytes on one line and cannot contain braces");
            }
            if (option.intelligence < -10 || option.intelligence > 10) {
                addIssue(issues, optionField + ".intelligence", "Intelligence must be between -10 and 10");
            }
            if (!validReaction(option.reaction)) {
                addIssue(issues, optionField + ".reaction", "Dialogue reaction must be good, neutral or bad");
            }
            if (option.targetIsProcedure) {
                if (!validIdentifier(option.target, 63)) {
                    addIssue(issues, optionField + ".target", "External targets must be valid SSL procedure identifiers");
                }
            } else if (!isEndTarget(option.target) && !validIdentifier(option.target, 24)) {
                addIssue(issues, optionField + ".target", "Option targets must name a dialogue node or the reserved 'end' target");
            }
        }
    }

    if (!nodeIds.contains(lowerAscii(dialogue.startNode))) {
        addIssue(issues, "startNode", "The start node does not exist in this dialogue");
    }
    for (std::size_t nodeIndex = 0; nodeIndex < dialogue.nodes.size(); ++nodeIndex) {
        const FissionDialogueNode& node = dialogue.nodes[nodeIndex];
        for (std::size_t optionIndex = 0; optionIndex < node.options.size(); ++optionIndex) {
            const FissionDialogueOption& option = node.options[optionIndex];
            if (!option.targetIsProcedure && !isEndTarget(option.target)
                && !nodeIds.contains(lowerAscii(option.target))) {
                addIssue(issues,
                    "nodes[" + std::to_string(nodeIndex) + "].options[" + std::to_string(optionIndex) + "].target",
                    "Option target does not exist in this dialogue");
            }
        }
    }
    return issues;
}

std::optional<FissionDialogueProjectFiles> serializeFissionDialogueProject(
    const FissionDialogueProject& dialogue,
    int scriptProgramIndex,
    std::string* error)
{
    const auto issues = validateFissionDialogueProject(dialogue);
    if (!issues.empty()) {
        if (error != nullptr) *error = issues.front().field + ": " + issues.front().message;
        return std::nullopt;
    }
    if (scriptProgramIndex < 0 || scriptProgramIndex >= fission::MOD_SCRIPT_MAX) {
        if (error != nullptr) *error = "FISSION dialogue script program index must be in the range 0-4095";
        return std::nullopt;
    }

    const int messageListId = scriptProgramIndex + 1;
    std::map<int, Msg::Message> messages;
    for (const FissionDialogueNode& node : dialogue.nodes) {
        messages.emplace(node.replyMessageId, Msg::Message{ node.replyMessageId, node.replyAudio, node.replyText });
        for (const FissionDialogueOption& option : node.options) {
            messages.emplace(option.messageId, Msg::Message{ option.messageId, {}, option.text });
        }
    }
    const std::string messagePath = "text/english/dialog/" + dialogue.scriptName + ".msg";
    const Msg messageFile(messagePath, std::move(messages));

    const auto startNode = std::find_if(dialogue.nodes.begin(), dialogue.nodes.end(), [&dialogue](const auto& node) {
        return lowerAscii(node.id) == lowerAscii(dialogue.startNode);
    });
    const std::string talkName = fissionDialogueTalkProcedureName(dialogue.scriptName);
    const std::string endName = endProcedureName(dialogue.scriptName);
    std::ostringstream ssl;
    ssl << "// Generated by MUCK. Edit the dialogue in MUCK; keep custom script logic in the main .ssl file.\n";
    ssl << "// Include this file from scripts/" << dialogue.scriptName << ".ssl.\n\n";
    ssl << "procedure " << talkName << ";\n";
    ssl << "procedure " << endName << ";\n";
    for (const FissionDialogueNode& node : dialogue.nodes) {
        ssl << "procedure " << nodeProcedureName(dialogue.scriptName, node.id) << ";\n";
    }
    ssl << "\nprocedure " << talkName << " begin\n";
    ssl << "    start_gdialog(" << messageListId << ", self_obj, 4, -1, -1);\n";
    ssl << "    gsay_start;\n";
    ssl << "    call " << nodeProcedureName(dialogue.scriptName, startNode->id) << ";\n";
    ssl << "    gsay_end;\n";
    ssl << "    end_dialogue;\n";
    ssl << "end\n\n";
    ssl << "procedure " << endName << " begin\n";
    ssl << "    end_dialogue;\n";
    ssl << "end\n\n";

    for (const FissionDialogueNode& node : dialogue.nodes) {
        ssl << "procedure " << nodeProcedureName(dialogue.scriptName, node.id) << " begin\n";
        ssl << "    gsay_reply(" << messageListId << ", " << node.replyMessageId << ");\n";
        for (const FissionDialogueOption& option : node.options) {
            std::string targetName;
            if (option.targetIsProcedure) {
                targetName = option.target;
            } else if (isEndTarget(option.target)) {
                targetName = endName;
            } else {
                const auto targetNode = std::find_if(dialogue.nodes.begin(), dialogue.nodes.end(), [&option](const auto& candidate) {
                    return lowerAscii(candidate.id) == lowerAscii(option.target);
                });
                targetName = nodeProcedureName(dialogue.scriptName, targetNode->id);
            }
            if (option.intelligence == 0) {
                ssl << "    gsay_option(" << messageListId << ", " << option.messageId << ", "
                    << targetName << ", " << reactionValue(option.reaction) << ");\n";
            } else {
                ssl << "    giq_option(" << option.intelligence << ", " << messageListId << ", "
                    << option.messageId << ", " << targetName << ", " << reactionValue(option.reaction) << ");\n";
            }
        }
        ssl << "end\n\n";
    }

    FissionDialogueProjectFiles result;
    result.files.push_back({ messagePath, writer::serializeMsg(messageFile) });
    result.files.push_back({ "scripts/" + dialogue.scriptName + "_dialogue.ssl", ssl.str() });
    if (error != nullptr) error->clear();
    return result;
}

std::string fissionDialogueTalkProcedureName(std::string_view scriptName)
{
    if (!fissionScriptSourceRelativePath(scriptName)) return {};
    return "muck_dialogue_" + std::string(scriptName) + "_talk";
}

std::string fissionDialogueIncludeDirective(std::string_view scriptName)
{
    if (!fissionScriptSourceRelativePath(scriptName)) return {};
    return "#include \"" + std::string(scriptName) + "_dialogue.ssl\"";
}

} // namespace geck::project
