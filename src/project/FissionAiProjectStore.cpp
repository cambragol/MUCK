#include "project/FissionAiProjectStore.h"

#include "project/ProjectDescriptor.h"
#include "reader/IniParser.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

namespace geck::project {
namespace {

namespace fs = std::filesystem;

void setError(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
}

std::optional<fs::path> projectAiPath(const Project& project, std::string* error)
{
    const auto relative = fissionAiProjectRelativePath(project.descriptor().internalName);
    if (!relative) {
        setError(error, "Could not determine the FISSION combat-AI path");
        return std::nullopt;
    }
    const auto path = project.workspace().resolveContentPath(*relative);
    if (!path || !project.workspace().isSafeContentPath(*path)) {
        setError(error, "FISSION combat-AI path is not safe inside the project workspace: " + *relative);
        return std::nullopt;
    }
    return path;
}

bool writeAtomic(const fs::path& destination, const std::string& contents, std::string* error)
{
    std::error_code ec;
    fs::create_directories(destination.parent_path(), ec);
    if (ec) {
        setError(error, "Could not create the combat-AI output directory: " + ec.message());
        return false;
    }

    const std::string transactionId = generateProjectId();
    fs::path temporary = destination;
    temporary += ".tmp." + transactionId;
    fs::path backup = destination;
    backup += ".bak." + transactionId;

    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            setError(error, "Could not create temporary combat-AI output: " + temporary.string());
            return false;
        }
        output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        output.close();
        if (!output) {
            fs::remove(temporary, ec);
            setError(error, "Could not write temporary combat-AI output: " + temporary.string());
            return false;
        }
    }

    ec.clear();
    const fs::file_status status = fs::symlink_status(destination, ec);
    const bool exists = !ec && status.type() != fs::file_type::not_found;
    if (ec == std::errc::no_such_file_or_directory) {
        ec.clear();
    } else if (ec) {
        fs::remove(temporary, ec);
        setError(error, "Could not inspect existing combat-AI output: " + ec.message());
        return false;
    }
    if (exists && status.type() != fs::file_type::regular) {
        fs::remove(temporary, ec);
        setError(error, "Existing combat-AI output is not a regular file: " + destination.string());
        return false;
    }

    bool backedUp = false;
    if (exists) {
        fs::rename(destination, backup, ec);
        if (ec) {
            fs::remove(temporary, ec);
            setError(error, "Could not protect the previous combat-AI output: " + ec.message());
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
        setError(error, "Could not install combat-AI output: " + installError);
        return false;
    }

    if (backedUp) {
        fs::remove(backup, ec);
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace

std::optional<FissionAiProject> FissionAiProjectStore::load(const Project& project, std::string* error)
{
    if (!project.isFissionMod()) {
        setError(error, "Combat-AI authoring is not available for total-conversion projects");
        return std::nullopt;
    }

    const auto path = projectAiPath(project, error);
    if (!path) {
        return std::nullopt;
    }

    std::error_code ec;
    const fs::file_status status = fs::symlink_status(*path, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        ec.clear();
        if (error != nullptr) {
            error->clear();
        }
        return FissionAiProject{};
    }
    if (ec) {
        setError(error, "Could not inspect project combat-AI file: " + ec.message());
        return std::nullopt;
    }
    if (status.type() != fs::file_type::regular) {
        setError(error, "Project combat-AI path must be a regular file: " + path->string());
        return std::nullopt;
    }

    std::ifstream input(*path, std::ios::binary);
    if (!input) {
        setError(error, "Could not open project combat-AI file: " + path->string());
        return std::nullopt;
    }

    FissionAiProject result;
    FissionAiPacketDefinition* current = nullptr;
    ini::parse(input,
        [&](const std::string& sectionName) {
            result.packets.push_back({});
            current = &result.packets.back();
            current->name = sectionName;
        },
        [&](const std::string& key, const std::string& value) {
            if (current != nullptr && key != "packet_num") {
                current->fields[key] = value;
            }
        });

    const auto issues = validateFissionAiProject(project.descriptor(), result);
    if (!issues.empty()) {
        setError(error, issues.front().field + ": " + issues.front().message);
        return std::nullopt;
    }
    if (error != nullptr) {
        error->clear();
    }
    return result;
}

bool FissionAiProjectStore::save(
    const Project& project,
    const FissionAiProject& aiProject,
    std::string* error)
{
    if (!project.isFissionMod()) {
        setError(error, "Combat-AI authoring can only be saved for FISSION mod projects");
        return false;
    }

    const auto runtimeFiles = serializeFissionAiProject(project.descriptor(), aiProject, error);
    if (!runtimeFiles) {
        return false;
    }

    const auto path = projectAiPath(project, error);
    if (!path) {
        return false;
    }
    return writeAtomic(*path, runtimeFiles->files.front().contents, error);
}

} // namespace geck::project
