#pragma once

#include <cstdint>
#include <string_view>

#include "format/pro/Pro.h"

namespace geck::fission {

inline constexpr uint32_t MOD_PROTO_START = 0x800000;
inline constexpr uint32_t MOD_PROTO_MAX = 0xFFFFFF;

// Matches FISSION's pid_is_modded(): the low 24-bit index selects the mod PID namespace.
inline constexpr bool isModProtoPid(uint32_t pid) noexcept
{
    return (pid & 0x00FFFFFFu) >= MOD_PROTO_START;
}

inline constexpr uint32_t MOD_GVAR_BASE = 4096;
inline constexpr uint32_t MOD_GVAR_COUNT = 4096;

inline constexpr int MOD_PACKET_BASE = 4096;
inline constexpr int MOD_PACKET_COUNT = 4096;

inline constexpr uint16_t MOD_QUEST_START = 200;
inline constexpr uint16_t MOD_QUEST_MAX = 1000;

inline constexpr uint16_t MOD_MAP_START = 200;
inline constexpr uint16_t MOD_MAP_MAX = 2000;
inline constexpr uint16_t MOD_AREA_START = 200;
inline constexpr uint16_t MOD_AREA_MAX = 5000;
inline constexpr uint16_t MOD_ENCOUNTER_TABLE_START = 1024;
inline constexpr uint16_t MOD_ENCOUNTER_TABLE_MAX = 2048;
inline constexpr uint16_t MOD_NAMED_ENCOUNTER_START = 1024;
inline constexpr uint16_t MOD_NAMED_ENCOUNTER_MAX = 2048;

inline constexpr int MOD_ART_START = 4096;
inline constexpr int MOD_ART_COUNT = 4096;
inline constexpr int MOD_SCRIPT_MAX = 4096;

enum class MessageBlockType : int {
    MAP = 1,
    WORLD_MAP = 2,
    PROTO = 3,
    PIPBOY = 4,
    COMBAT = 5,
    COMBAT_AI = 6,
    QUESTS = 7,
    AREA = 8,
};

// Shared FISSION base hash: 32-bit case-insensitive DJB2.
uint32_t hashStringCi(std::string_view str);

// Prototype IDs: hash "modName:protoName", then pack the object type in the high byte.
uint32_t makeProtoPid(
    std::string_view modName,
    std::string_view protoName,
    Pro::OBJECT_TYPE type);

// Consecutive message-ID block allocation (the FISSION generate_mod_block_base_id rules).
uint32_t makeMessageBlockBaseId(
    MessageBlockType blockType,
    std::string_view modName,
    std::string_view blockKey);

// Other DJB2-based mod identifiers.
uint32_t makeGvarIndex(std::string_view modName, std::string_view symbol);
int makeCombatAiPacketNumber(std::string_view modName, std::string_view sectionName);
uint32_t makePartyMemberStableId(std::string_view modName, std::string_view sectionName);
int makeElevatorId(std::string_view modName, std::string_view sectionName);
uint16_t makeQuestSlot(std::string_view modName, int offset);
uint32_t makeQuestModNamespace(std::string_view filename);

// World-map filename namespaces and deterministic table slots.
uint32_t makeWorldMapModNamespace(std::string_view filename);
uint16_t makeWorldMapSlot(
    std::string_view lookupName,
    uint32_t modNamespace,
    int mapIndexInMod);
uint16_t makeEncounterTableSlot(
    std::string_view lookupName,
    uint32_t modNamespace,
    int localIndex);
uint16_t makeNamedEncounterSlot(
    std::string_view name,
    uint32_t modNamespace,
    int localIndex);
uint16_t makeNamedEncounterLookupSlot(
    std::string_view name,
    uint32_t modNamespace);
uint16_t makeAreaSlot(
    std::string_view areaName,
    uint32_t modNamespace,
    int areaIndexInMod);

// Separate non-DJB2 index algorithms used by FISSION's art and script systems.
// assetBaseName is the basename without path or extension, as passed by art.cc.
int makeArtIndex(std::string_view assetBaseName);
int makeScriptIndex(std::string_view scriptName, int vanillaCount);

} // namespace geck::fission
