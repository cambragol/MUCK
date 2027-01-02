#include "project/FissionGameContentProjectStore.h"

#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace geck::project {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;

constexpr const char* kFormatId = "muck-fission-game-content-project";
constexpr unsigned kSchemaVersion = 3;

struct StoredProjectMetadata {
    FissionGameContentProject content;
    std::vector<FissionGameContentProjectFile> generatedOutputs;
    unsigned schemaVersion = 0;
};

void setError(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
}

bool readString(const Json& object, const char* key, std::string& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_string()) {
        return false;
    }
    value = it->get<std::string>();
    return true;
}

bool readInt(const Json& object, const char* key, int& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_number_integer()) {
        return false;
    }
    if (it->is_number_unsigned()) {
        const std::uint64_t raw = it->get<std::uint64_t>();
        if (raw > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
            return false;
        }
        value = static_cast<int>(raw);
        return true;
    }
    const std::int64_t raw = it->get<std::int64_t>();
    if (raw < std::numeric_limits<int>::min() || raw > std::numeric_limits<int>::max()) {
        return false;
    }
    value = static_cast<int>(raw);
    return true;
}

bool readBool(const Json& object, const char* key, bool& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_boolean()) {
        return false;
    }
    value = it->get<bool>();
    return true;
}

Json serializeProject(
    const FissionGameContentProject& content,
    const std::vector<FissionGameContentProjectFile>& generatedOutputs)
{
    Json root = Json::object();
    root["format"] = kFormatId;
    root["schemaVersion"] = kSchemaVersion;
    root["gvars"] = Json::array();
    root["quests"] = Json::array();
    root["holodisks"] = Json::array();
    root["heads"] = Json::array();
    root["backgrounds"] = Json::array();

    for (const FissionGvarDefinition& gvar : content.gvars) {
        Json item = Json::object();
        item["symbol"] = gvar.symbol;
        item["initialValue"] = gvar.initialValue;
        item["notes"] = gvar.notes;
        root["gvars"].push_back(std::move(item));
    }
    for (const FissionQuestDefinition& quest : content.quests) {
        Json item = Json::object();
        item["offset"] = quest.offset;
        item["areaName"] = quest.areaName;
        item["gvar"] = Json::object({
            { "vanilla", quest.gvar.vanilla },
            { "vanillaIndex", quest.gvar.vanillaIndex },
            { "modName", quest.gvar.modName },
            { "symbol", quest.gvar.symbol },
        });
        item["displayThreshold"] = quest.displayThreshold;
        item["completedThreshold"] = quest.completedThreshold;
        item["description"] = quest.description;
        item["audio"] = quest.audio;
        root["quests"].push_back(std::move(item));
    }
    for (const FissionHolodiskDefinition& holodisk : content.holodisks) {
        Json item = Json::object();
        item["blockKey"] = holodisk.blockKey;
        item["gvar"] = Json::object({
            { "vanilla", holodisk.gvar.vanilla },
            { "vanillaIndex", holodisk.gvar.vanillaIndex },
            { "modName", holodisk.gvar.modName },
            { "symbol", holodisk.gvar.symbol },
        });
        item["title"] = holodisk.title;
        item["audio"] = holodisk.audio;
        item["body"] = holodisk.body;
        root["holodisks"].push_back(std::move(item));
    }
    for (const FissionHeadDefinition& head : content.heads) {
        Json item = Json::object();
        item["assetName"] = head.assetName;
        item["goodFidgetCount"] = head.goodFidgetCount;
        item["neutralFidgetCount"] = head.neutralFidgetCount;
        item["badFidgetCount"] = head.badFidgetCount;
        item["npcScript"] = head.npcScript;
        item["backgroundGvar"] = Json::object();
        if (head.backgroundGvar) {
            item["backgroundGvar"] = Json::object({
                { "vanilla", head.backgroundGvar->vanilla },
                { "vanillaIndex", head.backgroundGvar->vanillaIndex },
                { "modName", head.backgroundGvar->modName },
                { "symbol", head.backgroundGvar->symbol },
            });
        }
        item["staticBackground"] = head.staticBackground;
        root["heads"].push_back(std::move(item));
    }
    for (const FissionBackgroundDefinition& background : content.backgrounds) {
        root["backgrounds"].push_back(Json::object({ { "assetName", background.assetName } }));
    }
    root["generatedOutputs"] = Json::array();
    for (const FissionGameContentProjectFile& output : generatedOutputs) {
        root["generatedOutputs"].push_back(Json::object({
            { "relativePath", output.relativePath },
            { "contents", output.contents },
        }));
    }
    return root;
}

