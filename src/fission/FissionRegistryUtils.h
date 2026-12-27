#pragma once

#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

/// Order already-discovered virtual paths from lowest to highest mounted-source
/// priority. Files within one source are ordered case-insensitively by path, as
/// in FISSION's xlistInitInLoadOrder(). Duplicate virtual paths are emitted once.
[[nodiscard]] std::vector<std::filesystem::path> orderPathsByMountPriority(
    const resource::DataFileSystem& files,
    const std::vector<std::filesystem::path>& paths);

/// Return files below the logical FISSION data tree in mounted-source order.
/// A loose data-directory mount exposes paths at the VFS root; mod directories
/// and DAT archives commonly expose the same paths below data/. Both layouts
/// are normalized, and higher-priority copies of the same logical path shadow
/// lower-priority copies. Files within one source are ordered case-insensitively.
[[nodiscard]] std::vector<std::filesystem::path> listDataFilesInMountOrder(
    const resource::DataFileSystem& files,
    std::string_view filenamePrefix,
    std::string_view relativeDirectory = {},
    std::string_view extension = ".txt",
    bool caseInsensitivePrefix = true,
    bool caseInsensitiveExtension = true);

/// Find one exact logical path below the FISSION data tree, regardless of
/// whether its mounted source exposes that path at the VFS root or under data/.
/// When multiple sources provide it, return the highest-priority source.
[[nodiscard]] std::optional<std::filesystem::path> findDataFileInMountOrder(
    const resource::DataFileSystem& files,
    const std::filesystem::path& dataRelativePath);

} // namespace geck::fission
