#include "project/FissionScriptProjectStore.h"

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

constexpr const char* kFormatId = "muck-fission-script-project";
constexpr unsigned kSchemaVersion = 2;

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

bool readInt(const Json& object, const char* key, int& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_number_integer()) {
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

Json serializeScriptProject(const FissionScriptProject& scriptProject)
{
    Json root = Json::object();
    root["format"] = kFormatId;
    root["schemaVersion"] = kSchemaVersion;
    root["scripts"] = Json::array();

    for (const FissionScriptDefinition& script : scriptProject.scripts) {
        Json item = Json::object();
        item["name"] = script.name;
        item["description"] = script.description;
        item["localVarsCount"] = script.localVarsCount;
        item["sourceAvailable"] = script.sourceAvailable;
        item["sourceKey"] = script.sourceKey;
        root["scripts"].push_back(std::move(item));
    }
    return root;
}

bool deserializeScriptProject(const Json& root, FissionScriptProject& result, std::string* error)
{
    if (!root.is_object()) {
        setError(error, "FISSION script metadata must be a JSON object");
        return false;
    }

    const auto format = root.find("format");
    const auto version = root.find("schemaVersion");
    const auto scripts = root.find("scripts");
    unsigned schemaVersion = 0;
    if (version != root.end() && version->is_number_integer()) {
        if (version->is_number_unsigned()) {
            const auto raw = version->get<std::uint64_t>();
            if (raw <= kSchemaVersion) schemaVersion = static_cast<unsigned>(raw);
        } else {
            const auto raw = version->get<std::int64_t>();
            if (raw >= 1 && raw <= static_cast<std::int64_t>(kSchemaVersion)) {
                schemaVersion = static_cast<unsigned>(raw);
            }
        }
    }
    const bool supportedVersion = schemaVersion == 1 || schemaVersion == kSchemaVersion;
    if (format == root.end() || !format->is_string() || format->get<std::string>() != kFormatId
        || !supportedVersion || scripts == root.end() || !scripts->is_array()) {
        setError(error, "Unsupported or invalid FISSION script project metadata format");
        return false;
    }

    FissionScriptProject parsed;
    for (const Json& item : *scripts) {
        FissionScriptDefinition script;
        if (!item.is_object()
            || !readString(item, "name", script.name)
            || !readString(item, "description", script.description)
            || !readInt(item, "localVarsCount", script.localVarsCount)) {
            setError(error, "Invalid script definition in FISSION script project metadata");
            return false;
        }
        if (schemaVersion >= 2
            && (!readBool(item, "sourceAvailable", script.sourceAvailable)
                || !readString(item, "sourceKey", script.sourceKey))) {
            setError(error, "Invalid source metadata in FISSION script project definition");
            return false;
        }
        parsed.scripts.push_back(std::move(script));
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

bool regularFileInsideWorkspace(const Project& project, const std::string& relativePath, std::string* error)
{
    const auto resolved = project.workspace().resolveContentPath(relativePath);
    if (!resolved || !project.workspace().isSafeContentPath(*resolved)) {
        setError(error, "FISSION script resource path is not safe inside the project workspace: " + relativePath);
        return false;
    }

    std::error_code ec;
    const fs::file_status status = fs::symlink_status(*resolved, ec);
    if (ec || status.type() != fs::file_type::regular) {
        setError(error, "The project script resource is missing or is not a regular project-owned file: " + resolved->string());
        return false;
    }
    return true;
}

} // namespace

std::optional<FissionScriptProject> FissionScriptProjectStore::load(const Project& project, std::string* error)
{
    if (!project.isFissionMod()) {
        setError(error, "FISSION script metadata is not available for total-conversion projects");
        return std::nullopt;
    }

    const fs::path metadataPath = project.workspace().editorDataPath() / "fission_script_project.json";
    if (!project.workspace().isSafeContentPath(metadataPath)) {
        setError(error, "MUCK script metadata path resolves outside the project workspace: " + metadataPath.string());
        return std::nullopt;
    }

    std::error_code ec;
    fs::file_status metadataStatus = fs::symlink_status(metadataPath, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        ec.clear();
        metadataStatus = fs::file_status(fs::file_type::not_found);
    }
    if (ec) {
        setError(error, "Could not inspect FISSION script metadata: " + ec.message());
        return std::nullopt;
    }
    if (metadataStatus.type() == fs::file_type::not_found) {
        const auto listRelative = fissionScriptListRelativePath(project.descriptor().internalName);
        if (!listRelative) {
            setError(error, "Could not determine the project-relative FISSION script-list path");
            return std::nullopt;
        }
        const auto listPath = project.workspace().resolveContentPath(*listRelative);
        if (!listPath || !project.workspace().isSafeContentPath(*listPath)) {
            setError(error, "FISSION script-list path is not safe inside the project workspace: " + *listRelative);
            return std::nullopt;
        }
        ec.clear();
        const fs::file_status listStatus = fs::symlink_status(*listPath, ec);
        if (ec != std::errc::no_such_file_or_directory && ec) {
            setError(error, "Could not inspect existing FISSION script registration: " + ec.message());
            return std::nullopt;
        }
        if (!ec && listStatus.type() != fs::file_type::not_found) {
            setError(error,
                "An existing FISSION script list was found, but this project has no MUCK script metadata. "
                "Bring the existing registrations into MUCK before changing them: " + listPath->string());
            return std::nullopt;
        }
        if (error != nullptr) {
            error->clear();
        }
        return FissionScriptProject{};
    }
    if (metadataStatus.type() != fs::file_type::regular) {
        setError(error, "FISSION script metadata must be a regular file inside the project workspace: " + metadataPath.string());
        return std::nullopt;
    }

    std::ifstream input(metadataPath, std::ios::binary);
    if (!input) {
        setError(error, "Could not open FISSION script metadata: " + metadataPath.string());
        return std::nullopt;
    }
    const std::string text{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    const Json json = Json::parse(text, nullptr, false);
    if (json.is_discarded()) {
        setError(error, "FISSION script metadata is not valid JSON: " + metadataPath.string());
        return std::nullopt;
    }

    FissionScriptProject result;
    if (!deserializeScriptProject(json, result, error)) {
        return std::nullopt;
    }
    const auto issues = validateFissionScriptProject(project.descriptor(), result);
    if (!issues.empty()) {
        setError(error, issues.front().field + ": " + issues.front().message);
        return std::nullopt;
    }
    if (error != nullptr) {
        error->clear();
    }
    return result;
}

bool FissionScriptProjectStore::save(
    const Project& project,
    const FissionScriptProject& scriptProject,
    std::string* error)
{
    if (!project.isFissionMod()) {
        setError(error, "FISSION script metadata can only be saved for FISSION mod projects");
        return false;
    }

    const auto runtimeFiles = serializeFissionScriptProject(project.descriptor(), scriptProject, error);
    if (!runtimeFiles) {
        return false;
    }

    for (const FissionScriptDefinition& script : scriptProject.scripts) {
        const auto relative = script.sourceAvailable
            ? fissionScriptSourceRelativePath(script.name)
            : fissionScriptProgramRelativePath(script.name);
        if (!relative || !regularFileInsideWorkspace(project, *relative, error)) {
            return false;
        }
    }

    std::string sidecar;
    try {
        sidecar = serializeScriptProject(scriptProject).dump(2) + "\n";
    } catch (const std::exception& exception) {
        setError(error, std::string("Could not serialize FISSION script metadata: ") + exception.what());
        return false;
    }

    std::vector<std::pair<fs::path, std::string>> outputs;
    const fs::path metadataPath = project.workspace().editorDataPath() / "fission_script_project.json";
    if (!project.workspace().isSafeContentPath(metadataPath)) {
        setError(error, "MUCK script metadata path resolves outside the project workspace: " + metadataPath.string());
        return false;
    }
    outputs.emplace_back(metadataPath, std::move(sidecar));

    for (const FissionScriptProjectFile& file : runtimeFiles->files) {
        const auto resolved = project.workspace().resolveContentPath(file.relativePath);
        if (!resolved || !project.workspace().isSafeContentPath(*resolved)) {
            setError(error, "FISSION script output path is not safe inside the project workspace: " + file.relativePath);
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
