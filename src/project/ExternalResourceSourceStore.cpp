#include "project/ExternalResourceSourceStore.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <set>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

namespace geck::project {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;

constexpr const char* kFormatId = "muck-external-resource-sources";
constexpr unsigned kSchemaVersion = 1;
constexpr std::uintmax_t kMaximumMetadataSize = 1024 * 1024;
constexpr std::size_t kMaximumSources = 64;

void setError(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
}

std::string lowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::string pathToUtf8(const fs::path& path)
{
    const std::u8string value = path.u8string();
    return std::string(value.begin(), value.end());
}

fs::path pathFromUtf8(const std::string& value)
{
    return fs::path(std::u8string(value.begin(), value.end()));
}

bool validDefinition(const ExternalResourceSourceDefinition& source)
{
    if (source.id.empty() || source.id.size() > 64
        || source.name.empty() || source.name.size() > 128
        || source.name == "." || source.name == ".."
        || source.name.find('/') != std::string::npos
        || source.name.find('\\') != std::string::npos
        || source.path.empty() || !source.path.is_absolute()) {
        return false;
    }
    if (std::any_of(source.name.begin(), source.name.end(), [](unsigned char ch) {
            return ch < 0x20 || ch == 0x7f;
        })) {
        return false;
    }
    return std::none_of(source.id.begin(), source.id.end(), [](unsigned char ch) {
        return !((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
            || (ch >= '0' && ch <= '9') || ch == '-');
    });
}

std::optional<std::string> serialize(
    const std::vector<ExternalResourceSourceDefinition>& sources,
    std::string* error)
{
    if (sources.size() > kMaximumSources) {
        setError(error, "A project can have at most 64 external reference sources.");
        return std::nullopt;
    }

    std::set<std::string> ids;
    std::set<std::string> paths;
    Json root = Json::object();
    root["format"] = kFormatId;
    root["schemaVersion"] = kSchemaVersion;
    root["sources"] = Json::array();

    for (const auto& source : sources) {
        if (!validDefinition(source)) {
            setError(error, "Invalid external resource source metadata.");
            return std::nullopt;
        }
        const std::string path = lowerAscii(pathToUtf8(source.path.lexically_normal()));
        if (!ids.insert(source.id).second || !paths.insert(path).second) {
            setError(error, "External resource source identities and paths must be unique.");
            return std::nullopt;
        }

        Json item = Json::object();
        item["id"] = source.id;
        item["name"] = source.name;
        item["path"] = pathToUtf8(source.path.lexically_normal());
        root["sources"].push_back(std::move(item));
    }

    try {
        return root.dump(2) + "\n";
    } catch (const std::exception& exception) {
        setError(error, std::string("Could not serialize external resource source metadata: ") + exception.what());
        return std::nullopt;
    }
}

std::optional<std::vector<ExternalResourceSourceDefinition>> deserialize(
    const Json& root,
    std::string* error)
{
    if (!root.is_object()) {
        setError(error, "External resource source metadata must be a JSON object.");
        return std::nullopt;
    }
    const auto format = root.find("format");
    const auto version = root.find("schemaVersion");
    const auto sources = root.find("sources");
    bool supportedVersion = false;
    if (version != root.end() && version->is_number_integer()) {
        if (version->is_number_unsigned()) {
            supportedVersion = version->get<std::uint64_t>() == kSchemaVersion;
        } else {
            supportedVersion = version->get<std::int64_t>() == static_cast<std::int64_t>(kSchemaVersion);
        }
    }
    if (format == root.end() || !format->is_string() || format->get<std::string>() != kFormatId
        || !supportedVersion
        || sources == root.end() || !sources->is_array() || sources->size() > kMaximumSources) {
        setError(error, "Unsupported or invalid external resource source metadata format.");
        return std::nullopt;
    }

    std::vector<ExternalResourceSourceDefinition> result;
    result.reserve(sources->size());
    std::set<std::string> ids;
    std::set<std::string> paths;
    for (const Json& item : *sources) {
        if (!item.is_object()) {
            setError(error, "Invalid external resource source entry.");
            return std::nullopt;
        }
        const auto id = item.find("id");
        const auto name = item.find("name");
        const auto path = item.find("path");
        if (id == item.end() || !id->is_string()
            || name == item.end() || !name->is_string()
            || path == item.end() || !path->is_string()) {
            setError(error, "External resource source entries require string id, name and path fields.");
            return std::nullopt;
        }

        ExternalResourceSourceDefinition definition;
        definition.id = id->get<std::string>();
        definition.name = name->get<std::string>();
        definition.path = pathFromUtf8(path->get<std::string>());
        if (!validDefinition(definition)) {
            setError(error, "Invalid external resource source identity, name or absolute path.");
            return std::nullopt;
        }

        const std::string normalizedPath = lowerAscii(pathToUtf8(definition.path.lexically_normal()));
        if (!ids.insert(definition.id).second || !paths.insert(normalizedPath).second) {
            setError(error, "External resource source identities and paths must be unique.");
            return std::nullopt;
        }
        result.push_back(std::move(definition));
    }

    if (error != nullptr) {
        error->clear();
    }
    return result;
}

bool replaceFile(const fs::path& temporary, const fs::path& destination, std::string* error)
{
    std::error_code ec;
    fs::rename(temporary, destination, ec);
    if (!ec) {
        return true;
    }

    std::error_code existsError;
    if (!fs::exists(destination, existsError)) {
        setError(error, existsError ? "Could not inspect existing external resource metadata: " + existsError.message()
                                    : "Could not install external resource metadata: " + ec.message());
        return false;
    }

    fs::path backup = destination;
    backup += ".bak";
    ec.clear();
    fs::remove(backup, ec);
    ec.clear();
    fs::rename(destination, backup, ec);
    if (ec) {
        setError(error, "Could not preserve existing external resource metadata: " + ec.message());
        return false;
    }

    ec.clear();
    fs::rename(temporary, destination, ec);
    if (ec) {
        const std::string installError = ec.message();
        std::error_code restoreError;
        fs::rename(backup, destination, restoreError);
        setError(error, restoreError
            ? "Could not install external resource metadata or restore its previous version: "
                + installError + "; " + restoreError.message()
            : "Could not install external resource metadata; the previous version was restored: " + installError);
        return false;
    }

    fs::remove(backup, ec);
    return true;
}

} // namespace

fs::path ExternalResourceSourceStore::metadataPath(const Project& project)
{
    return project.workspace().editorDataPath() / "external_resource_sources.json";
}

std::optional<std::vector<ExternalResourceSourceDefinition>> ExternalResourceSourceStore::load(
    const Project& project,
    std::string* error)
{
    const fs::path path = metadataPath(project);
    if (!project.workspace().isSafeContentPath(path)) {
        setError(error, "External resource source metadata path resolves outside the project workspace: " + path.string());
        return std::nullopt;
    }
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory || (!ec && status.type() == fs::file_type::not_found)) {
        if (error != nullptr) error->clear();
        return std::vector<ExternalResourceSourceDefinition>{};
    }
    if (ec) {
        setError(error, "Could not inspect external resource source metadata: " + ec.message());
        return std::nullopt;
    }
    if (status.type() != fs::file_type::regular) {
        setError(error, "External resource source metadata must be a regular file: " + path.string());
        return std::nullopt;
    }

