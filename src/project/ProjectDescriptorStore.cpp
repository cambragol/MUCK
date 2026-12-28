#include "project/ProjectDescriptorStore.h"

#include <exception>
#include <fstream>
#include <limits>
#include <iterator>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

namespace geck::project {
namespace {

using Json = nlohmann::ordered_json;
namespace fs = std::filesystem;

void setError(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
}

std::string validationError(const std::vector<DescriptorIssue>& issues)
{
    if (issues.empty()) {
        return {};
    }

    std::string message = "Invalid project descriptor";
    for (const DescriptorIssue& issue : issues) {
        message += "; " + issue.field + ": " + issue.message;
    }
    return message;
}

bool readString(const Json& object, const char* key, std::string& value, std::string* error)
{
    const auto it = object.find(key);
    if (it == object.end()) {
        setError(error, std::string("Missing required project descriptor field: ") + key);
        return false;
    }
    if (!it->is_string()) {
        setError(error, std::string("Project descriptor field must be a string: ") + key);
        return false;
    }
    value = it->get<std::string>();
    return true;
}

bool readBoolean(const Json& object, const char* key, bool& value, std::string* error)
{
    const auto it = object.find(key);
    if (it == object.end()) {
        setError(error, std::string("Missing required project descriptor field: ") + key);
        return false;
    }
    if (!it->is_boolean()) {
        setError(error, std::string("Project descriptor field must be a boolean: ") + key);
        return false;
    }
    value = it->get<bool>();
    return true;
}

bool readDependencies(const Json& object, std::vector<std::string>& dependencies, std::string* error)
{
    const auto it = object.find("dependencies");
    if (it == object.end()) {
        setError(error, "Missing required project descriptor field: dependencies");
        return false;
    }
    if (!it->is_array()) {
        setError(error, "Project descriptor field must be an array: dependencies");
        return false;
    }
    dependencies.clear();
    dependencies.reserve(it->size());
    for (std::size_t i = 0; i < it->size(); ++i) {
        const Json& entry = (*it)[i];
        if (!entry.is_string()) {
            setError(error, "Project descriptor dependency entries must be strings");
            return false;
        }
        dependencies.push_back(entry.get<std::string>());
    }
    return true;
}

bool readSchemaVersion(const Json& object, std::uint32_t& value, std::string* error)
{
    const auto it = object.find("schemaVersion");
    if (it == object.end()) {
        setError(error, "Missing required project descriptor field: schemaVersion");
        return false;
    }
    if (!it->is_number_unsigned() && !it->is_number_integer()) {
        setError(error, "Project descriptor field must be an integer: schemaVersion");
        return false;
    }

    if (it->is_number_unsigned()) {
        const auto raw = it->get<std::uint64_t>();
        if (raw > std::numeric_limits<std::uint32_t>::max()) {
            setError(error, "Project descriptor schemaVersion is outside the supported range");
            return false;
        }
        value = static_cast<std::uint32_t>(raw);
    } else {
        const auto raw = it->get<std::int64_t>();
        if (raw < 0 || static_cast<std::uint64_t>(raw) > std::numeric_limits<std::uint32_t>::max()) {
            setError(error, "Project descriptor schemaVersion is outside the supported range");
            return false;
        }
        value = static_cast<std::uint32_t>(raw);
    }
    return true;
}

fs::path siblingPath(const fs::path& path, std::string_view suffix)
{
    fs::path result = path;
    result += suffix;
    return result;
}

bool replaceFile(const fs::path& temporaryPath, const fs::path& destinationPath, std::string* error)
{
    std::error_code ec;
    fs::rename(temporaryPath, destinationPath, ec);
    if (!ec) {
        return true;
    }

    // POSIX rename replaces an existing file. On platforms where it does not,
    // move the old file aside and restore it if installing the new file fails.
    const std::string firstRenameError = ec.message();
    std::error_code existsError;
    if (!fs::exists(destinationPath, existsError)) {
        setError(error, existsError
            ? "Could not inspect existing project descriptor: " + existsError.message()
            : "Could not install project descriptor: " + firstRenameError);
        return false;
    }

    const fs::path backupPath = siblingPath(destinationPath, ".bak." + generateProjectId());
    ec.clear();
    fs::rename(destinationPath, backupPath, ec);
    if (ec) {
        setError(error, "Could not preserve the existing project descriptor: " + ec.message());
        return false;
    }

    ec.clear();
    fs::rename(temporaryPath, destinationPath, ec);
    if (ec) {
        const std::string installError = ec.message();
        std::error_code restoreError;
        fs::rename(backupPath, destinationPath, restoreError);
        setError(error, restoreError
            ? "Could not install the new descriptor or restore the previous descriptor: "
                + installError + "; " + restoreError.message()
            : "Could not install the new descriptor; the previous descriptor was restored: "
                + installError);
        return false;
    }

    std::error_code removeError;
    fs::remove(backupPath, removeError);
    return true;
}

} // namespace

std::optional<std::string> ProjectDescriptorStore::serialize(
    const ProjectDescriptor& descriptor,
    std::string* error)
{
    const auto issues = validateProjectDescriptor(descriptor);
    if (!issues.empty()) {
        setError(error, validationError(issues));
        return std::nullopt;
    }

    const TargetProfile* target = findTargetProfile(descriptor.target);
    if (target == nullptr) {
        setError(error, "Project descriptor target profile is not supported");
        return std::nullopt;
    }

    Json json = Json::object();
    json["format"] = std::string(kFormatId);
    json["schemaVersion"] = descriptor.schemaVersion;
    json["projectId"] = descriptor.projectId;
    json["displayName"] = descriptor.displayName;
    json["internalName"] = descriptor.internalName;
    json["author"] = descriptor.author;
    json["description"] = descriptor.description;
    json["version"] = descriptor.version;
    json["target"] = std::string(target->key);
    json["internalNameLocked"] = descriptor.internalNameLocked;
    json["dependencies"] = descriptor.dependencies;

    if (error != nullptr) {
        error->clear();
    }
    try {
        return json.dump(2) + "\n";
    } catch (const std::exception& exception) {
        setError(error, std::string("Could not serialize project descriptor: ") + exception.what());
        return std::nullopt;
    }
}

std::optional<ProjectDescriptor> ProjectDescriptorStore::deserialize(
    std::string_view jsonText,
    std::string* error)
{
    const std::string input(jsonText);
    Json json = Json::parse(input, nullptr, false);
    if (json.is_discarded()) {
        setError(error, "Project descriptor is not valid JSON");
        return std::nullopt;
    }
    if (!json.is_object()) {
        setError(error, "Project descriptor JSON root must be an object");
        return std::nullopt;
    }

    std::string format;
    if (!readString(json, "format", format, error)) {
        return std::nullopt;
    }
    if (format != kFormatId) {
        setError(error, "File is not a MUCK project descriptor");
        return std::nullopt;
    }

    ProjectDescriptor descriptor;
    if (!readSchemaVersion(json, descriptor.schemaVersion, error)) {
        return std::nullopt;
    }
    const std::uint32_t loadedSchemaVersion = descriptor.schemaVersion;
    if (loadedSchemaVersion != kPreviousProjectSchemaVersion
        && loadedSchemaVersion != kCurrentProjectSchemaVersion) {
        setError(error, "Unsupported project descriptor schema version");
        return std::nullopt;
    }

    if (!readString(json, "projectId", descriptor.projectId, error)
        || !readString(json, "displayName", descriptor.displayName, error)
        || !readString(json, "internalName", descriptor.internalName, error)
        || !readString(json, "author", descriptor.author, error)
        || !readString(json, "description", descriptor.description, error)
        || !readString(json, "version", descriptor.version, error)) {
        return std::nullopt;
    }

    std::string targetKey;
    if (!readString(json, "target", targetKey, error)) {
        return std::nullopt;
    }
    const TargetProfile* target = findTargetProfile(targetKey);
    if (target == nullptr) {
        setError(error, "Unsupported project target profile: " + targetKey);
        return std::nullopt;
    }
    descriptor.target = target->id;

    if (!readBoolean(json, "internalNameLocked", descriptor.internalNameLocked, error)) {
        return std::nullopt;
    }

    if (loadedSchemaVersion >= kCurrentProjectSchemaVersion
        && !readDependencies(json, descriptor.dependencies, error)) {
        return std::nullopt;
    }

    // Schema 1 did not record dependencies. Opening it upgrades the in-memory
    // descriptor so its next save writes the current schema with an empty list.
    descriptor.schemaVersion = kCurrentProjectSchemaVersion;

    const auto issues = validateProjectDescriptor(descriptor);
    if (!issues.empty()) {
        setError(error, validationError(issues));
        return std::nullopt;
    }

    if (error != nullptr) {
        error->clear();
    }
    return descriptor;
}

bool ProjectDescriptorStore::save(
    const ProjectDescriptor& descriptor,
    const fs::path& path,
    std::string* error)
{
    if (path.empty() || path.filename().empty()) {
        setError(error, "Project descriptor path cannot be empty");
        return false;
    }

    const auto contents = serialize(descriptor, error);
    if (!contents) {
        return false;
    }

    std::error_code ec;
    const fs::path parent = path.has_parent_path() ? path.parent_path() : fs::current_path();
    fs::create_directories(parent, ec);
    if (ec) {
        setError(error, "Could not create project workspace directory: " + ec.message());
        return false;
    }

    const bool destinationExists = fs::exists(path, ec);
    if (ec) {
        setError(error, "Could not inspect project descriptor destination: " + ec.message());
        return false;
    }
    if (destinationExists && fs::is_directory(path, ec)) {
        setError(error, "Project descriptor destination is a directory");
        return false;
    }
    if (ec) {
        setError(error, "Could not inspect project descriptor destination: " + ec.message());
        return false;
    }

    const fs::path temporaryPath = siblingPath(path, ".tmp." + generateProjectId());
    {
        std::ofstream stream(temporaryPath, std::ios::binary | std::ios::trunc);
        if (!stream.is_open()) {
            setError(error, "Could not create temporary project descriptor file");
            return false;
        }
        stream.write(contents->data(), static_cast<std::streamsize>(contents->size()));
        stream.flush();
        if (!stream.good()) {
            stream.close();
            fs::remove(temporaryPath, ec);
            setError(error, "Could not write complete project descriptor");
            return false;
        }
    }

    if (!replaceFile(temporaryPath, path, error)) {
        fs::remove(temporaryPath, ec);
        return false;
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::optional<ProjectDescriptor> ProjectDescriptorStore::load(
    const fs::path& path,
    std::string* error)
{
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec) {
        setError(error, "Could not read project descriptor size: " + ec.message());
        return std::nullopt;
    }
    if (size > kMaximumDescriptorSize) {
        setError(error, "Project descriptor exceeds the 1 MiB size limit");
        return std::nullopt;
    }

    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) {
        setError(error, "Could not open project descriptor for reading");
        return std::nullopt;
    }

    const std::string contents((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    if (stream.bad()) {
        setError(error, "Could not read complete project descriptor");
        return std::nullopt;
    }
    return deserialize(contents, error);
}

} // namespace geck::project
