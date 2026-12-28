#include "project/FissionMapProjectStore.h"

#include <array>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <system_error>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "project/ProjectDescriptor.h"

namespace geck::project {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::ordered_json;

constexpr const char* kFormatId = "muck-fission-map-project";
constexpr unsigned kSchemaVersion = 1;

void setError(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
}

bool readString(const Json& object, const char* key, std::string& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_string()) {
        return false;
    }
    value = it->get<std::string>();
    return true;
}

bool readBool(const Json& object, const char* key, bool& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_boolean()) {
        return false;
    }
    value = it->get<bool>();
    return true;
}

bool readInt(const Json& object, const char* key, int& value)
{
    const auto it = object.find(key);
    if (it == object.end() || !it->is_number_integer()) {
        return false;
    }
    if (it->is_number_unsigned()) {
        const auto raw = it->get<std::uint64_t>();
        if (raw > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
            return false;
        }
        value = static_cast<int>(raw);
        return true;
    }
    const auto raw = it->get<std::int64_t>();
    if (raw < std::numeric_limits<int>::min() || raw > std::numeric_limits<int>::max()) {
        return false;
    }
    value = static_cast<int>(raw);
    return true;
}

bool readOptionalInt(const Json& object, const char* key, std::optional<int>& value)
{
    const auto it = object.find(key);
    if (it == object.end()) {
        return false;
    }
    if (it->is_null()) {
        value.reset();
        return true;
    }
    if (!it->is_number_integer()) {
        return false;
    }
    if (it->is_number_unsigned()) {
        const auto raw = it->get<std::uint64_t>();
        if (raw > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
            return false;
        }
        value = static_cast<int>(raw);
        return true;
    }
    const auto raw = it->get<std::int64_t>();
    if (raw < std::numeric_limits<int>::min() || raw > std::numeric_limits<int>::max()) {
        return false;
    }
    value = static_cast<int>(raw);
    return true;
}

Json serializeMapProject(const FissionMapProject& mapProject)
{
    Json root = Json::object();
    root["format"] = kFormatId;
    root["schemaVersion"] = kSchemaVersion;
    root["maps"] = Json::array();
    root["areas"] = Json::array();

    for (const FissionMapDefinition& map : mapProject.maps) {
        Json item = Json::object();
        item["lookupName"] = map.lookupName;
        item["mapName"] = map.mapName;
        item["saved"] = map.saved;
        item["automap"] = map.automap;
        item["music"] = map.music;
        item["elevationNames"] = map.elevationNames;
        root["maps"].push_back(std::move(item));
    }

    for (const FissionWorldmapArea& area : mapProject.areas) {
        Json item = Json::object();
        item["name"] = area.name;
        item["displayName"] = area.displayName;
        item["worldX"] = area.worldX;
        item["worldY"] = area.worldY;
        item["startOn"] = area.startOn;
        item["locked"] = area.locked;
        item["size"] = area.size == FissionAreaSize::Small ? "small"
            : area.size == FissionAreaSize::Large ? "large" : "medium";
        item["townMapArtIndex"] = area.townMapArtIndex ? Json(*area.townMapArtIndex) : Json(nullptr);
        item["townMapLabelArtIndex"] = area.townMapLabelArtIndex ? Json(*area.townMapLabelArtIndex) : Json(nullptr);
        item["entrances"] = Json::array();
        for (const FissionMapEntrance& entrance : area.entrances) {
            Json entry = Json::object();
            entry["enabled"] = entrance.enabled;
            entry["townX"] = entrance.townX;
            entry["townY"] = entrance.townY;
            entry["lookupName"] = entrance.lookupName;
            entry["elevation"] = entrance.elevation;
            entry["tile"] = entrance.tile;
            entry["rotation"] = entrance.rotation;
            entry["label"] = entrance.label;
            item["entrances"].push_back(std::move(entry));
        }
        root["areas"].push_back(std::move(item));
    }
    return root;
}

