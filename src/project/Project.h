#pragma once

#include <filesystem>
#include <string>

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

    [[nodiscard]] const ProjectDescriptor& descriptor() const noexcept;
    [[nodiscard]] const ProjectWorkspace& workspace() const noexcept;
    [[nodiscard]] const TargetProfile& targetProfile() const;
    [[nodiscard]] bool isFissionMod() const;
    [[nodiscard]] bool isTotalConversion() const;

    /// Display names can change without changing generated FISSION identifiers.
    [[nodiscard]] bool setDisplayName(std::string displayName, std::string* error = nullptr);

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
