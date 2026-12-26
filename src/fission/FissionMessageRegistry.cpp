#include "FissionMessageRegistry.h"

#include "resource/DataFileSystem.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>

namespace geck::fission {
namespace {

struct ProtoMessageFileType {
    const char* filenamePrefix;
    const char* blockKey;
    FissionMessageList list;
};

constexpr ProtoMessageFileType kProtoMessageTypes[] = {
    {"pro_item_", "item", FissionMessageList::PROTO_ITEM},
    {"pro_crit_", "crit", FissionMessageList::PROTO_CRITTER},
    {"pro_scen_", "scen", FissionMessageList::PROTO_SCENERY},
    {"pro_wall_", "wall", FissionMessageList::PROTO_WALL},
    {"pro_tile_", "tile", FissionMessageList::PROTO_TILE},
    {"pro_misc_", "misc", FissionMessageList::PROTO_MISC},
};

struct ParsedMessage {
    int offset = 0;
    std::string audio;
    std::string text;
};

std::string normalizePath(std::string value)
{
    std::replace(value.begin(), value.end(), '\\', '/');
    while (!value.empty() && value.front() == '/') {
        value.erase(value.begin());
    }
    return std::filesystem::path(value).lexically_normal().generic_string();
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (unsigned char c : value) {
        if (c >= 'A' && c <= 'Z') {
            c += 'a' - 'A';
        }
        result.push_back(static_cast<char>(c));
    }
    return result;
}

bool startsWith(std::string_view value, std::string_view prefix)
{
    return value.size() >= prefix.size() && value.substr(0, prefix.size()) == prefix;
}

bool endsWith(std::string_view value, std::string_view suffix)
{
    return value.size() >= suffix.size() && value.substr(value.size() - suffix.size()) == suffix;
}

std::string trim(std::string_view value)
{
    const std::size_t first = value.find_first_not_of(" \t\r\n\f\v");
    if (first == std::string_view::npos) {
        return {};
    }
    const std::size_t last = value.find_last_not_of(" \t\r\n\f\v");
    return std::string(value.substr(first, last - first + 1));
}

bool parseInteger(std::string_view value, int& result)
{
    value = std::string_view(value.data(), value.size());
    if (value.empty()) {
        return false;
    }

    bool positiveSign = value.front() == '+';
    if (positiveSign) {
        value.remove_prefix(1);
        if (value.empty()) {
            return false;
        }
    }

    int parsed = 0;
    const auto converted = std::from_chars(value.data(), value.data() + value.size(), parsed, 10);
    if (converted.ec != std::errc{} || converted.ptr != value.data() + value.size()) {
        return false;
    }
    result = parsed;
    return true;
}

enum class FieldReadResult {
    OK,
    END_OF_FILE,
    MALFORMED,
};

FieldReadResult readMessageField(
    std::string_view contents,
    std::size_t& position,
    std::string& field)
{
    field.clear();

    // FISSION skips any characters until the next opening brace. A closing
    // brace before it is an error, not an end-of-file condition.
    while (position < contents.size() && contents[position] != '{') {
        if (contents[position] == '}') {
            return FieldReadResult::MALFORMED;
        }
        ++position;
    }
    if (position == contents.size()) {
        return FieldReadResult::END_OF_FILE;
    }
    ++position; // Consume '{'.

    while (position < contents.size()) {
        const char c = contents[position++];
        if (c == '}') {
            return FieldReadResult::OK;
        }
        if (c != '\n') {
            field.push_back(c);
            if (field.size() >= 1024) {
                return FieldReadResult::MALFORMED;
            }
        }
    }

    return FieldReadResult::MALFORMED;
}

bool parseMessageNumber(std::string_view value, int& result)
{
    if (value.empty()) {
        return false;
    }

    std::string_view parsedValue = value;
    std::string_view digits = value;
    if (digits.front() == '+' || digits.front() == '-') {
        digits.remove_prefix(1);
        if (digits.empty()) {
            return false;
        }
        if (value.front() == '+') {
            parsedValue.remove_prefix(1); // std::from_chars does not accept a leading '+'.
        }
    }
    for (const unsigned char c : digits) {
        if (c < '0' || c > '9') {
            return false;
        }
    }

    const auto converted = std::from_chars(
        parsedValue.data(), parsedValue.data() + parsedValue.size(), result, 10);
    return converted.ec == std::errc{} && converted.ptr == parsedValue.data() + parsedValue.size();
}

std::vector<ParsedMessage> parseMessageFile(
    std::string_view contents,
    std::size_t& malformedLines)
{
    std::vector<ParsedMessage> result;
    std::size_t position = 0;

    while (position < contents.size()) {
        ParsedMessage parsed;
        std::string number;
        std::string audio;
        std::string text;

        const FieldReadResult numberResult = readMessageField(contents, position, number);
        if (numberResult == FieldReadResult::END_OF_FILE) {
            break;
        }
        if (numberResult != FieldReadResult::OK
            || readMessageField(contents, position, audio) != FieldReadResult::OK
            || readMessageField(contents, position, text) != FieldReadResult::OK
            || !parseMessageNumber(number, parsed.offset)) {
            ++malformedLines;
            break; // FISSION stops loading this message file on a malformed entry.
        }

        parsed.audio = std::move(audio);
        parsed.text = std::move(text);
        result.push_back(std::move(parsed));
    }

    return result;
}

std::vector<std::filesystem::path> sortedMessageFiles(
    const resource::DataFileSystem& files,
    std::string_view directory,
    std::string_view prefix)
{
    std::vector<std::filesystem::path> result;
    std::unordered_map<std::string, bool> seen;
    for (const auto& listed : files.list("*")) {
        const std::filesystem::path path(normalizePath(listed.generic_string()));
        if (path.parent_path().generic_string() != directory) {
            continue;
        }
        const std::string filename = path.filename().string();
        if (!startsWith(filename, prefix) || !endsWith(filename, ".msg")) {
            continue;
        }
        const std::string key = lowerAscii(path.generic_string());
        if (seen.emplace(key, true).second) {
            result.push_back(path);
        }
    }

    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        const std::string leftName = lowerAscii(left.filename().string());
        const std::string rightName = lowerAscii(right.filename().string());
        if (leftName != rightName) {
            return leftName < rightName;
        }
        return left.generic_string() < right.generic_string();
    });
    return result;
}