bool deserializeMapProject(const Json& root, FissionMapProject& result, std::string* error)
{
    if (!root.is_object()) {
        setError(error, "FISSION map project metadata must be a JSON object");
        return false;
    }
    const auto format = root.find("format");
    const auto version = root.find("schemaVersion");
    const auto maps = root.find("maps");
    const auto areas = root.find("areas");
    bool supportedVersion = false;
    if (version != root.end() && version->is_number_integer()) {
        if (version->is_number_unsigned()) {
            supportedVersion = version->get<std::uint64_t>() == kSchemaVersion;
        } else {
            supportedVersion = version->get<std::int64_t>() == kSchemaVersion;
        }
    }
    if (format == root.end() || !format->is_string() || format->get<std::string>() != kFormatId
        || !supportedVersion
        || maps == root.end() || !maps->is_array()
        || areas == root.end() || !areas->is_array()) {
        setError(error, "Unsupported or invalid FISSION map project metadata format");
        return false;
    }

    FissionMapProject parsed;
    for (const Json& item : *maps) {
        FissionMapDefinition map;
        if (!item.is_object() || !readString(item, "lookupName", map.lookupName)
            || !readString(item, "mapName", map.mapName)
            || !readBool(item, "saved", map.saved)
            || !readBool(item, "automap", map.automap)
            || !readString(item, "music", map.music)) {
            setError(error, "Invalid map definition in FISSION map project metadata");
            return false;
        }
        const auto labels = item.find("elevationNames");
        if (labels == item.end() || !labels->is_array() || labels->size() != map.elevationNames.size()) {
            setError(error, "Each FISSION map definition must contain exactly three elevation names");
            return false;
        }
        for (std::size_t index = 0; index < map.elevationNames.size(); ++index) {
            if (!(*labels)[index].is_string()) {
                setError(error, "FISSION map elevation names must be strings");
                return false;
            }
            map.elevationNames[index] = (*labels)[index].get<std::string>();
        }
        parsed.maps.push_back(std::move(map));
    }

    for (const Json& item : *areas) {
        FissionWorldmapArea area;
        std::string size;
        if (!item.is_object() || !readString(item, "name", area.name)
            || !readString(item, "displayName", area.displayName)
            || !readInt(item, "worldX", area.worldX)
            || !readInt(item, "worldY", area.worldY)
            || !readBool(item, "startOn", area.startOn)
            || !readBool(item, "locked", area.locked)
            || !readString(item, "size", size)
            || !readOptionalInt(item, "townMapArtIndex", area.townMapArtIndex)
            || !readOptionalInt(item, "townMapLabelArtIndex", area.townMapLabelArtIndex)) {
            setError(error, "Invalid world-map area in FISSION map project metadata");
            return false;
        }
        if (size == "small") {
            area.size = FissionAreaSize::Small;
        } else if (size == "large") {
            area.size = FissionAreaSize::Large;
        } else if (size == "medium") {
            area.size = FissionAreaSize::Medium;
        } else {
            setError(error, "Unknown world-map area size in FISSION map project metadata");
            return false;
        }
        const auto entrances = item.find("entrances");
        if (entrances == item.end() || !entrances->is_array()) {
            setError(error, "World-map area entrances must be an array");
            return false;
        }
        for (const Json& entry : *entrances) {
            FissionMapEntrance entrance;
            if (!entry.is_object() || !readBool(entry, "enabled", entrance.enabled)
                || !readInt(entry, "townX", entrance.townX)
                || !readInt(entry, "townY", entrance.townY)
                || !readString(entry, "lookupName", entrance.lookupName)
                || !readInt(entry, "elevation", entrance.elevation)
                || !readInt(entry, "tile", entrance.tile)
                || !readInt(entry, "rotation", entrance.rotation)
                || !readString(entry, "label", entrance.label)) {
                setError(error, "Invalid entrance in FISSION map project metadata");
                return false;
            }
            area.entrances.push_back(std::move(entrance));
        }
        parsed.areas.push_back(std::move(area));
    }

    result = std::move(parsed);
    return true;
}

struct PendingWrite {
    fs::path destination;
    fs::path temporary;
    fs::path backup;
    std::string contents;
    bool backedUp = false;
    bool installed = false;
};

