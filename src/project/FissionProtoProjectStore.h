#pragma once

#include "project/FissionProtoProject.h"
#include "project/Project.h"

#include <optional>
#include <string>

namespace geck::project {

/// Loads and persists MUCK's editable FISSION prototype definitions. save()
/// regenerates the six runtime prototype lists and six typed message files.
class FissionProtoProjectStore final {
public:
    [[nodiscard]] static std::optional<FissionProtoProject> load(
        const Project& project,
        std::string* error = nullptr);

    [[nodiscard]] static bool save(
        const Project& project,
        const FissionProtoProject& protoProject,
        std::string* error = nullptr);
};

} // namespace geck::project
