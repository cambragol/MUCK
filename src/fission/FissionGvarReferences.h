#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

enum class FissionGvarReferenceKind {
    Read,
    Write,
};

struct FissionGvarSourceReference {
    std::string sourcePath;
    int line = 0;
    FissionGvarReferenceKind kind = FissionGvarReferenceKind::Read;
    std::string text;
};

struct FissionGvarReferenceReport {
    std::vector<FissionGvarSourceReference> references;
    std::size_t sourceCount = 0;
    std::size_t setterCount = 0;
    bool sourcesScanned = false;
    bool truncated = false;
    std::string scanError;
};

/// Find whole-identifier reads/writes in mounted SSL and C/C++ header sources.
/// `maxReferences` caps the returned line list so a common GVAR cannot flood a UI.
[[nodiscard]] FissionGvarReferenceReport findFissionGvarReferences(
    const resource::DataFileSystem& files,
    std::string_view symbol,
    std::size_t maxReferences = 400);

} // namespace geck::fission
