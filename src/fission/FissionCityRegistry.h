#pragma once

#include <cstddef>
#include <filesystem>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "format/city/CityTxt.h"

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {
class FissionMapRegistry;
}

namespace geck::fission {

inline constexpr int BASE_AREA_COUNT = 200;

/// One world-map area slot as FISSION resolves it from city.txt and city_<mod>.txt.
struct FissionCityEntry {
    geck::CityArea area; // area.index is the final runtime world-map area slot.
    int areaId = -1; // FISSION's script-facing area ID (not necessarily the runtime slot).
    uint32_t areaMessageBlockBaseId = 0;
    uint32_t entranceMessageBlockBaseId = 0;
    std::vector<int> entranceMapIndices; // Aligned with area.entrances; -1 means unresolved.
    bool vanilla = false;
    std::string modName;
    std::filesystem::path sourcePath;
    std::filesystem::path overridePath;
    int sectionIndex = -1;
    int localIndexInMod = -1;
    int entranceMessageOffset = -1;
    std::size_t definitionOrder = 0; // Later mounted definitions win name-based resolution.
};

struct FissionCityCollision {
    int index = -1;
    std::string existingAreaName;
    std::string rejectedAreaName;
    std::string modName;
    std::filesystem::path sourcePath;
};

struct FissionCityRegistryReport {
    bool vanillaFileFound = false;
    std::filesystem::path vanillaFilePath = "data/city.txt";
    std::size_t vanillaAreasLoaded = 0;
    std::size_t modFilesScanned = 0;
    std::size_t modEntriesScanned = 0; // Entries with area_name, including overrides/collisions.
    std::size_t modAreasAdded = 0;
    std::size_t baseAreasOverridden = 0;
    std::size_t collisionsSkipped = 0;
    std::size_t unresolvedEntranceMaps = 0;
    std::size_t unreadableModFiles = 0;
    std::vector<FissionCityCollision> collisions;
    std::string error;
};

/**
 * Read-only representation of FISSION's data/city.txt and data/city_<mod>.txt.
 *
 * Vanilla areas occupy slots 0-199 and load sequentially until the first section
 * without townmap_art_idx. Mod files are processed from lower to higher
 * mounted-source priority. Their section numbers are local only: sections containing area_name are
 * counted in ascending section-index order, and the local count is included in the
 * hashed slot calculation. A vanilla override consumes a local entry position but
 * retains its original slot and script-facing area ID.
 *
 * Entrance map names resolve case-insensitively against the completed FISSION map
 * registry, matching wmParseFindMapIdxMatch rather than the case-sensitive
 * lookup_name API used by some editor-facing map lookups.
 */
class FissionCityRegistry final {
public:
    [[nodiscard]] FissionCityRegistryReport rebuild(
        const resource::DataFileSystem& files,
        const FissionMapRegistry& maps);
    void clear() noexcept;

    [[nodiscard]] const FissionCityEntry* findByIndex(int index) const noexcept;
    /// Exact, case-sensitive area_name match; returns the latest definition.
    [[nodiscard]] const FissionCityEntry* findByName(std::string_view areaName) const noexcept;
    [[nodiscard]] const std::vector<FissionCityEntry>& entries() const noexcept;
    [[nodiscard]] int vanillaAreaCount() const noexcept;

private:
    std::vector<FissionCityEntry> _entries; // Sorted by final runtime area index.
    std::size_t _vanillaAreaCount = 0;
};

} // namespace geck::fission
