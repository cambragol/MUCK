#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

struct FissionEndgameEntry {
    int gvar = 0;
    int value = 0;
    int artNum = 0;
    std::string voiceOverBaseName;
    // FISSION initializes this to zero when the optional direction token is absent.
    int direction = 0;
    bool vanilla = false;
    std::string modName;
    std::filesystem::path sourcePath;
};

struct FissionEnddeathEntry {
    int gvar = 0;
    int value = 0;
    int worldAreaKnown = 0;
    int worldAreaNotKnown = 0;
    int minLevel = 0;
    int percentage = 0;
    std::string voiceOverBaseName;
    // Runtime selection state; FISSION initializes every loaded definition to false.
    bool enabled = false;
    bool vanilla = false;
    std::string modName;
    std::filesystem::path sourcePath;
};

struct FissionEndingRegistryReport {
    bool fallout1 = false;
    bool endgameVanillaFileFound = false;
    bool enddeathVanillaFileFound = false;
    bool usesFallout1DefaultSlideshow = false;
    bool usesFallout1DefaultDeathNarrators = false;
    std::filesystem::path endgameDataDirectory;
    std::filesystem::path enddeathDataDirectory;
    std::size_t endgameVanillaEntriesLoaded = 0;
    std::size_t endgameModFilesScanned = 0;
    std::size_t endgameModEntriesLoaded = 0;
    std::size_t endgameMalformedRowsSkipped = 0;
    std::size_t endgameUnreadableModFiles = 0;
    std::size_t enddeathVanillaEntriesLoaded = 0;
    std::size_t enddeathModFilesScanned = 0;
    std::size_t enddeathModEntriesLoaded = 0;
    std::size_t enddeathMalformedRowsSkipped = 0;
    std::size_t enddeathUnreadableModFiles = 0;
};

/**
 * Read-only view of FISSION's endgame.txt/endgame_<Mod>.txt and
 * enddeath.txt/enddeath_<Mod>.txt tables.
 *
 * Both tables load the vanilla file first, then process mod files from lowest to
 * highest mounted-source priority, with case-insensitive filename ordering inside
 * each source. Slideshow endings are keyed by (GVAR, value); death endings are keyed
 * by their complete selection condition. Later definitions replace matching rows
 * in place. Fallout 1 uses its hardcoded slideshow and death narrators only when the
 * corresponding data-driven table is empty; a mod file with at least one valid row
 * switches that path to data-driven mode.
 */
class FissionEndingRegistry final {
public:
    [[nodiscard]] FissionEndingRegistryReport rebuild(
        const resource::DataFileSystem& files,
        bool fallout1 = false);

    void clear() noexcept;
    [[nodiscard]] const std::vector<FissionEndgameEntry>& endgameEntries() const noexcept;
    [[nodiscard]] const std::vector<FissionEnddeathEntry>& enddeathEntries() const noexcept;
    [[nodiscard]] bool usesFallout1DefaultSlideshow() const noexcept;
    [[nodiscard]] bool usesFallout1DefaultDeathNarrators() const noexcept;

private:
    std::vector<FissionEndgameEntry> _endgameEntries;
    std::vector<FissionEnddeathEntry> _enddeathEntries;
    bool _fallout1DefaultSlideshow = false;
    bool _fallout1DefaultDeathNarrators = false;
};

} // namespace geck::fission
