#include "FissionCityRegistry.h"

#include "FissionIds.h"
#include "FissionMapRegistry.h"
#include "reader/IniParser.h"
#include "reader/TextParsing.h"
#include "resource/DataFileSystem.h"

#include <algorithm>
#include <map>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>

namespace geck::fission {
namespace {

using CityFields = std::map<std::string, std::string>;
using CitySections = std::map<std::string, CityFields>;
using CitySlots = std::map<int, FissionCityEntry>;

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

std::filesystem::path relativeVfsPath(const std::filesystem::path& path)
{
    std::string value = path.generic_string();
    std::replace(value.begin(), value.end(), '\\', '/');
    while (!value.empty() && value.front() == '/') {
        value.erase(value.begin());
    }
    return std::filesystem::path(value).lexically_normal();
}

CitySections parseCityConfig(const std::string& content)
{
    CitySections sections;
    std::string currentSection;
    std::istringstream stream(content);
    geck::ini::parse(
        stream,
        [&](const std::string& section) {
            currentSection = lowerAscii(section);
            sections.try_emplace(currentSection);
        },
        [&](const std::string& key, const std::string& value) {
            sections[currentSection][key] = value;
        });
    return sections;
}

const std::string* fieldValue(const CityFields& fields, std::string_view key)
{
    const auto it = fields.find(std::string(key));
    return it == fields.end() ? nullptr : &it->second;
}

std::string areaSectionName(int index, bool padded)
{
    std::string number = std::to_string(index);
    if (padded && number.size() < 2) {
        number.insert(number.begin(), '0');
    }
    return lowerAscii("Area " + number);
}

const CityFields* findBaseAreaSection(const CitySections& sections, int index)
{
    const auto it = sections.find(areaSectionName(index, true));
    return it == sections.end() ? nullptr : &it->second;
}

const CityFields* findModAreaSection(const CitySections& sections, int index)
{
    const std::string padded = areaSectionName(index, true);
    auto it = sections.find(padded);
    if (it != sections.end() && fieldValue(it->second, "area_name") != nullptr) {
        return &it->second;
    }

    const std::string ordinary = areaSectionName(index, false);
    it = sections.find(ordinary);
    if (it != sections.end() && fieldValue(it->second, "area_name") != nullptr) {
        return &it->second;
    }
    return nullptr;
}

std::vector<std::filesystem::path> sortedModCityPaths(const resource::DataFileSystem& files)
{
    std::vector<std::filesystem::path> candidates;
    for (const auto& listed : files.list("*")) {
        const auto path = relativeVfsPath(listed);
        if (lowerAscii(path.parent_path().generic_string()) != "data") {
            continue;
        }
        const std::string filename = path.filename().string();
        if (!startsWithCaseInsensitive(filename, "city_")
            || !endsWithCaseInsensitive(filename, ".txt")) {
            continue;
        }
        candidates.push_back(path);
    }

    std::sort(candidates.begin(), candidates.end(), [](const auto& left, const auto& right) {
        const std::string a = lowerAscii(left.filename().string());
        const std::string b = lowerAscii(right.filename().string());
        if (a != b) {
            return a < b;
        }
        return left.generic_string() < right.generic_string();
    });

    std::vector<std::filesystem::path> unique;
    std::unordered_set<std::string> seen;
    for (const auto& path : candidates) {
        if (seen.emplace(lowerAscii(path.filename().string())).second) {
            unique.push_back(path);
        }
    }
    return unique;
}

std::string modNameFromPath(const std::filesystem::path& path)
{
    const std::string filename = path.filename().string();
    // FISSION's city loader uses case-sensitive strncmp/extension handling here.
    constexpr std::string_view prefix = "city_";
    constexpr std::string_view suffix = ".txt";
    if (filename.size() <= prefix.size() + suffix.size()
        || filename.compare(0, prefix.size(), prefix) != 0
        || filename.compare(filename.size() - suffix.size(), suffix.size(), suffix) != 0) {
        return {};
    }
    const std::string modName = filename.substr(
        prefix.size(), filename.size() - prefix.size() - suffix.size());
    return modName.size() < 64 ? modName : std::string{};
}

int intOr(const std::string& value, int fallback)
{
    return geck::text::intOr(value, fallback);
}

bool parseState(const std::string& value, bool& state)
{
    if (equalsCaseInsensitive(value, "on")) {
        state = true;
        return true;
    }
    if (equalsCaseInsensitive(value, "off")) {
        state = false;
        return true;
    }
    return false;
}

int resolveMapIndex(std::string_view lookupName, const FissionMapRegistry& maps)
{
    for (const auto& map : maps.entries()) {
        if (equalsCaseInsensitive(map.lookupName, lookupName)) {
            return map.index;
        }
    }
    return -1;
}

void loadEntrances(
    FissionCityEntry& entry,
    const CityFields& fields,
    const FissionMapRegistry& maps,
    FissionCityRegistryReport& report)
{
    entry.area.entrances.clear();
    entry.entranceMapIndices.clear();

    for (int index = 0; index < 10; ++index) {
        const std::string key = "entrance_" + std::to_string(index);
        const std::string* raw = fieldValue(fields, key);
        if (raw == nullptr) {
            break;
        }

        const auto parts = geck::text::splitCsv(*raw);
        if (parts.size() < 7) {
            break;
        }

        geck::CityEntrance entrance;
        if (!parseState(parts[0], entrance.on)) {
            break;
        }
        entrance.townX = intOr(parts[1], -1);
        entrance.townY = intOr(parts[2], -1);
        entrance.map = parts[3];
        entrance.elevation = intOr(parts[4], -1);
        entrance.tile = intOr(parts[5], -1);
        entrance.orientation = intOr(parts[6], 0);

        const int mapIndex = resolveMapIndex(entrance.map, maps);
        if (mapIndex < 0) {
            ++report.unresolvedEntranceMaps;
            break; // FISSION's map parser aborts the remaining entrance list here.
        }

        entry.area.entrances.push_back(std::move(entrance));
        entry.entranceMapIndices.push_back(mapIndex);
    }
}

void applyInitialFields(
    FissionCityEntry& entry,
    const CityFields& fields,
    const FissionMapRegistry& maps,
    FissionCityRegistryReport& report)
{
    entry.area.name.clear();
    if (const auto* value = fieldValue(fields, "area_name")) {
        entry.area.name = value->substr(0, 40); // CityInfo::name is char[40].
    }

    if (const auto* value = fieldValue(fields, "world_pos")) {
        const auto parts = geck::text::splitCsv(*value);
        if (!parts.empty()) {
            entry.area.worldX = intOr(parts[0], entry.area.worldX);
        }
        if (parts.size() > 1) {
            entry.area.worldY = intOr(parts[1], entry.area.worldY);
        }
    }

    if (const auto* value = fieldValue(fields, "start_state")) {
        (void)parseState(*value, entry.area.startOn);
    }
    if (const auto* value = fieldValue(fields, "size")) {
        entry.area.size = lowerAscii(*value);
    }
    if (const auto* value = fieldValue(fields, "lock_state")) {
        (void)parseState(*value, entry.area.locked);
    }
    if (const auto* value = fieldValue(fields, "townmap_art_idx")) {
        entry.area.townMapArtIndex = intOr(*value, -1);
    }
    if (const auto* value = fieldValue(fields, "townmap_label_art_idx")) {
        entry.area.townMapLabelArtIndex = intOr(*value, -1);
    }

    loadEntrances(entry, fields, maps, report);
}

void applyOverrideFields(
    FissionCityEntry& entry,
    const CityFields& fields,
    const FissionMapRegistry& maps,
    FissionCityRegistryReport& report)
{
    if (const auto* value = fieldValue(fields, "area_name")) {
        entry.area.name = value->substr(0, 40);
    }
    if (const auto* value = fieldValue(fields, "world_pos")) {
        const auto parts = geck::text::splitCsv(*value);
        if (!parts.empty()) {
            entry.area.worldX = intOr(parts[0], entry.area.worldX);
        }
        if (parts.size() > 1) {
            entry.area.worldY = intOr(parts[1], entry.area.worldY);
        }
    }
    if (const auto* value = fieldValue(fields, "start_state")) {
        (void)parseState(*value, entry.area.startOn);
    }
    if (const auto* value = fieldValue(fields, "size")) {
        entry.area.size = lowerAscii(*value);
    }
    if (const auto* value = fieldValue(fields, "lock_state")) {
        (void)parseState(*value, entry.area.locked);
    }
    if (const auto* value = fieldValue(fields, "townmap_art_idx")) {
        entry.area.townMapArtIndex = intOr(*value, -1);
    }
    if (const auto* value = fieldValue(fields, "townmap_label_art_idx")) {
        entry.area.townMapLabelArtIndex = intOr(*value, -1);
    }

    // wmAreaUpdateFromConfig always discards the old entrance list, even when
    // the mod section supplies no entrance_0 key.
    loadEntrances(entry, fields, maps, report);
}

} // namespace

FissionCityRegistryReport FissionCityRegistry::rebuild(
    const resource::DataFileSystem& files,
    const FissionMapRegistry& maps)
{
    clear();
    FissionCityRegistryReport report;
    CitySlots slots;

    if (const auto bytes = files.readRawBytes("data/city.txt")) {
        report.vanillaFileFound = true;
        const std::string content(bytes->begin(), bytes->end());
        const CitySections sections = parseCityConfig(content);

        for (int index = 0; index < BASE_AREA_COUNT; ++index) {
            const CityFields* fields = findBaseAreaSection(sections, index);
            if (fields == nullptr || fieldValue(*fields, "townmap_art_idx") == nullptr) {
                break; // wmAreaLoadBaseFile stops at the first missing section/key.
            }

            FissionCityEntry entry;
            entry.area.index = index;
            entry.area.size = "large";
            entry.area.townMapArtIndex = -1;
            entry.area.townMapLabelArtIndex = -1;
            entry.area.locked = false;
            entry.area.startOn = false;
            entry.area.name.clear();
            entry.vanilla = true;
            entry.areaId = index;
            entry.sourcePath = "data/city.txt";
            entry.sectionIndex = index;
            applyInitialFields(entry, *fields, maps, report);
            slots.emplace(index, std::move(entry));
            ++report.vanillaAreasLoaded;
        }
    }

    const auto modPaths = sortedModCityPaths(files);
    report.modFilesScanned = modPaths.size();

    for (const auto& path : modPaths) {
        const auto bytes = files.readRawBytes(path);
        if (!bytes) {
            ++report.unreadableModFiles;
            continue;
        }

        const std::string content(bytes->begin(), bytes->end());
        const CitySections sections = parseCityConfig(content);
        const std::string modName = modNameFromPath(path);
        const uint32_t modNamespace = makeWorldMapModNamespace(path.filename().string());
        const uint32_t areaMessageBase = makeMessageBlockBaseId(MessageBlockType::AREA, modName, "areas");
        const uint32_t entranceMessageBase = makeMessageBlockBaseId(MessageBlockType::WORLD_MAP, modName, "worldmap");

        int localIndexInMod = 0;
        int currentEntranceOffset = 0;

        for (int sectionIndex = 0; sectionIndex < 1000; ++sectionIndex) {
            const CityFields* fields = findModAreaSection(sections, sectionIndex);
            if (fields == nullptr) {
                continue;
            }
            const std::string* areaName = fieldValue(*fields, "area_name");
            if (areaName == nullptr) {
                continue;
            }
            ++report.modEntriesScanned;

            // FISSION overrides vanilla areas by exact, case-sensitive area_name.
            bool overrodeBase = false;
            for (int baseIndex = 0; baseIndex < BASE_AREA_COUNT; ++baseIndex) {
                auto base = slots.find(baseIndex);
                if (base == slots.end() || base->second.area.name != *areaName) {
                    continue;
                }

                applyOverrideFields(base->second, *fields, maps, report);
                base->second.overridePath = path;
                base->second.entranceMessageOffset = -1;
                overrodeBase = true;
                ++report.baseAreasOverridden;
                break;
            }

            if (overrodeBase) {
                ++localIndexInMod; // Overrides consume the per-file hash/message position.
                continue;
            }

            const int targetSlot = makeAreaSlot(*areaName, modNamespace, localIndexInMod);
            auto existing = slots.find(targetSlot);
            if (existing != slots.end() && !existing->second.area.name.empty()
                && existing->second.area.name != *areaName) {
                report.collisions.push_back({
                    targetSlot,
                    existing->second.area.name,
                    *areaName,
                    modName,
                    path,
                });
                ++report.collisionsSkipped;
                ++localIndexInMod;
                continue;
            }

            const bool isNewSlot = existing == slots.end() || existing->second.area.name.empty();
            if (isNewSlot) {
                FissionCityEntry entry;
                entry.area.index = targetSlot;
                entry.area.size = "large";
                entry.area.townMapArtIndex = -1;
                entry.area.townMapLabelArtIndex = -1;
                entry.area.startOn = false;
                entry.area.locked = false;
                entry.areaId = targetSlot;
                entry.vanilla = false;
                entry.sourcePath = path;
                entry.sectionIndex = sectionIndex;
                entry.localIndexInMod = localIndexInMod;
                applyInitialFields(entry, *fields, maps, report);
                entry.entranceMessageOffset = currentEntranceOffset;
                entry.entranceMessageBlockBaseId = entranceMessageBase;
                currentEntranceOffset += static_cast<int>(entry.area.entrances.size());
                if (existing == slots.end()) {
                    existing = slots.emplace(targetSlot, std::move(entry)).first;
                } else {
                    existing->second = std::move(entry);
                }
                ++report.modAreasAdded;
            } else {
                applyOverrideFields(existing->second, *fields, maps, report);
                existing->second.overridePath = path;
                existing->second.sectionIndex = sectionIndex;
            }

            existing->second.localIndexInMod = localIndexInMod;
            existing->second.areaMessageBlockBaseId = areaMessageBase;
            existing->second.entranceMessageBlockBaseId = entranceMessageBase;
            if (areaMessageBase != 0) {
                existing->second.areaId = static_cast<int>(areaMessageBase + static_cast<uint32_t>(localIndexInMod));
            }
            existing->second.modName = modName.substr(0, 39);
            ++localIndexInMod;
        }
    }

    _entries.reserve(slots.size());
    for (auto& [index, entry] : slots) {
        (void)index;
        _entries.push_back(std::move(entry));
    }
    _vanillaAreaCount = report.vanillaAreasLoaded;
    return report;
}

void FissionCityRegistry::clear() noexcept
{
    _entries.clear();
    _vanillaAreaCount = 0;
}

const FissionCityEntry* FissionCityRegistry::findByIndex(int index) const noexcept
{
    const auto it = std::lower_bound(_entries.begin(), _entries.end(), index,
        [](const FissionCityEntry& entry, int value) { return entry.area.index < value; });
    return it != _entries.end() && it->area.index == index ? &*it : nullptr;
}

const FissionCityEntry* FissionCityRegistry::findByName(std::string_view areaName) const noexcept
{
    for (const auto& entry : _entries) {
        if (entry.area.name == areaName) {
            return &entry;
        }
    }
    return nullptr;
}

const std::vector<FissionCityEntry>& FissionCityRegistry::entries() const noexcept
{
    return _entries;
}

int FissionCityRegistry::vanillaAreaCount() const noexcept
{
    return static_cast<int>(_vanillaAreaCount);
}

} // namespace geck::fission