std::string modNameFromFilename(
    const std::filesystem::path& path,
    std::string_view prefix)
{
    const std::string filename = path.filename().string();
    if (!startsWith(filename, prefix) || !endsWith(filename, ".msg")) {
        return {};
    }
    const std::size_t start = prefix.size();
    const std::size_t length = filename.size() - start - 4;
    if (length == 0 || length >= 64) {
        return {};
    }
    return filename.substr(start, length);
}

std::string modNameFromTextFilename(
    const std::filesystem::path& path,
    std::string_view prefix)
{
    const std::string filename = path.filename().string();
    if (!startsWith(filename, prefix) || !endsWith(filename, ".txt")) {
        return {};
    }
    const std::size_t start = prefix.size();
    const std::size_t length = filename.size() - start - 4;
    if (length == 0 || length >= 64) {
        return {};
    }
    return filename.substr(start, length);
}

std::vector<std::filesystem::path> sortedTextFiles(
    const resource::DataFileSystem& files,
    std::string_view prefix)
{
    std::vector<std::filesystem::path> result;
    std::unordered_map<std::string, bool> seen;
    for (const auto& listed : files.list("*")) {
        const std::filesystem::path path(normalizePath(listed.generic_string()));
        if (path.parent_path().generic_string() != "data") {
            continue;
        }
        const std::string filename = path.filename().string();
        if (!startsWith(filename, prefix) || !endsWith(filename, ".txt")) {
            continue;
        }
        const std::string key = lowerAscii(path.generic_string());
        if (seen.emplace(key, true).second) {
            result.push_back(path);
        }
    }
    std::sort(result.begin(), result.end(), [](const auto& left, const auto& right) {
        const std::string leftName = lowerAscii(left.filename().string());
        const std::string rightName = lowerAscii(right.filename().string());
        if (leftName != rightName) {
            return leftName < rightName;
        }
        return left.generic_string() < right.generic_string();
    });
    return result;
}

