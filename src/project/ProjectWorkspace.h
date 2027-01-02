#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace geck::project {

/// Path semantics for one project workspace. This class does not create or delete
/// files; workspace creation is a separate operation built on this path model.
class ProjectWorkspace final {
public:
    static constexpr std::string_view kDescriptorFileName = "project.muck";
    static constexpr std::string_view kEditorDirectoryName = ".muck";

    explicit ProjectWorkspace(std::filesystem::path root);

    [[nodiscard]] const std::filesystem::path& rootPath() const noexcept;
    [[nodiscard]] std::filesystem::path descriptorPath() const;
    [[nodiscard]] std::filesystem::path editorDataPath() const;

    /// Find the owning project for an existing map file under its `maps/` or `MAPS/` folder.
    /// Returns the workspace root and the map path relative to it.
    [[nodiscard]] static std::optional<std::filesystem::path> rootContainingMap(
        const std::filesystem::path& mapPath,
        std::filesystem::path& relativeMapPath);

    /// Resolve a relative game-content path inside this workspace.
    /// Absolute paths, parent traversal and editor-only paths are rejected.
    [[nodiscard]] std::optional<std::filesystem::path> resolveContentPath(
        std::string_view relativePath) const;

    /// Check that a destination's existing parent path resolves inside this workspace.
    /// This rejects project subdirectories that are symlinks to locations such as the base game.
    [[nodiscard]] bool isSafeContentPath(const std::filesystem::path& path) const;

    /// Return the normalized archive-relative path for a content path, or nullopt
    /// when the path is invalid or belongs to MUCK's private project metadata.
    [[nodiscard]] std::optional<std::string> archiveRelativePath(
        std::string_view relativePath) const;

    [[nodiscard]] static bool isEditorOnlyPath(std::string_view relativePath);

private:
    std::filesystem::path _root;
};

} // namespace geck::project
