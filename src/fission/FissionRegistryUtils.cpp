#include "FissionRegistryUtils.h"

#include "resource/DataFileSystem.h"

#include <algorithm>
#include <string>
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
    std::string_view filenamePrefix)
{
    const std::string prefix = lowerAscii(filenamePrefix);
    std::vector<std::filesystem::path> candidates;

    for (const auto& listed : files.list("*")) {
        const auto path = relativeVfsPath(listed);
        if (lowerAscii(path.parent_path().generic_string()) != "data") {
            continue;
        }

        const std::string filename = lowerAscii(path.filename().string());
        if (filename.starts_with(prefix) && filename.ends_with(".txt")) {
            candidates.push_back(path);
        }
    }

    return orderPathsByMountPriority(files, candidates);
}

} // namespace geck::fission
