#include "FissionEndingRegistry.h"

#include "resource/DataFileSystem.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace geck::fission {
namespace {

constexpr std::size_t kFissionLineBufferSize = 256;
constexpr std::string_view kTextExtension = ".txt";
constexpr std::string_view kEndgamePrefix = "endgame_";
constexpr std::string_view kEnddeathPrefix = "enddeath_";

char asciiLower(char c) noexcept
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
    return value.size() >= suffix.size()
        && startsWithCaseInsensitive(value.substr(value.size() - suffix.size()), suffix);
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

bool isModFileName(std::string_view filename, std::string_view prefix) noexcept
{
    return filename.size() >= prefix.size() + kTextExtension.size()
        && startsWithCaseInsensitive(filename, prefix)
        && endsWithCaseInsensitive(filename, kTextExtension);
}

bool hasModFiles(
    const resource::DataFileSystem& files,
    const std::filesystem::path& dataDirectory,
    std::string_view prefix)
{
    for (const auto& listed : files.list("*")) {
        const auto path = relativeVfsPath(listed);
        if (path.parent_path() == dataDirectory && isModFileName(path.filename().string(), prefix)) {
            return true;
        }
    }
    return false;
}

std::filesystem::path findDataDirectory(
    const resource::DataFileSystem& files,
    const std::optional<std::vector<uint8_t>>& vanillaBytes,
    std::string_view vanillaFileName,
    std::string_view modPrefix)
{
    if (vanillaBytes) {
        return {};
    }
    if (hasModFiles(files, {}, modPrefix)) {
        return {};
    }
    if (hasModFiles(files, "data", modPrefix)) {
        return "data";
    }
    if (files.exists(vanillaFileName)) {
        return {};
    }
    if (files.exists(std::filesystem::path("data") / vanillaFileName)) {
        return "data";
    }
    return "data";
}

std::vector<std::filesystem::path> sortedModFiles(
    const resource::DataFileSystem& files,
    const std::filesystem::path& dataDirectory,
    std::string_view prefix)
{
    std::vector<std::filesystem::path> candidates;
    for (const auto& listed : files.list("*")) {
        const auto path = relativeVfsPath(listed);
        if (path.parent_path() == dataDirectory && isModFileName(path.filename().string(), prefix)) {
            candidates.push_back(path);
        }
    }

    // fileNameListInit first performs a case-insensitive sort and removes
    // case-insensitive duplicate basenames. The ending initializers then sort
    // the remaining names with strcmp (case-sensitive).
    std::sort(candidates.begin(), candidates.end(), [](const auto& left, const auto& right) {
        const std::string a = lowerAscii(left.filename().string());
        const std::string b = lowerAscii(right.filename().string());
        if (a != b) {
            return a < b;
        }
        return left.filename().string() < right.filename().string();
    });

    std::vector<std::filesystem::path> unique;
    std::unordered_set<std::string> seen;
    for (const auto& path : candidates) {
        if (seen.emplace(lowerAscii(path.filename().string())).second) {
            unique.push_back(path);
        }
    }

    std::sort(unique.begin(), unique.end(), [](const auto& left, const auto& right) {
        return left.filename().string() < right.filename().string();
    });
    return unique;
}

std::string modNameFromPath(const std::filesystem::path& path, std::string_view prefix)
{
    const std::string filename = path.filename().string();
    const std::size_t length = filename.size() - prefix.size() - kTextExtension.size();
    return filename.substr(prefix.size(), length);
}

bool isTokenDelimiter(char c) noexcept
{
    return c == ' ' || c == '\t' || c == ',' || c == '\r' || c == '\n';
}

std::vector<std::string_view> tokensForLine(std::string_view line, std::size_t maximum)
{
    std::size_t first = 0;
    while (first < line.size() && std::isspace(static_cast<unsigned char>(line[first])) != 0) {
        ++first;
    }
    if (first == line.size() || line[first] == '#') {
        return {};
    }

    std::vector<std::string_view> tokens;
    tokens.reserve(maximum);
    std::size_t cursor = first;
    while (cursor < line.size() && tokens.size() < maximum) {
        while (cursor < line.size() && isTokenDelimiter(line[cursor])) {
            ++cursor;
        }
        if (cursor == line.size()) {
            break;
        }
        const std::size_t tokenStart = cursor;
        while (cursor < line.size() && !isTokenDelimiter(line[cursor])) {
            ++cursor;
        }
        tokens.push_back(line.substr(tokenStart, cursor - tokenStart));
    }
    return tokens;
}

int fissionAtoi(std::string_view token)
{
    const std::string value(token);
    return std::atoi(value.c_str());
}

template <typename Callback>
void forEachFissionLine(const std::vector<uint8_t>& bytes, Callback&& callback)
{
    const std::string contents(bytes.begin(), bytes.end());
    std::size_t start = 0;
    while (start < contents.size()) {
        const std::size_t limit = std::min(contents.size(), start + kFissionLineBufferSize - 1);
        const std::size_t newline = contents.find('\n', start);
        const std::size_t end = newline != std::string::npos && newline < limit
            ? newline + 1
            : limit;
        callback(std::string_view(contents.data() + start, end - start));
        start = end;
    }
}

std::size_t appendEndgameFile(
    const std::vector<uint8_t>& bytes,
    bool vanilla,
    std::string modName,
    const std::filesystem::path& sourcePath,
    std::vector<FissionEndgameEntry>& entries,
    std::size_t& malformedRowsSkipped)
{
    std::size_t loaded = 0;
    forEachFissionLine(bytes, [&](std::string_view line) {
        const auto fields = tokensForLine(line, 5);
        if (fields.empty()) {
            return;
        }
        if (fields.size() < 4) {
            ++malformedRowsSkipped;
            return;
        }

        FissionEndgameEntry entry;
        entry.gvar = fissionAtoi(fields[0]);
        entry.value = fissionAtoi(fields[1]);
        entry.artNum = fissionAtoi(fields[2]);
        // endgame.cc stores this in char voiceOverBaseName[12]. Truncate to
        // that effective capacity without reproducing its unsafe strcpy.
        entry.voiceOverBaseName = std::string(fields[3].substr(0, 11));
        if (fields.size() >= 5) {
            entry.direction = fissionAtoi(fields[4]);
        }
        entry.vanilla = vanilla;
        entry.modName = modName;
        entry.sourcePath = sourcePath;
        entries.push_back(std::move(entry));
        ++loaded;
    });
    return loaded;
}

std::size_t appendEnddeathFile(
    const std::vector<uint8_t>& bytes,
    bool vanilla,
    std::string modName,
    const std::filesystem::path& sourcePath,
    std::vector<FissionEnddeathEntry>& entries,
    std::size_t& malformedRowsSkipped)
{
    std::size_t loaded = 0;
    forEachFissionLine(bytes, [&](std::string_view line) {
        const auto fields = tokensForLine(line, 7);
        if (fields.empty()) {
            return;
        }
        if (fields.size() < 7) {
            ++malformedRowsSkipped;
            return;
        }

        FissionEnddeathEntry entry;
        entry.gvar = fissionAtoi(fields[0]);
        entry.value = fissionAtoi(fields[1]);
        entry.worldAreaKnown = fissionAtoi(fields[2]);
        entry.worldAreaNotKnown = fissionAtoi(fields[3]);
        entry.minLevel = fissionAtoi(fields[4]);
        entry.percentage = fissionAtoi(fields[5]);
        // endgame.cc stores this in char voiceOverBaseName[16].
        entry.voiceOverBaseName = std::string(fields[6].substr(0, 15));
        entry.enabled = false;
        entry.vanilla = vanilla;
        entry.modName = modName;
        entry.sourcePath = sourcePath;
        entries.push_back(std::move(entry));
        ++loaded;
    });
    return loaded;
}

} // namespace

