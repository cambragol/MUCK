#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "DataFileSystem.h"
#include "fission/FissionAiRegistry.h"
#include "fission/FissionElevatorRegistry.h"
#include "fission/FissionArtRegistry.h"
#include "fission/FissionGvarRegistry.h"
#include "fission/FissionMapRegistry.h"
#include "fission/FissionCityRegistry.h"
#include "fission/FissionWorldmapRegistry.h"
#include "fission/FissionMessageRegistry.h"
#include "fission/FissionProtoRegistry.h"
#include "fission/FissionScriptRegistry.h"
#include "FrmResolver.h"
#include "ResourceRepository.h"
#include "TextureManager.h"
#include "fission/FissionPipboyRegistry.h"
#include "fission/FissionPartyRegistry.h"
#include "fission/FissionKarmaRegistry.h"
#include "fission/FissionEndingRegistry.h"

namespace geck {
class Pro;
}

namespace geck::fission {
struct FissionProtoLoadOptions;
}

namespace geck::resource {

class GameResources final {
public:
    GameResources();

    [[nodiscard]] DataFileSystem& files();

    [[nodiscard]] ResourceRepository& repository();

    /// Resolve a master-game PID through its vanilla LST, or a FISSION mod PID
    /// through the hashed prototype registry. FISSION mod PIDs are identified by
    /// their reserved low-24-bit index range, exactly as in FISSION's pid_is_modded().
    /// FISSION critter FID overrides use the mounted art registry to check whether
    /// the requested animation exists before choosing a directional rotation.
    [[nodiscard]] Pro* loadPro(uint32_t pid);

    /// Resolve a PID to its source .pro path using the same master/FISSION routing
    /// as loadPro(). This is useful for editor operations that need the raw file.
    [[nodiscard]] std::filesystem::path protoPath(uint32_t pid);

    /// Overload for callers that need to supply a custom art-availability check
    /// when FISSION selects a critter death-animation rotation. The default overload
    /// uses the mounted FISSION art registry automatically.
    [[nodiscard]] Pro* loadPro(uint32_t pid, const fission::FissionProtoLoadOptions& options);

    /// Rebuild the read-only FISSION prototype registry after adding/removing data
    /// layers. The first FISSION PID lookup also builds it lazily.
    [[nodiscard]] fission::FissionProtoRegistryReport rebuildFissionProtoRegistry();
    /// Return the currently mounted mod prototypes, optionally limited to one mod name.
    [[nodiscard]] std::vector<fission::FissionProtoEntry> fissionPrototypes(std::string_view modName = {});

    /// Rebuild the read-only FISSION art registry after adding/removing data layers.
    /// The first FRM resolver access also builds it lazily.
    [[nodiscard]] fission::FissionArtRegistryReport rebuildFissionArtRegistry();

    /// Rebuild FISSION mod message blocks after adding/removing data layers.
    [[nodiscard]] fission::FissionMessageRegistryReport rebuildFissionMessageRegistry(
        std::string_view language = "english");

    /// Resolve a message in one of FISSION's separate runtime message lists.
    [[nodiscard]] std::optional<fission::FissionMessageEntry> fissionMessage(
        fission::FissionMessageList list, int id);
    [[nodiscard]] std::vector<fission::FissionMessageCollision> fissionMessageCollisions();

    /// Convenience lookup for the message list belonging to a prototype type.
    [[nodiscard]] std::optional<fission::FissionMessageEntry> fissionProtoMessage(
        Pro::OBJECT_TYPE type, int id);

    /// Rebuild FISSION vanilla and mod GVAR assignments after changing mounted data paths.
    [[nodiscard]] fission::FissionGvarRegistryReport rebuildFissionGvarRegistry();

    /// Resolve a GVAR index or a mod-defined GVAR by its mod and symbol names.
    [[nodiscard]] std::optional<fission::FissionGvarEntry> fissionGvar(int index);
    [[nodiscard]] std::optional<fission::FissionGvarEntry> fissionGvarByName(
        std::string_view modName, std::string_view symbol);
    [[nodiscard]] std::vector<fission::FissionGvarEntry> fissionGvars();
    [[nodiscard]] std::vector<fission::FissionGvarCollision> fissionGvarCollisions();

