#pragma once

#include "fission/FissionScriptDependencyImportPlan.h"
#include "ui/FissionScriptCompiler.h"

#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace geck::project {
class Project;
}

namespace geck {

using FissionScriptImportTargetValidator = std::function<bool(
    std::string_view scriptName,
    int plannedScriptIndex,
    const std::vector<std::pair<int, std::string>>& plannedGvarSlots,
    std::string& error)>;

struct FissionScriptImportResult {
    bool success = false;
    std::string error;
    FissionScriptCompileResult compilation;
};

/// Executes the currently supported portion of a FISSION SSL dependency plan.
/// All source files are copied and rewritten in a temporary project, compiled
/// there, and only then committed to the real project as one rollback-capable
/// operation together with GVAR and script registration metadata.
class FissionScriptDependencyImporter final {
public:
    [[nodiscard]] static FissionScriptImportResult execute(
        const fission::FissionScriptDependencyImportPlan& plan,
        const project::Project& targetProject,
        const FissionScriptImportTargetValidator& validateTarget = {});
};

} // namespace geck
