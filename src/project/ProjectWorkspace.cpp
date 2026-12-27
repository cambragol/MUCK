#include "project/ProjectWorkspace.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <string>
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

std::optional<std::filesystem::path> ProjectWorkspace::resolveContentPath(
    std::string_view relativePath) const
{
    const auto relative = normalizedRelativePath(relativePath);
    if (!relative || isEditorOnlyPath(relative->generic_string())) {
        return std::nullopt;
    }
    return (_root / *relative).lexically_normal();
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