bool deserializeProject(
    const Json& root,
    FissionGameContentProject& result,
    std::vector<FissionGameContentProjectFile>& generatedOutputs,
    unsigned& schemaVersion,
    std::string* error)
{
    if (!root.is_object()) {
        setError(error, "FISSION game-content metadata must be a JSON object");
        return false;
    }
    const auto format = root.find("format");
    const auto version = root.find("schemaVersion");
    const auto gvars = root.find("gvars");
    const auto quests = root.find("quests");
    const auto holodisks = root.find("holodisks");
    const auto heads = root.find("heads");
    const auto backgrounds = root.find("backgrounds");
    const auto outputs = root.find("generatedOutputs");
    const bool supportedVersion = version != root.end() && version->is_number_integer()
        && version->get<int>() >= 1 && version->get<int>() <= static_cast<int>(kSchemaVersion);
    if (format == root.end() || !format->is_string() || format->get<std::string>() != kFormatId
        || !supportedVersion
        || gvars == root.end() || !gvars->is_array()
        || quests == root.end() || !quests->is_array()
        || outputs == root.end() || !outputs->is_array()
        || (version->get<int>() >= 2 && (holodisks == root.end() || !holodisks->is_array()))
        || (version->get<int>() >= 3 && (heads == root.end() || !heads->is_array()
            || backgrounds == root.end() || !backgrounds->is_array()))) {
        setError(error, "Unsupported or invalid FISSION game-content project metadata format");
        return false;
    }

    FissionGameContentProject parsed;
    for (const Json& item : *gvars) {
        if (!item.is_object()) {
            setError(error, "Invalid GVAR definition in FISSION game-content metadata");
            return false;
        }
        FissionGvarDefinition definition;
        if (!readString(item, "symbol", definition.symbol)
            || !readInt(item, "initialValue", definition.initialValue)
            || !readString(item, "notes", definition.notes)) {
            setError(error, "Invalid GVAR definition fields in FISSION game-content metadata");
            return false;
        }
        parsed.gvars.push_back(std::move(definition));
    }

    for (const Json& item : *quests) {
        if (!item.is_object()) {
            setError(error, "Invalid Quest definition in FISSION game-content metadata");
            return false;
        }
        FissionQuestDefinition quest;
        const auto gvar = item.find("gvar");
        if (!readInt(item, "offset", quest.offset)
            || !readString(item, "areaName", quest.areaName)
            || gvar == item.end() || !gvar->is_object()
            || !readBool(*gvar, "vanilla", quest.gvar.vanilla)
            || !readInt(*gvar, "vanillaIndex", quest.gvar.vanillaIndex)
            || !readString(*gvar, "modName", quest.gvar.modName)
            || !readString(*gvar, "symbol", quest.gvar.symbol)
            || !readInt(item, "displayThreshold", quest.displayThreshold)
            || !readInt(item, "completedThreshold", quest.completedThreshold)
            || !readString(item, "description", quest.description)
            || !readString(item, "audio", quest.audio)) {
            setError(error, "Invalid Quest definition fields in FISSION game-content metadata");
            return false;
        }
        parsed.quests.push_back(std::move(quest));
    }

    if (version->get<int>() >= 2) {
        for (const Json& item : *holodisks) {
            if (!item.is_object()) {
                setError(error, "Invalid holodisk definition in FISSION game-content metadata");
                return false;
            }
            FissionHolodiskDefinition holodisk;
            const auto gvar = item.find("gvar");
            if (!readString(item, "blockKey", holodisk.blockKey)
                || gvar == item.end() || !gvar->is_object()
                || !readBool(*gvar, "vanilla", holodisk.gvar.vanilla)
                || !readInt(*gvar, "vanillaIndex", holodisk.gvar.vanillaIndex)
                || !readString(*gvar, "modName", holodisk.gvar.modName)
                || !readString(*gvar, "symbol", holodisk.gvar.symbol)
                || !readString(item, "title", holodisk.title)
                || !readString(item, "audio", holodisk.audio)
                || !readString(item, "body", holodisk.body)) {
                setError(error, "Invalid holodisk definition fields in FISSION game-content metadata");
                return false;
            }
            parsed.holodisks.push_back(std::move(holodisk));
        }
    }
    if (version->get<int>() >= 3) {
        for (const Json& item : *heads) {
            if (!item.is_object()) {
                setError(error, "Invalid head definition in FISSION game-content metadata");
                return false;
            }
            FissionHeadDefinition head;
            if (!readString(item, "assetName", head.assetName)
                || !readInt(item, "goodFidgetCount", head.goodFidgetCount)
                || !readInt(item, "neutralFidgetCount", head.neutralFidgetCount)
                || !readInt(item, "badFidgetCount", head.badFidgetCount)
                || !readString(item, "npcScript", head.npcScript)
                || !readString(item, "staticBackground", head.staticBackground)) {
                setError(error, "Invalid head definition fields in FISSION game-content metadata");
                return false;
            }
            const auto backgroundGvar = item.find("backgroundGvar");
            if (backgroundGvar == item.end() || !backgroundGvar->is_object()) {
                setError(error, "Invalid head background GVAR in FISSION game-content metadata");
                return false;
            }
            if (!backgroundGvar->empty()) {
                FissionGvarReference reference;
                if (!readBool(*backgroundGvar, "vanilla", reference.vanilla)
                    || !readInt(*backgroundGvar, "vanillaIndex", reference.vanillaIndex)
                    || !readString(*backgroundGvar, "modName", reference.modName)
                    || !readString(*backgroundGvar, "symbol", reference.symbol)) {
                    setError(error, "Invalid head background GVAR reference fields in FISSION game-content metadata");
                    return false;
                }
                head.backgroundGvar = std::move(reference);
            }
            parsed.heads.push_back(std::move(head));
        }
        for (const Json& item : *backgrounds) {
            if (!item.is_object()) {
                setError(error, "Invalid background definition in FISSION game-content metadata");
                return false;
            }
            FissionBackgroundDefinition background;
            if (!readString(item, "assetName", background.assetName)) {
                setError(error, "Invalid background definition fields in FISSION game-content metadata");
                return false;
            }
            parsed.backgrounds.push_back(std::move(background));
        }
    }

    std::vector<FissionGameContentProjectFile> parsedOutputs;
    std::unordered_set<std::string> outputPaths;
    for (const Json& item : *outputs) {
        if (!item.is_object()) {
            setError(error, "Invalid generated output snapshot in FISSION game-content metadata");
            return false;
        }
        FissionGameContentProjectFile output;
        if (!readString(item, "relativePath", output.relativePath)
            || !readString(item, "contents", output.contents)
            || output.relativePath.empty()
            || !outputPaths.emplace(output.relativePath).second) {
            setError(error, "Invalid or duplicate generated output snapshot in FISSION game-content metadata");
            return false;
        }
        parsedOutputs.push_back(std::move(output));
    }

    result = std::move(parsed);
    generatedOutputs = std::move(parsedOutputs);
    schemaVersion = static_cast<unsigned>(version->get<int>());
    return true;
}

