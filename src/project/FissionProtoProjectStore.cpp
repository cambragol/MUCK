#include "project/FissionProtoProjectStore.h"

#include <array>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <system_error>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace geck::project {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;

constexpr const char* kFormatId = "muck-fission-proto-project";
constexpr unsigned kSchemaVersion = 4;

struct ProtoTypePath {
    FissionProtoType type;
};

constexpr std::array<ProtoTypePath, 6> kTypes{{
    { FissionProtoType::Item },
    { FissionProtoType::Critter },
    { FissionProtoType::Scenery },
    { FissionProtoType::Wall },
    { FissionProtoType::Tile },
    { FissionProtoType::Misc },
}};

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

bool readBool(const Json& object, const char* key, bool& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_boolean()) {
        return false;
    }
    value = it->get<bool>();
    return true;
}

bool readUInt32(const Json& object, const char* key, std::uint32_t& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_number_integer()) {
        return false;
    }
    if (it->is_number_unsigned()) {
        const auto raw = it->get<std::uint64_t>();
        if (raw > std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        value = static_cast<std::uint32_t>(raw);
        return true;
    }
    const auto raw = it->get<std::int64_t>();
    if (raw < 0 || static_cast<std::uint64_t>(raw) > std::numeric_limits<std::uint32_t>::max()) {
        return false;
    }
    value = static_cast<std::uint32_t>(raw);
    return true;
}

bool readInt(const Json& object, const char* key, std::optional<int>& value)
{
    const auto it = object.find(key);
    if (it == object.end()) {
        return false;
    }
    if (it->is_null()) {
        value.reset();
        return true;
    }
    if (!it->is_number_integer()) {
        return false;
    }
    if (it->is_number_unsigned()) {
        const auto raw = it->get<std::uint64_t>();
        if (raw > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
            return false;
        }
        value = static_cast<int>(raw);
        return true;
    }
    const auto raw = it->get<std::int64_t>();
    if (raw < std::numeric_limits<int>::min() || raw > std::numeric_limits<int>::max()) {
        return false;
    }
    value = static_cast<int>(raw);
    return true;
}

Json serializeProtoProject(const FissionProtoProject& protoProject)
{
    Json root = Json::object();
    root["format"] = kFormatId;
    root["schemaVersion"] = kSchemaVersion;
    root["prototypes"] = Json::array();

    for (const FissionProtoDefinition& proto : protoProject.prototypes) {
        Json item = Json::object();
        item["type"] = static_cast<unsigned>(proto.type);
        item["protoName"] = proto.protoName;
        item["displayName"] = proto.displayName;
        item["description"] = proto.description;
        if (!proto.sourceKey.empty()) {
            item["sourceKey"] = proto.sourceKey;
        }
        if (proto.omittedScript) {
            Json omitted = Json::object();
            omitted["sourceIndex"] = proto.omittedScript->sourceIndex;
            omitted["sourceName"] = proto.omittedScript->sourceName;
            omitted["sourceAvailable"] = proto.omittedScript->sourceAvailable;
            omitted["reason"] = proto.omittedScript->reason;
            item["omittedScript"] = std::move(omitted);
        }
        root["prototypes"].push_back(std::move(item));
    }
    return root;
}

