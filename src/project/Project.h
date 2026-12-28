#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "project/ProjectDescriptor.h"
#include "project/ProjectWorkspace.h"

namespace geck::project {

/// The in-memory representation of an open MUCK project.
/// Creating a Project object does not create directories or write descriptor files.
class Project final {
public:
    [[nodiscard]] static Project create(
        ProjectDescriptor descriptor,
        const std::filesystem::path& workspaceRoot);

    /// Open an existing project by its workspace root (the directory containing
    /// project.muck). Returns nullopt and sets error when loading or validation fails.
    [[nodiscard]] static std::optional<Project> open(
        const std::filesystem::path& workspaceRoot,
        std::string* error = nullptr);

    /// Persist the current descriptor to project.muck. The workspace root is
    /// created when necessary; target content directories are created in Step 1C.
    [[nodiscard]] bool save(std::string* error = nullptr) const;

    /// Create a new workspace on disk. The destination must not already exist.
    /// On failure, only the workspace directory created by this call is removed.
    [[nodiscard]] bool createWorkspace(std::string* error = nullptr) const;

    [[nodiscard]] const ProjectDescriptor& descriptor() const noexcept;
    [[nodiscard]] const ProjectWorkspace& workspace() const noexcept;
    [[nodiscard]] const TargetProfile& targetProfile() const;
    /// Absolute paths to the resource roots owned by this project, in target-profile order.
    [[nodiscard]] std::vector<std::filesystem::path> resourceDirectories() const;
    [[nodiscard]] bool isFissionMod() const;
    [[nodiscard]] bool isTotalConversion() const;

    /// Display names can change without changing generated FISSION identifiers.
    [[nodiscard]] bool setDisplayName(std::string displayName, std::string* error = nullptr);

    /// Replace the project's FISSION dependency list after validating names, limits
    /// and target compatibility. Dependencies are stored as mod internal names.
    [[nodiscard]] bool setDependencies(std::vector<std::string> dependencies, std::string* error = nullptr);

    /// The internal name is used by FISSION's generated-ID namespaces and package
    /// naming. Once content has used it, callers lock it to prevent accidental drift.
    [[nodiscard]] bool setInternalName(std::string internalName, std::string* error = nullptr);
    void lockInternalName() noexcept;

private:
    Project(ProjectDescriptor descriptor, ProjectWorkspace workspace);

    ProjectDescriptor _descriptor;
    ProjectWorkspace _workspace;
};

} // namespace geck::project