struct PendingWrite {
    fs::path destination;
    fs::path temporary;
    fs::path backup;
    std::string contents;
    bool backedUp = false;
    bool installed = false;
    bool removeOnly = false;
};

bool writeAll(std::vector<PendingWrite>& writes, std::string* error)
{
    const auto cleanupTemps = [&writes]() {
        for (const PendingWrite& write : writes) {
            std::error_code ec;
            fs::remove(write.temporary, ec);
        }
    };
    for (PendingWrite& write : writes) {
        if (write.removeOnly) {
            continue;
        }
        std::error_code ec;
        fs::create_directories(write.destination.parent_path(), ec);
        if (ec) {
            cleanupTemps();
            setError(error, "Could not create output directory for '" + write.destination.string() + "': " + ec.message());
            return false;
        }
        std::ofstream output(write.temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            cleanupTemps();
            setError(error, "Could not create temporary project file: " + write.temporary.string());
            return false;
        }
        output.write(write.contents.data(), static_cast<std::streamsize>(write.contents.size()));
        output.close();
        if (!output) {
            cleanupTemps();
            setError(error, "Could not write temporary project file: " + write.temporary.string());
            return false;
        }
    }

    const auto rollback = [&writes]() {
        for (auto it = writes.rbegin(); it != writes.rend(); ++it) {
            std::error_code ec;
            if (it->installed) {
                fs::remove(it->destination, ec);
            }
            if (it->backedUp) {
                ec.clear();
                fs::rename(it->backup, it->destination, ec);
            }
            ec.clear();
            fs::remove(it->temporary, ec);
        }
    };

    for (PendingWrite& write : writes) {
        std::error_code ec;
        const fs::file_status status = fs::symlink_status(write.destination, ec);
        const bool exists = !ec && status.type() != fs::file_type::not_found;
        if (ec == std::errc::no_such_file_or_directory) {
            ec.clear();
        } else if (ec) {
            setError(error, "Could not inspect existing project file '" + write.destination.string() + "': " + ec.message());
            rollback();
            return false;
        }
        if (exists) {
            if (status.type() != fs::file_type::regular) {
                setError(error, "Existing project output is not a regular file: " + write.destination.string());
                rollback();
                return false;
            }
            fs::rename(write.destination, write.backup, ec);
            if (ec) {
                setError(error, "Could not protect existing project output '" + write.destination.string() + "': " + ec.message());
                rollback();
                return false;
            }
            write.backedUp = true;
        }

        if (write.removeOnly) {
            continue;
        }

        ec.clear();
        fs::rename(write.temporary, write.destination, ec);
        if (ec) {
            setError(error, "Could not install project output '" + write.destination.string() + "': " + ec.message());
            rollback();
            return false;
        }
        write.installed = true;
    }

    for (const PendingWrite& write : writes) {
        if (write.backedUp) {
            std::error_code ec;
            fs::remove(write.backup, ec);
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::optional<fs::path> resolveProjectPath(
    const Project& project,
    std::string_view relative,
    std::string* error)
{
    const auto path = project.workspace().resolveContentPath(relative);
    if (!path || !project.workspace().isSafeContentPath(*path)) {
        setError(error, "FISSION game-content path is not safe inside the project workspace: " + std::string(relative));
        return std::nullopt;
    }
    return path;
}

std::optional<fs::path> metadataPath(const Project& project, std::string* error)
{
    const fs::path path = project.workspace().editorDataPath() / "fission_game_content_project.json";
    if (!project.workspace().isSafeContentPath(path)) {
        setError(error, "MUCK game-content metadata path resolves outside the project workspace: " + path.string());
        return std::nullopt;
    }
    return path;
}

bool readRegularFile(const fs::path& path, std::string& contents, std::string* error)
{
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(path, ec);
    if (ec || status.type() != fs::file_type::regular) {
        setError(error, "Expected a regular project-owned file: " + path.string());
        return false;
    }
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        setError(error, "Could not open project file: " + path.string());
        return false;
    }
    contents.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    if (!input.eof() && input.fail()) {
        setError(error, "Could not read project file: " + path.string());
        return false;
    }
    return true;
}

bool validateGeneratedOutputManifest(
    const ProjectDescriptor& descriptor,
    const FissionGameContentProject& content,
    const std::vector<FissionGameContentProjectFile>& outputs,
    unsigned schemaVersion,
    std::string* error)
{
    const auto gvarPath = fissionGvarProjectRelativePath(descriptor.internalName);
    const auto questPath = fissionQuestProjectRelativePath(descriptor.internalName);
    const auto questMessagesPath = fissionQuestMessagesProjectRelativePath(descriptor.internalName);
    const auto holodiskPath = fissionHolodiskProjectRelativePath(descriptor.internalName);
    if (!gvarPath || !questPath || !questMessagesPath || !holodiskPath) {
        setError(error, "FISSION game-content metadata contains an invalid mod name");
        return false;
    }

    std::unordered_set<std::string> expected{ *gvarPath, *questPath, *questMessagesPath };
    if (schemaVersion >= 2) {
        expected.emplace(*holodiskPath);
        for (const FissionHolodiskDefinition& holodisk : content.holodisks) {
            const auto path = fissionHolodiskMessagesProjectRelativePath(descriptor.internalName, holodisk.blockKey);
            if (!path || !expected.emplace(*path).second) {
                setError(error, "Invalid or duplicate holodisk message path in FISSION game-content metadata");
                return false;
            }
        }
    }
    if (schemaVersion >= 3) {
        if (!content.heads.empty()) {
            const auto path = fissionHeadListProjectRelativePath(descriptor.internalName);
            if (!path || !expected.emplace(*path).second) {
                setError(error, "Invalid or duplicate FISSION head-list path in game-content metadata");
                return false;
            }
        }
        if (!content.backgrounds.empty()) {
            const auto path = fissionBackgroundListProjectRelativePath(descriptor.internalName);
            if (!path || !expected.emplace(*path).second) {
                setError(error, "Invalid or duplicate FISSION background-list path in game-content metadata");
                return false;
            }
        }
    }
    if (outputs.size() != expected.size()) {
        setError(error, "FISSION game-content metadata has an incomplete generated output manifest");
        return false;
    }
    for (const FissionGameContentProjectFile& output : outputs) {
        if (expected.erase(output.relativePath) == 0) {
            setError(error, "Unexpected generated output path in FISSION game-content metadata: " + output.relativePath);
            return false;
        }
    }
    if (!expected.empty()) {
        setError(error, "FISSION game-content metadata is missing one or more generated output snapshots");
        return false;
    }
    return true;
}

std::optional<StoredProjectMetadata> loadMetadata(
    const fs::path& path,
    const ProjectDescriptor& descriptor,
    std::string* error)
{
    std::string text;
    if (!readRegularFile(path, text, error)) {
        return std::nullopt;
    }
    const Json json = Json::parse(text, nullptr, false);
    if (json.is_discarded()) {
        setError(error, "FISSION game-content metadata is not valid JSON: " + path.string());
        return std::nullopt;
    }
    StoredProjectMetadata result;
    if (!deserializeProject(json, result.content, result.generatedOutputs, result.schemaVersion, error)
        || !validateGeneratedOutputManifest(
            descriptor, result.content, result.generatedOutputs, result.schemaVersion, error)) {
        return std::nullopt;
    }
    return result;
}

std::optional<FissionGameContentProjectFiles> serializeForProject(
    const Project& project,
    const FissionGameContentProject& content,
    const FissionGameContentResolveContext& resolver,
    std::string* error)
{
    return serializeFissionGameContentProject(project.descriptor(), content, resolver, error);
}

} // namespace

std::optional<FissionGameContentProject> FissionGameContentProjectStore::load(
    const Project& project,
    std::string* error)
{
    if (!project.isFissionMod()) {
        setError(error, "FISSION game-content authoring is not available for total-conversion projects");
        return std::nullopt;
    }
    const auto sidecar = metadataPath(project, error);
    if (!sidecar) {
        return std::nullopt;
    }

    std::error_code ec;
    const fs::file_status status = fs::symlink_status(*sidecar, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        ec.clear();
        const auto gvarRelative = fissionGvarProjectRelativePath(project.descriptor().internalName);
        const auto questRelative = fissionQuestProjectRelativePath(project.descriptor().internalName);
        const auto messageRelative = fissionQuestMessagesProjectRelativePath(project.descriptor().internalName);
        const auto holodiskRelative = fissionHolodiskProjectRelativePath(project.descriptor().internalName);
        if (!gvarRelative || !questRelative || !messageRelative || !holodiskRelative) {
            setError(error, "Could not determine FISSION game-content output paths");
            return std::nullopt;
        }
        for (const std::string* relative : { &*gvarRelative, &*questRelative, &*messageRelative, &*holodiskRelative }) {
            const auto path = resolveProjectPath(project, *relative, error);
            if (!path) {
                return std::nullopt;
            }
            ec.clear();
            const fs::file_status outputStatus = fs::symlink_status(*path, ec);
            if (!ec && outputStatus.type() != fs::file_type::not_found) {
                setError(error,
                    "Existing FISSION game-content output was found without MUCK game-content metadata. "
                    "MUCK will not replace unimported content: " + path->string());
                return std::nullopt;
            }
            if (ec != std::errc::no_such_file_or_directory && ec) {
                setError(error, "Could not inspect existing FISSION game-content output: " + ec.message());
                return std::nullopt;
            }
        }
        if (error != nullptr) {
            error->clear();
        }
        return FissionGameContentProject{};
    }
    if (ec) {
        setError(error, "Could not inspect FISSION game-content metadata: " + ec.message());
        return std::nullopt;
    }
    if (status.type() != fs::file_type::regular) {
        setError(error, "FISSION game-content metadata must be a regular file: " + sidecar->string());
        return std::nullopt;
    }

    auto result = loadMetadata(*sidecar, project.descriptor(), error);
    if (!result) {
        return std::nullopt;
    }
    const auto issues = validateFissionGameContentProject(project.descriptor(), result->content);
    if (!issues.empty()) {
        setError(error, issues.front().field + ": " + issues.front().message);
        return std::nullopt;
    }
    if (error != nullptr) {
        error->clear();
    }
    return result->content;
}

bool FissionGameContentProjectStore::save(
    const Project& project,
    const FissionGameContentProject& content,
    const FissionGameContentResolveContext& resolver,
    std::string* error)
{
    if (!project.isFissionMod()) {
        setError(error, "FISSION game content can only be saved for FISSION mod projects");
        return false;
    }
    const auto outputs = serializeForProject(project, content, resolver, error);
    if (!outputs) {
        return false;
    }
    const auto sidecar = metadataPath(project, error);
    if (!sidecar) {
        return false;
    }

    std::error_code ec;
    const fs::file_status metadataStatus = fs::symlink_status(*sidecar, ec);
    const bool metadataExists = !ec && metadataStatus.type() != fs::file_type::not_found;
    if (ec == std::errc::no_such_file_or_directory) {
        ec.clear();
    } else if (ec) {
        setError(error, "Could not inspect FISSION game-content metadata: " + ec.message());
        return false;
    }
    if (metadataExists && metadataStatus.type() != fs::file_type::regular) {
        setError(error, "FISSION game-content metadata must be a regular file: " + sidecar->string());
        return false;
    }

    const auto currentMetadata = metadataExists ? loadMetadata(*sidecar, project.descriptor(), error)
        : std::optional<StoredProjectMetadata>{};
    if (metadataExists && !currentMetadata) {
        return false;
    }

    if (currentMetadata) {
        // Compare the exact previously generated snapshots stored in metadata.
        // This does not require re-resolving old references, so authors can
        // remove a quest whose area or dependency is no longer available.
        for (const FissionGameContentProjectFile& previous : currentMetadata->generatedOutputs) {
            const auto path = resolveProjectPath(project, previous.relativePath, error);
            if (!path) {
                return false;
            }
            std::error_code outputError;
            const fs::file_status outputStatus = fs::symlink_status(*path, outputError);
            if (outputError == std::errc::no_such_file_or_directory
                || (!outputError && outputStatus.type() == fs::file_type::not_found)) {
                // A missing generated file can be safely restored from the
                // current authoring model during the transaction below.
                continue;
            }
            if (outputError) {
                setError(error, "Could not inspect generated FISSION output '" + path->string()
                    + "': " + outputError.message());
                return false;
            }
            if (outputStatus.type() != fs::file_type::regular) {
                setError(error, "Generated FISSION output is no longer a regular file: " + path->string());
                return false;
            }
            std::string currentText;
            if (!readRegularFile(*path, currentText, error)) {
                return false;
            }
            if (currentText != previous.contents) {
                setError(error,
                    "A generated FISSION game-content file has changed outside MUCK. "
                    "It must be reconciled before MUCK can safely replace it: " + path->string());
                return false;
            }
        }
    } else {
        for (const FissionGameContentProjectFile& output : outputs->files) {
            const auto path = resolveProjectPath(project, output.relativePath, error);
            if (!path) {
                return false;
            }
            ec.clear();
            const fs::file_status status = fs::symlink_status(*path, ec);
            if (!ec && status.type() != fs::file_type::not_found) {
                setError(error,
                    "An existing FISSION game-content file has no MUCK metadata and will not be overwritten: "
                    + path->string());
                return false;
            }
            if (ec != std::errc::no_such_file_or_directory && ec) {
                setError(error, "Could not inspect existing FISSION game-content file: " + ec.message());
                return false;
            }
        }
    }

    // Newly introduced outputs (for example holodisk files added after a
    // schema-1 GVAR/Quest project) must not overwrite untracked content.
    std::unordered_set<std::string> previouslyTracked;
    if (currentMetadata) {
        for (const FissionGameContentProjectFile& previous : currentMetadata->generatedOutputs) {
            previouslyTracked.emplace(previous.relativePath);
        }
    }
    for (const FissionGameContentProjectFile& output : outputs->files) {
        if (previouslyTracked.contains(output.relativePath)) {
            continue;
        }
        const auto path = resolveProjectPath(project, output.relativePath, error);
        if (!path) {
            return false;
        }
        std::error_code outputError;
        const fs::file_status status = fs::symlink_status(*path, outputError);
        if (!outputError && status.type() != fs::file_type::not_found) {
            setError(error, "A new FISSION game-content output path is occupied by untracked content: " + path->string());
            return false;
        }
        if (outputError != std::errc::no_such_file_or_directory && outputError) {
            setError(error, "Could not inspect new FISSION game-content output: " + outputError.message());
            return false;
        }
    }

    std::string metadataText;
    try {
        metadataText = serializeProject(content, outputs->files).dump(2) + "\n";
    } catch (const std::exception& exception) {
        setError(error, std::string("Could not serialize FISSION game-content metadata: ") + exception.what());
        return false;
    }

    std::vector<std::pair<fs::path, std::string>> pending;
    pending.emplace_back(*sidecar, std::move(metadataText));
    std::unordered_set<std::string> currentOutputPaths;
    for (const FissionGameContentProjectFile& output : outputs->files) {
        currentOutputPaths.emplace(output.relativePath);
        const auto path = resolveProjectPath(project, output.relativePath, error);
        if (!path) {
            return false;
        }
        pending.emplace_back(*path, output.contents);
    }

    std::vector<fs::path> staleOutputPaths;
    if (currentMetadata) {
        for (const FissionGameContentProjectFile& previous : currentMetadata->generatedOutputs) {
            if (currentOutputPaths.contains(previous.relativePath)) {
                continue;
            }
            const auto path = resolveProjectPath(project, previous.relativePath, error);
            if (!path) {
                return false;
            }
            staleOutputPaths.push_back(*path);
        }
    }

    const std::string transactionId = generateProjectId();
    std::vector<PendingWrite> writes;
    writes.reserve(pending.size());
    for (auto& [destination, contents] : pending) {
        PendingWrite write;
        write.destination = destination;
        write.temporary = destination;
        write.temporary += ".tmp." + transactionId;
        write.backup = destination;
        write.backup += ".bak." + transactionId;
        write.contents = std::move(contents);
        writes.push_back(std::move(write));
    }
    for (const fs::path& stalePath : staleOutputPaths) {
        PendingWrite write;
        write.destination = stalePath;
        write.backup = stalePath;
        write.backup += ".bak." + transactionId;
        write.removeOnly = true;
        writes.push_back(std::move(write));
    }
    return writeAll(writes, error);
}

} // namespace geck::project
