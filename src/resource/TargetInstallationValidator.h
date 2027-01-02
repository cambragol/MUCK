#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace geck::project {
struct TargetProfile;
}

namespace geck::resource {

/// Result of checking that a selected installation can provide the base resources
/// required by MUCK. This verifies structure and readability; it does not claim to
/// prove the game's identity. Identity is selected by the project target and explicitly
/// confirmed by the user when automatic identification is unavailable.
struct TargetInstallationValidation {
    bool valid = false;
    std::filesystem::path rootPath;
    std::vector<std::filesystem::path> dataPaths;
    std::vector<std::string> missingResources;
    std::string error;
};

/// Verify a target installation without changing application settings or global mounts.
/// Accepts the installation directory or a selected `data`, `master`, or `critter` layer.
/// Both DAT archives and extracted directories (`master.dat`/`critter.dat` or `master`/`critter`)
/// are supported. The effective ordered data paths are returned for runtime use.
[[nodiscard]] TargetInstallationValidation validateTargetInstallation(
    const std::filesystem::path& selectedPath,
    const project::TargetProfile& target);

} // namespace geck::resource
