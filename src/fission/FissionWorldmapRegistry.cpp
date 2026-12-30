#include "FissionWorldmapRegistry.h"

#include "FissionIds.h"
#include "FissionMapRegistry.h"
#include "FissionRegistryUtils.h"
#include "reader/IniParser.h"
#include "reader/TextParsing.h"
#include "reader/worldmap/WorldmapTxtReader.h"
#include "resource/DataFileSystem.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <utility>

namespace geck::fission {
namespace {

struct ConfigSection {
    std::string name; // First spelling retained by FISSION's case-insensitive dictionary.
    std::map<std::string, std::string> fields;
};

using ConfigSections = std::map<std::string, ConfigSection>;
using EncounterTableSlots = std::map<int, FissionWorldmapEncounterTable>;
using NamedEncounterSlots = std::map<int, FissionWorldmapNamedEncounter>;
using TileOverrideSlots = std::map<int, FissionWorldmapTileOverride>;

char asciiLower(char value) noexcept
{
    const unsigned char c = static_cast<unsigned char>(value);
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : value;
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (const char c : value) {
        result.push_back(asciiLower(c));
    }
    return result;
}

bool equalsCaseInsensitive(std::string_view left, std::string_view right) noexcept
{
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (asciiLower(left[i]) != asciiLower(right[i])) {
            return false;
        }
    }
    return true;
}

bool startsWithCaseInsensitive(std::string_view value, std::string_view prefix) noexcept
{
    return value.size() >= prefix.size()
        && equalsCaseInsensitive(value.substr(0, prefix.size()), prefix);
}

bool endsWithCaseInsensitive(std::string_view value, std::string_view suffix) noexcept
{
    return value.size() >= suffix.size()
        && equalsCaseInsensitive(value.substr(value.size() - suffix.size()), suffix);
}

ConfigSections parseConfig(const std::string& contents)
{
    ConfigSections sections;
    std::string currentSection;
    std::istringstream stream(contents);

    geck::ini::parse(
        stream,
        [&](const std::string& section) {
            currentSection = lowerAscii(section);
            sections.try_emplace(currentSection, ConfigSection{section, {}});
        },
        [&](const std::string& key, const std::string& value) {
            sections[currentSection].fields[key] = value;
        });

    return sections;
}

const std::string* fieldValue(const ConfigSection& section, std::string_view key)
{
    const auto it = section.fields.find(std::string(key));
    return it == section.fields.end() ? nullptr : &it->second;
}

const ConfigSection* findSection(const ConfigSections& sections, std::string_view name)
{
    const auto it = sections.find(lowerAscii(name));
    return it == sections.end() ? nullptr : &it->second;
}

std::string indexedSectionName(std::string_view prefix, int index)
{
    return std::string(prefix) + std::to_string(index);
}

std::string modNameFromPath(const std::filesystem::path& path)
{
    const std::string filename = path.filename().string();
    constexpr std::string_view prefix = "worldmap_";
    constexpr std::string_view suffix = ".txt";

    // FISSION's mod-name extraction uses case-sensitive prefix/suffix comparisons.
    if (filename.size() <= prefix.size() + suffix.size()
        || filename.compare(0, prefix.size(), prefix) != 0
        || filename.compare(filename.size() - suffix.size(), suffix.size(), suffix) != 0) {
        return {};
    }

    const std::string name = filename.substr(
        prefix.size(), filename.size() - prefix.size() - suffix.size());
    return name.size() < 64 ? name : std::string{};
}

const FissionMapEntry* findMapCaseInsensitive(
    const FissionMapRegistry& maps,
    std::string_view lookupName)
{
    return maps.findByLookupNameCaseInsensitive(lookupName);
}

int findEncounterTableSlotByName(
    const EncounterTableSlots& slots,
    std::string_view lookupName)
{
    for (const auto& [index, table] : slots) {
        if (equalsCaseInsensitive(table.lookupName, lookupName)) {
            return index;
        }
    }
    return -1;
}

int findNamedEncounterSlotByName(
    const NamedEncounterSlots& slots,
    std::string_view name)
{
    for (const auto& [index, encounter] : slots) {
        if (equalsCaseInsensitive(encounter.name, name)) {
            return index;
        }
    }
    return -1;
}

std::string encounterNameFromSection(const ConfigSection& section)
{
    constexpr std::string_view prefix = "Encounter: ";
    if (section.name.size() < prefix.size()
        || section.name.compare(0, prefix.size(), prefix) != 0) {
        return {};
    }

    std::string name = section.name.substr(prefix.size());
    while (!name.empty() && name.front() == ' ') {
        name.erase(name.begin());
    }
    while (!name.empty() && name.back() == ' ') {
        name.pop_back();
    }
    if (name.size() > 63) {
        name.resize(63);
    }
    return name;
}

const geck::Encounter* findParsedEncounter(
    const geck::WorldmapTxt& parsedWorldmap,
    std::string_view name)
{
    const auto found = std::find_if(
        parsedWorldmap.encounters.begin(), parsedWorldmap.encounters.end(),
        [&](const geck::Encounter& encounter) {
            return encounter.name.size() >= name.size()
                && equalsCaseInsensitive(
                    std::string_view(encounter.name).substr(0, name.size()), name);
        });
    return found != parsedWorldmap.encounters.end() ? &*found : nullptr;
}

FissionWorldmapNamedEncounter makeNamedEncounter(
    int index,
    int lazyLookupIndex,
    const std::string& encounterName,
    const ConfigSection& section,
    const geck::Encounter& parsed,
    bool vanilla,
    const std::string& modName,
    const std::filesystem::path& sourcePath,
    int sectionIndex,
    int localIndexInMod,
    std::size_t definitionOrder)
{
    FissionWorldmapNamedEncounter named;
    named.index = index;
    named.lazyLookupIndex = lazyLookupIndex;
    named.name = encounterName.substr(0, 39); // FISSION stores the runtime name in char[40].
    named.encounter = parsed;
    named.encounter.name = named.name;
    named.fields = section.fields;
    named.vanilla = vanilla;
    named.modName = modName;
    named.sourcePath = sourcePath;
    named.sectionIndex = sectionIndex;
    named.localIndexInMod = localIndexInMod;
    named.definitionOrder = definitionOrder;
    return named;
}

void applyMapList(
    FissionWorldmapEncounterTable& table,
    const std::string& value,
    const FissionMapRegistry& maps,
    FissionWorldmapRegistryReport& report)
{
    std::size_t position = 0;
    while (position < value.size() && table.mapIndices.size() < 6) {
        const std::size_t comma = value.find(',', position);
        std::string_view name(value.data() + position,
            comma == std::string::npos ? value.size() - position : comma - position);
        // strParseStrFromFunc skips leading ASCII spaces, but does not trim a token's end.
        while (!name.empty() && name.front() == ' ') {
            name.remove_prefix(1);
        }

        const FissionMapEntry* map = findMapCaseInsensitive(maps, name);
        if (map == nullptr) {
            ++report.unresolvedMapNames;
            break; // wmReadEncounterType stops when a map name cannot be resolved.
        }

        table.mapLookupNames.emplace_back(name);
        table.mapIndices.push_back(map->index);
        if (comma == std::string::npos) {
            break;
        }
        position = comma + 1;
    }
}

std::vector<std::string> referencedNamedEncounters(std::string_view definition)
{
    std::vector<std::string> names;
    std::size_t position = 0;

    // FISSION's encounter parser advances through comma-separated chunks and
    // recognizes an enc: sub-entry only when that is the current chunk.
    while (position < definition.size()) {
        const std::size_t comma = definition.find(',', position);
        std::string_view chunk = definition.substr(position,
            comma == std::string_view::npos ? definition.size() - position : comma - position);
        while (!chunk.empty() && chunk.front() == ' ') {
            chunk.remove_prefix(1);
        }

        if (startsWithCaseInsensitive(chunk, "enc:")) {
            chunk.remove_prefix(4);
            while (!chunk.empty() && chunk.front() == ' ') {
                chunk.remove_prefix(1);
            }

            if (!chunk.empty() && chunk.front() == '(') {
                const std::size_t close = chunk.find(')');
                if (close != std::string_view::npos) {
                    chunk.remove_prefix(close + 1);
                    while (!chunk.empty() && chunk.front() == ' ') {
                        chunk.remove_prefix(1);
                    }
                }
            }

            const std::size_t end = chunk.find_first_of(" \t");
            const std::string_view name = chunk.substr(0, end);
            if (!name.empty()) {
                names.emplace_back(name);
            }
        }

        if (comma == std::string_view::npos) {
            break;
        }
        position = comma + 1;
    }

    return names;
}

void applyEntryMap(
    FissionWorldmapEncounterTableEntry& entry,
    const FissionMapRegistry& maps,
    FissionWorldmapRegistryReport& report)
{
    // FISSION uses strstr("map:"), so this particular token is case-sensitive.
    const std::size_t keyPosition = entry.definition.find("map:");
    if (keyPosition == std::string::npos) {
        return;
    }

    const std::size_t valueStart = keyPosition + 4;
    const std::size_t valueEnd = entry.definition.find(',', valueStart);
    std::string_view mapName(entry.definition.data() + valueStart,
        valueEnd == std::string::npos ? entry.definition.size() - valueStart : valueEnd - valueStart);
    // As above, FISSION skips leading spaces but leaves trailing spaces in the token.
    while (!mapName.empty() && mapName.front() == ' ') {
        mapName.remove_prefix(1);
    }
    entry.mapLookupName.assign(mapName);

    const FissionMapEntry* map = findMapCaseInsensitive(maps, entry.mapLookupName);
    if (map != nullptr) {
        entry.mapIndex = map->index;
    } else {
        ++report.unresolvedMapNames;
    }
}

bool isSubtileKey(std::string_view key)
{
    // FISSION asks for exactly the 42 keys "0_0" through "6_5".
    for (int x = 0; x < SUBTILE_GRID_WIDTH; ++x) {
        for (int y = 0; y < SUBTILE_GRID_HEIGHT; ++y) {
            if (key == std::to_string(x) + "_" + std::to_string(y)) {
                return true;
            }
        }
    }
    return false;
}

bool isRecognizedTileField(std::string_view key)
{
    return key == "art_idx"
        || key == "walk_mask_name"
        || key == "encounter_difficulty"
        || isSubtileKey(key);
}

int fissionAtoi(std::string_view value)
{
    // FISSION uses atoi(sectionKey + 5), which returns zero when no digits are present
    // and accepts a numeric prefix followed by other characters.
    const std::string copy(value);
    return std::atoi(copy.c_str());
}

FissionWorldmapEncounterTable makeEncounterTable(
    int index,
    const std::string& lookupName,
    const ConfigSection& section,
    const std::filesystem::path& sourcePath,
    bool vanilla,
    std::string modName,
    uint32_t messageBlockBaseId,
    int localIndex,
    const FissionMapRegistry& maps,
    FissionWorldmapRegistryReport& report)
{
    FissionWorldmapEncounterTable table;
    table.index = index;
    table.lookupName = lookupName;
    table.vanilla = vanilla;
    table.modName = std::move(modName);
    table.sourcePath = sourcePath;
    table.messageBlockBaseId = messageBlockBaseId;
    table.localIndexInMod = localIndex;

    if (const std::string* mapNames = fieldValue(section, "maps")) {
        applyMapList(table, *mapNames, maps, report);
    }

    for (int entryIndex = 0; entryIndex < 40; ++entryIndex) {
        const std::string key = "enc_" + (entryIndex < 10 ? std::string("0") : std::string())
            + std::to_string(entryIndex);
        const std::string* definition = fieldValue(section, key);
        if (definition == nullptr) {
            break;
        }

        FissionWorldmapEncounterTableEntry entry;
        entry.entryIndex = entryIndex;
        entry.definition = *definition;
        entry.messageId = table.messageIdForEntry(entryIndex);
        entry.namedEncounterNames = referencedNamedEncounters(entry.definition);
        applyEntryMap(entry, maps, report);
        table.entries.push_back(std::move(entry));
    }

    return table;
}

} // namespace

