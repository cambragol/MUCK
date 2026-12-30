#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "project/ProjectDescriptor.h"

namespace geck::project {

/// Reads and writes the versioned JSON project descriptor.
/// The store is Qt-free and does not create the rest of the workspace layout.
class ProjectDescriptorStore final {
public:
    static constexpr std::string_view kFormatId = "muck-project";
    static constexpr std::uintmax_t kMaximumDescriptorSize = 1024 * 1024;

    /// Serialize a valid descriptor to UTF-8 JSON. Returns nullopt and sets error
    /// when validation fails.
    [[nodiscard]] static std::optional<std::string> serialize(
        const ProjectDescriptor& descriptor,
        std::string* error = nullptr);

    /// Parse and validate a UTF-8 JSON descriptor.
    [[nodiscard]] static std::optional<ProjectDescriptor> deserialize(
        std::string_view jsonText,
        std::string* error = nullptr);

    /// Save to a file, creating its parent directory when needed. Existing files
    /// are replaced through a sibling temporary file so an interrupted write does
    /// not leave a partially-written project descriptor.
    [[nodiscard]] static bool save(
        const ProjectDescriptor& descriptor,
        const std::filesystem::path& path,
        std::string* error = nullptr);

    /// Load a descriptor from disk. Files larger than 1 MiB are rejected.
    [[nodiscard]] static std::optional<ProjectDescriptor> load(
        const std::filesystem::path& path,
        std::string* error = nullptr);
};

} // namespace geck::project
