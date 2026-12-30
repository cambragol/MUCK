#include "FissionElevatorRegistry.h"

#include "FissionIds.h"
#include "format/maps/MapsTxt.h"
#include "reader/IniParser.h"
#include "reader/maps/MapsTxtReader.h"
#include "resource/DataFileSystem.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <map>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace geck::fission {
namespace {

constexpr int kFallout2ElevatorCount = 50;
constexpr int kFallout1ElevatorCount = 12;
constexpr std::string_view kAutomaticPrefix = "AutomaticElevator:";

struct LegacyLevelDefault {
    int mapIndex;
    int elevation;
    int tile;
    char key;
};

struct LegacyElevatorDefault {
    int id;
    int backgroundFrmId;
    int panelFrmId;
    int levelCount;
    std::array<LegacyLevelDefault, FISSION_ELEVATOR_LEVEL_MAX> levels;
};

// These are the compiled-in fallback tables from FISSION's elevator.cc.
// The first 24 Fallout 2 slots have definitions; the remaining 26 are
// intentionally empty but still reserve their legacy IDs.
constexpr std::array<LegacyElevatorDefault, 24> kFallout2Defaults = {{
    { 0, 143, -1, 4, {{{14, 0, 18940, '1'}, {14, 1, 18936, '2'}, {15, 0, 21340, '3'}, {15, 1, 21340, '4'}}} },
    { 1, 143, 150, 2, {{{13, 0, 20502, 'G'}, {14, 0, 14912, '1'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 2, 144, -1, 3, {{{33, 0, 12498, '1'}, {33, 1, 20094, '2'}, {34, 0, 17312, '3'}, {0, 0, -1, '\0'}}} },
    { 3, 144, 145, 2, {{{34, 0, 16140, '3'}, {34, 1, 16140, '4'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 4, 146, -1, 3, {{{49, 0, 14920, '1'}, {49, 1, 15120, '2'}, {50, 0, 12944, '3'}, {0, 0, -1, '\0'}}} },
    { 5, 146, 147, 2, {{{50, 0, 24520, '3'}, {50, 1, 25316, '4'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 6, 146, -1, 3, {{{42, 0, 22526, '1'}, {42, 1, 22526, '2'}, {42, 2, 22526, '3'}, {0, 0, -1, '\0'}}} },
    { 7, 146, 151, 3, {{{42, 2, 14086, '3'}, {43, 0, 14086, '4'}, {43, 2, 14086, '6'}, {0, 0, -1, '\0'}}} },
    { 8, 148, -1, 3, {{{40, 0, 14104, '1'}, {40, 1, 22504, '2'}, {40, 2, 17312, '3'}, {0, 0, -1, '\0'}}} },
    { 9, 146, -1, 3, {{{9, 0, 13704, '1'}, {9, 1, 23302, '2'}, {9, 2, 17308, '3'}, {0, 0, -1, '\0'}}} },
    { 10, 146, -1, 3, {{{28, 0, 19300, '1'}, {28, 1, 19300, '2'}, {28, 2, 20110, '3'}, {0, 0, -1, '\0'}}} },
    { 11, 146, 147, 2, {{{28, 2, 20118, '3'}, {29, 0, 21710, '4'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 12, 388, -1, 4, {{{28, 0, 20122, '1'}, {28, 1, 20124, '2'}, {28, 2, 20940, '3'}, {29, 0, 22540, '4'}}} },
    { 13, 143, 150, 2, {{{12, 1, 16052, '1'}, {12, 2, 14480, '2'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 14, 148, -1, 3, {{{6, 0, 14104, '1'}, {6, 1, 22504, '2'}, {6, 2, 17312, '3'}, {0, 0, -1, '\0'}}} },
    { 15, 148, -1, 3, {{{30, 0, 14104, '1'}, {30, 1, 22504, '2'}, {30, 2, 17312, '3'}, {0, 0, -1, '\0'}}} },
    { 16, 148, -1, 3, {{{36, 0, 13704, '1'}, {36, 1, 23302, '2'}, {36, 2, 17308, '3'}, {0, 0, -1, '\0'}}} },
    { 17, 143, 150, 2, {{{39, 0, 17285, '1'}, {36, 0, 19472, '2'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 18, 143, 150, 2, {{{109, 2, 10701, '1'}, {109, 1, 10705, '2'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 19, 143, 150, 2, {{{109, 2, 14697, '1'}, {109, 1, 15099, '2'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 20, 143, 150, 2, {{{109, 2, 23877, '1'}, {109, 1, 25481, '2'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 21, 143, 150, 2, {{{109, 2, 26130, '1'}, {109, 1, 24721, '2'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 22, 143, 150, 2, {{{137, 0, 23953, '1'}, {148, 1, 16526, '2'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 23, 143, 150, 2, {{{62, 0, 13901, '1'}, {63, 1, 17923, '2'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
}};

constexpr std::array<LegacyElevatorDefault, 12> kFallout1Defaults = {{
    { 0, 143, -1, 4, {{{14, 0, 18940, '1'}, {14, 1, 18936, '2'}, {15, 0, 21340, '3'}, {15, 1, 21340, '4'}}} },
    { 1, 143, 150, 2, {{{13, 0, 20502, 'G'}, {14, 0, 14912, '1'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 2, 144, -1, 3, {{{33, 0, 12498, '1'}, {33, 1, 20094, '2'}, {34, 0, 17312, '3'}, {0, 0, -1, '\0'}}} },
    { 3, 144, 145, 2, {{{34, 0, 16140, '3'}, {34, 1, 16140, '4'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 4, 146, -1, 3, {{{31, 0, 14920, '1'}, {31, 1, 14920, '2'}, {32, 0, 12944, '3'}, {0, 0, -1, '\0'}}} },
    { 5, 146, 147, 2, {{{32, 0, 24520, '3'}, {32, 1, 24520, '4'}, {0, 0, -1, '\0'}, {0, 0, -1, '\0'}}} },
    { 6, 146, -1, 3, {{{42, 0, 22526, '1'}, {42, 1, 22526, '2'}, {42, 2, 22526, '3'}, {0, 0, -1, '\0'}}} },
    { 7, 146, 151, 3, {{{42, 2, 14086, '3'}, {43, 0, 14086, '4'}, {43, 2, 14086, '6'}, {0, 0, -1, '\0'}}} },
    { 8, 148, -1, 3, {{{6, 0, 14104, '1'}, {6, 1, 22504, '2'}, {6, 2, 17312, '3'}, {0, 0, -1, '\0'}}} },
    { 9, 148, -1, 3, {{{9, 0, 13704, '1'}, {9, 1, 23302, '2'}, {9, 2, 17308, '3'}, {0, 0, -1, '\0'}}} },
    { 10, 148, -1, 3, {{{9, 0, 13704, '1'}, {9, 1, 23302, '2'}, {9, 2, 17308, '3'}, {0, 0, -1, '\0'}}} },
    { 11, 146, 152, 3, {{{43, 0, 14130, '4'}, {43, 1, 14130, '5'}, {43, 2, 14130, '6'}, {0, 0, -1, '\0'}}} },
}};

char asciiLower(char value) noexcept
{
    const unsigned char c = static_cast<unsigned char>(value);
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c + ('a' - 'A'));
    }
    return value;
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

std::string nameKey(std::string_view modName, std::string_view sectionName)
{
    std::string key = lowerAscii(modName);
    key.push_back('\x1f');
    key += lowerAscii(sectionName);
    return key;
}

std::string relativeVfsPath(const std::filesystem::path& path)
{
    std::string value = path.generic_string();
    std::replace(value.begin(), value.end(), '\\', '/');
    while (!value.empty() && value.front() == '/') {
        value.erase(value.begin());
    }
    return std::filesystem::path(value).lexically_normal().generic_string();
}

struct ParsedSection {
    std::string name;
    std::map<std::string, std::string> fields;
};

using ParsedSections = std::map<std::string, ParsedSection>;

ParsedSections parseSections(const std::string& contents)
{
    ParsedSections sections;
    ParsedSection* current = nullptr;
    std::istringstream stream(contents);
    ini::parse(stream,
        [&](const std::string& sectionName) {
            const std::string key = lowerAscii(sectionName);
            auto [it, inserted] = sections.try_emplace(key);
            if (inserted) {
                it->second.name = sectionName;
            }
            current = &it->second;
        },
        [&](const std::string& key, const std::string& value) {
            if (current != nullptr) {
                current->fields[key] = value;
            }
        });
    return sections;
}

int configInt(const std::string& value)
{
    // FISSION's configGetInt() treats a present, non-numeric value as zero.
    return static_cast<int>(std::strtol(value.c_str(), nullptr, 0));
}

bool isNumericSection(std::string_view name)
{
    return !name.empty() && std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return c >= '0' && c <= '9';
    });
}

const std::string* field(const ParsedSection& section, std::string_view key)
{
    const auto it = section.fields.find(std::string(key));
    return it == section.fields.end() ? nullptr : &it->second;
}

struct VfsFile {
    std::filesystem::path path;
    std::string filename;
    int mountOrder = -1;
    resource::MountedSourceInfo::Kind sourceKind = resource::MountedSourceInfo::Kind::Directory;
};

int mountOrderFor(
    const std::optional<resource::MountedSourceInfo>& source,
    const std::vector<resource::MountedSourceInfo>& mounts)
{
    if (!source) {
        return -1;
    }
    int order = -1;
    for (std::size_t i = 0; i < mounts.size(); ++i) {
        if (mounts[i].kind == source->kind && mounts[i].sourcePath == source->sourcePath) {
            order = static_cast<int>(i);
        }
    }
    return order;
}

bool candidateIsPreferred(const VfsFile& candidate, const VfsFile& current)
{
    if (candidate.mountOrder != current.mountOrder) {
        return candidate.mountOrder > current.mountOrder;
    }

    // Loose data directories are mounted as the VFS root. DAT files retain
    // their internal "data/" prefix.
    const std::string candidatePath = candidate.path.generic_string();
    const std::string currentPath = current.path.generic_string();
    const bool candidatePrefixed = candidatePath.rfind("data/", 0) == 0;
    const bool currentPrefixed = currentPath.rfind("data/", 0) == 0;
    const bool candidateMatches = candidate.sourceKind == resource::MountedSourceInfo::Kind::Directory
        ? !candidatePrefixed : candidatePrefixed;
    const bool currentMatches = current.sourceKind == resource::MountedSourceInfo::Kind::Directory
        ? !currentPrefixed : currentPrefixed;
    if (candidateMatches != currentMatches) {
        return candidateMatches;
    }
    return candidate.path.generic_string() < current.path.generic_string();
}

std::optional<VfsFile> chooseFile(
    const resource::DataFileSystem& files,
    const std::vector<std::filesystem::path>& candidates)
{
    const auto mounts = files.mounts();
    std::optional<VfsFile> best;
    for (const auto& path : candidates) {
        if (!files.exists(path)) {
            continue;
        }
        const auto source = files.sourceInfo(path);
        VfsFile candidate;
        candidate.path = path;
        candidate.filename = path.filename().string();
        candidate.mountOrder = mountOrderFor(source, mounts);
        if (source) {
            candidate.sourceKind = source->kind;
        }
        if (!best || candidateIsPreferred(candidate, *best)) {
            best = std::move(candidate);
        }
    }
    return best;
}

std::string modNameFromFilename(std::string_view filename)
{
    constexpr std::string_view prefix = "elevators_";
    constexpr std::string_view suffix = ".cfg";
    if (filename.size() <= prefix.size() + suffix.size()
        || filename.compare(0, prefix.size(), prefix) != 0
        || filename.compare(filename.size() - suffix.size(), suffix.size(), suffix) != 0) {
        return {};
    }
    return std::string(filename.substr(prefix.size(), filename.size() - prefix.size() - suffix.size()));
}

std::vector<VfsFile> findModElevatorFiles(const resource::DataFileSystem& files)
{
    const auto mounts = files.mounts();
    std::unordered_map<std::string, VfsFile> byFilename;
    for (const auto& listed : files.list("*")) {
        const std::string relative = relativeVfsPath(listed);
        const std::filesystem::path path(relative);
        const bool expectedParent = !path.has_parent_path()
            || path.parent_path() == std::filesystem::path("data");
        const std::string filename = path.filename().string();
        if (!expectedParent || filename.size() <= 14
            || filename.compare(0, 10, "elevators_") != 0
            || filename.compare(filename.size() - 4, 4, ".cfg") != 0) {
            continue;
        }

        const auto source = files.sourceInfo(path);
        VfsFile candidate;
        candidate.path = path;
        candidate.filename = filename;
        candidate.mountOrder = mountOrderFor(source, mounts);
        if (source) {
            candidate.sourceKind = source->kind;
        }

        const std::string key = lowerAscii(filename);
        const auto existing = byFilename.find(key);
        if (existing == byFilename.end() || candidateIsPreferred(candidate, existing->second)) {
            byFilename[key] = std::move(candidate);
        }
    }

    std::vector<VfsFile> result;
    result.reserve(byFilename.size());
    for (auto& [key, file] : byFilename) {
        (void)key;
        result.push_back(std::move(file));
    }

    // The editor can infer layer order from mounted source order. Within one
    // mount, filenames give a stable order because the original mod list is
    // not part of DataFileSystem's public interface.
    std::sort(result.begin(), result.end(), [](const VfsFile& left, const VfsFile& right) {
        if (left.mountOrder != right.mountOrder) {
            return left.mountOrder < right.mountOrder;
        }
        return left.filename < right.filename;
    });
    return result;
}

std::optional<geck::MapsTxt> loadMapsTxt(const resource::DataFileSystem& files)
{
    const auto mapsFile = chooseFile(files, { "data/maps.txt", "maps.txt" });
    if (!mapsFile) {
        return std::nullopt;
    }
    const auto bytes = files.readRawBytes(mapsFile->path);
    if (!bytes) {
        return std::nullopt;
    }
    return geck::parseMapsTxt(std::string(bytes->begin(), bytes->end()));
}

void addHardcodedDefaults(
    std::vector<FissionElevatorEntry>& entries,
    FissionGameVersion version,
    const std::optional<geck::MapsTxt>& maps)
{
    const int count = version == FissionGameVersion::Fallout1
        ? kFallout1ElevatorCount : kFallout2ElevatorCount;
    entries.reserve(static_cast<std::size_t>(count));

    for (int id = 0; id < count; ++id) {
        FissionElevatorEntry entry;
        entry.id = id;
        entry.legacyId = id;
        entry.vanilla = true;
        entry.hardcodedDefinition = true;

        if (version == FissionGameVersion::Fallout2) {
            // Slots 24-49 are zero-initialized in FISSION's compiled table.
            for (auto& level : entry.levels) {
                level.mapIndex = 0;
                level.elevation = 0;
                level.tile = 0;
            }
        }

        const LegacyElevatorDefault* defaults = nullptr;
        if (version == FissionGameVersion::Fallout1) {
            defaults = &kFallout1Defaults[static_cast<std::size_t>(id)];
        } else if (id < static_cast<int>(kFallout2Defaults.size())) {
            defaults = &kFallout2Defaults[static_cast<std::size_t>(id)];
        }

        if (defaults != nullptr) {
            entry.backgroundFrmId = defaults->backgroundFrmId;
            entry.panelFrmId = defaults->panelFrmId;
            entry.levelCount = defaults->levelCount;
            for (std::size_t levelIndex = 0; levelIndex < entry.levels.size(); ++levelIndex) {
                const LegacyLevelDefault& source = defaults->levels[levelIndex];
                FissionElevatorLevel& target = entry.levels[levelIndex];
                target.key = source.key;
                target.mapIndex = source.mapIndex;
                target.elevation = source.elevation;
                target.tile = source.tile;
            }
        } else if (version == FissionGameVersion::Fallout2) {
            entry.backgroundFrmId = 0;
            entry.panelFrmId = 0;
        }

        if (maps) {
            for (auto& level : entry.levels) {
                if (const auto info = maps->find(level.mapIndex); info) {
                    level.mapLookupName = info->lookupName;
                }
            }
        }
        entries.push_back(std::move(entry));
    }
}

bool applyOverride(
    const ParsedSection& section,
    const std::optional<geck::MapsTxt>& maps,
    FissionElevatorEntry& entry)
{
    if (const std::string* value = field(section, "name")) {
        if (value->empty()) {
            return false;
        }
        entry.name = *value;
    }
    if (const std::string* value = field(section, "backgroundfrm")) {
        entry.backgroundFrmId = configInt(*value);
    }
    if (const std::string* value = field(section, "panelfrm")) {
        entry.panelFrmId = configInt(*value);
    }
    if (const std::string* value = field(section, "levelcount")) {
        const int count = configInt(*value);
        if (count < 1 || count > static_cast<int>(FISSION_ELEVATOR_LEVEL_MAX)) {
            return false;
        }
        entry.levelCount = count;
    }

    for (std::size_t levelIndex = 0; levelIndex < FISSION_ELEVATOR_LEVEL_MAX; ++levelIndex) {
        const std::string suffix = std::to_string(levelIndex + 1);
        FissionElevatorLevel& level = entry.levels[levelIndex];

        if (const std::string* value = field(section, "level" + suffix + "key")) {
            if (value->empty()) {
                return false;
            }
            level.key = value->front();
        }
        if (const std::string* value = field(section, "level" + suffix + "map")) {
            if (!maps) {
                return false;
            }
            const auto info = maps->findByLookupName(*value);
            if (!info) {
                return false;
            }
            level.mapLookupName = *value;
            level.mapIndex = info->index;
        }
        if (const std::string* value = field(section, "level" + suffix + "elevation")) {
            level.elevation = configInt(*value);
        }
        if (const std::string* value = field(section, "level" + suffix + "tile")) {
            level.tile = configInt(*value);
        }
        if (const std::string* value = field(section, "gaugepositionforlevel" + suffix)) {
            level.gaugePosition = configInt(*value);
            level.hasGaugePosition = true;
        }
    }
    return true;
}

bool loadFullDefinition(
    const ParsedSection& section,
    const geck::MapsTxt& maps,
    FissionElevatorEntry& entry)
{
    const std::string* name = field(section, "name");
    const std::string* background = field(section, "backgroundfrm");
    const std::string* panel = field(section, "panelfrm");
    const std::string* countValue = field(section, "levelcount");
    if (name == nullptr || background == nullptr || panel == nullptr || countValue == nullptr) {
        return false;
    }

    const int levelCount = configInt(*countValue);
    if (levelCount < 1 || levelCount > static_cast<int>(FISSION_ELEVATOR_LEVEL_MAX)) {
        return false;
    }

    entry.name = *name;
    entry.backgroundFrmId = configInt(*background);
    entry.panelFrmId = configInt(*panel);
    entry.levelCount = levelCount;

    for (int levelIndex = 0; levelIndex < levelCount; ++levelIndex) {
        const std::string suffix = std::to_string(levelIndex + 1);
        const std::string* key = field(section, "level" + suffix + "key");
        const std::string* map = field(section, "level" + suffix + "map");
        const std::string* elevation = field(section, "level" + suffix + "elevation");
        const std::string* tile = field(section, "level" + suffix + "tile");
        if (key == nullptr || key->empty() || map == nullptr || elevation == nullptr || tile == nullptr) {
            return false;
        }

        const auto mapInfo = maps.findByLookupName(*map);
        if (!mapInfo) {
            return false;
        }

        FissionElevatorLevel& target = entry.levels[static_cast<std::size_t>(levelIndex)];
        target.key = key->front();
        target.mapLookupName = *map;
        target.mapIndex = mapInfo->index;
        target.elevation = configInt(*elevation);
        target.tile = configInt(*tile);
    }

    for (int levelIndex = 0; levelIndex < levelCount; ++levelIndex) {
        const std::string key = std::string("gaugepositionforlevel") + std::to_string(levelIndex + 1);
        if (const std::string* value = field(section, key)) {
            FissionElevatorLevel& target = entry.levels[static_cast<std::size_t>(levelIndex)];
            target.gaugePosition = configInt(*value);
            target.hasGaugePosition = true;
        }
    }
    return true;
}

void processAutomaticSection(
    const ParsedSection& section,
    const std::filesystem::path& sourcePath,
    std::vector<FissionAutomaticElevatorAppearance>& appearances,
    FissionElevatorRegistryReport& report)
{
    const std::string artworkName = section.name.substr(kAutomaticPrefix.size());
    if (artworkName.empty() || artworkName.size() >= 260) {
        return;
    }

    auto existing = std::find_if(appearances.begin(), appearances.end(), [&](const auto& item) {
        return lowerAscii(item.artworkName) == lowerAscii(artworkName);
    });
    if (existing == appearances.end()) {
        if (appearances.size() >= FISSION_AUTOMATIC_ELEVATOR_MAX) {
            return;
        }
        appearances.push_back({});
        existing = std::prev(appearances.end());
        existing->artworkName = artworkName;
    }

    for (int buttons = 2; buttons <= 4; ++buttons) {
        const std::size_t index = static_cast<std::size_t>(buttons - 2);
        if (const std::string* value = field(section, "backgroundfrm" + std::to_string(buttons) + "buttons")) {
            const int artId = configInt(*value);
            if (artId == -1 || artId >= 0) {
                existing->backgroundFrmIds[index] = artId;
            }
        }
        if (const std::string* value = field(section, "panelfrm" + std::to_string(buttons) + "buttons")) {
            const int artId = configInt(*value);
            if (artId == -1 || artId >= 0) {
                existing->panelFrmIds[index] = artId;
            }
        }
    }
    existing->sourcePath = sourcePath;
    ++report.automaticSectionsLoaded;
}

} // namespace

FissionElevatorRegistryReport FissionElevatorRegistry::rebuild(
    const resource::DataFileSystem& files,
    FissionGameVersion version)
{
    clear();
    _gameVersion = version;
    FissionElevatorRegistryReport report;

    const std::optional<geck::MapsTxt> maps = loadMapsTxt(files);
    addHardcodedDefaults(_entries, version, maps);
    report.hardcodedElevatorsSeeded = _entries.size();

    const std::vector<std::filesystem::path> vanillaPaths = version == FissionGameVersion::Fallout1
        ? std::vector<std::filesystem::path> { "data/fallout1/elevators.txt", "fallout1/elevators.txt" }
        : std::vector<std::filesystem::path> { "data/elevators.txt", "elevators.txt" };
    const auto vanillaFile = chooseFile(files, vanillaPaths);
    if (vanillaFile) {
        report.vanillaFileFound = true;
        report.vanillaFilePath = vanillaFile->path;
        const auto bytes = files.readRawBytes(vanillaFile->path);
        if (bytes) {
            const ParsedSections sections = parseSections(std::string(bytes->begin(), bytes->end()));
            report.vanillaSectionsScanned = sections.size();
            _automaticAppearances.clear();
            if (maps) {
                for (const auto& [key, section] : sections) {
                    (void)key;
                    if (section.name.compare(0, kAutomaticPrefix.size(), kAutomaticPrefix) == 0) {
                        processAutomaticSection(section, vanillaFile->path, _automaticAppearances, report);
                        continue;
                    }
                    if (!isNumericSection(section.name)) {
                        continue;
                    }

                    const std::string* legacyIdField = field(section, "legacyid");
                    if (legacyIdField == nullptr) {
                        ++report.malformedSections;
                        continue;
                    }
                    const int legacyId = configInt(*legacyIdField);
                    if (legacyId < 0) {
                        ++report.malformedSections;
                        continue;
                    }

                    FissionElevatorEntry loaded;
                    loaded.id = legacyId;
                    loaded.legacyId = legacyId;
                    loaded.vanilla = true;
                    loaded.sectionName = section.name;
                    loaded.sourcePath = vanillaFile->path;
                    if (!loadFullDefinition(section, *maps, loaded)) {
                        ++report.malformedSections;
                        continue;
                    }

                    const auto existing = std::find_if(_entries.begin(), _entries.end(), [&](const auto& item) {
                        return item.id == loaded.id;
                    });
                    if (existing != _entries.end()) {
                        for (std::size_t i = 0; i < loaded.levels.size(); ++i) {
                            if (existing->levels[i].hasGaugePosition && !loaded.levels[i].hasGaugePosition) {
                                loaded.levels[i].gaugePosition = existing->levels[i].gaugePosition;
                                loaded.levels[i].hasGaugePosition = true;
                            }
                        }
                        *existing = std::move(loaded);
                    } else {
                        _entries.push_back(std::move(loaded));
                    }
                    ++report.vanillaDefinitionsLoaded;
                }
            } else {
                for (const auto& [key, section] : sections) {
                    (void)key;
                    if (section.name.compare(0, kAutomaticPrefix.size(), kAutomaticPrefix) == 0) {
                        processAutomaticSection(section, vanillaFile->path, _automaticAppearances, report);
                    } else if (isNumericSection(section.name)) {
                        ++report.malformedSections;
                    }
                }
            }
        } else {
            report.error = "FISSION elevator definition file could not be read";
        }
    }

    const std::vector<VfsFile> modFiles = findModElevatorFiles(files);
    for (const VfsFile& modFile : modFiles) {
        ++report.modFilesScanned;
        const std::string modName = modNameFromFilename(modFile.filename);
        if (modName.empty()) {
            continue;
        }
        const auto bytes = files.readRawBytes(modFile.path);
        if (!bytes) {
            ++report.unreadableModFiles;
            continue;
        }

        const ParsedSections sections = parseSections(std::string(bytes->begin(), bytes->end()));
        report.modSectionsScanned += sections.size();
        for (const auto& [key, section] : sections) {
            (void)key;
            if (section.name.compare(0, kAutomaticPrefix.size(), kAutomaticPrefix) == 0) {
                processAutomaticSection(section, modFile.path, _automaticAppearances, report);
                continue;
            }
            if (!isNumericSection(section.name)) {
                continue;
            }

            const std::string* legacyIdField = field(section, "legacyid");
            if (legacyIdField != nullptr) {
                const int legacyId = configInt(*legacyIdField);
                auto target = std::find_if(_entries.begin(), _entries.end(), [&](const auto& item) {
                    return item.id == legacyId;
                });
                if (legacyId < 0 || target == _entries.end()) {
                    ++report.missingOverrideTargets;
                    continue;
                }

                FissionElevatorEntry updated = *target;
                if (!applyOverride(section, maps, updated)) {
                    ++report.malformedSections;
                    continue;
                }
                updated.modOverridden = true;
                updated.lastOverrideMod = modName;
                updated.lastOverrideSection = section.name;
                updated.sourcePath = modFile.path;
                *target = std::move(updated);
                ++report.modOverridesApplied;
                continue;
            }

            if (!maps) {
                ++report.malformedSections;
                continue;
            }
            FissionElevatorEntry loaded;
            loaded.id = makeElevatorId(modName, section.name);
            loaded.legacyId = -1;
            loaded.modAdded = true;
            loaded.modName = modName;
            loaded.sectionName = section.name;
            loaded.sourcePath = modFile.path;
            if (!loadFullDefinition(section, *maps, loaded)) {
                ++report.malformedSections;
                continue;
            }

            const auto existing = std::find_if(_entries.begin(), _entries.end(), [&](const auto& item) {
                return item.id == loaded.id;
            });
            if (existing != _entries.end()) {
                report.collisions.push_back({
                    loaded.id,
                    existing->modName,
                    existing->sectionName,
                    modName,
                    section.name,
                    existing->sourcePath,
                    modFile.path,
                });
                ++report.idReplacements;
                for (std::size_t i = 0; i < loaded.levels.size(); ++i) {
                    if (existing->levels[i].hasGaugePosition && !loaded.levels[i].hasGaugePosition) {
                        loaded.levels[i].gaugePosition = existing->levels[i].gaugePosition;
                        loaded.levels[i].hasGaugePosition = true;
                    }
                }
                *existing = std::move(loaded);
            } else {
                _entries.push_back(std::move(loaded));
            }
            ++report.modElevatorsAdded;
        }
    }

    rebuildIndexes();
    return report;
}

const FissionElevatorEntry* FissionElevatorRegistry::findById(int id) const noexcept
{
    const auto it = _byId.find(id);
    return it == _byId.end() ? nullptr : &_entries[it->second];
}

const FissionElevatorEntry* FissionElevatorRegistry::findByName(
    std::string_view modName,
    std::string_view sectionName) const
{
    const auto it = _byName.find(nameKey(modName, sectionName));
    return it == _byName.end() ? nullptr : &_entries[it->second];
}

const std::vector<FissionElevatorEntry>& FissionElevatorRegistry::entries() const noexcept
{
    return _entries;
}

const std::vector<FissionAutomaticElevatorAppearance>& FissionElevatorRegistry::automaticAppearances() const noexcept
{
    return _automaticAppearances;
}

FissionGameVersion FissionElevatorRegistry::gameVersion() const noexcept
{
    return _gameVersion;
}

void FissionElevatorRegistry::clear() noexcept
{
    _entries.clear();
    _automaticAppearances.clear();
    _byId.clear();
    _byName.clear();
}

void FissionElevatorRegistry::rebuildIndexes()
{
    _byId.clear();
    _byName.clear();
    for (std::size_t i = 0; i < _entries.size(); ++i) {
        _byId[_entries[i].id] = i;
        if (!_entries[i].sectionName.empty()) {
            _byName[nameKey(_entries[i].modName, _entries[i].sectionName)] = i;
        }
    }
}

} // namespace geck::fission
