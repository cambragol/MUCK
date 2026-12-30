#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

inline constexpr int BASE_MAP_COUNT = 200;

/// One resolved slot in FISSION's world-map map registry.
struct FissionMapEntry {
    int index = -1; // World-map map index referenced by exits, areas and encounters.
    std::string lookupName; // Exact lookup_name; FISSION compares this case-sensitively.
    std::string mapFileName; // map_name lowercased as stored by FISSION, without adding ".map".
    std::map<std::string, std::string> fields; // Recognized config values retained after mod overrides.
    bool vanilla = false; // True for slots 0-199, including vanilla maps overridden by mods.
    std::string modName; // Suffix from maps_<modName>.txt for a mod-added map.
    std::filesystem::path sourcePath; // File which first supplied this map slot.
    std::filesystem::path overridePath; // Most recent maps_<mod>.txt override for a vanilla map.
    std::string overrideModName;
    int sectionIndex = -1; // Section number in the source file.
    int localIndexInMod = -1; // Sequential entry position used by FISSION's slot/message allocation.
    int nameMessageOffset = -1; // FISSION's per-slot offset; vanilla map slots keep -1.
    std::size_t definitionOrder = 0; // Later mounted definitions win name-based resolution.
};

struct FissionMapCollision {
    int index = -1;
    std::string existingLookupName;
    std::string existingModName;
    std::string rejectedLookupName;
    std::string rejectedModName;
    std::filesystem::path existingListPath;
    std::filesystem::path rejectedListPath;
};

struct FissionMapRegistryReport {
    bool vanillaListFound = false;
    std::filesystem::path vanillaListPath = "data/maps.txt";
    std::size_t vanillaMapsLoaded = 0;
    std::size_t modListFilesScanned = 0;
    std::size_t modEntriesScanned = 0; // Sections with lookup_name, including overrides and collisions.
    std::size_t modMapsAdded = 0;
    std::size_t baseMapsOverridden = 0;
    std::size_t missingMapNames = 0;
    std::size_t unreadableModFiles = 0;
    std::vector<FissionMapCollision> collisions;
    std::string error;
};

/**
 * Read-only representation of FISSION's data/maps.txt and data/maps_<mod>.txt.
 *
 * Base maps occupy 0-199 and load sequentially, stopping at the first missing
 * section or lookup_name. Mod files are processed from lower to higher mounted
 * source priority. Their section numbers are local only: FISSION counts sections that
 * contain lookup_name (including vanilla overrides) and hashes that local count
 * into slots 200-1999. A local entry also reserves three map-message IDs.
 * Config section/key lookup is case-insensitive, while lookup_name matching is
 * case-sensitive, matching FISSION's config dictionary and map lookup routines.
 *
 * A mod entry whose lookup_name exactly matches a base map updates that base
 * entry in place and does not receive a mod slot or message offset. A collision
 * with a different lookup_name is reported and skipped. FISSION nevertheless
 * writes the rejected entry's message offset to the occupied slot before
 * detecting the collision, so that side effect is retained here too.
 */
class FissionMapRegistry final {
public:
    [[nodiscard]] FissionMapRegistryReport rebuild(const resource::DataFileSystem& files);
    void clear() noexcept;

    [[nodiscard]] const FissionMapEntry* findByIndex(int index) const noexcept;
    /// Exact, case-sensitive lookup_name match, returning the latest definition.
    [[nodiscard]] const FissionMapEntry* findByLookupName(std::string_view lookupName) const noexcept;
    /// Case-insensitive lookup_name match, returning the latest definition.
    [[nodiscard]] const FissionMapEntry* findByLookupNameCaseInsensitive(
        std::string_view lookupName) const noexcept;
    /// Case-insensitive match against FISSION's lowercased map_name value.
    [[nodiscard]] const FissionMapEntry* findByMapName(std::string_view mapFileName) const;
    [[nodiscard]] const std::vector<FissionMapEntry>& entries() const noexcept;
    [[nodiscard]] int vanillaMapCount() const noexcept;

private:
    std::vector<FissionMapEntry> _entries; // Sorted by final map index.
    std::size_t _vanillaMapCount = 0;
};

} // namespace geck::fission
