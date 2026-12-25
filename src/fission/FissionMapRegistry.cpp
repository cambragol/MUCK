#include "FissionMapRegistry.h"

#include "FissionIds.h"
#include "reader/TextParsing.h"
#include "resource/DataFileSystem.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>

namespace geck::fission {
namespace {

using MapFields = std::map<std::string, std::string>;
using MapSlots = std::map<int, FissionMapEntry>;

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

bool startsWith(std::string_view value, std::string_view prefix) noexcept
{
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

bool startsWithCaseInsensitive(std::string_view value, std::string_view prefix) noexcept
{
    if (value.size() < prefix.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (asciiLower(value[i]) != asciiLower(prefix[i])) {
            return false;
        }
    }
    return true;
}

bool endsWithCaseInsensitive(std::string_view value, std::string_view suffix) noexcept
{
    if (value.size() < suffix.size()) {
        return false;
    }
    return startsWithCaseInsensitive(value.substr(value.size() - suffix.size()), suffix);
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

std::map<std::string, MapFields> parseMapConfig(const std::string& content)
{
    std::map<std::string, MapFields> sections;
    std::string currentSection;
    bool inSection = false;
    std::istringstream stream(content);
    std::string line;

    // Match configParseLine/configGetString in FISSION: strip ';' comments,
    // trim section names and key/value pairs, compare section/key names without
    // regard to case, merge repeated sections and let the last repeated key win.
    while (std::getline(stream, line)) {
        const std::size_t comment = line.find(';');
        if (comment != std::string::npos) {
            line.resize(comment);
        }
        const std::string trimmed = geck::text::trim(line);
        if (trimmed.empty()) {
            continue;
        }
        if (trimmed.front() == '[') {
            const std::size_t close = trimmed.find(']');
            if (close != std::string::npos) {
                currentSection = lowerAscii(geck::text::trim(trimmed.substr(1, close - 1)));
                sections.try_emplace(currentSection);
                inSection = true;
                continue;
            }
        }
        if (!inSection) {
            continue;
        }
        const std::size_t equals = trimmed.find('=');
        if (equals == std::string::npos) {
            continue;
        }
        const std::string key = lowerAscii(geck::text::trim(trimmed.substr(0, equals)));
        const std::string value = geck::text::trim(trimmed.substr(equals + 1));
        sections[currentSection][key] = value;
    }
    return sections;
}

std::optional<std::string> fieldValue(const MapFields& fields, std::string_view key)
{
    const auto it = fields.find(std::string(key));
    if (it == fields.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::string paddedMapSection(int index)
{
    std::string value = std::to_string(index);
    while (value.size() < 3) {
        value.insert(value.begin(), '0');
    }
    return lowerAscii("Map " + value);
}

std::string ordinaryMapSection(int index)
{
    return lowerAscii("Map " + std::to_string(index));
}

const MapFields* findModMapSection(
    const std::map<std::string, MapFields>& sections,
    int index,
    std::string& sectionName)
{
    const std::string ordinary = ordinaryMapSection(index);
    auto it = sections.find(ordinary);
    if (it != sections.end() && it->second.find("lookup_name") != it->second.end()) {
        sectionName = ordinary;
        return &it->second;
    }

    const std::string padded = paddedMapSection(index);
    it = sections.find(padded);
    if (it != sections.end() && it->second.find("lookup_name") != it->second.end()) {
        sectionName = padded;
        return &it->second;
    }

    return nullptr;
}

std::vector<std::filesystem::path> sortedModMapPaths(const resource::DataFileSystem& files)
{
    std::vector<std::filesystem::path> candidates;
    for (const auto& listed : files.list("*")) {
        const auto path = relativeVfsPath(listed);
        if (lowerAscii(path.parent_path().generic_string()) != "data") {
            continue;
        }

        const std::string filename = path.filename().string();
        if (!startsWithCaseInsensitive(filename, "maps_")
            || !endsWithCaseInsensitive(filename, ".txt")) {
            continue;
        }
        candidates.push_back(path);
    }

    // fileNameListInit sorts with compat_stricmp and removes case-insensitive
    // duplicate filenames. The VFS read below resolves the winning mounted copy.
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
    constexpr std::string_view prefix = "maps_";
    if (!startsWithCaseInsensitive(filename, prefix) || !endsWithCaseInsensitive(filename, ".txt")) {
        return {};
    }
    return filename.substr(prefix.size(), filename.size() - prefix.size() - 4);
}

bool isRandomStartField(std::string_view key) noexcept
{
    return startsWith(key, "random_start_point_");
}

std::unordered_set<std::string> readableRandomStartFields(const MapFields& fields)
{
    std::unordered_set<std::string> result;
    for (int index = 0;; ++index) {
        const std::string key = "random_start_point_" + std::to_string(index);
        if (fields.find(key) == fields.end()) {
            break;
        }
        result.insert(key);
    }
    return result;
}

MapFields initialFields(const MapFields& source)
{
    // wmMapInitFromConfig requires map_name and returns immediately when it is
    // absent. In that case FISSION has only copied lookup_name into the slot.
    if (source.find("map_name") == source.end()) {
        MapFields result;
        if (const auto lookupName = fieldValue(source, "lookup_name")) {
            result.emplace("lookup_name", *lookupName);
        }
        return result;
    }

    MapFields result = source;
    // FISSION reads start-point keys sequentially and stops at the first gap.
    const auto readableStartFields = readableRandomStartFields(result);
    for (auto it = result.begin(); it != result.end();) {
        if (isRandomStartField(it->first) && readableStartFields.find(it->first) == readableStartFields.end()) {
            it = result.erase(it);
        } else {
            ++it;
        }
    }
    return result;
}

void applyModMapInitialization(FissionMapEntry& entry, const MapFields& modFields)
{
    // wmMapInitFromConfig returns before processing optional values if a map
    // definition lacks its required map_name.
    if (modFields.find("map_name") == modFields.end()) {
        return;
    }

    const auto ambient = fieldValue(modFields, "ambient_sfx");
    std::optional<std::string> combinedAmbient;
    if (ambient) {
        const auto previous = fieldValue(entry.fields, "ambient_sfx");
        combinedAmbient = previous && !previous->empty()
            ? *previous + "," + *ambient
            : *ambient;
    }

    MapFields fields = initialFields(modFields);
    for (const auto& [key, value] : fields) {
        if (key == "lookup_name" || key == "ambient_sfx") {
            continue;
        }
        if (isRandomStartField(key) && fields.find("random_start_point_0") == fields.end()) {
            continue;
        }
        entry.fields[key] = value;
    }
    if (combinedAmbient) {
        entry.fields["ambient_sfx"] = *combinedAmbient;
    }
    if (const auto mapName = fieldValue(modFields, "map_name")) {
        entry.mapFileName = lowerAscii(*mapName);
        entry.fields["map_name"] = entry.mapFileName;
    }
}

void applyOverride(FissionMapEntry& entry, const MapFields& modFields)
{
    const bool replacesStartPoints = modFields.find("random_start_point_0") != modFields.end();
    const auto readableStartFields = replacesStartPoints
        ? readableRandomStartFields(modFields)
        : std::unordered_set<std::string>{};
    if (replacesStartPoints) {
        for (auto it = entry.fields.begin(); it != entry.fields.end();) {
            if (isRandomStartField(it->first)) {
                it = entry.fields.erase(it);
            } else {
                ++it;
            }
        }
    }

    for (const auto& [key, value] : modFields) {
        // FISSION uses lookup_name to find the base slot; it never changes the
        // identity of that slot while applying an override.
        if (key == "lookup_name") {
            continue;
        }
        if (isRandomStartField(key) && readableStartFields.find(key) == readableStartFields.end()) {
            continue;
        }
        entry.fields[key] = value;
    }

    if (const auto mapName = fieldValue(modFields, "map_name")) {
        entry.mapFileName = lowerAscii(*mapName);
        entry.fields["map_name"] = entry.mapFileName;
    }
}

FissionMapEntry makeMapEntry(
    int index,
    const std::string& lookupName,
    const MapFields& sourceFields,
    bool vanilla,
    const std::filesystem::path& sourcePath,
    int sectionIndex)
{
    FissionMapEntry entry;
    entry.index = index;
    entry.lookupName = lookupName;
    entry.fields = initialFields(sourceFields);
    entry.vanilla = vanilla;
    entry.sourcePath = sourcePath;
    entry.sectionIndex = sectionIndex;
    if (const auto mapName = fieldValue(entry.fields, "map_name")) {
        entry.mapFileName = lowerAscii(*mapName);
        entry.fields["map_name"] = entry.mapFileName;
    }
    return entry;
}

} // namespace

FissionMapRegistryReport FissionMapRegistry::rebuild(const resource::DataFileSystem& files)
{
    clear();
    FissionMapRegistryReport report;
    MapSlots slots;

    if (const auto bytes = files.readRawBytes(report.vanillaListPath)) {
        report.vanillaListFound = true;
        const std::string content(bytes->begin(), bytes->end());
        const auto sections = parseMapConfig(content);

        // FISSION loads base maps from [Map 000] upward and stops at the first
        // section without lookup_name. The section number is the final slot.
        for (int index = 0; index < BASE_MAP_COUNT; ++index) {
            const auto it = sections.find(paddedMapSection(index));
            if (it == sections.end()) {
                break;
            }
            const auto lookupName = fieldValue(it->second, "lookup_name");
            if (!lookupName) {
                break;
            }

            FissionMapEntry entry = makeMapEntry(
                index, *lookupName, it->second, true, report.vanillaListPath, index);
            slots[index] = std::move(entry);
            ++report.vanillaMapsLoaded;
        }
    }

    const auto modPaths = sortedModMapPaths(files);
    report.modListFilesScanned = modPaths.size();

    for (const auto& path : modPaths) {
        const auto bytes = files.readRawBytes(path);
        if (!bytes) {
            ++report.unreadableModFiles;
            continue;
        }

        const std::string content(bytes->begin(), bytes->end());
        const auto sections = parseMapConfig(content);
        const std::string modName = modNameFromPath(path);
        const uint32_t modNamespace = makeWorldMapModNamespace(path.filename().string());
        int mapIndexInMod = 0;

        // The engine probes local section indices 0..999, first as [Map N],
        // then as [Map NNN]. Gaps do not consume a local allocation index.
        for (int sectionIndex = 0; sectionIndex < 1000; ++sectionIndex) {
            std::string sectionName;
            const MapFields* fields = findModMapSection(sections, sectionIndex, sectionName);
            if (fields == nullptr) {
                continue;
            }

            const auto lookupNameValue = fieldValue(*fields, "lookup_name");
            if (!lookupNameValue) {
                continue;
            }
            const std::string& lookupName = *lookupNameValue;
            ++report.modEntriesScanned;

            // Mod files override base maps by exact lookup_name, before hashing
            // a new slot. These overrides consume a local entry position too.
            bool overrodeBase = false;
            for (int baseIndex = 0; baseIndex < BASE_MAP_COUNT; ++baseIndex) {
                auto base = slots.find(baseIndex);
                if (base == slots.end() || base->second.lookupName != lookupName) {
                    continue;
                }

                applyOverride(base->second, *fields);
                base->second.overridePath = path;
                base->second.overrideModName = modName;
                overrodeBase = true;
                ++report.baseMapsOverridden;
                break;
            }

            if (!overrodeBase) {
                const int localIndex = mapIndexInMod;
                const int slotIndex = makeWorldMapSlot(lookupName, modNamespace, localIndex);
                auto existing = slots.find(slotIndex);
                if (existing != slots.end() && existing->second.lookupName != lookupName) {
                    // FISSION writes the message offset before checking for a
                    // collision, so even a rejected entry changes this slot's
                    // offset. Preserve that observable engine behaviour.
                    existing->second.nameMessageOffset = localIndex * 3;
                    report.collisions.push_back({
                        slotIndex,
                        existing->second.lookupName,
                        existing->second.modName,
                        lookupName,
                        modName,
                        existing->second.sourcePath,
                        path,
                    });
                } else if (existing == slots.end()) {
                    FissionMapEntry entry = makeMapEntry(
                        slotIndex, lookupName, *fields, false, path, sectionIndex);
                    entry.modName = modName;
                    entry.localIndexInMod = localIndex;
                    entry.nameMessageOffset = localIndex * 3;
                    slots.emplace(slotIndex, std::move(entry));
                    ++report.modMapsAdded;
                } else {
                    // A second definition landing on the same slot with the same
                    // lookup_name is not a FISSION collision. Keep the slot and
                    // apply the newly supplied fields, as the engine does when it
                    // initializes that MapInfo again.
                    applyModMapInitialization(existing->second, *fields);
                    existing->second.localIndexInMod = localIndex;
                    existing->second.nameMessageOffset = localIndex * 3;
                }
            }

            ++mapIndexInMod;
        }
    }

    _entries.reserve(slots.size());
    for (auto& [index, entry] : slots) {
        (void)index;
        if (entry.mapFileName.empty()) {
            ++report.missingMapNames;
        }
        _entries.push_back(std::move(entry));
    }
    _vanillaMapCount = report.vanillaMapsLoaded;
    return report;
}

void FissionMapRegistry::clear() noexcept
{
    _entries.clear();
    _vanillaMapCount = 0;
}

const FissionMapEntry* FissionMapRegistry::findByIndex(int index) const noexcept
{
    const auto it = std::lower_bound(_entries.begin(), _entries.end(), index,
        [](const FissionMapEntry& entry, int value) { return entry.index < value; });
    return it != _entries.end() && it->index == index ? &*it : nullptr;
}

const FissionMapEntry* FissionMapRegistry::findByLookupName(std::string_view lookupName) const noexcept
{
    for (const auto& entry : _entries) {
        if (entry.lookupName == lookupName) {
            return &entry;
        }
    }
    return nullptr;
}

const FissionMapEntry* FissionMapRegistry::findByMapName(std::string_view mapFileName) const
{
    std::string target = lowerAscii(mapFileName);
    const std::size_t extension = target.find('.');
    if (extension != std::string::npos) {
        target.resize(extension);
    }
    for (const auto& entry : _entries) {
        if (entry.mapFileName == target) {
            return &entry;
        }
    }
    return nullptr;
}

const std::vector<FissionMapEntry>& FissionMapRegistry::entries() const noexcept
{
    return _entries;
}

int FissionMapRegistry::vanillaMapCount() const noexcept
{
    return static_cast<int>(_vanillaMapCount);
}

} // namespace geck::fission
