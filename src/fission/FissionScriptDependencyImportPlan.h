#pragma once

#include "fission/FissionScriptDependencyCompatibility.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace geck::project {
class Project;
}

namespace geck::resource {
class GameResources;
}

namespace geck::fission {

enum class FissionScriptImportPlanItemKind {
    GlobalVariable,
    Prototype,
    Script,
    IncludeFile,
    SymbolRewrite,
};

struct FissionScriptImportPlanItem {
    FissionScriptImportPlanItemKind kind = FissionScriptImportPlanItemKind::Prototype;
    std::string identity;
    std::filesystem::path sourcePath;
    std::filesystem::path targetPath;
    std::filesystem::path secondaryTargetPath;
    std::vector<std::filesystem::path> additionalTargetPaths;
    std::optional<std::int64_t> sourceValue;
    std::optional<std::int64_t> targetValue;
    std::optional<std::int64_t> secondaryTargetValue;
    std::optional<int> initialValue;
    std::optional<int> localVarsCount;
    std::size_t sourceLine = 0;
    std::string sourceExpression;
    std::string detail;
};

/// DEFERRED FEATURE: general cross-mod SSL/resource import is intentionally paused until the
/// Fallout 2/FISSION authoring suite is complete. Retain the read-only planner and regression
/// coverage; resume dependency-closure expansion in the dedicated migration phase.
/// An in-memory, read-only proposal for importing one SSL and its supported
/// dependency closure into a FISSION project. Building a plan never writes files.
struct FissionScriptDependencyImportPlan {
    bool previewable = false;
    bool executionReady = false;
    bool prototypeScanComplete = false;
    std::size_t prototypeFilesInspected = 0;
    std::size_t transitiveDependencyCount = 0;
    std::string scriptName;
    std::vector<FissionScriptImportPlanItem> items;
    std::vector<std::string> warnings;
    std::vector<std::string> blockers;

    [[nodiscard]] std::size_t count(FissionScriptImportPlanItemKind kind) const noexcept;
    [[nodiscard]] std::string toText() const;
};

class FissionScriptDependencyImportPlanner final {
public:
    [[nodiscard]] static FissionScriptDependencyImportPlan build(
        const FissionScriptDependencyAnalysis& analysis,
        const FissionScriptTargetCompatibility& compatibility,
        resource::GameResources& source,
        resource::GameResources& target,
        const project::Project& targetProject);
};

} // namespace geck::fission