int FissionWorldmapEncounterTable::messageIdForEntry(int entryIndex) const noexcept
{
    if (entryIndex < 0) {
        return -1;
    }
    if (messageBlockBaseId == 3000) {
        return 3000 + ENCOUNTER_TABLE_MESSAGE_BLOCK_SIZE * localIndexInMod + entryIndex;
    }
    return static_cast<int>(messageBlockBaseId)
        + ENCOUNTER_TABLE_MESSAGE_OFFSET
        + ENCOUNTER_TABLE_MESSAGE_BLOCK_SIZE * localIndexInMod
        + entryIndex;
}

FissionWorldmapRegistryReport FissionWorldmapRegistry::rebuild(
    const resource::DataFileSystem& files,
    const FissionMapRegistry& maps)
{
    clear();
    FissionWorldmapRegistryReport report;
    EncounterTableSlots tableSlots;
    NamedEncounterSlots namedSlots;
    TileOverrideSlots tileSlots;

    const auto vanillaBytes = files.readRawBytes("data/worldmap.txt");
    if (!vanillaBytes) {
        return report; // FISSION only processes mod worldmap text after loading worldmap.txt.
    }

    report.vanillaFileFound = true;
    const std::string vanillaContents(vanillaBytes->begin(), vanillaBytes->end());
    const ConfigSections vanillaSections = parseConfig(vanillaContents);
    const geck::WorldmapTxt parsedVanillaWorldmap = parseWorldmapTxt(vanillaContents);

    for (int index = 0; index < TOTAL_ENCOUNTER_TABLE_MAX; ++index) {
        const ConfigSection* section = findSection(vanillaSections, indexedSectionName("Encounter Table ", index));
        if (section == nullptr) {
            break;
        }
        const std::string* lookupName = fieldValue(*section, "lookup_name");
        if (lookupName == nullptr) {
            break;
        }

        auto table = makeEncounterTable(
            index,
            *lookupName,
            *section,
            "data/worldmap.txt",
            true,
            {},
            3000,
            index,
            maps,
            report);
        tableSlots.emplace(index, std::move(table));
        ++report.vanillaEncounterTablesLoaded;
    }

    // FISSION does not eagerly load every [Encounter: ...] section from the
    // base file. It loads a vanilla named encounter the first time a vanilla
    // encounter-table entry references it, assigning the next sequential slot.
    // Preserve that first-reference order so vanilla slot IDs remain accurate.
    int vanillaNamedIndex = 0;
    for (const auto& [tableIndex, table] : tableSlots) {
        (void)tableIndex;
        for (const auto& tableEntry : table.entries) {
            for (const std::string& encounterName : tableEntry.namedEncounterNames) {
                if (equalsCaseInsensitive(encounterName, "player")) {
                    continue; // FISSION resolves the special "player" token as slot -1.
                }
                if (findNamedEncounterSlotByName(namedSlots, encounterName) != -1) {
                    continue;
                }
                if (vanillaNamedIndex >= MOD_NAMED_ENCOUNTER_START) {
                    break;
                }

                const std::string sectionName = "Encounter: " + encounterName;
                const ConfigSection* section = findSection(vanillaSections, sectionName);
                if (section == nullptr || fieldValue(*section, "type_00") == nullptr) {
                    continue;
                }
                const geck::Encounter* parsed = findParsedEncounter(parsedVanillaWorldmap, encounterName);
                if (parsed == nullptr) {
                    continue;
                }

                auto named = makeNamedEncounter(
                    vanillaNamedIndex,
                    -1,
                    encounterName,
                    *section,
                    *parsed,
                    true,
                    {},
                    report.vanillaFilePath,
                    static_cast<int>(std::distance(vanillaSections.begin(),
                        vanillaSections.find(lowerAscii(sectionName)))),
                    -1,
                    0);
                namedSlots.emplace(vanillaNamedIndex, std::move(named));
                ++vanillaNamedIndex;
                ++report.vanillaNamedEncountersLoaded;
            }
        }
    }

    if (const ConfigSection* tileData = findSection(vanillaSections, "Tile Data")) {
        if (const std::string* value = fieldValue(*tileData, "num_horizontal_tiles")) {
            _numHorizontalTiles = geck::text::intOr(*value, 0);
        }
    }

    for (int tileIndex = 0; tileIndex < 9999; ++tileIndex) {
        const ConfigSection* section = findSection(vanillaSections, indexedSectionName("Tile ", tileIndex));
        if (section == nullptr || fieldValue(*section, "art_idx") == nullptr) {
            break;
        }
        ++_vanillaTileCount;
    }

    const auto modPaths = listDataFilesInMountOrder(files, "worldmap_");
    report.modFilesScanned = modPaths.size();
    std::size_t definitionOrder = 0;

    for (const auto& path : modPaths) {
        const auto bytes = files.readRawBytes(path);
        if (!bytes) {
            ++report.unreadableModFiles;
            continue;
        }

        const std::string contents(bytes->begin(), bytes->end());
        const ConfigSections sections = parseConfig(contents);
        const geck::WorldmapTxt parsedWorldmap = parseWorldmapTxt(contents);
        const std::string modName = modNameFromPath(path);
        const uint32_t modNamespace = makeWorldMapModNamespace(path.filename().string());
        const uint32_t messageBlockBaseId = modName.empty()
            ? 0
            : makeMessageBlockBaseId(MessageBlockType::WORLD_MAP, modName, "worldmap");

        std::vector<const ConfigSection*> orderedSections;
        orderedSections.reserve(sections.size());
        for (const auto& [key, section] : sections) {
            (void)key;
            orderedSections.push_back(&section);
        }

        int tableIndexInMod = 0;
        for (int tableNumber = 0; tableNumber < 1000; ++tableNumber) {
            const ConfigSection* section = findSection(
                sections, indexedSectionName("Encounter Table ", tableNumber));
            if (section == nullptr) {
                break;
            }
            const std::string* lookupName = fieldValue(*section, "lookup_name");
            if (lookupName == nullptr) {
                break;
            }

            const int localIndex = tableIndexInMod++;
            const int existingByNameIndex = findEncounterTableSlotByName(tableSlots, *lookupName);
            const auto existingByName = tableSlots.find(existingByNameIndex);
            const bool replacingExisting = existingByName != tableSlots.end();
            const bool vanillaSlot = replacingExisting && existingByName->second.vanilla;
            const int targetSlot = replacingExisting
                ? existingByNameIndex
                : makeEncounterTableSlot(*lookupName, modNamespace, localIndex);

            const auto existingSlot = tableSlots.find(targetSlot);
            if (!replacingExisting && existingSlot != tableSlots.end()
                && !equalsCaseInsensitive(existingSlot->second.lookupName, *lookupName)) {
                report.collisions.push_back({
                    FissionWorldmapCollisionKind::EncounterTable,
                    targetSlot,
                    existingSlot->second.lookupName,
                    *lookupName,
                    modName,
                    path,
                });
                continue;
            }

            auto table = makeEncounterTable(
                targetSlot,
                *lookupName,
                *section,
                path,
                vanillaSlot,
                modName,
                messageBlockBaseId,
                localIndex,
                maps,
                report);
            table.definitionOrder = ++definitionOrder;
            if (replacingExisting) {
                existingByName->second = std::move(table);
                ++report.modEncounterTablesOverridden;
            } else {
                tableSlots.emplace(targetSlot, std::move(table));
                ++report.modEncounterTablesAdded;
            }
        }

        int namedIndexInMod = 0;
        for (std::size_t sectionIndex = 0; sectionIndex < orderedSections.size(); ++sectionIndex) {
            const ConfigSection& section = *orderedSections[sectionIndex];
            std::string encounterName = encounterNameFromSection(section);
            if (encounterName.empty()) {
                continue;
            }

            const int localIndex = namedIndexInMod++;
            if (fieldValue(section, "type_00") == nullptr) {
                continue;
            }

            const geck::Encounter* parsed = findParsedEncounter(parsedWorldmap, encounterName);
            if (parsed == nullptr) {
                continue;
            }

            const std::string runtimeName = encounterName.substr(0, 39);
            const int existingByNameIndex = findNamedEncounterSlotByName(namedSlots, runtimeName);
            const auto existingByName = namedSlots.find(existingByNameIndex);
            const bool replacingExisting = existingByName != namedSlots.end();
            const bool vanillaSlot = replacingExisting && existingByName->second.vanilla;
            const int targetSlot = replacingExisting
                ? existingByNameIndex
                : makeNamedEncounterSlot(encounterName, modNamespace, localIndex);

            const auto existingSlot = namedSlots.find(targetSlot);
            if (!replacingExisting && existingSlot != namedSlots.end()
                && !equalsCaseInsensitive(existingSlot->second.name, runtimeName)) {
                report.collisions.push_back({
                    FissionWorldmapCollisionKind::NamedEncounter,
                    targetSlot,
                    existingSlot->second.name,
                    runtimeName,
                    modName,
                    path,
                });
                continue;
            }

            const int lazyLookupIndex = replacingExisting
                ? existingByName->second.lazyLookupIndex
                : makeNamedEncounterLookupSlot(encounterName, modNamespace);
            auto named = makeNamedEncounter(
                targetSlot,
                vanillaSlot ? -1 : lazyLookupIndex,
                encounterName,
                section,
                *parsed,
                vanillaSlot,
                modName,
                path,
                static_cast<int>(sectionIndex),
                localIndex,
                ++definitionOrder);

            if (replacingExisting) {
                existingByName->second = std::move(named);
                ++report.modNamedEncountersOverridden;
            } else {
                namedSlots.emplace(targetSlot, std::move(named));
                ++report.modNamedEncountersAdded;
            }
        }

        // Tile overrides have no hashed IDs. Later mounted files replace only
        // the fields they provide, leaving earlier fields intact.
        for (const ConfigSection* section : orderedSections) {
            constexpr std::string_view prefix = "Tile ";
            if (section->name.size() < prefix.size()
                || section->name.compare(0, prefix.size(), prefix) != 0) {
                continue;
            }

            ++report.modTileSectionsScanned;
            const int tileIndex = fissionAtoi(std::string_view(section->name).substr(prefix.size()));
            if (tileIndex < 0 || tileIndex >= _vanillaTileCount) {
                ++report.invalidTileSections;
                continue;
            }

            FissionWorldmapTileOverride& tile = tileSlots[tileIndex];
            tile.tileIndex = tileIndex;
            for (const auto& [key, value] : section->fields) {
                if (!isRecognizedTileField(key)) {
                    continue;
                }
                tile.fields[key] = FissionWorldmapTileField{value, modName, path};
                ++report.modTileFieldsRecorded;
            }
        }
    }

    _encounterTables.reserve(tableSlots.size());
    for (auto& [index, table] : tableSlots) {
        (void)index;
        _encounterTables.push_back(std::move(table));
    }

    _namedEncounters.reserve(namedSlots.size());
    for (auto& [index, encounter] : namedSlots) {
        (void)index;
        _namedEncounters.push_back(std::move(encounter));
    }

    _vanillaEncounterTableCount = static_cast<int>(report.vanillaEncounterTablesLoaded);

    _tileOverrides.reserve(tileSlots.size());
    for (auto& [index, tile] : tileSlots) {
        (void)index;
        _tileOverrides.push_back(std::move(tile));
    }

    return report;
}