FissionEndingRegistryReport FissionEndingRegistry::rebuild(
    const resource::DataFileSystem& files,
    bool fallout1)
{
    clear();
    FissionEndingRegistryReport report;
    report.fallout1 = fallout1;

    auto endgameBytes = files.readRawBytes("endgame.txt");
    if (!endgameBytes) {
        endgameBytes = files.readRawBytes(std::filesystem::path("data") / "endgame.txt");
        if (endgameBytes) {
            report.endgameDataDirectory = "data";
        }
    }
    if (!endgameBytes) {
        report.endgameDataDirectory = findDataDirectory(
            files, endgameBytes, "endgame.txt", kEndgamePrefix);
    }
    if (endgameBytes) {
        report.endgameVanillaFileFound = true;
        const auto sourcePath = report.endgameDataDirectory / "endgame.txt";
        report.endgameVanillaEntriesLoaded = appendEndgameFile(
            *endgameBytes, true, {}, sourcePath, _endgameEntries, report.endgameMalformedRowsSkipped);
    }

    for (const auto& path : sortedModFiles(files, report.endgameDataDirectory, kEndgamePrefix)) {
        ++report.endgameModFilesScanned;
        const auto bytes = files.readRawBytes(path);
        if (!bytes) {
            ++report.endgameUnreadableModFiles;
            continue;
        }
        report.endgameModEntriesLoaded += appendEndgameFile(
            *bytes, false, modNameFromPath(path, kEndgamePrefix), path,
            _endgameEntries, report.endgameMalformedRowsSkipped);
    }

    auto enddeathBytes = files.readRawBytes("enddeath.txt");
    if (!enddeathBytes) {
        enddeathBytes = files.readRawBytes(std::filesystem::path("data") / "enddeath.txt");
        if (enddeathBytes) {
            report.enddeathDataDirectory = "data";
        }
    }
    if (!enddeathBytes) {
        report.enddeathDataDirectory = findDataDirectory(
            files, enddeathBytes, "enddeath.txt", kEnddeathPrefix);
    }
    if (enddeathBytes) {
        report.enddeathVanillaFileFound = true;
        const auto sourcePath = report.enddeathDataDirectory / "enddeath.txt";
        report.enddeathVanillaEntriesLoaded = appendEnddeathFile(
            *enddeathBytes, true, {}, sourcePath, _enddeathEntries, report.enddeathMalformedRowsSkipped);
    }

    for (const auto& path : sortedModFiles(files, report.enddeathDataDirectory, kEnddeathPrefix)) {
        ++report.enddeathModFilesScanned;
        const auto bytes = files.readRawBytes(path);
        if (!bytes) {
            ++report.enddeathUnreadableModFiles;
            continue;
        }
        report.enddeathModEntriesLoaded += appendEnddeathFile(
            *bytes, false, modNameFromPath(path, kEnddeathPrefix), path,
            _enddeathEntries, report.enddeathMalformedRowsSkipped);
    }

    _fallout1DefaultSlideshow = fallout1 && _endgameEntries.empty();
    _fallout1DefaultDeathNarrators = fallout1 && _enddeathEntries.empty();
    report.usesFallout1DefaultSlideshow = _fallout1DefaultSlideshow;
    report.usesFallout1DefaultDeathNarrators = _fallout1DefaultDeathNarrators;
    return report;
}

void FissionEndingRegistry::clear() noexcept
{
    _endgameEntries.clear();
    _enddeathEntries.clear();
    _fallout1DefaultSlideshow = false;
    _fallout1DefaultDeathNarrators = false;
}

const std::vector<FissionEndgameEntry>& FissionEndingRegistry::endgameEntries() const noexcept
{
    return _endgameEntries;
}

const std::vector<FissionEnddeathEntry>& FissionEndingRegistry::enddeathEntries() const noexcept
{
    return _enddeathEntries;
}

bool FissionEndingRegistry::usesFallout1DefaultSlideshow() const noexcept
{
    return _fallout1DefaultSlideshow;
}

bool FissionEndingRegistry::usesFallout1DefaultDeathNarrators() const noexcept
{
    return _fallout1DefaultDeathNarrators;
}

} // namespace geck::fission