std::string languageDirectory(std::string_view language)
{
    std::string result = "text/";
    result.append(language.empty() ? "english" : language);
    result.append("/game");
    return result;
}

} // namespace

std::optional<FissionMessageList> fissionProtoMessageList(Pro::OBJECT_TYPE type) noexcept
{
    switch (type) {
    case Pro::OBJECT_TYPE::ITEM: return FissionMessageList::PROTO_ITEM;
    case Pro::OBJECT_TYPE::CRITTER: return FissionMessageList::PROTO_CRITTER;
    case Pro::OBJECT_TYPE::SCENERY: return FissionMessageList::PROTO_SCENERY;
    case Pro::OBJECT_TYPE::WALL: return FissionMessageList::PROTO_WALL;
    case Pro::OBJECT_TYPE::TILE: return FissionMessageList::PROTO_TILE;
    case Pro::OBJECT_TYPE::MISC: return FissionMessageList::PROTO_MISC;
    }
    return std::nullopt;
}

std::string_view fissionMessageListName(FissionMessageList list) noexcept
{
    switch (list) {
    case FissionMessageList::MAP: return "map";
    case FissionMessageList::PROTO_ITEM: return "proto_item";
    case FissionMessageList::PROTO_CRITTER: return "proto_critter";
    case FissionMessageList::PROTO_SCENERY: return "proto_scenery";
    case FissionMessageList::PROTO_WALL: return "proto_wall";
    case FissionMessageList::PROTO_TILE: return "proto_tile";
    case FissionMessageList::PROTO_MISC: return "proto_misc";
    case FissionMessageList::PIPBOY: return "pipboy";
    case FissionMessageList::QUESTS: return "quests";
    case FissionMessageList::COMBAT_AI: return "combat_ai";
    case FissionMessageList::WORLD_MAP: return "worldmap";
    case FissionMessageList::COUNT: break;
    }
    return "unknown";
}

