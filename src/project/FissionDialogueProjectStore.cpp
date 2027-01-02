#include "project/FissionDialogueProjectStore.h"

#include "project/FissionScriptProject.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <nlohmann/json.hpp>
#include <system_error>
#include <utility>

namespace geck::project {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;

constexpr const char* kFormatId = "muck-fission-dialogue-project";
constexpr int kSchemaVersion = 1;
constexpr std::uintmax_t kMaximumMetadataBytes = 2 * 1024 * 1024;

void setError(std::string* error, std::string message)
{
    if (error != nullptr) *error = std::move(message);
}

std::optional<fs::path> metadataPath(const Project& project, std::string_view scriptName, std::string* error)
{
    if (!project.isFissionMod()) {
        setError(error, "Native dialogue projects are only available for FISSION mod projects");
        return std::nullopt;
    }
    if (!fissionScriptSourceRelativePath(scriptName)) {
        setError(error, "The dialogue script name is invalid");
        return std::nullopt;
    }
    const fs::path path = project.workspace().editorDataPath() / "fission_dialogue" / (std::string(scriptName) + ".json");
    if (!project.workspace().isSafeContentPath(path)) {
        setError(error, "FISSION dialogue metadata path is not safely contained in the project workspace: " + path.string());
        return std::nullopt;
    }
    return path;
}

std::string reactionName(FissionDialogueReaction reaction)
{
    switch (reaction) {
    case FissionDialogueReaction::Good: return "good";
    case FissionDialogueReaction::Neutral: return "neutral";
    case FissionDialogueReaction::Bad: return "bad";
    }
    return "neutral";
}

bool parseReaction(const Json& value, FissionDialogueReaction& reaction)
{
    if (!value.is_string()) return false;
    const std::string raw = value.get<std::string>();
    if (raw == "good") reaction = FissionDialogueReaction::Good;
    else if (raw == "neutral") reaction = FissionDialogueReaction::Neutral;
    else if (raw == "bad") reaction = FissionDialogueReaction::Bad;
    else return false;
    return true;
}

Json serialize(const FissionDialogueProject& dialogue)
{
    Json root = Json::object();
    root["format"] = kFormatId;
    root["schemaVersion"] = kSchemaVersion;
    root["scriptName"] = dialogue.scriptName;
    root["startNode"] = dialogue.startNode;
    root["nodes"] = Json::array();
    for (const FissionDialogueNode& node : dialogue.nodes) {
        Json nodeJson = Json::object();
        nodeJson["id"] = node.id;
        nodeJson["replyMessageId"] = node.replyMessageId;
        nodeJson["replyText"] = node.replyText;
        nodeJson["replyAudio"] = node.replyAudio;
        nodeJson["options"] = Json::array();
        for (const FissionDialogueOption& option : node.options) {
            Json optionJson = Json::object();
            optionJson["messageId"] = option.messageId;
            optionJson["text"] = option.text;
            optionJson["target"] = option.target;
            optionJson["targetIsProcedure"] = option.targetIsProcedure;
            optionJson["intelligence"] = option.intelligence;
            optionJson["reaction"] = reactionName(option.reaction);
            nodeJson["options"].push_back(std::move(optionJson));
        }
        root["nodes"].push_back(std::move(nodeJson));
    }
    return root;
}

bool readString(const Json& object, const char* key, std::string& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_string()) return false;
    value = it->get<std::string>();
    return true;
}

bool readInt(const Json& object, const char* key, int& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_number_integer()) return false;
    if (it->is_number_unsigned()) {
        const auto raw = it->get<std::uint64_t>();
        if (raw > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) return false;
        value = static_cast<int>(raw);
    } else {
        const auto raw = it->get<std::int64_t>();
        if (raw < std::numeric_limits<int>::min() || raw > std::numeric_limits<int>::max()) return false;
        value = static_cast<int>(raw);
    }
    return true;
}

bool readBool(const Json& object, const char* key, bool& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_boolean()) return false;
    value = it->get<bool>();
    return true;
}

