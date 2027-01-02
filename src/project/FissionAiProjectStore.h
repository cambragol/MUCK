#pragma once

#include "project/FissionAiProject.h"
#include "project/Project.h"

#include <optional>
#include <string>

namespace geck::project {

/// Loads and saves the project's runtime data/ai_<mod>.txt combat-AI file.
class FissionAiProjectStore final {
public:
    [[nodiscard]] static std::optional<FissionAiProject> load(
        const Project& project,
        std::string* error = nullptr);

    [[nodiscard]] static bool save(
        const Project& project,
        const FissionAiProject& aiProject,
        std::string* error = nullptr);
};

} // namespace geck::project
