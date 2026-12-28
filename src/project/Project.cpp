#include "project/Project.h"

#include "project/ProjectDescriptorStore.h"

#include <stdexcept>
#include <system_error>
#include <filesystem>
#include <utility>

namespace geck::project {

Project::Project(ProjectDescriptor descriptor, ProjectWorkspace workspace)
    : _descriptor(std::move(descriptor))
    , _workspace(std::move(workspace))
{
}

Project Project::create(ProjectDescriptor descriptor, const std::filesystem::path& workspaceRoot)
{
    if (descriptor.projectId.empty()) {
        descriptor.projectId = generateProjectId();
    }

    const auto issues = validateProjectDescriptor(descriptor);
    if (!issues.empty()) {
        throw std::invalid_argument("Invalid project descriptor: " + issues.front().message);
    }

    return Project(std::move(descriptor), ProjectWorkspace(workspaceRoot));
}

std::optional<Project> Project::open(
    const std::filesystem::path& workspaceRoot,
    std::string* error)
{
    try {
        ProjectWorkspace workspace(workspaceRoot);
        auto descriptor = ProjectDescriptorStore::load(workspace.descriptorPath(), error);
        if (!descriptor) {
            return std::nullopt;
        }
        if (error != nullptr) {
            error->clear();
        }
        return Project(std::move(*descriptor), std::move(workspace));
    } catch (const std::exception& exception) {
        if (error != nullptr) {
            *error = exception.what();
        }
        return std::nullopt;
    }
}

bool Project::save(std::string* error) const
{
    return ProjectDescriptorStore::save(_descriptor, _workspace.descriptorPath(), error);
}

bool Project::createWorkspace(std::string* error) const
{
    namespace fs = std::filesystem;
    const fs::path& root = _workspace.rootPath();
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(root, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) {
        if (error != nullptr) {
            *error = "Unable to inspect project workspace destination: " + ec.message();
        }
        return false;
    }
    if (status.type() != fs::file_type::not_found) {
        if (error != nullptr) {
            *error = "Project workspace destination already exists";
        }
        return false;
    }

    ec.clear();
    fs::create_directories(root.parent_path(), ec);
    if (ec) {
        if (error != nullptr) {
            *error = "Unable to create project workspace parent directory: " + ec.message();
        }
        return false;
    }

    ec.clear();
    if (!fs::create_directory(root, ec) || ec) {
        if (error != nullptr) {
            *error = ec ? "Unable to create project workspace: " + ec.message()
                        : "Project workspace destination already exists";
        }
        return false;
    }

    const auto cleanup = [&root]() {
        std::error_code cleanupError;
        fs::remove_all(root, cleanupError);
    };

    for (const std::string_view directory : targetProfile().workspaceDirectories) {
        ec.clear();
        fs::create_directories(root / fs::path(directory), ec);
        if (ec) {
            if (error != nullptr) {
                *error = "Unable to create project content directory '" + std::string(directory)
                    + "': " + ec.message();
            }
            cleanup();
            return false;
        }
    }

    ec.clear();
    fs::create_directory(_workspace.editorDataPath(), ec);
    if (ec) {
        if (error != nullptr) {
            *error = "Unable to create MUCK project metadata directory: " + ec.message();
        }
        cleanup();
        return false;
    }

    if (!save(error)) {
        cleanup();
        return false;
    }

    if (error != nullptr) {
        error->clear();
    }
    return true;
}

const ProjectDescriptor& Project::descriptor() const noexcept
{
    return _descriptor;
}

const ProjectWorkspace& Project::workspace() const noexcept
{
    return _workspace;
}

const TargetProfile& Project::targetProfile() const
{
    const TargetProfile* profile = findTargetProfile(_descriptor.target);
    if (profile == nullptr) {
        throw std::logic_error("Project contains an unsupported target profile");
    }
    return *profile;
}

std::vector<std::filesystem::path> Project::resourceDirectories() const
{
    std::vector<std::filesystem::path> paths;
    paths.reserve(targetProfile().workspaceDirectories.size());
    for (const std::string_view directory : targetProfile().workspaceDirectories) {
        paths.push_back(_workspace.rootPath() / std::filesystem::path(directory));
    }
    return paths;
}

bool Project::isFissionMod() const
{
    return targetProfile().packageKind == PackageKind::FissionMod;
}

bool Project::isTotalConversion() const
{
    return targetProfile().packageKind == PackageKind::TotalConversion;
}

bool Project::setDisplayName(std::string displayName, std::string* error)
{
    if (displayName.find_first_not_of(" \t\r\n") == std::string::npos) {
        if (error != nullptr) {
            *error = "Project display name cannot be empty";
        }
        return false;
    }
    _descriptor.displayName = std::move(displayName);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Project::setDependencies(std::vector<std::string> dependencies, std::string* error)
{
    ProjectDescriptor candidate = _descriptor;
    candidate.dependencies = std::move(dependencies);
    const auto issues = validateProjectDescriptor(candidate);
    if (!issues.empty()) {
        if (error != nullptr) {
            *error = issues.front().field + ": " + issues.front().message;
        }
        return false;
    }
    _descriptor.dependencies = std::move(candidate.dependencies);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Project::setInternalName(std::string internalName, std::string* error)
{
    if (internalName == _descriptor.internalName) {
        if (error != nullptr) {
            error->clear();
        }
        return true;
    }
    if (_descriptor.internalNameLocked) {
        if (error != nullptr) {
            *error = "Project internal name is locked because generated identities depend on it";
        }
        return false;
    }
    if (!isValidInternalName(internalName)) {
        if (error != nullptr) {
            *error = "Internal name must contain 1-64 ASCII letters, digits or underscores";
        }
        return false;
    }
    _descriptor.internalName = std::move(internalName);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

void Project::lockInternalName() noexcept
{
    _descriptor.internalNameLocked = true;
}

} // namespace geck::project