bool deserializeProtoProject(const Json& root, FissionProtoProject& result, std::string* error)
{
    if (!root.is_object()) {
        setError(error, "FISSION prototype metadata must be a JSON object");
        return false;
    }
    const auto format = root.find("format");
    const auto version = root.find("schemaVersion");
    const auto prototypes = root.find("prototypes");
    bool supportedVersion = false;
    unsigned schemaVersion = 0;
    if (version != root.end() && version->is_number_integer()) {
        if (version->is_number_unsigned()) {
            const std::uint64_t value = version->get<std::uint64_t>();
            supportedVersion = value >= 1 && value <= kSchemaVersion;
            if (supportedVersion) schemaVersion = static_cast<unsigned>(value);
        } else {
            const std::int64_t value = version->get<std::int64_t>();
            supportedVersion = value >= 1 && value <= kSchemaVersion;
            if (supportedVersion) schemaVersion = static_cast<unsigned>(value);
        }
    }
    if (format == root.end() || !format->is_string() || format->get<std::string>() != kFormatId
        || !supportedVersion || prototypes == root.end() || !prototypes->is_array()) {
        setError(error, "Unsupported or invalid FISSION prototype project metadata format");
        return false;
    }

    FissionProtoProject parsed;
    parsed.needsLegacyMigration = schemaVersion <= 3;
    for (const Json& item : *prototypes) {
        if (!item.is_object()) {
            setError(error, "Invalid prototype definition in FISSION prototype metadata");
            return false;
        }

        unsigned type = 0;
        std::string protoName;
        std::string displayName;
        std::string description;
        const auto typeIt = item.find("type");
        if (typeIt == item.end() || !typeIt->is_number_unsigned()
            || !readString(item, "protoName", protoName)
            || !readString(item, "displayName", displayName)
            || !readString(item, "description", description)) {
            setError(error, "Invalid prototype definition in FISSION prototype metadata");
            return false;
        }
        type = typeIt->get<unsigned>();
        if (type > static_cast<unsigned>(FissionProtoType::Misc)) {
            setError(error, "Unknown prototype type in FISSION prototype metadata");
            return false;
        }

        FissionProtoDefinition proto;
        proto.type = static_cast<FissionProtoType>(type);
        proto.protoName = std::move(protoName);
        proto.displayName = std::move(displayName);
        proto.description = std::move(description);
        const auto sourceKey = item.find("sourceKey");
        if (sourceKey != item.end()) {
            if (!sourceKey->is_string()) {
                setError(error, "Invalid external source identity in FISSION prototype metadata");
                return false;
            }
            proto.sourceKey = sourceKey->get<std::string>();
            if (proto.sourceKey.size() > 64) {
                setError(error, "External source identity is too long in FISSION prototype metadata");
                return false;
            }
        }

        if (schemaVersion >= 3) {
            const auto omitted = item.find("omittedScript");
            if (omitted != item.end()) {
                if (!omitted->is_object()) {
                    setError(error, "Invalid omitted script dependency in FISSION prototype metadata");
                    return false;
                }
                FissionProtoScriptOmission omission;
                if (!readUInt32(*omitted, "sourceIndex", omission.sourceIndex)
                    || !readString(*omitted, "sourceName", omission.sourceName)
                    || !readBool(*omitted, "sourceAvailable", omission.sourceAvailable)
                    || !readString(*omitted, "reason", omission.reason)) {
                    setError(error, "Invalid omitted script dependency details in FISSION prototype metadata");
                    return false;
                }
                proto.omittedScript = std::move(omission);
            }
        }

        // Schema versions 1-3 stored authoring values as FISSION list overrides.
        // Keep them only long enough for the project dialog to materialize them
        // into the prototype's native .pro fields. Schema v4 has no such data.
        if (schemaVersion >= 4 && item.contains("overrides")) {
            setError(error, "Schema v4 FISSION prototype metadata cannot contain list overrides");
            return false;
        }
        if (schemaVersion <= 3) {
            const auto overrides = item.find("overrides");
            if (overrides == item.end() || !overrides->is_object()
                || !readInt(*overrides, "fid", proto.legacyProperties.fid)
                || !readInt(*overrides, "inventoryFid", proto.legacyProperties.inventoryFid)
                || !readInt(*overrides, "aiPacket", proto.legacyProperties.aiPacket)
                || !readInt(*overrides, "script", proto.legacyProperties.script)
                || !readInt(*overrides, "maleFid", proto.legacyProperties.maleFid)
                || !readInt(*overrides, "femaleFid", proto.legacyProperties.femaleFid)) {
                setError(error, "Invalid legacy prototype overrides in FISSION prototype metadata");
                return false;
            }
        }
        parsed.prototypes.push_back(std::move(proto));
    }

    result = std::move(parsed);
    return true;
}

struct PendingWrite {
    fs::path destination;
    fs::path temporary;
    fs::path backup;
    std::string contents;
    bool backedUp = false;
    bool installed = false;
};

