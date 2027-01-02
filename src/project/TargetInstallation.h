#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "project/ProjectTarget.h"
#include "project/ProjectWorkspace.h"

namespace geck::project {

/// A machine-local binding between a project target profile and the installation
/// that supplies its base-game resources. Paths are deliberately not stored in
/// project.muck so a project can be moved to another computer and relinked there.
enum class TargetInstallationIdentitySource {
    AutomaticallyDetected,
    UserConfirmed,
};

struct TargetInstallation {
    TargetGameId game = TargetGameId::Fallout2;
    std::filesystem::path rootPath;
    TargetInstallationIdentitySource identitySource = TargetInstallationIdentitySource::UserConfirmed;

    [[nodiscard]] bool operator==(const TargetInstallation&) const = default;
};

/// Reads and writes the local target installation record at .muck/target-installation.json.
/// This file is intentionally excluded from portable project packages; it is not part of project.muck.
class TargetInstallationStore final {
public:
    [[nodiscard]] static std::filesystem::path path(const ProjectWorkspace& workspace);
    [[nodiscard]] static bool exists(const ProjectWorkspace& workspace);

    [[nodiscard]] static std::optional<TargetInstallation> load(
        const ProjectWorkspace& workspace,
        std::string* error = nullptr);

    [[nodiscard]] static bool save(
        const ProjectWorkspace& workspace,
        const TargetInstallation& installation,
        std::string* error = nullptr);
};

} // namespace geck::project
