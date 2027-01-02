#pragma once

#include "project/FissionDialogueProject.h"
#include "project/Project.h"

#include <optional>
#include <string>
#include <string_view>

namespace geck::project {

/// Persists the editable FISSION dialogue graph as private MUCK metadata.
/// Runtime .msg and SSL include files are produced separately by the serializer.
class FissionDialogueProjectStore final {
public:
    [[nodiscard]] static std::optional<FissionDialogueProject> load(
        const Project& project,
        std::string_view scriptName,
        std::string* error = nullptr);

    [[nodiscard]] static bool save(
        const Project& project,
        const FissionDialogueProject& dialogue,
        std::string* error = nullptr);
};

} // namespace geck::project