FissionMessageRegistryReport FissionMessageRegistry::rebuild(
    const resource::DataFileSystem& files,
    std::string_view language)
{
    FissionMessageRegistryReport report;
    std::vector<MessageMap> rebuilt(static_cast<std::size_t>(FissionMessageList::COUNT));
    std::vector<std::pair<FissionMessageList, std::filesystem::path>> rebuiltLoadedFiles;
    const std::string messageDirectory = languageDirectory(language);

    const auto loadFile = [&](
        const std::filesystem::path& path,
        FissionMessageList list,
        MessageBlockType blockType,
        const std::string& modName,
        const std::string& blockKey,
        bool combinedMapFile = false) {
        ++report.messageFilesScanned;
        const auto bytes = files.readRawBytes(path);
        if (!bytes) {
            ++report.missingMessageFiles;
            return;
        }

        const uint32_t baseId = makeMessageBlockBaseId(blockType, modName, blockKey);
        const uint32_t areaBaseId = combinedMapFile
            ? makeMessageBlockBaseId(MessageBlockType::AREA, modName, "areas") : 0;
        if (baseId == 0 || (combinedMapFile && areaBaseId == 0)) {
            return;
        }

        const std::size_t malformedBefore = report.malformedMessageLines;
        const std::string contents(bytes->begin(), bytes->end());
        const auto parsed = parseMessageFile(contents, report.malformedMessageLines);
        for (const ParsedMessage& message : parsed) {
            int64_t finalId = static_cast<int64_t>(baseId) + message.offset;
            MessageBlockType effectiveType = blockType;
            uint32_t effectiveBase = baseId;
            if (combinedMapFile && message.offset >= 1500) {
                finalId = static_cast<int64_t>(areaBaseId) + (message.offset - 1500);
                effectiveType = MessageBlockType::AREA;
                effectiveBase = areaBaseId;
            }
            if (combinedMapFile && message.offset < 1500) {
                effectiveType = MessageBlockType::MAP;
            }
            if (finalId < std::numeric_limits<int>::min() || finalId > std::numeric_limits<int>::max()) {
                continue;
            }

            FissionMessageEntry entry;
            entry.id = static_cast<int>(finalId);
            entry.offset = message.offset;
            entry.blockType = effectiveType;
            entry.blockBaseId = effectiveBase;
            entry.modName = modName;
            entry.blockKey = blockKey;
            entry.audio = message.audio;
            entry.text = message.text;
            entry.messagePath = path;
            if (const auto source = files.sourceInfo(path)) {
                entry.sourceMount = source->sourcePath;
                entry.sourceLabel = source->displayLabel;
            }

            MessageMap& destination = rebuilt[static_cast<std::size_t>(list)];
            const auto previous = destination.find(entry.id);
            if (previous != destination.end()) {
                report.collisions.push_back({
                    list,
                    entry.id,
                    previous->second.messagePath,
                    previous->second.modName,
                    entry.messagePath,
                    entry.modName,
                });
                previous->second = std::move(entry); // FISSION's message list keeps the latest entry.
            } else {
                destination.emplace(entry.id, std::move(entry));
            }
            ++report.messagesLoaded;
        }
        if (report.malformedMessageLines == malformedBefore) {
            rebuiltLoadedFiles.emplace_back(list, path);
        }
        ++report.messageFilesLoaded;
    };

    // FISSION loads prototype message files in type order, with each type's
    // filenames sorted case-insensitively.
    for (const ProtoMessageFileType& type : kProtoMessageTypes) {
        for (const auto& path : sortedMessageFiles(files, messageDirectory, type.filenamePrefix)) {
            const std::string modName = modNameFromFilename(path, type.filenamePrefix);
            if (!modName.empty()) {
                loadFile(path, type.list, MessageBlockType::PROTO, modName, type.blockKey);
            }
        }
    }

    // Map and area names share gMapMessageList. Offsets >= 1500 are mapped
    // into the separate AREA block (offset - 1500), as in messageListLoadCombined.
    auto mapMessageFiles = sortedMessageFiles(files, messageDirectory, "map_");
    if (mapMessageFiles.empty() && language != "english") {
        // FISSION explicitly falls back to the English map_<mod>.msg file set
        // when the selected language contains no mod map-name message files.
        mapMessageFiles = sortedMessageFiles(files, "text/english/game", "map_");
    }
    for (const auto& path : mapMessageFiles) {
        const std::string modName = modNameFromFilename(path, "map_");
        if (!modName.empty()) {
            loadFile(path, FissionMessageList::MAP, MessageBlockType::MAP, modName, "maps", true);
        }
    }

    for (const auto& path : sortedMessageFiles(files, messageDirectory, "combatai_")) {
        const std::string modName = modNameFromFilename(path, "combatai_");
        if (!modName.empty()) {
            loadFile(path, FissionMessageList::COMBAT_AI, MessageBlockType::COMBAT_AI, modName, "combatai");
        }
    }

    for (const auto& path : sortedMessageFiles(files, messageDirectory, "worldmap_")) {
        const std::string modName = modNameFromFilename(path, "worldmap_");
        if (!modName.empty()) {
            loadFile(path, FissionMessageList::WORLD_MAP, MessageBlockType::WORLD_MAP, modName, "worldmap");
        }
    }

    // Quest message files are activated by data/quests_<mod>.txt in FISSION.
    for (const auto& metadataPath : sortedTextFiles(files, "quests_")) {
        const std::string modName = modNameFromTextFilename(metadataPath, "quests_");
        if (modName.empty()) {
            continue;
        }
        std::filesystem::path path = std::filesystem::path(messageDirectory)
            / ("quests_" + modName + ".msg");
        if (!files.exists(path) && language != "english") {
            path = std::filesystem::path("text/english/game") / ("quests_" + modName + ".msg");
        }
        if (files.exists(path)) {
            loadFile(path, FissionMessageList::QUESTS, MessageBlockType::QUESTS, modName, "quests");
        } else {
            ++report.missingMessageFiles;
        }
    }

    // Holodisk message files are activated by data/holodisk_<mod>.txt. Each
    // non-comment row is "GVAR, blockKey" and allocates one Pip-Boy block.
    for (const auto& metadataPath : sortedTextFiles(files, "holodisk_")) {
        const std::string modName = modNameFromTextFilename(metadataPath, "holodisk_");
        if (modName.empty()) {
            continue;
        }
        const auto bytes = files.readRawBytes(metadataPath);
        if (!bytes) {
            continue;
        }
        std::istringstream stream(std::string(bytes->begin(), bytes->end()));
        std::string line;
        while (std::getline(stream, line)) {
            const std::string cleaned = trim(line);
            if (cleaned.empty() || cleaned.front() == '#' || cleaned.front() == ';') {
                continue;
            }
            const std::size_t comma = cleaned.find(',');
            if (comma == std::string::npos) {
                continue;
            }
            int gvar = 0;
            if (!parseInteger(trim(std::string_view(cleaned).substr(0, comma)), gvar)) {
                continue;
            }
            (void)gvar; // The GVAR selects the holodisk; the message block key selects its IDs.
            std::string blockKey = trim(std::string_view(cleaned).substr(comma + 1));
            const std::size_t whitespace = blockKey.find_first_of(" \t\r\n");
            if (whitespace != std::string::npos) {
                blockKey.resize(whitespace);
            }
            if (blockKey.empty() || blockKey.size() >= 64) {
                continue;
            }
            std::filesystem::path path = std::filesystem::path(messageDirectory)
                / ("holodisk_" + modName + "_" + blockKey + ".msg");
            if (!files.exists(path) && language != "english") {
                path = std::filesystem::path("text/english/game")
                    / ("holodisk_" + modName + "_" + blockKey + ".msg");
            }
            if (files.exists(path)) {
                loadFile(path, FissionMessageList::PIPBOY, MessageBlockType::PIPBOY, modName, blockKey);
            } else {
                ++report.missingMessageFiles;
            }
        }
    }

    {
        const std::scoped_lock lock(_mutex);
        _messages = std::move(rebuilt);
        _loadedFiles = std::move(rebuiltLoadedFiles);
    }
    return report;
}