    /// Rebuild FISSION vanilla and mod combat AI packets after changing mounted data paths.
    [[nodiscard]] fission::FissionAiRegistryReport rebuildFissionAiRegistry();
    [[nodiscard]] std::optional<fission::FissionAiPacketEntry> fissionAiPacket(int packetNum);
    [[nodiscard]] std::optional<fission::FissionAiPacketEntry> fissionAiPacketByName(
        std::string_view modName, std::string_view sectionName);
    [[nodiscard]] std::vector<fission::FissionAiPacketEntry> fissionAiPackets();

    /// Rebuild FISSION's base and mod map index table. Mod map slots and their
    /// three-per-map message offsets are calculated using FISSION's filename hash.
    [[nodiscard]] fission::FissionMapRegistryReport rebuildFissionMapRegistry();
    [[nodiscard]] std::optional<fission::FissionMapEntry> fissionMap(int index);
    /// Exact, case-sensitive lookup_name match, matching FISSION's world-map lookup.
    [[nodiscard]] std::optional<fission::FissionMapEntry> fissionMapByLookupName(std::string_view lookupName);
    [[nodiscard]] std::vector<fission::FissionMapEntry> fissionMaps();

    /// Rebuild FISSION's vanilla and mod world-map area table from city.txt and city_<mod>.txt.
    /// Entrance map names resolve against the FISSION map registry.
    [[nodiscard]] fission::FissionCityRegistryReport rebuildFissionCityRegistry();
    [[nodiscard]] std::optional<fission::FissionCityEntry> fissionCity(int index);
    [[nodiscard]] std::optional<fission::FissionCityEntry> fissionCityByName(std::string_view areaName);
    [[nodiscard]] std::vector<fission::FissionCityEntry> fissionCities();

    /// Rebuild FISSION's encounter tables, named encounters, and per-tile overrides
    /// from worldmap.txt and worldmap_<mod>.txt. The associated worldmap_<mod>.msg
    /// files are resolved separately by the FISSION message registry.
    [[nodiscard]] fission::FissionWorldmapRegistryReport rebuildFissionWorldmapRegistry();
    [[nodiscard]] std::optional<fission::FissionWorldmapEncounterTable> fissionWorldmapEncounterTable(int index);
    [[nodiscard]] std::optional<fission::FissionWorldmapEncounterTable> fissionWorldmapEncounterTableByName(
        std::string_view lookupName);
    [[nodiscard]] std::vector<fission::FissionWorldmapEncounterTable> fissionWorldmapEncounterTables();
    [[nodiscard]] std::optional<fission::FissionWorldmapNamedEncounter> fissionWorldmapNamedEncounter(int index);
    [[nodiscard]] std::optional<fission::FissionWorldmapNamedEncounter> fissionWorldmapNamedEncounterByLazyLookupIndex(int index);
    [[nodiscard]] std::optional<fission::FissionWorldmapNamedEncounter> fissionWorldmapNamedEncounterByName(
        std::string_view name);
    [[nodiscard]] std::vector<fission::FissionWorldmapNamedEncounter> fissionWorldmapNamedEncounters();
    [[nodiscard]] std::optional<fission::FissionWorldmapTileOverride> fissionWorldmapTileOverride(int tileIndex);
    [[nodiscard]] std::vector<fission::FissionWorldmapTileOverride> fissionWorldmapTileOverrides();
    [[nodiscard]] int fissionWorldmapVanillaEncounterTableCount();
    [[nodiscard]] int fissionWorldmapVanillaTileCount();
    [[nodiscard]] int fissionWorldmapNumHorizontalTiles();

    /// Rebuild FISSION's hardcoded, configured, and mod-defined elevator table.
    /// The caller selects Fallout 1 or Fallout 2 because the two games have
    /// different built-in elevator definitions.
    [[nodiscard]] fission::FissionElevatorRegistryReport rebuildFissionElevatorRegistry(
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);
    [[nodiscard]] std::optional<fission::FissionElevatorEntry> fissionElevator(
        int id,
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);
    [[nodiscard]] std::optional<fission::FissionElevatorEntry> fissionElevatorByName(
        std::string_view modName,
        std::string_view sectionName,
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);
    [[nodiscard]] std::vector<fission::FissionElevatorEntry> fissionElevators(
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);
    [[nodiscard]] std::vector<fission::FissionAutomaticElevatorAppearance> fissionAutomaticElevatorAppearances(
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);

