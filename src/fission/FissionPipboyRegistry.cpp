#include "FissionPipboyRegistry.h"

#include "FissionIds.h"
#include "FissionMessageRegistry.h"
#include "resource/DataFileSystem.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace geck::fission {
namespace {

constexpr int kBaseQuestCount = MOD_QUEST_START;
constexpr int kModQuestStart = MOD_QUEST_START;
constexpr int kModQuestMax = MOD_QUEST_MAX;
constexpr std::size_t kMetadataLineSize = 255;

char asciiLower(char c)
{
    const unsigned char value = static_cast<unsigned char>(c);
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value + ('a' - 'A'));
    }
    return c;
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (char c : value) {
        result.push_back(asciiLower(c));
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

std::filesystem::path relativeVfsPath(const std::filesystem::path& path)
{
    std::string value = path.generic_string();
    std::replace(value.begin(), value.end(), '\\', '/');
    while (!value.empty() && value.front() == '/') {
        value.erase(value.begin());
    }
    return std::filesystem::path(value).lexically_normal();
}

std::vector<std::filesystem::path> sortedMetadataFiles(
    const resource::DataFileSystem& files,
    std::string_view prefix)
{
    std::vector<std::filesystem::path> candidates;
    for (const auto& listed : files.list("*")) {
        const auto path = relativeVfsPath(listed);
        if (path.parent_path().generic_string() != "data") {
            continue;
        }
        const std::string filename = path.filename().string();
        if (!startsWith(filename, prefix) || !endsWith(filename, ".txt")) {
            continue;
        }
        candidates.push_back(path);
    }

    // FISSION's fileNameListInit sorts filenames case-insensitively and removes
    // case-insensitive duplicates before each loader processes the files.
    std::sort(candidates.begin(), candidates.end(), [](const auto& left, const auto& right) {
        const std::string a = lowerAscii(left.filename().string());
        const std::string b = lowerAscii(right.filename().string());
        if (a != b) {
            return a < b;
        }
        return left.generic_string() < right.generic_string();
    });

    std::vector<std::filesystem::path> result;
    std::unordered_set<std::string> seen;
    for (const auto& path : candidates) {
        if (seen.emplace(lowerAscii(path.filename().string())).second) {
            result.push_back(path);
        }
    }
    return result;
}

std::string modNameFromPath(
    const std::filesystem::path& path,
    std::string_view prefix)
{
    const std::string filename = path.filename().string();
    if (!startsWith(filename, prefix) || !endsWith(filename, ".txt")) {
        return {};
    }
    const std::size_t length = filename.size() - prefix.size() - 4;
    if (length == 0 || length >= 64) {
        return {};
    }
    return filename.substr(prefix.size(), length);
}

std::string stripLineEnding(std::string line)
{
    while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) {
        line.pop_back();
    }
    if (line.size() > kMetadataLineSize) {
        line.resize(kMetadataLineSize);
    }
    return line;
}

void skipWhitespace(std::string_view value, std::size_t& position)
{
    while (position < value.size()
        && std::isspace(static_cast<unsigned char>(value[position]))) {
        ++position;
    }
}

bool parseIntegerPrefix(std::string_view value, std::size_t& position, int& result)
{
    skipWhitespace(value, position);
    bool negative = false;
    if (position < value.size() && (value[position] == '+' || value[position] == '-')) {
        negative = value[position] == '-';
        ++position;
    }

    const std::size_t digitsStart = position;
    if (digitsStart >= value.size()
        || value[digitsStart] < '0' || value[digitsStart] > '9') {
        return false;
    }
    std::uint64_t magnitude = 0;
    const char* const begin = value.data() + position;
    const char* const end = value.data() + value.size();
    const auto parsed = std::from_chars(begin, end, magnitude, 10);
    if (parsed.ptr == begin || parsed.ec != std::errc{}) {
        return false;
    }

    const std::uint64_t positiveLimit = static_cast<std::uint64_t>(std::numeric_limits<int>::max());
    const std::uint64_t negativeLimit = positiveLimit + 1;
    if ((!negative && magnitude > positiveLimit) || (negative && magnitude > negativeLimit)) {
        return false;
    }

    if (negative && magnitude == negativeLimit) {
        result = std::numeric_limits<int>::min();
    } else {
        const int signedMagnitude = static_cast<int>(magnitude);
        result = negative ? -signedMagnitude : signedMagnitude;
    }
    position = static_cast<std::size_t>(parsed.ptr - value.data());
    return true;
}

