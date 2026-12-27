#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "format/worldmap/WorldmapTxt.h"

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {
class FissionMapRegistry;
}

namespace geck::fission {

inline constexpr int TOTAL_ENCOUNTER_TABLE_MAX = 2048;
inline constexpr int TOTAL_NAMED_ENCOUNTER_MAX = 2048;
inline constexpr int ENCOUNTER_TABLE_MESSAGE_OFFSET = 100;
inline constexpr int ENCOUNTER_TABLE_MESSAGE_BLOCK_SIZE = 50;

struct FissionWorldmapEncounterTableEntry {
    int entryIndex = -1;
    std::string definition; // Original enc_NN value, including conditions and sub-encounter syntax.
    int messageId = -1;
    std::string mapLookupName; // Optional map: value in the entry.
    int mapIndex = -1; // -1 when no map: value or when it cannot be resolved.
    std::vector<std::string> namedEncounterNames; // Names following enc:; raw spelling is retained.
};

struct FissionWorldmapEncounterTable {
    int index = -1; // Vanilla sequential index or hashed mod slot.
    std::string lookupName;
    std::vector<std::string> mapLookupNames;
    std::vector<int> mapIndices; // Aligned with mapLookupNames; -1 means unresolved.
    std::vector<FissionWorldmapEncounterTableEntry> entries;
    uint32_t messageBlockBaseId = 0; // 3000 for vanilla tables; hashed worldmap block base for mods.
    int localIndexInMod = -1;
    bool vanilla = false;
    std::string modName;
    std::filesystem::path sourcePath;
    std::size_t definitionOrder = 0; // Later mounted definitions replace earlier logical tables.

    /// Message used for this table entry in worldmap.msg / worldmap_<mod>.msg.
    [[nodiscard]] int messageIdForEntry(int entryIndex) const noexcept;
};

struct FissionWorldmapNamedEncounter {
    int index = -1; // Hashed eager-load slot from FISSION's second pass.
    int lazyLookupIndex = -1; // Alternate name-only slot used by FISSION's lazy loader.
    std::string name;
    geck::Encounter encounter; // Parsed type_NN entries; raw fields below preserve all source data.
    std::map<std::string, std::string> fields;
    std::string modName;
    std::filesystem::path sourcePath;
    int sectionIndex = -1; // Position in FISSION's case-insensitively sorted config section list.
    int localIndexInMod = -1;
    bool vanilla = false; // True when this logical encounter occupies a vanilla slot.
    std::size_t definitionOrder = 0; // Later mounted definitions replace earlier logical encounters.
};

struct FissionWorldmapTileField {
    std::string value;
    std::string modName;
    std::filesystem::path sourcePath;
};

struct FissionWorldmapTileOverride {
    int tileIndex = -1;
    // Last raw value supplied for each recognized key. Later files replace only supplied keys.
    std::map<std::string, FissionWorldmapTileField> fields;
};

enum class FissionWorldmapCollisionKind {
    EncounterTable,
    NamedEncounter,
};

struct FissionWorldmapCollision {
    FissionWorldmapCollisionKind kind = FissionWorldmapCollisionKind::EncounterTable;
    int index = -1;
    std::string existingName;
    std::string rejectedName;
    std::string modName;
    std::filesystem::path sourcePath;
};

struct FissionWorldmapRegistryReport {
    bool vanillaFileFound = false;
    std::filesystem::path vanillaFilePath = "data/worldmap.txt";
    std::size_t vanillaEncounterTablesLoaded = 0;
    std::size_t vanillaNamedEncountersLoaded = 0;
    std::size_t modFilesScanned = 0;
    std::size_t modEncounterTablesAdded = 0;
    std::size_t modEncounterTablesOverridden = 0;
    std::size_t modNamedEncountersAdded = 0;
    std::size_t modNamedEncountersOverridden = 0;
    std::size_t modTileSectionsScanned = 0;
    std::size_t modTileFieldsRecorded = 0;
    std::size_t invalidTileSections = 0;
    std::size_t unresolvedMapNames = 0;
    std::size_t unreadableModFiles = 0;
    std::vector<FissionWorldmapCollision> collisions;
    std::string error;
};

/**
 * Read-only representation of FISSION's worldmap.txt and worldmap_<mod>.txt data.
 *
 * Vanilla encounter tables and named encounters occupy sequential indices. Mod
 * definitions use filename-namespaced DJB2 slots unless they override an existing
 * logical definition, in which case the existing slot is retained. Mod files are
 * processed from lower to higher mounted-source priority. Tile sections are not
 * hashed: later files replace only the fields they supply, preserving other fields
 * fields. The associated worldmap_<mod>.msg files are loaded by the existing
 * FissionMessageRegistry; encounter-table message IDs are exposed here using
 * FISSION's 3000 / base+100 allocation formulas.
 */
class FissionWorldmapRegistry final {
public:
    [[nodiscard]] FissionWorldmapRegistryReport rebuild(
        const resource::DataFileSystem& files,
        const FissionMapRegistry& maps);
    void clear() noexcept;

    [[nodiscard]] const FissionWorldmapEncounterTable* findEncounterTable(int index) const noexcept;
    /// Case-insensitive lookup_name match, returning the latest definition.
    [[nodiscard]] const FissionWorldmapEncounterTable* findEncounterTableByName(
        std::string_view lookupName) const noexcept;
    [[nodiscard]] const std::vector<FissionWorldmapEncounterTable>& encounterTables() const noexcept;

    [[nodiscard]] const FissionWorldmapNamedEncounter* findNamedEncounter(int index) const noexcept;
    /// Lookup through FISSION's alternate name-only lazy-load slot.
    [[nodiscard]] const FissionWorldmapNamedEncounter* findNamedEncounterByLazyLookupIndex(int index) const noexcept;
    /// Case-insensitive name match, returning the latest definition.
    [[nodiscard]] const FissionWorldmapNamedEncounter* findNamedEncounterByName(
        std::string_view name) const noexcept;
    [[nodiscard]] const std::vector<FissionWorldmapNamedEncounter>& namedEncounters() const noexcept;

    [[nodiscard]] const FissionWorldmapTileOverride* findTileOverride(int tileIndex) const noexcept;
    [[nodiscard]] const std::vector<FissionWorldmapTileOverride>& tileOverrides() const noexcept;

    [[nodiscard]] int vanillaEncounterTableCount() const noexcept;
    [[nodiscard]] int vanillaTileCount() const noexcept;
    [[nodiscard]] int numHorizontalTiles() const noexcept;

private:
    std::vector<FissionWorldmapEncounterTable> _encounterTables;
    std::vector<FissionWorldmapNamedEncounter> _namedEncounters;
    std::vector<FissionWorldmapTileOverride> _tileOverrides;
    int _vanillaEncounterTableCount = 0;
    int _vanillaTileCount = 0;
    int _numHorizontalTiles = 0;
};

} // namespace geck::fission
