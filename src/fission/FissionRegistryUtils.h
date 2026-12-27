#pragma once

#include <filesystem>
#include <string_view>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

/// Return data/<prefix>*.txt files from lowest to highest mounted-source priority.
/// Files in the same mount retain the VFS enumeration order; filenames never
/// establish precedence. Duplicate virtual paths are emitted only once.
[[nodiscard]] std::vector<std::filesystem::path> listDataFilesInMountOrder(
    const resource::DataFileSystem& files,
    std::string_view filenamePrefix);

} // namespace geck::fission
