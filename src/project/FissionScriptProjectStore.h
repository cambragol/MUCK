#pragma once

#include "project/FissionScriptProject.h"
#include "project/Project.h"

#include <optional>
#include <string>

namespace geck::project {

/// Loads and persists MUCK's editable FISSION script definitions. save()
/// regenerates scripts/scripts_<mod>.lst; SSL and compiled INT files remain
/// ordinary project-owned resources and are never overwritten by this store.
class FissionScriptProjectStore final {
public:
    [[nodiscard]] static std::optional<FissionScriptProject> load(
        const Project& project,
        std::string* error = nullptr);

    [[nodiscard]] static bool save(
        const Project& project,
        const FissionScriptProject& scriptProject,
        std::string* error = nullptr);
};

} // namespace geck::project