void FissionWorldmapRegistry::clear() noexcept
{
    _encounterTables.clear();
    _namedEncounters.clear();
    _tileOverrides.clear();
    _vanillaEncounterTableCount = 0;
    _vanillaTileCount = 0;
    _numHorizontalTiles = 0;
}

const FissionWorldmapEncounterTable* FissionWorldmapRegistry::findEncounterTable(int index) const noexcept
{
    const auto it = std::lower_bound(_encounterTables.begin(), _encounterTables.end(), index,
        [](const FissionWorldmapEncounterTable& entry, int value) { return entry.index < value; });
    return it != _encounterTables.end() && it->index == index ? &*it : nullptr;
}

const FissionWorldmapEncounterTable* FissionWorldmapRegistry::findEncounterTableByName(
    std::string_view lookupName) const noexcept
{
    const FissionWorldmapEncounterTable* best = nullptr;
    for (const auto& entry : _encounterTables) {
        if (equalsCaseInsensitive(entry.lookupName, lookupName)
            && (best == nullptr || entry.definitionOrder > best->definitionOrder)) {
            best = &entry;
        }
    }
    return best;
}

const std::vector<FissionWorldmapEncounterTable>& FissionWorldmapRegistry::encounterTables() const noexcept
{
    return _encounterTables;
}

