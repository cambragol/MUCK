#include "FissionKarmaRegistry.h"

#include "resource/DataFileSystem.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace geck::fission {
namespace {

constexpr std::size_t kFissionLineBufferSize = 256;
constexpr std::string_view kModFilePrefix = "karmavar_";
constexpr std::string_view kTextExtension = ".txt";

char asciiLower(char c) noexcept
{
    const unsigned char value = static_cast<unsigned char>(c);
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value + ('a' - 'A'));
    }
    return c;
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

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (char c : value) {
        result.push_back(asciiLower(c));
    }
    return result;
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

std::vector<std::filesystem::path> sortedModFiles(
    const resource::DataFileSystem& files,
    const std::filesystem::path& dataDirectory)
{
    std::vector<std::filesystem::path> candidates;
    for (const auto& listed : files.list("*")) {
        const auto path = relativeVfsPath(listed);
        if (path.parent_path() != dataDirectory) {
            continue;
        }

        const std::string filename = path.filename().string();
        if (filename.size() < kModFilePrefix.size() + kTextExtension.size()
            || !startsWithCaseInsensitive(filename, kModFilePrefix)
            || !endsWithCaseInsensitive(filename, kTextExtension)) {
            continue;
        }
        candidates.push_back(path);
    }

    // fileNameListInit first sorts case-insensitively and removes duplicate
    // basenames. karmaInit then applies a second, case-sensitive strcmp sort.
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

    std::sort(unique.begin(), unique.end(), [](const auto& left, const auto& right) {
        return left.filename().string() < right.filename().string();
    });
    return unique;
}

std::string modNameFromPath(const std::filesystem::path& path)
{
    const std::string filename = path.filename().string();
    const std::size_t length = filename.size() - kModFilePrefix.size() - kTextExtension.size();
    return filename.substr(kModFilePrefix.size(), length);
}

bool isTokenDelimiter(char c) noexcept
{
    return c == ' ' || c == '\t' || c == ',';
}

// FISSION uses atoi(), so a token with a numeric prefix is accepted and a
// token with no numeric prefix becomes zero. Keep that permissive conversion.
int fissionAtoi(std::string_view token)
{
    const std::string value(token);
    return std::atoi(value.c_str());
}

bool parseKarmaRow(std::string_view line, FissionKarmaEntry& entry)
{
    std::size_t first = 0;
    while (first < line.size() && std::isspace(static_cast<unsigned char>(line[first])) != 0) {
        ++first;
    }
    if (first == line.size() || line[first] == '#') {
        return false;
    }

    std::array<std::string_view, 4> fields;
    std::size_t fieldCount = 0;
    std::size_t cursor = first;
    while (cursor < line.size() && fieldCount < fields.size()) {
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
        fields[fieldCount++] = line.substr(tokenStart, cursor - tokenStart);
    }

    if (fieldCount != fields.size()) {
        return false;
    }

    entry.gvar = fissionAtoi(fields[0]);
    entry.artNum = fissionAtoi(fields[1]);
    entry.nameMessageId = fissionAtoi(fields[2]);
    entry.descriptionMessageId = fissionAtoi(fields[3]);
    return true;
}

std::size_t appendKarmaFile(
    const std::vector<uint8_t>& bytes,
    bool vanilla,
    std::string modName,
    const std::filesystem::path& sourcePath,
    std::vector<FissionKarmaEntry>& entries,
    std::size_t& malformedRowsSkipped)
{
    const std::string contents(bytes.begin(), bytes.end());
    std::size_t loaded = 0;
    std::size_t start = 0;

    // fileReadString(string, sizeof(string), ...) behaves like fgets(): each
    // read returns at most 255 bytes, so an overlong physical line is processed
    // as successive chunks. Preserve that edge case as well.
    while (start < contents.size()) {
        const std::size_t limit = std::min(contents.size(), start + kFissionLineBufferSize - 1);
        const std::size_t newline = contents.find('\n', start);
        const std::size_t end = newline != std::string::npos && newline < limit
            ? newline + 1
            : limit;
        const std::string_view line(contents.data() + start, end - start);
        FissionKarmaEntry entry;
        if (parseKarmaRow(line, entry)) {
            entry.vanilla = vanilla;
            entry.modName = modName;
            entry.sourcePath = sourcePath;
            entries.push_back(std::move(entry));
            ++loaded;
        } else {
            std::size_t first = 0;
            while (first < line.size() && std::isspace(static_cast<unsigned char>(line[first])) != 0) {
                ++first;
            }
            if (first < line.size() && line[first] != '#') {
                ++malformedRowsSkipped;
            }
        }
        start = end;
    }
    return loaded;
}

bool hasModFiles(
    const resource::DataFileSystem& files,
    const std::filesystem::path& dataDirectory)
{
    for (const auto& listed : files.list("*")) {
        const auto path = relativeVfsPath(listed);
        if (path.parent_path() != dataDirectory) {
            continue;
        }
        const std::string filename = path.filename().string();
        if (filename.size() >= kModFilePrefix.size() + kTextExtension.size()
            && startsWithCaseInsensitive(filename, kModFilePrefix)
            && endsWithCaseInsensitive(filename, kTextExtension)) {
            return true;
        }
    }
    return false;
}

std::filesystem::path findDataDirectory(
    const resource::DataFileSystem& files,
    const std::optional<std::vector<uint8_t>>& vanillaBytes)
{
    if (vanillaBytes) {
        return {};
    }
    if (hasModFiles(files, {})) {
        return {};
    }
    return "data";
}

} // namespace

FissionKarmaRegistryReport FissionKarmaRegistry::rebuild(
    const resource::DataFileSystem& files,
    bool fallout2)
{
    clear();
    FissionKarmaRegistryReport report;
    if (!fallout2) {
        report.skippedForFallout1 = true;
        return report;
    }

    auto vanillaBytes = files.readRawBytes("karmavar.txt");
    if (!vanillaBytes) {
        vanillaBytes = files.readRawBytes(std::filesystem::path("data") / "karmavar.txt");
        if (vanillaBytes) {
            report.dataDirectory = "data";
            report.vanillaFilePath = report.dataDirectory / "karmavar.txt";
        }
    }
    if (!vanillaBytes) {
        report.dataDirectory = findDataDirectory(files, vanillaBytes);
        report.vanillaFilePath = report.dataDirectory / "karmavar.txt";
    }

    if (vanillaBytes) {
        report.vanillaFileFound = true;
        report.vanillaEntriesLoaded = appendKarmaFile(
            *vanillaBytes, true, {}, report.vanillaFilePath, _entries, report.malformedRowsSkipped);
    }

    for (const auto& modPath : sortedModFiles(files, report.dataDirectory)) {
        ++report.modFilesScanned;
        const auto bytes = files.readRawBytes(modPath);
        if (!bytes) {
            ++report.unreadableModFiles;
            continue;
        }
        const std::size_t loaded = appendKarmaFile(
            *bytes, false, modNameFromPath(modPath), modPath, _entries, report.malformedRowsSkipped);
        report.modEntriesLoaded += loaded;
    }

    // FISSION's comparator only compares GVAR. A stable sort preserves source
    // order for equal values, whose ordering is unspecified by its qsort call.
    std::stable_sort(_entries.begin(), _entries.end(), [](const auto& left, const auto& right) {
        return left.gvar < right.gvar;
    });
    report.entriesLoaded = _entries.size();
    return report;
}

void FissionKarmaRegistry::clear() noexcept
{
    _entries.clear();
}

const std::vector<FissionKarmaEntry>& FissionKarmaRegistry::entries() const noexcept
{
    return _entries;
}

} // namespace geck::fission
