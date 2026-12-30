#pragma once

#include <filesystem>
#include <string_view>

namespace geck::project {

/// True when a resource path is generated or indexed by MUCK's FISSION project
/// model and must not be copied verbatim from another game into a project.
[[nodiscard]] bool isFissionManagedResourcePath(std::string_view relativePath) noexcept;

/// FISSION map resources use the canonical uppercase MAPS directory. Normalize
/// that first path component without changing the map filename or its extension.
[[nodiscard]] std::filesystem::path canonicalFissionMapResourcePath(
    const std::filesystem::path& relativePath);

} // namespace geck::project
