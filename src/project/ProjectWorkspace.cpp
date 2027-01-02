#include "project/ProjectWorkspace.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace geck::project {
namespace {

std::string normalizeSeparators(std::string_view value)
{
    std::string result(value);
    std::replace(result.begin(), result.end(), '\\', '/');
    return result;
}

std::string lowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::optional<std::filesystem::path> normalizedRelativePath(std::string_view value)
{
    if (value.empty()) {
        return std::nullopt;
    }

    const std::string normalized = normalizeSeparators(value);
    if (normalized.empty() || normalized.front() == '/') {
        return std::nullopt;
    }
    // Reject Windows drive-qualified paths even when validating on POSIX.
    if (normalized.size() >= 2 && std::isalpha(static_cast<unsigned char>(normalized[0]))
        && normalized[1] == ':') {
        return std::nullopt;
    }

    const std::filesystem::path path(normalized);
    if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) {
        return std::nullopt;
    }

    for (const auto& part : path) {
        if (part == ".." || part == ".") {
            return std::nullopt;
        }
    }

    const std::filesystem::path clean = path.lexically_normal();
    if (clean.empty() || clean == ".") {
        return std::nullopt;
    }
    return clean;
}

} // namespace

ProjectWorkspace::ProjectWorkspace(std::filesystem::path root)
{
    if (root.empty()) {
        throw std::invalid_argument("Project workspace root cannot be empty");
    }
    _root = std::filesystem::absolute(std::move(root)).lexically_normal();
}

const std::filesystem::path& ProjectWorkspace::rootPath() const noexcept
{
    return _root;
}

std::filesystem::path ProjectWorkspace::descriptorPath() const
{
    return _root / kDescriptorFileName;
}

std::filesystem::path ProjectWorkspace::editorDataPath() const
{
    return _root / kEditorDirectoryName;
}

std::optional<std::filesystem::path> ProjectWorkspace::rootContainingMap(
    const std::filesystem::path& mapPath,
    std::filesystem::path& relativeMapPath)
{
    namespace fs = std::filesystem;
    if (mapPath.empty()) {
        return std::nullopt;
    }

    std::error_code ec;
    const fs::path absoluteMap = fs::absolute(mapPath, ec).lexically_normal();
    if (ec || !fs::is_regular_file(absoluteMap, ec) || ec) {
        return std::nullopt;
    }

    for (fs::path directory = absoluteMap.parent_path(); !directory.empty();) {
        ec.clear();
        if (fs::is_regular_file(directory / kDescriptorFileName, ec) && !ec) {
            const fs::path relative = absoluteMap.lexically_relative(directory);
            if (relative.empty() || relative.is_absolute()) {
                return std::nullopt;
            }
            for (const fs::path& part : relative) {
                if (part == ".." || part == ".") {
                    return std::nullopt;
                }
            }
            const auto first = relative.begin();
            if (first == relative.end() || lowerAscii(first->string()) != "maps") {
                return std::nullopt;
            }

            // A lexical MAPS path is not enough: a symlink inside a workspace could
            // otherwise make an external map look project-owned and cause the project
            // target resources/save policy to be applied to a file outside the workspace.
            ec.clear();
            const fs::path canonicalRoot = fs::canonical(directory, ec);
            if (ec) {
                return std::nullopt;
            }
            ec.clear();
            const fs::path canonicalMap = fs::canonical(absoluteMap, ec);
            if (ec) {
                return std::nullopt;
            }
            const fs::path canonicalRelative = canonicalMap.lexically_relative(canonicalRoot);
            if (canonicalRelative.empty() || canonicalRelative.is_absolute()) {
                return std::nullopt;
            }
            for (const fs::path& part : canonicalRelative) {
                if (part == ".." || part == ".") {
                    return std::nullopt;
                }
            }

            relativeMapPath = relative;
            return directory;
        }

        const fs::path parent = directory.parent_path();
        if (parent == directory) {
            break;
        }
        directory = parent;
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> ProjectWorkspace::resolveContentPath(
    std::string_view relativePath) const
{
    const auto relative = normalizedRelativePath(relativePath);
    if (!relative || isEditorOnlyPath(relative->generic_string())) {
        return std::nullopt;
    }
    return (_root / *relative).lexically_normal();
}

bool ProjectWorkspace::isSafeContentPath(const std::filesystem::path& path) const
{
    namespace fs = std::filesystem;
    if (path.empty()) {
        return false;
    }

    // Compare canonical paths, not lexical spellings. On macOS, for example, a
    // temporary directory may be reached through /var/... while QFileSystemModel
    // returns its canonical /private/var/... path. Both name the same location and
    // must be treated as inside the project. weakly_canonical also resolves every
    // existing symlink component (including the final component) while preserving
    // a not-yet-created destination suffix, so an escaping symlink is still rejected.
    std::error_code ec;
    const fs::path canonicalRoot = fs::canonical(_root, ec);
    if (ec) {
        return false;
    }

    const fs::path candidate = (path.is_absolute() ? path : _root / path).lexically_normal();
    ec.clear();
    const fs::path canonicalCandidate = fs::weakly_canonical(candidate, ec);
    if (ec) {
        return false;
    }

    const fs::path relative = canonicalCandidate.lexically_relative(canonicalRoot);
    if (relative.empty() || relative.is_absolute() || relative == ".") {
        return false;
    }
    for (const auto& part : relative) {
        if (part == ".." || part == ".") {
            return false;
        }
    }
    return true;
}

std::optional<std::string> ProjectWorkspace::archiveRelativePath(
    std::string_view relativePath) const
{
    const auto relative = normalizedRelativePath(relativePath);
    if (!relative || isEditorOnlyPath(relative->generic_string())) {
        return std::nullopt;
    }
    return relative->generic_string();
}

bool ProjectWorkspace::isEditorOnlyPath(std::string_view relativePath)
{
    const auto normalized = normalizedRelativePath(relativePath);
    if (!normalized) {
        return false;
    }

    const std::string path = lowerAscii(normalized->generic_string());
    const std::string descriptorName(kDescriptorFileName);
    if (path == descriptorName
        || path.rfind(descriptorName + ".tmp.", 0) == 0
        || path.rfind(descriptorName + ".bak.", 0) == 0) {
        return true;
    }

    const std::string editorDir = std::string(kEditorDirectoryName);
    return path == editorDir || path.rfind(editorDir + "/", 0) == 0;
}

} // namespace geck::project
