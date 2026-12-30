#include "FissionIds.h"

#include <cctype>
#include <stdexcept>
#include <string>

namespace geck::fission {
namespace {

struct MessageBlockRange {
    MessageBlockType type;
    uint32_t start;
    uint32_t max;
    uint32_t blockSize;
};

constexpr MessageBlockRange kMessageBlockRanges[] = {
    { MessageBlockType::MAP, 5000, 500000, 100 },
    { MessageBlockType::AREA, 500001, 1000000, 30 },
    { MessageBlockType::PROTO, 5000, 1000000, 1000 },
    { MessageBlockType::PIPBOY, 100000, 1000000, 200 },
    { MessageBlockType::COMBAT, 30000, 1000000, 1000 },
    { MessageBlockType::COMBAT_AI, 100000, 1000000, 1000 },
    { MessageBlockType::QUESTS, 20000, 1000000, 100 },
    { MessageBlockType::WORLD_MAP, 20000, 1000000, 500 },
};

std::string boundedKey(std::string_view key, size_t bufferSize)
{
    const size_t length = key.find('\0');
    if (length != std::string_view::npos) {
        key = key.substr(0, length);
    }
    return std::string(key.substr(0, bufferSize - 1));
}

std::string makeCompositeKey(
    std::string_view first,
    char separator,
    std::string_view second,
    size_t bufferSize)
{
    std::string key;
    key.reserve(first.size() + second.size() + 1);
    key.append(first);
    key.push_back(separator);
    key.append(second);
    return boundedKey(key, bufferSize);
}

// GVAR, combat-AI and party-member keys retain only alphanumeric characters,
// underscores and the namespace separator before applying the shared hash.
std::string normalizeSymbolKey(std::string_view modName, std::string_view symbol)
{
    const std::string combined = makeCompositeKey(modName, ':', symbol, 256);
    std::string normalized;
    normalized.reserve(combined.size());

    for (unsigned char c : combined) {
        if (c == ':' || c == '_' || std::isalnum(c)) {
            normalized.push_back(static_cast<char>(std::tolower(c)));
        }
    }

    return normalized;
}

std::string makeWorldMapKey(
    std::string_view first,
    uint32_t modNamespace,
    int localIndex,
    bool includeIndex)
{
    std::string key;
    key.reserve(first.size() + 32);
    key.append(first);
    key.push_back('|');
    key.append(std::to_string(modNamespace));

    if (includeIndex) {
        key.push_back('|');
        key.append(std::to_string(localIndex));
    }

    return boundedKey(key, 256);
}

uint16_t mapToSlot(uint32_t hash, uint16_t start, uint16_t end)
{
    return static_cast<uint16_t>(start + (hash % (end - start)));
}

uint32_t makeFilenameNamespace(std::string_view filename)
{
    const size_t slash = filename.find_last_of('/');
    if (slash != std::string_view::npos) {
        filename.remove_prefix(slash + 1);
    }

    filename = filename.substr(0, 259);
    const size_t dot = filename.find_last_of('.');
    if (dot != std::string_view::npos) {
        filename = filename.substr(0, dot);
    }

    return hashStringCi(filename);
}

uint64_t base36Value(std::string_view value, bool skipUnderscore)
{
    uint64_t hash = 0;

    for (unsigned char c : value) {
        int digitValue;
        if (c >= '0' && c <= '9') {
            digitValue = c - '0';
        } else if (c >= 'a' && c <= 'z') {
            digitValue = c - 'a' + 10;
        } else if (c >= 'A' && c <= 'Z') {
            digitValue = c - 'A' + 10;
        } else if (skipUnderscore && c == '_') {
            continue;
        } else if (!skipUnderscore && c == '_') {
            // artGetStableIndex's original conversion treats '_' using the
            // non-digit branch: '_' - 'a' + 10 == 8. Preserve that behavior.
            digitValue = c - 'a' + 10;
        } else {
            continue;
        }

        hash = hash * 36 + static_cast<uint64_t>(digitValue);
    }

    return hash;
}

} // namespace

uint32_t hashStringCi(std::string_view str)
{
    uint32_t hash = 5381;

    for (unsigned char c : str) {
        if (c == '\0') {
            break;
        }
        c = static_cast<unsigned char>(std::tolower(c));
        hash = ((hash << 5) + hash) + c;
    }

    return hash;
}

uint32_t makeProtoPid(
    std::string_view modName,
    std::string_view protoName,
    Pro::OBJECT_TYPE type)
{
    if (modName.empty() || protoName.empty()) {
        throw std::invalid_argument("Mod and prototype names cannot be empty");
    }

    const uint32_t typeValue = static_cast<uint32_t>(type);
    if (typeValue > static_cast<uint32_t>(Pro::OBJECT_TYPE::MISC)) {
        throw std::invalid_argument("Invalid FISSION prototype type");
    }

    const std::string key = makeCompositeKey(modName, ':', protoName, 256);
    const uint32_t rangeSize = MOD_PROTO_MAX - MOD_PROTO_START + 1;
    const uint32_t index = MOD_PROTO_START + (hashStringCi(key) % rangeSize);

    return (typeValue << 24) | index;
}

uint32_t makeMessageBlockBaseId(
    MessageBlockType blockType,
    std::string_view modName,
    std::string_view blockKey)
{
    const MessageBlockRange* range = nullptr;
    for (const MessageBlockRange& candidate : kMessageBlockRanges) {
        if (candidate.type == blockType) {
            range = &candidate;
            break;
        }
    }

    if (range == nullptr || range->blockSize == 0 || range->max < range->start) {
        return 0;
    }

    const uint32_t rangeSize = range->max - range->start + 1;
    const uint32_t blockCount = rangeSize / range->blockSize;
    if (blockCount == 0) {
        return 0;
    }

    const std::string key = makeCompositeKey(modName, ':', blockKey, 256);
    const uint32_t blockIndex = hashStringCi(key) % blockCount;
    return range->start + (blockIndex * range->blockSize);
}

uint32_t makeGvarIndex(std::string_view modName, std::string_view symbol)
{
    const std::string key = normalizeSymbolKey(modName, symbol);
    return MOD_GVAR_BASE + (hashStringCi(key) % MOD_GVAR_COUNT);
}

int makeCombatAiPacketNumber(std::string_view modName, std::string_view sectionName)
{
    const std::string key = normalizeSymbolKey(modName, sectionName);
    return MOD_PACKET_BASE + static_cast<int>(hashStringCi(key) % MOD_PACKET_COUNT);
}

uint32_t makePartyMemberStableId(std::string_view modName, std::string_view sectionName)
{
    const std::string key = normalizeSymbolKey(modName, sectionName);
    return hashStringCi(key);
}

int makeElevatorId(std::string_view modName, std::string_view sectionName)
{
    const std::string key = makeCompositeKey(modName, ':', sectionName, 320);
    const uint32_t hash = hashStringCi(key);
    return static_cast<int>(0x40000000u | (hash & 0x3FFFFFFFu));
}

uint16_t makeQuestSlot(std::string_view modName, int offset)
{
    std::string key;
    key.reserve(modName.size() + 16);
    key.append(modName);
    key.push_back(':');
    key.append(std::to_string(offset));
    key = boundedKey(key, 256);

    return static_cast<uint16_t>(MOD_QUEST_START
        + (hashStringCi(key) % (MOD_QUEST_MAX - MOD_QUEST_START)));
}

uint32_t makeQuestModNamespace(std::string_view filename)
{
    return makeFilenameNamespace(filename);
}

uint32_t makeWorldMapModNamespace(std::string_view filename)
{
    return makeFilenameNamespace(filename);
}

uint16_t makeWorldMapSlot(
    std::string_view lookupName,
    uint32_t modNamespace,
    int mapIndexInMod)
{
    const std::string key = makeWorldMapKey(lookupName, modNamespace, mapIndexInMod, true);
    return mapToSlot(hashStringCi(key), MOD_MAP_START, MOD_MAP_MAX);
}

uint16_t makeEncounterTableSlot(
    std::string_view lookupName,
    uint32_t modNamespace,
    int localIndex)
{
    const std::string key = makeWorldMapKey(lookupName, modNamespace, localIndex, true);
    return mapToSlot(hashStringCi(key), MOD_ENCOUNTER_TABLE_START, MOD_ENCOUNTER_TABLE_MAX);
}

uint16_t makeNamedEncounterSlot(
    std::string_view name,
    uint32_t modNamespace,
    int localIndex)
{
    const std::string key = makeWorldMapKey(name, modNamespace, localIndex, true);
    return mapToSlot(hashStringCi(key), MOD_NAMED_ENCOUNTER_START, MOD_NAMED_ENCOUNTER_MAX);
}

uint16_t makeNamedEncounterLookupSlot(
    std::string_view name,
    uint32_t modNamespace)
{
    const std::string key = makeWorldMapKey(name, modNamespace, 0, false);
    return mapToSlot(hashStringCi(key), MOD_NAMED_ENCOUNTER_START, MOD_NAMED_ENCOUNTER_MAX);
}

uint16_t makeAreaSlot(
    std::string_view areaName,
    uint32_t modNamespace,
    int areaIndexInMod)
{
    const std::string key = makeWorldMapKey(areaName, modNamespace, areaIndexInMod, true);
    return mapToSlot(hashStringCi(key), MOD_AREA_START, MOD_AREA_MAX);
}

int makeArtIndex(std::string_view assetBaseName)
{
    std::string normalized;
    normalized.reserve(63);

    for (unsigned char c : assetBaseName) {
        if (normalized.size() >= 63) {
            break;
        }

        if (c >= '0' && c <= '9') {
            normalized.push_back(static_cast<char>(c));
        } else if (c >= 'a' && c <= 'z') {
            normalized.push_back(static_cast<char>(c));
        } else if (c >= 'A' && c <= 'Z') {
            normalized.push_back(static_cast<char>(std::tolower(c)));
        } else if (c == '_') {
            normalized.push_back('_');
        }
    }

    return MOD_ART_START + static_cast<int>(base36Value(normalized, false) % MOD_ART_COUNT);
}

int makeScriptIndex(std::string_view scriptName, int vanillaCount)
{
    if (vanillaCount < 0 || vanillaCount >= MOD_SCRIPT_MAX) {
        throw std::invalid_argument("FISSION vanilla script count must be between 0 and 4095");
    }

    const std::string_view name = scriptName.substr(0, 13);
    return vanillaCount + static_cast<int>(base36Value(name, true) % (MOD_SCRIPT_MAX - vanillaCount));
}

} // namespace geck::fission