bool writeAll(const std::vector<PendingWrite>& writes, std::string* error)
{
    std::error_code ec;
    const auto removeTemporaryFiles = [&writes]() {
        for (const PendingWrite& write : writes) {
            std::error_code cleanupError;
            fs::remove(write.temporary, cleanupError);
        }
    };
    for (const PendingWrite& write : writes) {
        fs::create_directories(write.destination.parent_path(), ec);
        if (ec) {
            setError(error, "Could not create project output directory: " + ec.message());
            removeTemporaryFiles();
            return false;
        }
        std::ofstream output(write.temporary, std::ios::binary | std::ios::trunc);
        if (!output) {
            setError(error, "Could not create temporary project output: " + write.temporary.string());
            removeTemporaryFiles();
            return false;
        }
        output.write(write.contents.data(), static_cast<std::streamsize>(write.contents.size()));
        output.close();
        if (!output) {
            setError(error, "Could not write temporary project output: " + write.temporary.string());
            removeTemporaryFiles();
            return false;
        }
    }

    std::vector<PendingWrite> committed;
    committed.reserve(writes.size());
    auto rollback = [&committed, &writes]() {
        for (auto it = committed.rbegin(); it != committed.rend(); ++it) {
            std::error_code rollbackError;
            if (it->installed) {
                fs::remove(it->destination, rollbackError);
            }
            if (it->backedUp) {
                rollbackError.clear();
                fs::rename(it->backup, it->destination, rollbackError);
            }
        }
        for (const PendingWrite& write : writes) {
            std::error_code rollbackError;
            fs::remove(write.temporary, rollbackError);
        }
    };

    for (PendingWrite write : writes) {
        ec.clear();
        const bool destinationExists = fs::exists(write.destination, ec);
        if (ec) {
            setError(error, "Could not inspect project output '" + write.destination.string()
                + "': " + ec.message());
            rollback();
            return false;
        }
        if (destinationExists) {
            const bool destinationIsDirectory = fs::is_directory(write.destination, ec);
            if (ec) {
                setError(error, "Could not inspect project output '" + write.destination.string()
                    + "': " + ec.message());
                rollback();
                return false;
            }
            if (destinationIsDirectory) {
                setError(error, "A directory already occupies a FISSION output file path: " + write.destination.string());
                rollback();
                return false;
            }
            fs::rename(write.destination, write.backup, ec);
            if (ec) {
                setError(error, "Could not preserve existing project file '" + write.destination.string()
                    + "': " + ec.message());
                rollback();
                return false;
            }
            write.backedUp = true;
        }
        committed.push_back(write);
        ec.clear();
        fs::rename(write.temporary, write.destination, ec);
        if (ec) {
            setError(error, "Could not install project file '" + write.destination.string()
                + "': " + ec.message());
            rollback();
            return false;
        }
        committed.back().installed = true;
    }

    for (const PendingWrite& write : committed) {
        if (write.backedUp) {
            ec.clear();
            fs::remove(write.backup, ec);
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

} // namespace

std::optional<FissionMapProject> FissionMapProjectStore::load(const Project& project, std::string* error)
{
    if (!project.isFissionMod()) {
        setError(error, "FISSION map metadata is not available for total-conversion projects");
        return std::nullopt;
    }

    const fs::path path = project.workspace().editorDataPath() / "fission_map_project.json";
    std::error_code ec;
    if (!fs::exists(path, ec)) {
        if (ec) {
            setError(error, "Could not inspect FISSION map metadata: " + ec.message());
            return std::nullopt;
        }
        const std::array<std::optional<std::string>, 5> runtimePaths{{
            fissionModConfigRelativePath(project.descriptor().internalName),
            fissionMapsRelativePath(project.descriptor().internalName),
            fissionCityRelativePath(project.descriptor().internalName),
            fissionMapMessagesRelativePath(project.descriptor().internalName),
            fissionWorldmapMessagesRelativePath(project.descriptor().internalName),
        }};
        for (const auto& relative : runtimePaths) {
            if (!relative) {
                setError(error, "Could not determine a project-relative FISSION registration path");
                return std::nullopt;
            }
            const auto runtimePath = project.workspace().resolveContentPath(*relative);
            if (!runtimePath) {
                setError(error, "FISSION registration path is not safe inside the project workspace: " + *relative);
                return std::nullopt;
            }
            ec.clear();
            if (fs::exists(*runtimePath, ec)) {
                setError(error,
                    "Existing FISSION registration files were found, but this project has no MUCK map metadata. "
                    "Import or reconcile the existing registrations before creating a new map: " + runtimePath->string());
                return std::nullopt;
            }
            if (ec) {
                setError(error, "Could not inspect existing FISSION registrations: " + ec.message());
                return std::nullopt;
            }
        }
        if (error != nullptr) {
            error->clear();
        }
        return FissionMapProject{};
    }

    std::ifstream input(path, std::ios::binary);
    if (!input) {
        setError(error, "Could not open FISSION map metadata: " + path.string());
        return std::nullopt;
    }
    const std::string text{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    const Json json = Json::parse(text, nullptr, false);
    if (json.is_discarded()) {
        setError(error, "FISSION map metadata is not valid JSON: " + path.string());
        return std::nullopt;
    }

    FissionMapProject result;
    if (!deserializeMapProject(json, result, error)) {
        return std::nullopt;
    }
    const auto issues = validateFissionMapProject(project.descriptor(), result);
    if (!issues.empty()) {
        setError(error, issues.front().field + ": " + issues.front().message);
        return std::nullopt;
    }
    if (error != nullptr) {
        error->clear();
    }
    return result;
}

bool FissionMapProjectStore::save(
    const Project& project,
    const FissionMapProject& mapProject,
    std::string* error)
{
    if (!project.isFissionMod()) {
        setError(error, "FISSION map metadata can only be saved for FISSION mod projects");
        return false;
    }

    const auto runtimeFiles = serializeFissionMapProject(project.descriptor(), mapProject, error);
    if (!runtimeFiles) {
        return false;
    }

    std::string sidecar;
    try {
        sidecar = serializeMapProject(mapProject).dump(2) + "\n";
    } catch (const std::exception& exception) {
        setError(error, std::string("Could not serialize FISSION map metadata: ") + exception.what());
        return false;
    }

    std::vector<std::pair<std::string, std::string>> outputs;
    const fs::path sidecarPath = project.workspace().editorDataPath() / "fission_map_project.json";
    if (!project.workspace().isSafeContentPath(sidecarPath)) {
        setError(error, "MUCK project metadata path resolves outside the project workspace: " + sidecarPath.string());
        return false;
    }
    outputs.emplace_back(sidecarPath.string(), std::move(sidecar));

    const auto addOutput = [&](const std::optional<std::string>& relative, const std::string& contents) -> bool {
        if (!relative) {
            setError(error, "Could not determine a project-relative FISSION output path");
            return false;
        }
        const auto resolved = project.workspace().resolveContentPath(*relative);
        if (!resolved || !project.workspace().isSafeContentPath(*resolved)) {
            setError(error, "FISSION output path is not safe inside the project workspace: " + *relative);
            return false;
        }
        outputs.emplace_back(resolved->string(), contents);
        return true;
    };

    if (!addOutput(fissionModConfigRelativePath(project.descriptor().internalName), runtimeFiles->modConfig)
        || !addOutput(fissionMapsRelativePath(project.descriptor().internalName), runtimeFiles->maps)
        || !addOutput(fissionCityRelativePath(project.descriptor().internalName), runtimeFiles->city)
        || !addOutput(fissionMapMessagesRelativePath(project.descriptor().internalName), runtimeFiles->mapMessages)
        || !addOutput(fissionWorldmapMessagesRelativePath(project.descriptor().internalName), runtimeFiles->worldmapMessages)) {
        return false;
    }

    const std::string transactionId = generateProjectId();
    std::vector<PendingWrite> writes;
    writes.reserve(outputs.size());
    for (auto& [pathText, contents] : outputs) {
        PendingWrite write;
        write.destination = fs::path(pathText);
        write.temporary = write.destination;
        write.temporary += ".tmp." + transactionId;
        write.backup = write.destination;
        write.backup += ".bak." + transactionId;
        write.contents = std::move(contents);
        writes.push_back(std::move(write));
    }
    return writeAll(writes, error);
}

} // namespace geck::project
