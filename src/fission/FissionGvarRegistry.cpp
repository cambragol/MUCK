#include "FissionGvarRegistry.h"

#include "FissionIds.h"
#include "FissionVanillaGvarCatalog.h"
#include "FissionRegistryUtils.h"
#include "resource/DataFileSystem.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace geck::fission {
namespace {

constexpr std::size_t kVanillaReadBufferSize = 258;
constexpr std::size_t kModReadBufferSize = 256;
constexpr std::size_t kModNameBufferSize = 64;
constexpr std::size_t kSymbolBufferSize = 128;
constexpr std::string_view kVanillaSection = "GAME_GLOBAL_VARS"; // globalVarsRead compares 16 bytes.

char asciiLower(char value) noexcept
{
    const unsigned char c = static_cast<unsigned char>(value);
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c + ('a' - 'A'));
    }
    return value;
}

bool equalsAsciiCaseInsensitive(std::string_view left, std::string_view right) noexcept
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

std::string normalizeLineEndings(std::string_view text)
{
    std::string result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n') {
            continue;
        }
        result.push_back(text[i]);
    }
    return result;
}

// FISSION uses fgets-style fixed buffers. A physical line longer than the
// buffer is therefore read as multiple chunks, each processed independently.
std::vector<std::string_view> readLineChunks(
    const std::string& text,
    std::size_t bufferSize)
{
    std::vector<std::string_view> lines;
    const std::size_t maxChunk = bufferSize - 1;
    std::size_t offset = 0;

    while (offset < text.size()) {
        const std::size_t newline = text.find('\n', offset);
        const std::size_t physicalEnd = newline == std::string::npos ? text.size() : newline + 1;
        while (offset < physicalEnd) {
            const std::size_t length = std::min(maxChunk, physicalEnd - offset);
            lines.emplace_back(text.data() + offset, length);
            offset += length;
        }
    }

    return lines;
}

int parseVanillaDefault(std::string_view line)
{
    const std::size_t semicolon = line.find(';');
    if (semicolon != std::string_view::npos) {
        line = line.substr(0, semicolon);
    }

    const std::size_t equals = line.find('=');
    if (equals == std::string_view::npos) {
        return 0;
    }

    const std::string value(line.substr(equals + 1));
    return std::atoi(value.c_str());
}

struct ParsedModGvar {
    std::string symbol;
    int defaultValue = 0;
};

bool isIgnoredModLine(std::string_view line)
{
    std::size_t start = 0;
    while (start < line.size() && std::isspace(static_cast<unsigned char>(line[start]))) {
        ++start;
    }
    return start == line.size() || line[start] == '#'
        || (line[start] == '/' && start + 1 < line.size() && line[start + 1] == '/');
}

bool parseModGvarLine(std::string_view line, ParsedModGvar& parsed)
{
    std::size_t start = 0;
    while (start < line.size() && std::isspace(static_cast<unsigned char>(line[start]))) {
        ++start;
    }

    if (start == line.size() || line[start] == '#') {
        return false;
    }
    if (line[start] == '/' && start + 1 < line.size() && line[start + 1] == '/') {
        return false;
    }

    const std::size_t equals = line.find('=', start);
    if (equals == std::string_view::npos) {
        return false;
    }

    std::size_t symbolEnd = equals;
    if (symbolEnd > start && line[symbolEnd - 1] == ':') {
        --symbolEnd;
    }
    while (symbolEnd > start && std::isspace(static_cast<unsigned char>(line[symbolEnd - 1]))) {
        --symbolEnd;
    }

    const std::size_t symbolLength = symbolEnd - start;
    if (symbolLength == 0 || symbolLength >= kSymbolBufferSize) {
        return false;
    }

    parsed.symbol.assign(line.substr(start, symbolLength));

    std::size_t valueStart = equals + 1;
    while (valueStart < line.size() && std::isspace(static_cast<unsigned char>(line[valueStart]))) {
        ++valueStart;
    }
    const std::size_t semicolon = line.find(';', valueStart);
    if (semicolon != std::string_view::npos) {
        line = line.substr(0, semicolon);
    }
    const std::string value(line.substr(valueStart));
    parsed.defaultValue = std::atoi(value.c_str());
    return true;
}

std::string modNameFromFilename(std::string_view filename)
{
    constexpr std::string_view prefix = "gvar_";
    if (filename.size() <= prefix.size() || filename.substr(0, prefix.size()) != prefix) {
        return {};
    }

    const std::string_view suffix = filename.substr(prefix.size());
    const std::size_t dot = suffix.find('.');
    if (dot == std::string_view::npos || dot == 0) {
        return {};
    }

    return std::string(suffix.substr(0, std::min(dot, kModNameBufferSize - 1)));
}

std::vector<std::filesystem::path> modGvarFiles(const resource::DataFileSystem& files)
{
    return listDataFilesInMountOrder(files, "gvar_", {}, ".txt", false, false);
}

} // namespace

