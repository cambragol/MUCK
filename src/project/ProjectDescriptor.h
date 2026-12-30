#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "project/ProjectTarget.h"

namespace geck::project {

inline constexpr std::uint32_t kCurrentProjectSchemaVersion = 2;
inline constexpr std::uint32_t kPreviousProjectSchemaVersion = 1;
inline constexpr std::size_t kMaximumInternalNameLength = 64;
inline constexpr std::size_t kMaximumFissionDependencyNameLength = 63;
inline constexpr std::size_t kMaximumFissionDependencies = 16;

/// Persistent project metadata. Serialization is deliberately kept separate from
/// this domain model so the descriptor format can be reviewed independently.
struct ProjectDescriptor {
    std::uint32_t schemaVersion = kCurrentProjectSchemaVersion;
    std::string projectId;
    std::string displayName;
    std::string internalName;
    std::string author;
    std::string description;
    std::string version = "0.1.0";
    TargetProfileId target = TargetProfileId::FissionFallout2;
    bool internalNameLocked = false;
    std::vector<std::string> dependencies;
};

enum class DescriptorIssueCode {
    UnsupportedSchemaVersion,
    InvalidProjectId,
    EmptyDisplayName,
    InvalidInternalName,
    EmptyVersion,
    UnsupportedTarget,
    InvalidDependencies,
};

struct DescriptorIssue {
    DescriptorIssueCode code;
    std::string field;
    std::string message;
};

/// Generate a lowercase UUID v4 suitable for the persistent projectId field.
[[nodiscard]] std::string generateProjectId();

/// Check whether a value has the standard 8-4-4-4-12 UUID text layout.
[[nodiscard]] bool isValidProjectId(std::string_view value) noexcept;

/// Internal names are portable package/namespace identifiers, not display text.
/// Only ASCII letters, digits and underscore are accepted. This avoids punctuation
/// being discarded by some FISSION namespace-key normalizers.
[[nodiscard]] bool isValidInternalName(std::string_view value) noexcept;

/// FISSION mod names used in dependency metadata must be 1-63 ASCII letters,
/// digits or underscores. FISSION stores at most 16 dependencies.
[[nodiscard]] bool isValidFissionModName(std::string_view value) noexcept;

/// Validate required metadata and target selection. Author and description are optional.
[[nodiscard]] std::vector<DescriptorIssue> validateProjectDescriptor(
    const ProjectDescriptor& descriptor);

} // namespace geck::project