    /// Rebuild the read-only FISSION script table after changing mounted data paths.
    /// The base scripts.lst determines the vanilla range; scripts_<mod>.lst entries
    /// are assigned stable indices in the remaining 0-4095 slots.
    [[nodiscard]] fission::FissionScriptRegistryReport rebuildFissionScriptRegistry(
        std::string_view language = "english");

    /// Resolve a 0-based FISSION program index to its script-list entry and compiled
    /// .int resource path. The MapScript SID type is separate from this index.
    [[nodiscard]] std::optional<fission::FissionScriptEntry> fissionScript(int programIndex);
    [[nodiscard]] std::optional<fission::FissionScriptEntry> fissionScriptByName(std::string_view name);
    [[nodiscard]] std::vector<fission::FissionScriptEntry> fissionScripts();

    /// FISSION tile art entries as (hashed index, list name), sorted by index.
    [[nodiscard]] std::vector<std::pair<int, std::string>> fissionTileEntries();

    [[nodiscard]] FrmResolver& frmResolver();

    [[nodiscard]] TextureManager& textures();

    void clearCaches();
    void clearAllDataPaths();

    /// Rebuild FISSION quest and holodisk metadata. Mod holodisk entries are
    /// included only when their message block was successfully loaded.
    [[nodiscard]] fission::FissionPipboyRegistryReport rebuildFissionPipboyRegistry(
        std::string_view language = "english");
    [[nodiscard]] std::optional<fission::FissionQuestEntry> fissionQuest(int slot);
    [[nodiscard]] std::vector<fission::FissionQuestEntry> fissionQuests();
    [[nodiscard]] std::vector<fission::FissionQuestCollision> fissionQuestCollisions();
    [[nodiscard]] std::vector<fission::FissionHolodiskEntry> fissionHolodisks();

    /// Rebuild and query the read-only FISSION party companion definitions.
    [[nodiscard]] fission::FissionPartyRegistryReport rebuildFissionPartyRegistry();
    [[nodiscard]] std::optional<fission::FissionPartyMemberEntry> fissionPartyMemberByPid(int pid);
    [[nodiscard]] std::optional<fission::FissionPartyMemberEntry> fissionPartyMemberByStableId(uint32_t stableId);
    [[nodiscard]] std::vector<fission::FissionPartyMemberEntry> fissionPartyMembers();

    /// Rebuild and query FISSION's Fallout 2 karma definitions; Fallout 1 uses its hardcoded roster.
    [[nodiscard]] fission::FissionKarmaRegistryReport rebuildFissionKarmaRegistry(
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);
    [[nodiscard]] std::vector<fission::FissionKarmaEntry> fissionKarmaEntries(
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);

    /// Rebuild and query FISSION's vanilla and mod endgame/death-ending tables.
    /// Fallout 1's hardcoded defaults are used only when the corresponding table is empty.
    [[nodiscard]] fission::FissionEndingRegistryReport rebuildFissionEndingRegistry(
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);
    [[nodiscard]] std::vector<fission::FissionEndgameEntry> fissionEndgameEntries(
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);
    [[nodiscard]] std::vector<fission::FissionEnddeathEntry> fissionEnddeathEntries(
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);
    [[nodiscard]] bool fissionUsesFallout1DefaultSlideshow(
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);
    [[nodiscard]] bool fissionUsesFallout1DefaultDeathNarrators(
        fission::FissionGameVersion version = fission::FissionGameVersion::Fallout2);

private:
    struct FissionProtoLookup {
        fission::FissionProtoEntry entry;
        uint64_t generation = 0;
    };

    [[nodiscard]] FissionProtoLookup resolveFissionProto(uint32_t pid);
    void ensureFissionMessageRegistry();
    void ensureFissionGvarRegistryLocked();
    void ensureFissionScriptRegistryLocked();
    void ensureFissionAiRegistryLocked();
    void ensureFissionMapRegistryLocked();
    void ensureFissionCityRegistryLocked();
    void ensureFissionWorldmapRegistryLocked();
    void ensureFissionElevatorRegistryLocked(fission::FissionGameVersion version);