std::optional<FissionMessageEntry> FissionMessageRegistry::find(FissionMessageList list, int id) const
{
    const std::size_t index = static_cast<std::size_t>(list);
    if (index >= static_cast<std::size_t>(FissionMessageList::COUNT)) {
        return std::nullopt;
    }
    const std::scoped_lock lock(_mutex);
    const auto& messageMap = _messages[index];
    const auto found = messageMap.find(id);
    if (found == messageMap.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<FissionMessageEntry> FissionMessageRegistry::entries(FissionMessageList list) const
{
    const std::size_t index = static_cast<std::size_t>(list);
    if (index >= static_cast<std::size_t>(FissionMessageList::COUNT)) {
        return {};
    }
    const std::scoped_lock lock(_mutex);
    std::vector<FissionMessageEntry> result;
    result.reserve(_messages[index].size());
    for (const auto& [id, entry] : _messages[index]) {
        (void)id;
        result.push_back(entry);
    }
    return result;
}

bool FissionMessageRegistry::hasLoadedFile(
    FissionMessageList list,
    const std::filesystem::path& path) const
{
    const std::string requested = normalizePath(path.generic_string());
    const std::scoped_lock lock(_mutex);
    return std::any_of(_loadedFiles.begin(), _loadedFiles.end(), [&](const auto& loaded) {
        return loaded.first == list && normalizePath(loaded.second.generic_string()) == requested;
    });
}

void FissionMessageRegistry::clear()
{
    const std::scoped_lock lock(_mutex);
    for (auto& messageMap : _messages) {
        messageMap.clear();
    }
    _loadedFiles.clear();
}

} // namespace geck::fission
