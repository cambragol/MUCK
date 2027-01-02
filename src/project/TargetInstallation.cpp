#include "project/TargetInstallation.h"

#include <cstdint>
#include <fstream>
#include <exception>
#include <iterator>
#include <system_error>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

namespace geck::project {
namespace {

using Json = nlohmann::ordered_json;
namespace fs = std::filesystem;

constexpr std::uint32_t kSchemaVersion = 1;
constexpr std::uintmax_t kMaximumFileSize = 64 * 1024;
constexpr std::string_view kFileName = "target-installation.json";

void setError(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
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

bool isInsideWorkspace(const fs::path& root, const fs::path& directory, std::string* error)
{
    std::error_code ec;
    const fs::path canonicalDirectory = fs::canonical(directory, ec);
    if (ec) {
        setError(error, "Could not resolve the project metadata directory: " + ec.message());
        return false;
    }
    const fs::path relative = canonicalDirectory.lexically_relative(root);
    if (relative.empty() || relative.is_absolute() || relative == "."
        || *relative.begin() == "..") {
        setError(error, "The project metadata directory resolves outside the workspace");
        return false;
    }
    return true;
}

bool isSafeEditorDirectory(const ProjectWorkspace& workspace, std::string* error, bool allowMissing)
{
    std::error_code ec;
    const fs::path root = fs::canonical(workspace.rootPath(), ec);
    if (ec) {
        setError(error, "Could not resolve the project workspace: " + ec.message());
        return false;
    }

    const fs::path editorDirectory = workspace.editorDataPath();
    const fs::file_status status = fs::symlink_status(editorDirectory, ec);
    if (ec == std::errc::no_such_file_or_directory || status.type() == fs::file_type::not_found) {
        if (allowMissing) {
            return true;
        }
        setError(error, "The project metadata directory is missing");
        return false;
    }
    if (ec) {
        setError(error, "Could not inspect the project metadata directory: " + ec.message());
        return false;
    }
    if (status.type() != fs::file_type::directory) {
        setError(error, "The project metadata directory is not a real directory");
        return false;
    }
    return isInsideWorkspace(root, editorDirectory, error);
}

bool ensureSafeEditorDirectory(const ProjectWorkspace& workspace, std::string* error)
{
    std::error_code ec;
    const fs::path root = fs::canonical(workspace.rootPath(), ec);
    if (ec) {
        setError(error, "Could not resolve the project workspace: " + ec.message());
        return false;
    }

    const fs::path editorDirectory = workspace.editorDataPath();
    fs::file_status status = fs::symlink_status(editorDirectory, ec);
    if (ec == std::errc::no_such_file_or_directory || status.type() == fs::file_type::not_found) {
        ec.clear();
        if (!fs::create_directory(editorDirectory, ec) || ec) {
            setError(error, ec ? "Could not create the project metadata directory: " + ec.message()
                               : "The project metadata directory could not be created");
            return false;
        }
    } else if (ec) {
        setError(error, "Could not inspect the project metadata directory: " + ec.message());
        return false;
    } else if (status.type() != fs::file_type::directory) {
        setError(error, "The project metadata directory is not a real directory");
        return false;
    }

    return isInsideWorkspace(root, editorDirectory, error);
}
} // namespace

fs::path TargetInstallationStore::path(const ProjectWorkspace& workspace)
{
    return workspace.editorDataPath() / fs::path(kFileName);
}

bool TargetInstallationStore::exists(const ProjectWorkspace& workspace)
{
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(path(workspace), ec);
    return !ec && status.type() == fs::file_type::regular;
}

std::optional<TargetInstallation> TargetInstallationStore::load(
    const ProjectWorkspace& workspace,
    std::string* error)
{
    if (!isSafeEditorDirectory(workspace, error, true)) {
        return std::nullopt;
    }

    const fs::path filePath = path(workspace);
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(filePath, ec);
    if (ec == std::errc::no_such_file_or_directory || status.type() == fs::file_type::not_found) {
        setError(error, "This project has no target installation configured");
        return std::nullopt;
    }
    if (ec) {
        setError(error, "Could not inspect the target installation record: " + ec.message());
        return std::nullopt;
    }
    if (status.type() != fs::file_type::regular) {
        setError(error, "The target installation record must be a regular file");
        return std::nullopt;
    }

    const auto size = fs::file_size(filePath, ec);
    if (ec || size > kMaximumFileSize) {
        setError(error, ec ? "Could not inspect the target installation record size: " + ec.message()
                           : "The target installation record is too large");
        return std::nullopt;
    }

    std::ifstream input(filePath, std::ios::binary);
    if (!input) {
        setError(error, "Could not open the target installation record");
        return std::nullopt;
    }
    const std::string contents((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (input.bad()) {
        setError(error, "Could not read the target installation record");
        return std::nullopt;
    }

    const Json json = Json::parse(contents, nullptr, false);
    if (json.is_discarded() || !json.is_object()) {
        setError(error, "The target installation record is not a valid JSON object");
        return std::nullopt;
    }

    if (!json.contains("format") || !json["format"].is_string()
        || json["format"].get<std::string>() != "muck-target-installation") {
        setError(error, "The file is not a MUCK target installation record");
        return std::nullopt;
    }
    if (!json.contains("schemaVersion") || !json["schemaVersion"].is_number_integer()
        || json["schemaVersion"] != kSchemaVersion) {
        setError(error, "Unsupported target installation record schema version");
        return std::nullopt;
    }
    if (!json.contains("game") || !json["game"].is_string()
        || !json.contains("rootPath") || !json["rootPath"].is_string()
        || !json.contains("identitySource") || !json["identitySource"].is_string()) {
        setError(error, "The target installation record is missing required fields");
        return std::nullopt;
    }

    const TargetGame* game = findTargetGame(json["game"].get<std::string>());
    if (game == nullptr) {
        setError(error, "The target installation record names an unsupported base game");
        return std::nullopt;
    }

    TargetInstallation installation;
    installation.game = game->id;
    try {
        installation.rootPath = pathFromUtf8(json["rootPath"].get<std::string>());
    } catch (const std::exception& exception) {
        setError(error, std::string("The target installation path is invalid: ") + exception.what());
        return std::nullopt;
    }
    if (installation.rootPath.empty() || !installation.rootPath.is_absolute()) {
        setError(error, "The target installation path must be an absolute local path");
        return std::nullopt;
    }

    const std::string source = json["identitySource"].get<std::string>();
    if (source == "automatic") {
        installation.identitySource = TargetInstallationIdentitySource::AutomaticallyDetected;
    } else if (source == "user-confirmed") {
        installation.identitySource = TargetInstallationIdentitySource::UserConfirmed;
    } else {
        setError(error, "The target installation record has an unknown identity source");
        return std::nullopt;
    }

    if (error != nullptr) {
        error->clear();
    }
    return installation;
}

bool TargetInstallationStore::save(
    const ProjectWorkspace& workspace,
    const TargetInstallation& installation,
    std::string* error)
{
    if (!ensureSafeEditorDirectory(workspace, error)) {
        return false;
    }
    if (findTargetGame(installation.game) == nullptr) {
        setError(error, "Cannot save an unsupported target game identity");
        return false;
    }
    if (installation.rootPath.empty() || !installation.rootPath.is_absolute()) {
        setError(error, "Target installation path must be an absolute local path");
        return false;
    }
    if (installation.identitySource != TargetInstallationIdentitySource::AutomaticallyDetected
        && installation.identitySource != TargetInstallationIdentitySource::UserConfirmed) {
        setError(error, "Cannot save an unknown target identity confirmation state");
        return false;
    }

    Json json = Json::object();
    json["format"] = "muck-target-installation";
    json["schemaVersion"] = kSchemaVersion;
    json["game"] = std::string(findTargetGame(installation.game)->key);
    json["rootPath"] = pathToUtf8(installation.rootPath.lexically_normal());
    json["identitySource"] = installation.identitySource == TargetInstallationIdentitySource::AutomaticallyDetected
        ? "automatic" : "user-confirmed";

    const fs::path destination = path(workspace);
    fs::path temporary = destination;
    temporary += ".tmp";
    fs::path backup = destination;
    backup += ".bak";

    std::error_code preflightError;
    for (const fs::path& transient : { destination, temporary, backup }) {
        const fs::file_status transientStatus = fs::symlink_status(transient, preflightError);
        if (preflightError == std::errc::no_such_file_or_directory) {
            preflightError.clear();
            continue;
        }
        if (preflightError) {
            setError(error, "Could not inspect target installation record paths: " + preflightError.message());
            return false;
        }
        if (transientStatus.type() == fs::file_type::symlink
            || (transientStatus.type() != fs::file_type::not_found
                && transientStatus.type() != fs::file_type::regular)) {
            setError(error, "Target installation record paths must be regular files, not links or special files");
            return false;
        }
    }
    if (fs::exists(temporary, preflightError) && !preflightError) {
        fs::remove(temporary, preflightError);
        if (preflightError) {
            setError(error, "Could not remove a stale temporary target installation record: " + preflightError.message());
            return false;
        }
    }

    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            setError(error, "Could not create the temporary target installation record");
            return false;
        }
        const std::string contents = json.dump(2) + "\n";
        output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        output.flush();
        if (!output) {
            output.close();
            std::error_code removeError;
            fs::remove(temporary, removeError);
            setError(error, "Could not write the target installation record");
            return false;
        }
    }

    std::error_code ec;
    fs::rename(temporary, destination, ec);
    if (ec) {
        // On platforms where rename does not replace an existing file, preserve the old record
        // until the new one has been installed successfully.
        std::error_code existsError;
        const bool destinationExists = fs::exists(destination, existsError);
        if (existsError) {
            fs::remove(temporary, existsError);
            setError(error, "Could not inspect the existing target installation record");
            return false;
        }
        if (destinationExists) {
            // A backup left by an interrupted previous update is stale: the destination is
            // still the authoritative record. Remove it before preserving the current record.
            if (fs::exists(backup, existsError) && !existsError) {
                fs::remove(backup, existsError);
            }
            if (existsError) {
                fs::remove(temporary, existsError);
                setError(error, "Could not remove a stale target installation record backup");
                return false;
            }
            ec.clear();
            fs::rename(destination, backup, ec);
            if (ec) {
                fs::remove(temporary, existsError);
                setError(error, "Could not preserve the existing target installation record: " + ec.message());
                return false;
            }
        }
        ec.clear();
        fs::rename(temporary, destination, ec);
        if (ec) {
            const std::string installError = ec.message();
            if (destinationExists) {
                std::error_code restoreError;
                fs::rename(backup, destination, restoreError);
                setError(error, restoreError
                    ? "Could not install or restore the target installation record: " + installError + "; " + restoreError.message()
                    : "Could not install the target installation record; the previous record was restored: " + installError);
            } else {
                setError(error, "Could not install the target installation record: " + installError);
            }
            return false;
        }
        if (destinationExists) {
            fs::remove(backup, existsError);
        }
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace geck::project