bool deserialize(const Json& root, std::string_view expectedScript, FissionDialogueProject& result, std::string* error)
{
    if (!root.is_object()) {
        setError(error, "FISSION dialogue metadata must be a JSON object");
        return false;
    }
    const auto format = root.find("format");
    const auto version = root.find("schemaVersion");
    const auto nodes = root.find("nodes");
    int schemaVersion = 0;
    if (version != root.end() && version->is_number_integer()) {
        if (version->is_number_unsigned()) {
            const auto raw = version->get<std::uint64_t>();
            if (raw <= kSchemaVersion) schemaVersion = static_cast<int>(raw);
        } else {
            const auto raw = version->get<std::int64_t>();
            if (raw >= 0 && raw <= kSchemaVersion) schemaVersion = static_cast<int>(raw);
        }
    }
    if (format == root.end() || !format->is_string() || format->get<std::string>() != kFormatId
        || schemaVersion != kSchemaVersion || nodes == root.end() || !nodes->is_array()) {
        setError(error, "Unsupported or invalid FISSION dialogue metadata format");
        return false;
    }

    FissionDialogueProject parsed;
    if (!readString(root, "scriptName", parsed.scriptName)
        || !readString(root, "startNode", parsed.startNode)
        || parsed.scriptName != expectedScript) {
        setError(error, "FISSION dialogue metadata script identity does not match the requested script");
        return false;
    }
    if (nodes->size() > kFissionDialogueMaximumNodes) {
        setError(error, "FISSION dialogue metadata contains too many nodes");
        return false;
    }
    for (const Json& nodeJson : *nodes) {
        FissionDialogueNode node;
        if (!nodeJson.is_object()) {
            setError(error, "Invalid FISSION dialogue node in metadata");
            return false;
        }
        const auto options = nodeJson.find("options");
        if (options == nodeJson.end() || !options->is_array() || options->size() > kFissionDialogueMaximumOptionsPerNode
            || !readString(nodeJson, "id", node.id)
            || !readInt(nodeJson, "replyMessageId", node.replyMessageId)
            || !readString(nodeJson, "replyText", node.replyText)
            || !readString(nodeJson, "replyAudio", node.replyAudio)) {
            setError(error, "Invalid FISSION dialogue node in metadata");
            return false;
        }
        for (const Json& optionJson : *options) {
            FissionDialogueOption option;
            if (!optionJson.is_object()
                || !readInt(optionJson, "messageId", option.messageId)
                || !readString(optionJson, "text", option.text)
                || !readString(optionJson, "target", option.target)
                || !readBool(optionJson, "targetIsProcedure", option.targetIsProcedure)
                || !readInt(optionJson, "intelligence", option.intelligence)
                || !parseReaction(optionJson.value("reaction", Json()), option.reaction)) {
                setError(error, "Invalid FISSION dialogue option in metadata");
                return false;
            }
            node.options.push_back(std::move(option));
        }
        parsed.nodes.push_back(std::move(node));
    }

    const auto issues = validateFissionDialogueProject(parsed);
    if (!issues.empty()) {
        setError(error, issues.front().field + ": " + issues.front().message);
        return false;
    }
    result = std::move(parsed);
    return true;
}