bool parseQuestFields(
    std::string_view line,
    int& location,
    int& descriptionOrOffset,
    int& gvar,
    int& displayThreshold,
    int& completedThreshold)
{
    line = line.substr(0, kMetadataLineSize);
    int* const fields[] = {
        &location,
        &descriptionOrOffset,
        &gvar,
        &displayThreshold,
        &completedThreshold,
    };

    std::size_t position = 0;
    for (std::size_t i = 0; i < std::size(fields); ++i) {
        if (!parseIntegerPrefix(line, position, *fields[i])) {
            return false;
        }
        if (i + 1 < std::size(fields)) {
            skipWhitespace(line, position);
            if (position >= line.size() || line[position] != ',') {
                return false;
            }
            ++position;
        }
    }
    return true;
}

std::string_view nextVanillaHolodiskToken(std::string_view line, std::size_t& position)
{
    while (position < line.size()
        && (line[position] == ' ' || line[position] == '\t' || line[position] == ',')) {
        ++position;
    }
    const std::size_t start = position;
    while (position < line.size()
        && line[position] != ' ' && line[position] != '\t' && line[position] != ',') {
        ++position;
    }
    return line.substr(start, position - start);
}

int parseAtoiCompatible(std::string_view token)
{
    std::size_t position = 0;
    int value = 0;
    return parseIntegerPrefix(token, position, value) ? value : 0;
}

std::optional<std::filesystem::path> findModMessagePath(
    const resource::DataFileSystem& files,
    std::string_view language,
    std::string_view filename)
{
    const std::string languageName = language.empty() ? "english" : std::string(language);
    const auto localized = std::filesystem::path("text") / languageName / "game" / filename;
    if (files.exists(localized)) {
        return localized;
    }
    if (languageName != "english") {
        const auto english = std::filesystem::path("text/english/game") / filename;
        if (files.exists(english)) {
            return english;
        }
    }
    return std::nullopt;
}

void attachSourceInfo(
    const resource::DataFileSystem& files,
    const std::filesystem::path& path,
    std::filesystem::path& sourceMount,
    std::string& sourceLabel)
{
    if (const auto source = files.sourceInfo(path)) {
        sourceMount = source->sourcePath;
        sourceLabel = source->displayLabel;
    }
}

void loadVanillaQuests(
    const resource::DataFileSystem& files,
    std::map<int, FissionQuestEntry>& quests,
    FissionPipboyRegistryReport& report)
{
    const std::filesystem::path path = "data/quests.txt";
    const auto bytes = files.readRawBytes(path);
    if (!bytes) {
        report.error = "FISSION data/quests.txt was not found";
        return;
    }
    report.vanillaQuestFileFound = true;

    const std::string contents(bytes->begin(), bytes->end());
    std::istringstream stream(contents);
    std::string line;
    int slot = 0;
    while (slot < kBaseQuestCount && std::getline(stream, line)) {
        line = stripLineEnding(std::move(line));
        if (line.empty() || line.front() == '#' || line.front() == ';') {
            continue;
        }

        FissionQuestEntry entry;
        entry.slot = slot;
        entry.vanilla = true;
        entry.sourcePath = path;
        if (!parseQuestFields(line, entry.location, entry.descriptionMessageId,
                entry.gvar, entry.displayThreshold, entry.completedThreshold)) {
            ++report.malformedQuestLines;
            continue;
        }
        attachSourceInfo(files, path, entry.sourceMount, entry.sourceLabel);
        quests[slot] = std::move(entry);
        ++slot;
        ++report.vanillaQuestsLoaded;
    }
}