const FissionWorldmapNamedEncounter* FissionWorldmapRegistry::findNamedEncounter(int index) const noexcept
{
    const auto it = std::lower_bound(_namedEncounters.begin(), _namedEncounters.end(), index,
        [](const FissionWorldmapNamedEncounter& entry, int value) { return entry.index < value; });
    return it != _namedEncounters.end() && it->index == index ? &*it : nullptr;
}

const FissionWorldmapNamedEncounter* FissionWorldmapRegistry::findNamedEncounterByLazyLookupIndex(
    int index) const noexcept
{
    const auto it = std::find_if(_namedEncounters.begin(), _namedEncounters.end(),
        [index](const FissionWorldmapNamedEncounter& entry) { return entry.lazyLookupIndex == index; });
    return it != _namedEncounters.end() ? &*it : nullptr;
}

const FissionWorldmapNamedEncounter* FissionWorldmapRegistry::findNamedEncounterByName(
    std::string_view name) const noexcept
{
    const FissionWorldmapNamedEncounter* best = nullptr;
    for (const auto& entry : _namedEncounters) {
        if (equalsCaseInsensitive(entry.name, name)
            && (best == nullptr || entry.definitionOrder > best->definitionOrder)) {
            best = &entry;
        }
    }
    return best;
}

const std::vector<FissionWorldmapNamedEncounter>& FissionWorldmapRegistry::namedEncounters() const noexcept
{
    return _namedEncounters;
}

const FissionWorldmapTileOverride* FissionWorldmapRegistry::findTileOverride(int tileIndex) const noexcept
{
    const auto it = std::lower_bound(_tileOverrides.begin(), _tileOverrides.end(), tileIndex,
        [](const FissionWorldmapTileOverride& entry, int value) { return entry.tileIndex < value; });
    return it != _tileOverrides.end() && it->tileIndex == tileIndex ? &*it : nullptr;
}

const std::vector<FissionWorldmapTileOverride>& FissionWorldmapRegistry::tileOverrides() const noexcept
{
    return _tileOverrides;
}

int FissionWorldmapRegistry::vanillaEncounterTableCount() const noexcept
{
    return _vanillaEncounterTableCount;
}

int FissionWorldmapRegistry::vanillaTileCount() const noexcept
{
    return _vanillaTileCount;
}

int FissionWorldmapRegistry::numHorizontalTiles() const noexcept
{
    return _numHorizontalTiles;
}

} // namespace geck::fission
