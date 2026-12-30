#include "FissionRegistryUtils.h"

#include "resource/DataFileSystem.h"

#include <algorithm>
#include <map>
#include <string>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace geck::fission {
namespace {

char asciiLower(char value) noexcept
{
    const unsigned char c = static_cast<unsigned char>(value);
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : value;
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (const char c : value) {
        result.push_back(asciiLower(c));
    }
    return result;
}

std::filesystem::path relativeVfsPath(const std::filesystem::path& path)
{
    std::string value = path.generic_string();
    std::replace(value.begin(), value.end(), '\\', '/');
    while (!value.empty() && value.front() == '/') {
        value.erase(value.begin());
    }
    return std::filesystem::path(value).lexically_normal();
}

std::filesystem::path logicalDataPath(const std::filesystem::path& path)
{
    auto component = path.begin();
    if (component == path.end() || lowerAscii(component->string()) != "data") {
        return path;
    }

    std::filesystem::path result;
    for (++component; component != path.end(); ++component) {
        result /= *component;
    }
    return result;
}

} // namespace

std::vector<std::filesystem::path> orderPathsByMountPriority(
    const resource::DataFileSystem& files,
    const std::vector<std::filesystem::path>& paths)
{
    struct Candidate {
        std::filesystem::path path;
        std::size_t mountOrder = 0;
        std::string lowerPath;
    };

    const auto mounts = files.mounts();
    std::vector<Candidate> candidates;
    candidates.reserve(paths.size());
    std::unordered_set<std::string> seenPaths;

    for (const auto& listed : paths) {
        const auto path = relativeVfsPath(listed);
        const std::string key = lowerAscii(path.generic_string());
        if (!seenPaths.emplace(key).second) {
            continue;
        }

        const auto source = files.sourceInfo(path);
        if (!source) {
            continue;
        }

        std::size_t mountOrder = mounts.size();
        for (std::size_t index = 0; index < mounts.size(); ++index) {
            if (mounts[index].kind == source->kind
                && mounts[index].sourcePath.lexically_normal() == source->sourcePath.lexically_normal()) {
                mountOrder = index;
            }
        }
        if (mountOrder == mounts.size()) {
            continue;
        }

        candidates.push_back({path, mountOrder, key});
    }

    // FISSION sorts each individual source's results case-insensitively, but
    // never sorts across sources because source order carries mod precedence.
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& left, const Candidate& right) {
        if (left.mountOrder != right.mountOrder) {
            return left.mountOrder < right.mountOrder;
        }
        if (left.lowerPath != right.lowerPath) {
            return left.lowerPath < right.lowerPath;
        }
        return left.path.generic_string() < right.path.generic_string();
    });

    std::vector<std::filesystem::path> result;
    result.reserve(candidates.size());
    for (auto& candidate : candidates) {
        result.push_back(std::move(candidate.path));
    }
    return result;
}

std::vector<std::filesystem::path> listDataFilesInMountOrder(
    const resource::DataFileSystem& files,
    std::string_view filenamePrefix,
    std::string_view relativeDirectory,
    std::string_view extension,
    bool caseInsensitivePrefix,
    bool caseInsensitiveExtension)
{
    const std::string prefix = lowerAscii(filenamePrefix);
    const std::string directory = lowerAscii(relativeDirectory);
    const std::string suffix = lowerAscii(extension);
    std::vector<std::filesystem::path> candidates;

    for (const auto& listed : files.list("*")) {
        const auto path = relativeVfsPath(listed);
        const auto source = files.sourceInfo(path);
        if (!source) {
            continue;
        }

        // Sources may expose a mixture of root-relative files (for example,
        // text/...) and files under a data/ prefix (for example, quests_...).
        // Normalize each path independently; the presence of a sibling data/
        // directory does not mean every file in that mount is data-prefixed.
        const std::filesystem::path logicalPath = logicalDataPath(path);
        const std::string dataParent = lowerAscii(logicalPath.parent_path().generic_string());
        if (dataParent != directory) {
            continue;
        }

        const std::string filename = logicalPath.filename().string();
        const bool prefixMatches = caseInsensitivePrefix
            ? lowerAscii(filename).starts_with(prefix)
            : filename.starts_with(filenamePrefix);
        const bool extensionMatches = caseInsensitiveExtension
            ? lowerAscii(filename).ends_with(suffix)
            : filename.ends_with(extension);
        if (!prefixMatches || !extensionMatches) {
            continue;
        }
        candidates.push_back(path);
    }

    // Normalize both root-relative and data/-prefixed paths independently so
    // duplicate logical files shadow lower-priority copies across mount layouts.
    const auto ordered = orderPathsByMountPriority(files, candidates);
    std::map<std::string, std::filesystem::path> preferredByPath;
    for (const auto& path : ordered) {
        const auto logicalPath = logicalDataPath(path);
        preferredByPath[lowerAscii(logicalPath.generic_string())] = path;
    }

    std::vector<std::filesystem::path> preferred;
    preferred.reserve(preferredByPath.size());
    for (auto& [logicalPath, path] : preferredByPath) {
        (void)logicalPath;
        preferred.push_back(std::move(path));
    }

    return orderPathsByMountPriority(files, preferred);
}

std::optional<std::filesystem::path> findDataFileInMountOrder(
    const resource::DataFileSystem& files,
    const std::filesystem::path& dataRelativePath)
{
    const std::string requested = lowerAscii(relativeVfsPath(dataRelativePath).generic_string());
    std::vector<std::filesystem::path> candidates;

    for (const auto& listed : files.list("*")) {
        const auto path = relativeVfsPath(listed);
        const auto source = files.sourceInfo(path);
        if (!source) {
            continue;
        }

        // A mount can contain both data/foo and text/foo. Only strip a leading
        // data/ component when it is actually present on this particular path.
        const auto logicalPath = logicalDataPath(path);
        if (lowerAscii(logicalPath.generic_string()) == requested) {
            candidates.push_back(path);
        }
    }

    const auto ordered = orderPathsByMountPriority(files, candidates);
    if (ordered.empty()) {
        return std::nullopt;
    }
    return ordered.back();
}
} // namespace geck::fission
