#include "project/FissionMapProject.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <unordered_set>
#include <utility>

namespace geck::project {
namespace {

bool isAsciiNameCharacter(char value) noexcept
{
    const unsigned char c = static_cast<unsigned char>(value);
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
        || (c >= '0' && c <= '9') || c == '_';
}

std::string lowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

bool validConfigValue(std::string_view value)
{
    return value.find_first_of("\r\n;") == std::string_view::npos;
}

bool validMessageText(std::string_view value)
{
    return value.find_first_of("\r\n}") == std::string_view::npos;
}

void addIssue(
    std::vector<FissionMapProjectIssue>& issues,
    std::string field,
    std::string message)
{
    issues.push_back({ FissionMapProjectIssue::Severity::Error, std::move(field), std::move(message) });
}

const char* areaSizeName(FissionAreaSize size)
{
    switch (size) {
    case FissionAreaSize::Small: return "small";
    case FissionAreaSize::Medium: return "medium";
    case FissionAreaSize::Large: return "large";
    }
    return "medium";
}

std::string yesNo(bool value)
{
    return value ? "yes" : "no";
}

std::string onOff(bool value)
{
    return value ? "On" : "Off";
}

void appendMessage(std::ostringstream& out, int offset, const std::string& text)
{
    out << '{' << offset << "}{}{" << text << "}\n";
}

} // namespace

std::vector<FissionMapProjectIssue> validateFissionMapProject(
    const ProjectDescriptor& descriptor,
    const FissionMapProject& mapProject)
{
    std::vector<FissionMapProjectIssue> issues;
    if (const auto descriptorIssues = validateProjectDescriptor(descriptor); !descriptorIssues.empty()) {
        for (const auto& issue : descriptorIssues) {
            addIssue(issues, issue.field, issue.message);
        }
        return issues;
    }
    const TargetProfile* profile = findTargetProfile(descriptor.target);
    if (profile == nullptr || !profile->supportsFissionRegistries) {
        addIssue(issues, "target", "Map registration files are only supported by FISSION project targets");
        return issues;
    }
    if (!isValidFissionModName(descriptor.internalName)) {
        addIssue(issues, "internalName", "FISSION mod names must contain 1-63 ASCII letters, digits or underscores");
    }

    if (mapProject.maps.size() > 500) {
        addIssue(issues, "maps", "A FISSION mod can define at most 500 maps because map message offsets 0-1499 are reserved for three elevations per map");
    }
    if (mapProject.areas.size() > 1000) {
        addIssue(issues, "areas", "A FISSION mod can define at most 1000 world-map areas");
    }

    std::unordered_set<std::string> mapLookups;
    std::unordered_set<std::string> mapNames;
    for (std::size_t index = 0; index < mapProject.maps.size(); ++index) {
        const FissionMapDefinition& map = mapProject.maps[index];
        const std::string field = "maps[" + std::to_string(index) + "]";
        if (map.lookupName.empty() || map.lookupName.size() > 39 || !validConfigValue(map.lookupName)) {
            addIssue(issues, field + ".lookupName", "Lookup name must contain 1-39 characters and cannot contain line breaks or semicolons");
        }
        if (!map.lookupName.empty() && !mapLookups.emplace(lowerAscii(map.lookupName)).second) {
            addIssue(issues, field + ".lookupName", "Lookup names must be unique within the project");
        }
        if (map.mapName.empty() || map.mapName.size() > 8
            || !std::all_of(map.mapName.begin(), map.mapName.end(), isAsciiNameCharacter)) {
            addIssue(issues, field + ".mapName", "Map filename must be 1-8 ASCII letters, digits or underscores, without an extension");
        }
        if (!map.mapName.empty() && !mapNames.emplace(lowerAscii(map.mapName)).second) {
            addIssue(issues, field + ".mapName", "Map filenames must be unique within the project");
        }
        if (!validConfigValue(map.music)) {
            addIssue(issues, field + ".music", "Music name cannot contain line breaks or semicolons");
        }
        for (std::size_t elevation = 0; elevation < map.elevationNames.size(); ++elevation) {
            const std::string& label = map.elevationNames[elevation];
            if (label.empty() || !validMessageText(label)) {
                addIssue(issues, field + ".elevationNames[" + std::to_string(elevation) + "]",
                    "Each map elevation needs a non-empty message label without line breaks or closing braces");
            }
        }
    }

    std::unordered_set<std::string> areaNames;
    for (std::size_t index = 0; index < mapProject.areas.size(); ++index) {
        const FissionWorldmapArea& area = mapProject.areas[index];
        const std::string field = "areas[" + std::to_string(index) + "]";
        if (area.name.empty() || area.name.size() > 39 || !validConfigValue(area.name)) {
            addIssue(issues, field + ".name", "Area name must contain 1-39 characters and cannot contain line breaks or semicolons");
        }
        if (!area.name.empty() && !areaNames.emplace(lowerAscii(area.name)).second) {
            addIssue(issues, field + ".name", "Area names must be unique within the project");
        }
        if (area.displayName.empty() || !validMessageText(area.displayName)) {
            addIssue(issues, field + ".displayName", "World-map display name is required and cannot contain line breaks or closing braces");
        }
        if (area.entrances.empty()) {
            addIssue(issues, field + ".entrances", "A world-map area must have at least one entrance");
        }
        if (area.entrances.size() > 10) {
            addIssue(issues, field + ".entrances", "FISSION supports at most 10 entrances per world-map area");
        }
        for (std::size_t entranceIndex = 0; entranceIndex < area.entrances.size(); ++entranceIndex) {
            const FissionMapEntrance& entrance = area.entrances[entranceIndex];
            const std::string entranceField = field + ".entrances[" + std::to_string(entranceIndex) + "]";
            if (entrance.lookupName.empty() || entrance.lookupName.size() > 39 || !validConfigValue(entrance.lookupName)) {
                addIssue(issues, entranceField + ".lookupName", "Entrance map lookup name must contain 1-39 characters and cannot contain line breaks or semicolons");
            } else if (mapLookups.find(lowerAscii(entrance.lookupName)) == mapLookups.end()) {
                addIssue(issues, entranceField + ".lookupName", "Entrance must refer to a map defined in this project");
            }
            if (entrance.elevation < -1 || entrance.elevation > 2) {
                addIssue(issues, entranceField + ".elevation", "Entrance elevation must be -1, 0, 1 or 2");
            }
            if (entrance.tile < -1) {
                addIssue(issues, entranceField + ".tile", "Entrance tile must be -1 or a non-negative tile index");
            }
            if (entrance.rotation < 0 || entrance.rotation > 6 || entrance.rotation % 2 != 0) {
                addIssue(issues, entranceField + ".rotation", "Entrance rotation must be 0, 2, 4 or 6");
            }
            if (entrance.label.empty() || !validMessageText(entrance.label)) {
                addIssue(issues, entranceField + ".label", "Entrance label is required and cannot contain line breaks or closing braces");
            }
        }
    }
    return issues;
}

std::optional<std::string> serializeFissionModConfig(
    const ProjectDescriptor& descriptor,
    std::string* error)
{
    const auto issues = validateProjectDescriptor(descriptor);
    if (!issues.empty()) {
        if (error != nullptr) {
            *error = issues.front().field + ": " + issues.front().message;
        }
        return std::nullopt;
    }
    const TargetProfile* profile = findTargetProfile(descriptor.target);
    if (profile == nullptr || !profile->supportsFissionRegistries) {
        if (error != nullptr) {
            *error = "Mod metadata can only be generated for FISSION project targets";
        }
        return std::nullopt;
    }
    if (!isValidFissionModName(descriptor.internalName)) {
        if (error != nullptr) {
            *error = "FISSION mod names must contain 1-63 ASCII letters, digits or underscores";
        }
        return std::nullopt;
    }
    if (!validConfigValue(descriptor.displayName) || !validConfigValue(descriptor.internalName)
        || !validConfigValue(descriptor.description) || !validConfigValue(descriptor.author)) {
        if (error != nullptr) {
            *error = "FISSION mod metadata values cannot contain line breaks or semicolons";
        }
        return std::nullopt;
    }

    std::ostringstream out;
    out << "[mod_info]\n"
        << "display_name = " << descriptor.displayName << '\n'
        << "name = " << descriptor.internalName << '\n'
        << "description = " << descriptor.description << '\n'
        << "author = " << descriptor.author << '\n';
    if (!descriptor.dependencies.empty()) {
        out << "dependencies = ";
        for (std::size_t index = 0; index < descriptor.dependencies.size(); ++index) {
            if (index != 0) {
                out << ", ";
            }
            out << descriptor.dependencies[index];
        }
        out << '\n';
    }
    if (error != nullptr) {
        error->clear();
    }
    return out.str();
}

std::optional<FissionMapProjectFiles> serializeFissionMapProject(
    const ProjectDescriptor& descriptor,
    const FissionMapProject& mapProject,
    std::string* error)
{
    const auto issues = validateFissionMapProject(descriptor, mapProject);
    if (!issues.empty()) {
        if (error != nullptr) {
            *error = issues.front().field + ": " + issues.front().message;
        }
        return std::nullopt;
    }
    const auto modConfig = serializeFissionModConfig(descriptor, error);
    if (!modConfig) {
        return std::nullopt;
    }

    FissionMapProjectFiles files;
    files.modConfig = *modConfig;

    std::ostringstream maps;
    for (std::size_t index = 0; index < mapProject.maps.size(); ++index) {
        const FissionMapDefinition& map = mapProject.maps[index];
        maps << "[Map " << index << "]\n"
             << "lookup_name = " << map.lookupName << '\n'
             << "map_name = " << lowerAscii(map.mapName) << '\n'
             << "saved = " << yesNo(map.saved) << '\n'
             << "automap = " << yesNo(map.automap) << '\n';
        if (!map.music.empty()) {
            maps << "music = " << map.music << '\n';
        }
        maps << '\n';
    }
    files.maps = maps.str();

    std::ostringstream city;
    std::ostringstream mapMessages;
    std::ostringstream worldmapMessages;
    for (std::size_t index = 0; index < mapProject.maps.size(); ++index) {
        const auto& labels = mapProject.maps[index].elevationNames;
        for (std::size_t elevation = 0; elevation < labels.size(); ++elevation) {
            appendMessage(mapMessages, static_cast<int>(index * 3 + elevation), labels[elevation]);
        }
    }

    std::size_t entranceMessageOffset = 0;
    for (std::size_t index = 0; index < mapProject.areas.size(); ++index) {
        const FissionWorldmapArea& area = mapProject.areas[index];
        city << "[Area " << index << "]\n"
             << "area_name = " << area.name << '\n'
             << "world_pos = " << area.worldX << ',' << area.worldY << '\n'
             << "start_state = " << onOff(area.startOn) << '\n'
             << "lock_state = " << onOff(area.locked) << '\n'
             << "size = " << areaSizeName(area.size) << '\n';
        if (area.townMapArtIndex) {
            city << "townmap_art_idx = " << *area.townMapArtIndex << '\n';
        }
        if (area.townMapLabelArtIndex) {
            city << "townmap_label_art_idx = " << *area.townMapLabelArtIndex << '\n';
        }
        for (std::size_t entranceIndex = 0; entranceIndex < area.entrances.size(); ++entranceIndex) {
            const FissionMapEntrance& entrance = area.entrances[entranceIndex];
            city << "entrance_" << entranceIndex << " = "
                 << onOff(entrance.enabled) << ','
                 << entrance.townX << ','
                 << entrance.townY << ','
                 << entrance.lookupName << ','
                 << entrance.elevation << ','
                 << entrance.tile << ','
                 << entrance.rotation << '\n';
            appendMessage(worldmapMessages, static_cast<int>(entranceMessageOffset++), entrance.label);
        }
        city << '\n';
        appendMessage(mapMessages, 1500 + static_cast<int>(index), area.displayName);
    }

    files.city = city.str();
    files.mapMessages = mapMessages.str();
    files.worldmapMessages = worldmapMessages.str();
    if (error != nullptr) {
        error->clear();
    }
    return files;
}

std::optional<std::string> fissionMapRelativePath(std::string_view mapName)
{
    if (mapName.empty() || mapName.size() > 8
        || !std::all_of(mapName.begin(), mapName.end(), isAsciiNameCharacter)) {
        return std::nullopt;
    }
    return "MAPS/" + lowerAscii(std::string(mapName)) + ".map";
}

std::optional<std::string> fissionModConfigRelativePath(std::string_view modName)
{
    if (!isValidFissionModName(modName)) {
        return std::nullopt;
    }
    return "data/mod_" + std::string(modName) + ".cfg";
}

std::optional<std::string> fissionMapsRelativePath(std::string_view modName)
{
    if (!isValidFissionModName(modName)) {
        return std::nullopt;
    }
    return "data/maps_" + std::string(modName) + ".txt";
}

std::optional<std::string> fissionCityRelativePath(std::string_view modName)
{
    if (!isValidFissionModName(modName)) {
        return std::nullopt;
    }
    return "data/city_" + std::string(modName) + ".txt";
}

std::optional<std::string> fissionMapMessagesRelativePath(std::string_view modName)
{
    if (!isValidFissionModName(modName)) {
        return std::nullopt;
    }
    return "text/english/game/map_" + std::string(modName) + ".msg";
}

std::optional<std::string> fissionWorldmapMessagesRelativePath(std::string_view modName)
{
    if (!isValidFissionModName(modName)) {
        return std::nullopt;
    }
    return "text/english/game/worldmap_" + std::string(modName) + ".msg";
}

std::optional<std::string> fissionGamRelativePath(std::string_view mapName)
{
    if (mapName.empty() || mapName.size() > 8
        || !std::all_of(mapName.begin(), mapName.end(), isAsciiNameCharacter)) {
        return std::nullopt;
    }
    return "MAPS/" + lowerAscii(std::string(mapName)) + ".gam";
}

} // namespace geck::project