    DataFileSystem _files;
    ResourceRepository _repository;
    fission::FissionArtRegistry _fissionArtRegistry;
    fission::FissionMessageRegistry _fissionMessageRegistry;
    std::vector<fission::FissionMessageCollision> _fissionMessageCollisions;
    fission::FissionGvarRegistry _fissionGvarRegistry;
    std::vector<fission::FissionGvarCollision> _fissionGvarCollisions;
    fission::FissionScriptRegistry _fissionScriptRegistry;
    fission::FissionAiRegistry _fissionAiRegistry;
    fission::FissionMapRegistry _fissionMapRegistry;
    fission::FissionCityRegistry _fissionCityRegistry;
    fission::FissionWorldmapRegistry _fissionWorldmapRegistry;
    fission::FissionElevatorRegistry _fissionElevatorRegistry;
    FrmResolver _frmResolver;
    TextureManager _textures;
    fission::FissionProtoRegistry _fissionProtoRegistry;
    mutable std::mutex _fissionProtoRegistryMutex;
    bool _fissionProtoRegistryBuilt = false;
    uint64_t _fissionProtoRegistryGeneration = 0;
    mutable std::mutex _fissionArtRegistryMutex;
    bool _fissionArtRegistryBuilt = false;
    uint64_t _fissionArtRegistryGeneration = 0;
    mutable std::mutex _fissionMessageRegistryMutex;
    bool _fissionMessageRegistryBuilt = false;
    std::string _fissionMessageLanguage = "english";
    mutable std::mutex _fissionGvarRegistryMutex;
    bool _fissionGvarRegistryBuilt = false;
    mutable std::mutex _fissionScriptRegistryMutex;
    bool _fissionScriptRegistryBuilt = false;
    std::string _fissionScriptLanguage = "english";
    mutable std::mutex _fissionAiRegistryMutex;
    bool _fissionAiRegistryBuilt = false;
    mutable std::mutex _fissionMapRegistryMutex;
    bool _fissionMapRegistryBuilt = false;
    mutable std::mutex _fissionCityRegistryMutex;
    bool _fissionCityRegistryBuilt = false;
    mutable std::mutex _fissionWorldmapRegistryMutex;
    bool _fissionWorldmapRegistryBuilt = false;
    mutable std::mutex _fissionElevatorRegistryMutex;
    bool _fissionElevatorRegistryBuilt = false;
    fission::FissionGameVersion _fissionElevatorGameVersion = fission::FissionGameVersion::Fallout2;

    void ensureFissionPipboyRegistry();
    fission::FissionPipboyRegistry _fissionPipboyRegistry;
    std::vector<fission::FissionQuestCollision> _fissionQuestCollisions;
    mutable std::mutex _fissionPipboyRegistryMutex;
    bool _fissionPipboyRegistryBuilt = false;
    std::string _fissionPipboyLanguage = "english";


    void ensureFissionPartyRegistryLocked();
    fission::FissionPartyRegistry _fissionPartyRegistry;
    mutable std::mutex _fissionPartyRegistryMutex;
    bool _fissionPartyRegistryBuilt = false;

    void ensureFissionKarmaRegistryLocked(fission::FissionGameVersion version);
    fission::FissionKarmaRegistry _fissionKarmaRegistry;
    mutable std::mutex _fissionKarmaRegistryMutex;
    bool _fissionKarmaRegistryBuilt = false;
    fission::FissionGameVersion _fissionKarmaGameVersion = fission::FissionGameVersion::Fallout2;

    void ensureFissionEndingRegistryLocked(fission::FissionGameVersion version);
    fission::FissionEndingRegistry _fissionEndingRegistry;
    mutable std::mutex _fissionEndingRegistryMutex;
    bool _fissionEndingRegistryBuilt = false;
    fission::FissionGameVersion _fissionEndingGameVersion = fission::FissionGameVersion::Fallout2;
};

} // namespace geck::resource
