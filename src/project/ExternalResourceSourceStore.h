#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "project/Project.h"

namespace geck::project {

/// Project-persisted identity for one external, read-only reference source.
/// The path is absolute so the source can be restored when the project is reopened.
struct ExternalResourceSourceDefinition {
    std::string id;
    std::string name;
    std::filesystem::path path;
};

/// Reads and writes the project's external reference-source list in .muck metadata.
/// This sidecar deliberately does not change project.muck's schema version.
class ExternalResourceSourceStore final {
public:
    [[nodiscard]] static std::optional<std::vector<ExternalResourceSourceDefinition>> load(
        const Project& project,
        std::string* error = nullptr);

    [[nodiscard]] static bool save(
        const Project& project,
        const std::vector<ExternalResourceSourceDefinition>& sources,
        std::string* error = nullptr);

    [[nodiscard]] static std::filesystem::path metadataPath(const Project& project);
};

} // namespace geck::project