void loadModQuests(
    const resource::DataFileSystem& files,
    std::map<int, FissionQuestEntry>& quests,
    FissionPipboyRegistryReport& report)
{
    for (const auto& path : sortedMetadataFiles(files, "quests_")) {
        const std::string modName = modNameFromPath(path, "quests_");
        if (modName.empty()) {
            continue;
        }
        ++report.modQuestFilesScanned;
        const auto bytes = files.readRawBytes(path);
        if (!bytes) {
            continue;
        }

        const uint32_t baseMessageId = makeMessageBlockBaseId(MessageBlockType::QUESTS, modName, "quests");
        std::istringstream stream{std::string(bytes->begin(), bytes->end())};
        std::string line;
        while (std::getline(stream, line)) {
            line = stripLineEnding(std::move(line));
            if (line.empty() || line.front() == '#' || line.front() == ';') {
                continue;
            }

            ++report.modQuestEntriesScanned;
            int location = 0;
            int offset = 0;
            int gvar = 0;
            int displayThreshold = 0;
            int completedThreshold = 0;
            if (!parseQuestFields(line, location, offset, gvar, displayThreshold, completedThreshold)) {
                ++report.malformedQuestLines;
                continue;
            }

            const int slot = makeQuestSlot(modName, offset);
            if (slot < kModQuestStart || slot >= kModQuestMax) {
                ++report.malformedQuestLines;
                continue;
            }

            // FISSION tests location != 0 rather than a separate occupied flag.
            // Preserve that detail, including the ability of a location-zero
            // entry to be replaced by a later mod entry.
            const auto previous = quests.find(slot);
            if (previous != quests.end() && previous->second.location != 0) {
                ++report.questCollisions;
                report.collisions.push_back({
                    slot,
                    previous->second.modName,
                    modName,
                    previous->second.modOffset,
                    offset,
                });
                continue;
            }

            const int64_t descriptionMessageId = static_cast<int64_t>(baseMessageId) + offset;
            if (descriptionMessageId < std::numeric_limits<int>::min()
                || descriptionMessageId > std::numeric_limits<int>::max()) {
                ++report.malformedQuestLines;
                continue;
            }

            FissionQuestEntry entry;
            entry.slot = slot;
            entry.location = location;
            entry.descriptionMessageId = static_cast<int>(descriptionMessageId);
            entry.gvar = gvar;
            entry.displayThreshold = displayThreshold;
            entry.completedThreshold = completedThreshold;
            entry.modOffset = offset;
            entry.modName = modName;
            entry.sourcePath = path;
            attachSourceInfo(files, path, entry.sourceMount, entry.sourceLabel);
            quests[slot] = std::move(entry);
            ++report.modQuestEntriesLoaded;
        }
    }
}

void loadVanillaHolodisks(
    const resource::DataFileSystem& files,
    std::vector<FissionHolodiskEntry>& holodisks,
    FissionPipboyRegistryReport& report)
{
    const std::filesystem::path path = "data/holodisk.txt";
    const auto bytes = files.readRawBytes(path);
    if (!bytes) {
        return; // FISSION treats the vanilla holodisk file as optional.
    }
    report.vanillaHolodiskFileFound = true;

    std::istringstream stream{std::string(bytes->begin(), bytes->end())};
    std::string line;
    while (std::getline(stream, line)) {
        line = stripLineEnding(std::move(line));
        const std::string_view bounded(line.data(), std::min(line.size(), kMetadataLineSize));
        std::size_t position = 0;
        skipWhitespace(bounded, position);
        if (position < bounded.size() && bounded[position] == '#') {
            continue;
        }

        const std::string_view gvarToken = nextVanillaHolodiskToken(bounded, position);
        const std::string_view nameToken = nextVanillaHolodiskToken(bounded, position);
        const std::string_view descriptionToken = nextVanillaHolodiskToken(bounded, position);
        if (gvarToken.empty() || nameToken.empty() || descriptionToken.empty()) {
            continue;
        }

        FissionHolodiskEntry entry;
        entry.gvar = parseAtoiCompatible(gvarToken);
        entry.nameMessageId = parseAtoiCompatible(nameToken);
        entry.descriptionMessageId = parseAtoiCompatible(descriptionToken);
        entry.vanilla = true;
        entry.sourcePath = path;
        attachSourceInfo(files, path, entry.sourceMount, entry.sourceLabel);
        holodisks.push_back(std::move(entry));
        ++report.vanillaHolodisksLoaded;
    }
}

