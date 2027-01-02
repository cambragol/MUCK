#pragma once

#include "project/FissionGameContentProject.h"
#include "project/Project.h"

#include <optional>
#include <string>

namespace geck::project {

/// Loads and atomically saves MUCK's GVAR/Quest authoring metadata together
/// with the corresponding FISSION runtime registration and quest message files.
class FissionGameContentProjectStore final {
public:
    [[nodiscard]] static std::optional<FissionGameContentProject> load(
        const Project& project,
        std::string* error = nullptr);

    [[nodiscard]] static bool save(
        const Project& project,
        const FissionGameContentProject& content,
        const FissionGameContentResolveContext& resolver,
        std::string* error = nullptr);
};

} // namespace geck::project