bool writeAtomic(const fs::path& destination, const std::string& contents, std::string* error)
{
    std::error_code ec;
    fs::create_directories(destination.parent_path(), ec);
    if (ec) {
        setError(error, "Could not create the FISSION dialogue metadata directory: " + ec.message());
        return false;
    }
    const std::string id = generateProjectId();
    fs::path temporary = destination;
    temporary += ".tmp." + id;
    fs::path backup = destination;
    backup += ".bak." + id;
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            setError(error, "Could not create temporary FISSION dialogue metadata: " + temporary.string());
            return false;
        }
        output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        output.close();
        if (!output) {
            fs::remove(temporary, ec);
            setError(error, "Could not write temporary FISSION dialogue metadata: " + temporary.string());
            return false;
        }
    }

    ec.clear();
    const fs::file_status status = fs::symlink_status(destination, ec);
    const bool exists = !ec && status.type() != fs::file_type::not_found;
    if (ec == std::errc::no_such_file_or_directory) ec.clear();
    else if (ec) {
        fs::remove(temporary, ec);
        setError(error, "Could not inspect existing FISSION dialogue metadata: " + ec.message());
        return false;
    }
    if (exists && status.type() != fs::file_type::regular) {
        fs::remove(temporary, ec);
        setError(error, "FISSION dialogue metadata destination is not a regular file: " + destination.string());
        return false;
    }

    bool backedUp = false;
    if (exists) {
        fs::rename(destination, backup, ec);
        if (ec) {
            fs::remove(temporary, ec);
            setError(error, "Could not preserve previous FISSION dialogue metadata: " + ec.message());
            return false;
        }
        backedUp = true;
    }
    fs::rename(temporary, destination, ec);
    if (ec) {
        const std::string installError = ec.message();
        if (backedUp) {
            ec.clear();
            fs::rename(backup, destination, ec);
        }
        fs::remove(temporary, ec);
        setError(error, "Could not install FISSION dialogue metadata: " + installError);
        return false;
    }
    if (backedUp) fs::remove(backup, ec);
    if (error != nullptr) error->clear();
    return true;
}

} // namespace

std::optional<FissionDialogueProject> FissionDialogueProjectStore::load(
    const Project& project,
    std::string_view scriptName,
    std::string* error)
{
    const auto path = metadataPath(project, scriptName, error);
    if (!path) return std::nullopt;

    std::error_code ec;
    const fs::file_status status = fs::symlink_status(*path, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        if (error != nullptr) error->clear();
        return FissionDialogueProject{ std::string(scriptName), "start", {} };
    }
    if (ec || status.type() != fs::file_type::regular) {
        setError(error, "FISSION dialogue metadata must be a regular project file: " + path->string());
        return std::nullopt;
    }
    const auto size = fs::file_size(*path, ec);
    if (ec || size > kMaximumMetadataBytes) {
        setError(error, "FISSION dialogue metadata is unreadable or exceeds the 2 MiB size limit");
        return std::nullopt;
    }
    std::ifstream input(*path, std::ios::binary);
    if (!input) {
        setError(error, "Could not open FISSION dialogue metadata: " + path->string());
        return std::nullopt;
    }
    const std::string contents{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    if ((!input.eof() && input.fail()) || contents.size() > kMaximumMetadataBytes) {
        setError(error, "FISSION dialogue metadata could not be read or exceeds the 2 MiB size limit");
        return std::nullopt;
    }
    const Json root = Json::parse(contents, nullptr, false);
    if (root.is_discarded()) {
        setError(error, "FISSION dialogue metadata is not valid JSON: " + path->string());
        return std::nullopt;
    }
    FissionDialogueProject result;
    if (!deserialize(root, scriptName, result, error)) return std::nullopt;
    if (error != nullptr) error->clear();
    return result;
}

bool FissionDialogueProjectStore::save(
    const Project& project,
    const FissionDialogueProject& dialogue,
    std::string* error)
{
    const auto path = metadataPath(project, dialogue.scriptName, error);
    if (!path) return false;
    const auto issues = validateFissionDialogueProject(dialogue);
    if (!issues.empty()) {
        setError(error, issues.front().field + ": " + issues.front().message);
        return false;
    }
    const std::string contents = serialize(dialogue).dump(2) + "\n";
    if (contents.size() > kMaximumMetadataBytes) {
        setError(error, "FISSION dialogue metadata exceeds the 2 MiB size limit");
        return false;
    }
    if (!project.workspace().isSafeContentPath(*path)) {
        setError(error, "FISSION dialogue metadata path is not safely contained in the project workspace");
        return false;
    }
    return writeAtomic(*path, contents, error);
}

} // namespace geck::project
