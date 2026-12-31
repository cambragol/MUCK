#pragma once

#include "fission/FissionScriptDependencyAnalyzer.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::resource {
class GameResources;
}

namespace geck::fission {

enum class FissionScriptTargetStatus {
    Compatible,
    Remappable,
    Missing,
    Different,
    Unverified,
};

struct FissionScriptTargetDependency {
    std::string symbol;
    FissionScriptDependencyKind kind = FissionScriptDependencyKind::Prototype;
    FissionScriptTargetStatus status = FissionScriptTargetStatus::Unverified;
    std::int64_t sourceValue = 0;
    std::optional<std::int64_t> targetValue;
    std::string detail;
};

struct FissionScriptTargetCompatibility {
    bool evaluated = false;
    std::vector<FissionScriptTargetDependency> dependencies;

    [[nodiscard]] std::size_t count(FissionScriptTargetStatus status) const noexcept;
};

/// Conservative, read-only comparison of analyzed source references against two
/// mounted FISSION resource sets. A match is reported only when resource identity
/// can be established; numeric index availability alone is never treated as proof.
class FissionScriptDependencyCompatibilityAnalyzer final {
public:
    [[nodiscard]] static FissionScriptTargetCompatibility analyze(
        const FissionScriptDependencyAnalysis& analysis,
        resource::GameResources& source,
        resource::GameResources& target,
        std::string_view targetModName);
};

[[nodiscard]] const char* fissionScriptTargetStatusName(FissionScriptTargetStatus status) noexcept;

} // namespace geck::fission
