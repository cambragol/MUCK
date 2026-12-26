#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

struct FissionKarmaEntry {
    int gvar = 0;
    int artNum = 0;
    int nameMessageId = 0;
    int descriptionMessageId = 0;
    bool vanilla = false;
    std::string modName;
    std::filesystem::path sourcePath;
};

struct FissionKarmaRegistryReport {
    bool skippedForFallout1 = false;
    bool vanillaFileFound = false;
    std::filesystem::path vanillaFilePath = "karmavar.txt";
    std::filesystem::path dataDirectory;
    std::size_t vanillaEntriesLoaded = 0;
    std::size_t modFilesScanned = 0;
    std::size_t modEntriesLoaded = 0;
    std::size_t malformedRowsSkipped = 0;
    std::size_t unreadableModFiles = 0;
    std::size_t entriesLoaded = 0;
};

/**
 * Read-only view of FISSION's Fallout 2 karmavar.txt and karmavar_<Mod>.txt data.
 *
 * FISSION appends the vanilla rows followed by mod rows in case-sensitive filename
 * order, then sorts the complete table by GVAR. Rows are not deduplicated. Equal
 * GVAR rows have no defined order in FISSION's qsort comparator; this registry
 * preserves their source/load order for deterministic results across platforms.
 * Fallout 1 uses its separate hardcoded karma roster and does not load these files.
 */
class FissionKarmaRegistry final {
public:
    [[nodiscard]] FissionKarmaRegistryReport rebuild(
        const resource::DataFileSystem& files,
        bool fallout2 = true);

    void clear() noexcept;
    [[nodiscard]] const std::vector<FissionKarmaEntry>& entries() const noexcept;

private:
    std::vector<FissionKarmaEntry> _entries;
};

} // namespace geck::fission