void loadModHolodisks(
    const resource::DataFileSystem& files,
    const FissionMessageRegistry& messages,
    std::string_view language,
    std::vector<FissionHolodiskEntry>& holodisks,
    FissionPipboyRegistryReport& report)
{
    for (const auto& path : sortedMetadataFiles(files, "holodisk_")) {
        const std::string modName = modNameFromPath(path, "holodisk_");
        if (modName.empty()) {
            continue;
        }
        ++report.modHolodiskFilesScanned;
        const auto bytes = files.readRawBytes(path);
        if (!bytes) {
            continue;
        }

        std::istringstream stream{std::string(bytes->begin(), bytes->end())};
        std::string line;
        while (std::getline(stream, line)) {
            line = stripLineEnding(std::move(line));
            if (line.empty() || line.front() == '#' || line.front() == ';') {
                continue;
            }

            ++report.modHolodiskEntriesScanned;
            int gvar = 0;
            std::size_t position = 0;
            if (!parseIntegerPrefix(line, position, gvar)) {
                ++report.malformedHolodiskLines;
                continue;
            }
            skipWhitespace(line, position);
            if (position >= line.size() || line[position] != ',') {
                ++report.malformedHolodiskLines;
                continue;
            }
            ++position;
            skipWhitespace(line, position);
            const std::size_t blockKeyStart = position;
            while (position < line.size()
                && !std::isspace(static_cast<unsigned char>(line[position]))) {
                ++position;
            }
            if (blockKeyStart == position) {
                ++report.malformedHolodiskLines;
                continue;
            }
            const std::string blockKey = line.substr(blockKeyStart, std::min<std::size_t>(63, position - blockKeyStart));
            const uint32_t baseId = makeMessageBlockBaseId(MessageBlockType::PIPBOY, modName, blockKey);
            if (baseId == 0) {
                ++report.malformedHolodiskLines;
                continue;
            }

            const std::string messageFilename = "holodisk_" + modName + "_" + blockKey + ".msg";
            const auto messagePath = findModMessagePath(files, language, messageFilename);
            if (!messagePath) {
                ++report.missingHolodiskMessageFiles;
                continue;
            }
            if (!messages.hasLoadedFile(FissionMessageList::PIPBOY, *messagePath)) {
                ++report.invalidHolodiskMessageFiles;
                continue;
            }

            FissionHolodiskEntry entry;
            entry.gvar = gvar;
            entry.nameMessageId = static_cast<int>(baseId);
            entry.descriptionMessageId = static_cast<int>(baseId + 1);
            entry.modName = modName;
            entry.blockKey = blockKey;
            entry.sourcePath = path;
            entry.messagePath = *messagePath;
            attachSourceInfo(files, path, entry.sourceMount, entry.sourceLabel);
            holodisks.push_back(std::move(entry));
            ++report.modHolodisksLoaded;
        }
    }
}

} // namespace

FissionPipboyRegistryReport FissionPipboyRegistry::rebuild(
    const resource::DataFileSystem& files,
    const FissionMessageRegistry& messages,
    std::string_view language)
{
    FissionPipboyRegistryReport report;
    std::map<int, FissionQuestEntry> questsBySlot;
    std::vector<FissionHolodiskEntry> holodisksInLoadOrder;

    loadVanillaQuests(files, questsBySlot, report);
    if (!report.vanillaQuestFileFound) {
        std::scoped_lock lock(_mutex);
        _quests.clear();
        _holodisks.clear();
        return report;
    }

    loadModQuests(files, questsBySlot, report);
    loadVanillaHolodisks(files, holodisksInLoadOrder, report);
    loadModHolodisks(files, messages, language, holodisksInLoadOrder, report);

    {
        std::scoped_lock lock(_mutex);
        _quests = std::move(questsBySlot);
        _holodisks = std::move(holodisksInLoadOrder);
    }
    return report;
}

std::optional<FissionQuestEntry> FissionPipboyRegistry::findQuest(int slot) const
{
    const std::scoped_lock lock(_mutex);
    const auto found = _quests.find(slot);
    if (found == _quests.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<FissionQuestEntry> FissionPipboyRegistry::quests() const
{
    const std::scoped_lock lock(_mutex);
    std::vector<FissionQuestEntry> result;
    result.reserve(_quests.size());
    for (const auto& [slot, entry] : _quests) {
        (void)slot;
        result.push_back(entry);
    }
    return result;
}

std::vector<FissionHolodiskEntry> FissionPipboyRegistry::holodisks() const
{
    const std::scoped_lock lock(_mutex);
    return _holodisks;
}

void FissionPipboyRegistry::clear()
{
    const std::scoped_lock lock(_mutex);
    _quests.clear();
    _holodisks.clear();
}

} // namespace geck::fission