bool writeAll(const std::vector<PendingWrite>& writes, std::string* error)
{
    std::error_code ec;
    const auto removeTemporaryFiles = [&writes]() {
        for (const PendingWrite& write : writes) {
            std::error_code cleanupError;
            fs::remove(write.temporary, cleanupError);
        }
    };

    for (const PendingWrite& write : writes) {
        fs::create_directories(write.destination.parent_path(), ec);
        if (ec) {
            setError(error, "Could not create project output directory: " + ec.message());
            removeTemporaryFiles();
            return false;
        }
        std::ofstream output(write.temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            setError(error, "Could not create temporary project output: " + write.temporary.string());
            removeTemporaryFiles();
            return false;
        }
        output.write(write.contents.data(), static_cast<std::streamsize>(write.contents.size()));
        output.close();
        if (!output) {
            setError(error, "Could not write temporary project output: " + write.temporary.string());
            removeTemporaryFiles();
            return false;
        }
    }

    std::vector<PendingWrite> committed;
    committed.reserve(writes.size());
    const auto rollback = [&committed, &writes]() {
        for (auto it = committed.rbegin(); it != committed.rend(); ++it) {
            std::error_code rollbackError;
            if (it->installed) {
                fs::remove(it->destination, rollbackError);
            }
            if (it->backedUp) {
                rollbackError.clear();
                fs::rename(it->backup, it->destination, rollbackError);
            }
        }
        for (const PendingWrite& write : writes) {
            std::error_code cleanupError;
            fs::remove(write.temporary, cleanupError);
        }
    };

    for (PendingWrite write : writes) {
        ec.clear();
        const bool exists = fs::exists(write.destination, ec);
        if (ec) {
            setError(error, "Could not inspect project output '" + write.destination.string() + "': " + ec.message());
            rollback();
            return false;
        }
        if (exists) {
            const bool isDirectory = fs::is_directory(write.destination, ec);
            if (ec || isDirectory) {
                setError(error, "A directory or inaccessible path occupies a FISSION output file: " + write.destination.string());
                rollback();
                return false;
            }
            fs::rename(write.destination, write.backup, ec);
            if (ec) {
                setError(error, "Could not preserve existing project file '" + write.destination.string() + "': " + ec.message());
                rollback();
                return false;
            }
            write.backedUp = true;
        }

        committed.push_back(write);
        ec.clear();
        fs::rename(write.temporary, write.destination, ec);
        if (ec) {
            setError(error, "Could not install project file '" + write.destination.string() + "': " + ec.message());
            rollback();
            return false;
        }
        committed.back().installed = true;
    }

    for (const PendingWrite& write : committed) {
        if (write.backedUp) {
            std::error_code cleanupError;
            fs::remove(write.backup, cleanupError);
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace

std::optional<FissionProtoProject> FissionProtoProjectStore::load(const Project& project, std::string* error)
{
    if (!project.isFissionMod()) {
        setError(error, "FISSION prototype metadata is not available for total-conversion projects");
        return std::nullopt;
    }

    const fs::path path = project.workspace().editorDataPath() / "fission_proto_project.json";
    if (!project.workspace().isSafeContentPath(path)) {
        setError(error, "MUCK prototype metadata path resolves outside the project workspace: " + path.string());
        return std::nullopt;
    }

    std::error_code ec;
    fs::file_status metadataStatus = fs::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        ec.clear();
        metadataStatus = fs::file_status(fs::file_type::not_found);
    }
    if (ec) {
        setError(error, "Could not inspect FISSION prototype metadata: " + ec.message());
        return std::nullopt;
    }
    if (metadataStatus.type() == fs::file_type::not_found) {
        for (const ProtoTypePath& type : kTypes) {
            for (const auto& relative : {
                fissionProtoListRelativePath(project.descriptor().internalName, type.type),
                fissionProtoMessagesRelativePath(project.descriptor().internalName, type.type) }) {
                if (!relative) {
                    setError(error, "Could not determine a project-relative FISSION prototype path");
                    return std::nullopt;
                }
                const auto runtimePath = project.workspace().resolveContentPath(*relative);
                if (!runtimePath) {
                    setError(error, "FISSION prototype path is not safe inside the project workspace: " + *relative);
                    return std::nullopt;
                }
                ec.clear();
                if (fs::exists(*runtimePath, ec)) {
                    setError(error,
                        "Existing FISSION prototype files were found, but this project has no MUCK prototype metadata. "
                        "Bring the existing prototypes into MUCK before changing them: " + runtimePath->string());
                    return std::nullopt;
                }
                if (ec) {
                    setError(error, "Could not inspect existing FISSION prototype files: " + ec.message());
                    return std::nullopt;
                }
            }
        }
        if (error != nullptr) {
            error->clear();
        }
        return FissionProtoProject{};
    }
    if (metadataStatus.type() != fs::file_type::regular) {
        setError(error, "FISSION prototype metadata must be a regular file inside the project workspace: " + path.string());
        return std::nullopt;
    }

    std::ifstream input(path, std::ios::binary);
    if (!input) {
        setError(error, "Could not open FISSION prototype metadata: " + path.string());
        return std::nullopt;
    }
    const std::string text{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    const Json json = Json::parse(text, nullptr, false);
    if (json.is_discarded()) {
        setError(error, "FISSION prototype metadata is not valid JSON: " + path.string());
        return std::nullopt;
    }

    FissionProtoProject result;
    if (!deserializeProtoProject(json, result, error)) {
        return std::nullopt;
    }
    // Legacy properties are intentionally retained during load so the object
    // manager can materialize them into native .pro fields. Validate the normal
    // project model without treating those migration-only values as authored data.
    FissionProtoProject validationProject = result;
    for (FissionProtoDefinition& definition : validationProject.prototypes) {
        definition.legacyProperties = {};
    }
    const auto issues = validateFissionProtoProject(project.descriptor(), validationProject);
    if (!issues.empty()) {
        setError(error, issues.front().field + ": " + issues.front().message);
        return std::nullopt;
    }
    if (error != nullptr) {
        error->clear();
    }
    return result;
}

bool FissionProtoProjectStore::save(
    const Project& project,
    const FissionProtoProject& protoProject,
    std::string* error)
{
    if (!project.isFissionMod()) {
        setError(error, "FISSION prototype metadata can only be saved for FISSION mod projects");
        return false;
    }

    const auto runtimeFiles = serializeFissionProtoProject(project.descriptor(), protoProject, error);
    if (!runtimeFiles) {
        return false;
    }

    for (const FissionProtoDefinition& proto : protoProject.prototypes) {
        const auto relative = fissionProtoRelativePath(proto.type, proto.protoName);
        if (!relative) {
            setError(error, "Could not determine a project-relative prototype file path");
            return false;
        }
        const auto resolved = project.workspace().resolveContentPath(*relative);
        if (!resolved || !project.workspace().isSafeContentPath(*resolved)) {
            setError(error, "Prototype file path is not safe inside the project workspace: " + *relative);
            return false;
        }
        std::error_code ec;
        const fs::file_status fileStatus = fs::symlink_status(*resolved, ec);
        if (ec || fileStatus.type() != fs::file_type::regular) {
            setError(error, "The project prototype file is missing or is not a regular project-owned file: " + resolved->string());
            return false;
        }
    }

    std::string sidecar;
    try {
        sidecar = serializeProtoProject(protoProject).dump(2) + "\n";
    } catch (const std::exception& exception) {
        setError(error, std::string("Could not serialize FISSION prototype metadata: ") + exception.what());
        return false;
    }

    std::vector<std::pair<fs::path, std::string>> outputs;
    const fs::path sidecarPath = project.workspace().editorDataPath() / "fission_proto_project.json";
    if (!project.workspace().isSafeContentPath(sidecarPath)) {
        setError(error, "MUCK project metadata path resolves outside the project workspace: " + sidecarPath.string());
        return false;
    }
    outputs.emplace_back(sidecarPath, std::move(sidecar));

    for (const FissionProtoProjectFile& file : runtimeFiles->files) {
        const auto resolved = project.workspace().resolveContentPath(file.relativePath);
        if (!resolved || !project.workspace().isSafeContentPath(*resolved)) {
            setError(error, "FISSION prototype output path is not safe inside the project workspace: " + file.relativePath);
            return false;
        }
        outputs.emplace_back(*resolved, file.contents);
    }

    const std::string transactionId = generateProjectId();
    std::vector<PendingWrite> writes;
    writes.reserve(outputs.size());
    for (auto& [destination, contents] : outputs) {
        PendingWrite write;
        write.destination = destination;
        write.temporary = destination;
        write.temporary += ".tmp." + transactionId;
        write.backup = destination;
        write.backup += ".bak." + transactionId;
        write.contents = std::move(contents);
        writes.push_back(std::move(write));
    }

    return writeAll(writes, error);
}

} // namespace geck::project