FissionGvarRegistryReport FissionGvarRegistry::rebuild(const resource::DataFileSystem& files)
{
    clear();
    FissionGvarRegistryReport report;

    // Resolve the logical FISSION data path across both loose data roots and
    // archive entries, which commonly retain their leading data/ directory.
    const auto vanillaPath = findDataFileInMountOrder(files, "vault13.gam");
    if (!vanillaPath) {
        report.error = "FISSION vault13.gam was not found in the mounted data files";
        return report;
    }

    const auto vanillaBytes = files.readRawBytes(*vanillaPath);
    if (!vanillaBytes) {
        report.error = "FISSION vault13.gam was found at '" + vanillaPath->generic_string()
            + "' but could not be read";
        return report;
    }
    report.vanillaFileFound = true;

    const std::string vanillaText = normalizeLineEndings(
        std::string_view(reinterpret_cast<const char*>(vanillaBytes->data()), vanillaBytes->size()));
    const auto vanillaLines = readLineChunks(vanillaText, kVanillaReadBufferSize);

    bool inSection = false;
    for (const std::string_view line : vanillaLines) {
        if (!inSection) {
            if (line.size() >= kVanillaSection.size()
                && line.substr(0, kVanillaSection.size()) == kVanillaSection) {
                inSection = true;
                report.vanillaSectionFound = true;
            }
            continue;
        }

        // Match globalVarsRead(): only a newline at byte zero and // at byte
        // zero are ignored. In particular, # comments and whitespace-only
        // records still reserve vanilla indices.
        if (line.empty() || line.front() == '\n') {
            continue;
        }
        if (line.size() >= 2 && line[0] == '/' && line[1] == '/') {
            continue;
        }

        FissionGvarEntry entry;
        entry.index = report.vanillaCount++;
        entry.defaultValue = parseVanillaDefault(line);
        entry.vanilla = true;
        entry.sourcePath = *vanillaPath;
        _entries.push_back(std::move(entry));
    }

    _vanillaCount = report.vanillaCount;
    // Attach source-defined vanilla symbols only when the complete positional
    // count matches a known FISSION game_vars.h enum. Never guess for custom data.
    for (FissionGvarEntry& entry : _entries) {
        if (!entry.vanilla) {
            continue;
        }
        if (const auto symbol = fissionVanillaGvarName(entry.index, _vanillaCount)) {
            entry.symbol = std::string(*symbol);
        }
    }

    std::unordered_map<int, std::size_t> occupied;
    const auto listFiles = modGvarFiles(files);
    report.modFilesScanned = listFiles.size();

    for (const auto& path : listFiles) {
        const std::string modName = modNameFromFilename(path.filename().string());
        if (modName.empty()) {
            continue;
        }

        const auto bytes = files.readRawBytes(path);
        if (!bytes) {
            continue;
        }

        const std::string text = normalizeLineEndings(
            std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
        const auto lines = readLineChunks(text, kModReadBufferSize);
        for (const std::string_view line : lines) {
            ParsedModGvar parsed;
            if (!parseModGvarLine(line, parsed)) {
                if (!isIgnoredModLine(line)) {
                    ++report.malformedModEntries;
                }
                continue;
            }
            ++report.modEntriesScanned;

            const int index = static_cast<int>(makeGvarIndex(modName, parsed.symbol));
            const auto existing = occupied.find(index);
            if (existing != occupied.end()) {
                const FissionGvarEntry& winner = _entries[existing->second];
                report.collisions.push_back({
                    index,
                    winner.modName,
                    winner.symbol,
                    modName,
                    parsed.symbol,
                    winner.sourcePath,
                    path,
                });
                continue;
            }

            FissionGvarEntry entry;
            entry.index = index;
            entry.modName = modName;
            entry.symbol = std::move(parsed.symbol);
            entry.defaultValue = parsed.defaultValue;
            entry.sourcePath = path;
            occupied.emplace(index, _entries.size());
            _entries.push_back(std::move(entry));
        }
    }

    std::sort(_entries.begin(), _entries.end(), [](const auto& left, const auto& right) {
        return left.index < right.index;
    });
    _byIndex.reserve(_entries.size());
    for (std::size_t i = 0; i < _entries.size(); ++i) {
        _byIndex.emplace(_entries[i].index, i);
    }

    report.entriesLoaded = _entries.size();
    return report;
}

const FissionGvarEntry* FissionGvarRegistry::findByIndex(int index) const noexcept
{
    const auto it = _byIndex.find(index);
    return it == _byIndex.end() ? nullptr : &_entries[it->second];
}

const FissionGvarEntry* FissionGvarRegistry::findByName(
    std::string_view modName,
    std::string_view symbol) const noexcept
{
    for (const auto& entry : _entries) {
        if (!entry.vanilla
            && equalsAsciiCaseInsensitive(entry.modName, modName)
            && equalsAsciiCaseInsensitive(entry.symbol, symbol)) {
            return &entry;
        }
    }
    return nullptr;
}

const std::vector<FissionGvarEntry>& FissionGvarRegistry::entries() const noexcept
{
    return _entries;
}

int FissionGvarRegistry::vanillaCount() const noexcept
{
    return _vanillaCount;
}

void FissionGvarRegistry::clear() noexcept
{
    _entries.clear();
    _byIndex.clear();
    _vanillaCount = 0;
}

} // namespace geck::fission
