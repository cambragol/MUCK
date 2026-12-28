#pragma once

#include <optional>
#include <string>

#include "project/FissionMapProject.h"
#include "project/Project.h"

namespace geck::project {

/// Loads and persists MUCK's editable FISSION map metadata. The private JSON
/// document lives under .muck/; save() also regenerates the runtime registry
/// and message files in the project workspace as one recoverable file update.
class FissionMapProjectStore final {
public:
    [[nodiscard]] static std::optional<FissionMapProject> load(
        const Project& project,
        std::string* error = nullptr);

    [[nodiscard]] static bool save(
        const Project& project,
        const FissionMapProject& mapProject,
        std::string* error = nullptr);
};

} // namespace geck::project
