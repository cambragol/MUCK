#pragma once

#include <filesystem>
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

/// Return data/<prefix>*.txt files in mounted-source order, with case-insensitive
/// path ordering inside each source. Duplicate virtual paths are emitted once.
[[nodiscard]] std::vector<std::filesystem::path> listDataFilesInMountOrder(
    const resource::DataFileSystem& files,
    std::string_view filenamePrefix);

} // namespace geck::fission