    const auto size = fs::file_size(path, ec);
    if (ec || size > kMaximumMetadataSize) {
        setError(error, ec ? "Could not inspect external resource source metadata size: " + ec.message()
                           : "External resource source metadata exceeds the 1 MiB size limit.");
        return std::nullopt;
    }

    std::ifstream input(path, std::ios::binary);
    if (!input) {
        setError(error, "Could not open external resource source metadata: " + path.string());
        return std::nullopt;
    }
    const std::string text{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    const Json json = Json::parse(text, nullptr, false);
    if (json.is_discarded()) {
        setError(error, "External resource source metadata is not valid JSON: " + path.string());
        return std::nullopt;
    }
    return deserialize(json, error);
}

bool ExternalResourceSourceStore::save(
    const Project& project,
    const std::vector<ExternalResourceSourceDefinition>& sources,
    std::string* error)
{
    const auto contents = serialize(sources, error);
    if (!contents) {
        return false;
    }

    const fs::path destination = metadataPath(project);
    if (!project.workspace().isSafeContentPath(destination)) {
        setError(error, "External resource source metadata path resolves outside the project workspace: " + destination.string());
        return false;
    }
    std::error_code ec;
    fs::create_directories(destination.parent_path(), ec);
    if (ec) {
        setError(error, "Could not create MUCK metadata directory: " + ec.message());
        return false;
    }

    fs::path temporary = destination;
    temporary += ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            setError(error, "Could not create temporary external resource metadata: " + temporary.string());
            return false;
        }
        output.write(contents->data(), static_cast<std::streamsize>(contents->size()));
        output.close();
        if (!output) {
            fs::remove(temporary, ec);
            setError(error, "Could not write temporary external resource metadata: " + temporary.string());
            return false;
        }
    }

    if (!replaceFile(temporary, destination, error)) {
        fs::remove(temporary, ec);
        return false;
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace geck::project
