#include "FissionScriptRegistry.h"

#include "FissionIds.h"
#include "resource/DataFileSystem.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace geck::fission {
namespace {

constexpr int kScriptSlotCount = 4096;
constexpr std::size_t kScriptNameLimit = 13;

struct ParsedScriptLine {
    std::string name;
    int localVarsCount = 0;
    bool hasName = false;
    bool tooLong = false;
};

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

bool startsWithCaseInsensitive(std::string_view value, std::string_view prefix)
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

bool endsWithCaseInsensitive(std::string_view value, std::string_view suffix)
{
    if (value.size() < suffix.size()) {
        return false;
    }
    const std::size_t start = value.size() - suffix.size();
    return startsWithCaseInsensitive(value.substr(start), suffix);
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

bool isSimpleLanguageName(std::string_view language)
{
    if (language.empty() || language == "." || language == "..") {
        return false;
    }
    return language.find('/') == std::string_view::npos
        && language.find('\\') == std::string_view::npos;
}

std::string normalizedLanguage(std::string_view language)
{
    if (!isSimpleLanguageName(language)) {
        return "english";
    }
    return std::string(language);
}

ParsedScriptLine parseScriptLine(std::string_view line)
{
    ParsedScriptLine result;
    const std::size_t extension = line.find(".int");
    if (extension != std::string_view::npos) {
        if (extension > kScriptNameLimit) {
            result.tooLong = true;
            return result;
        }
        result.name.assign(line.substr(0, extension));
        result.hasName = !result.name.empty();
    }

    // FISSION only reads local_vars when the line also contains a '#'.
    if (line.find('#') != std::string_view::npos) {
        const std::size_t marker = line.find("local_vars=");
        if (marker != std::string_view::npos) {
            const std::string value(line.substr(marker + 11));
            result.localVarsCount = std::atoi(value.c_str());
        }
    }
    return result;
}

std::vector<std::filesystem::path> sortedModListPaths(const resource::DataFileSystem& files)
{
    std::vector<std::filesystem::path> candidates;
    for (const auto& listed : files.list("*")) {
        const auto path = relativeVfsPath(listed);
        if (path.parent_path().generic_string() != "scripts") {
            continue;
        }
        const std::string filename = path.filename().string();
        if (!startsWithCaseInsensitive(filename, "scripts_")
            || !endsWithCaseInsensitive(filename, ".lst")) {
            continue;
        }
        candidates.push_back(path);
    }

    // fileNameListInit removes case-insensitive duplicate filenames from the
    // mounted data sources. Reading the remaining virtual path then obtains the
    // file supplied by the highest-priority mounted layer.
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

    // scriptsLoadScriptsList() sorts the basenames again using strcmp after
    // fileNameListInit's case-insensitive ordering. Match that final order.
    std::sort(unique.begin(), unique.end(), [](const auto& left, const auto& right) {
        return left.filename().string() < right.filename().string();
    });
    return unique;
}

std::string modNameFromListPath(const std::filesystem::path& path)
{
    const std::string filename = path.filename().string();
    constexpr std::string_view prefix = "scripts_";
    if (!startsWithCaseInsensitive(filename, prefix) || !endsWithCaseInsensitive(filename, ".lst")) {
        return {};
    }
    const std::size_t length = filename.size() - prefix.size() - 4;
    if (length == 0) {
        return {};
    }
    return filename.substr(prefix.size(), length);
}

std::filesystem::path chooseProgramPath(
    const resource::DataFileSystem& files,
    std::string_view name,
    std::string_view language)
{
    if (!language.empty()) {
        const auto localized = std::filesystem::path("scripts") / language / (std::string(name) + ".int");
        if (files.exists(localized)) {
            return localized;
        }
    }
    return std::filesystem::path("scripts") / (std::string(name) + ".int");
}

std::filesystem::path chooseVanillaListPath(
    const resource::DataFileSystem& files,
    std::string_view language)
{
    if (!language.empty()) {
        const auto localized = std::filesystem::path("scripts") / language / "scripts.lst";
        if (files.exists(localized)) {
            return localized;
        }
    }
    return "scripts/scripts.lst";
}

} // namespace

FissionScriptRegistryReport FissionScriptRegistry::rebuild(
    const resource::DataFileSystem& files,
    std::string_view language)
{
    clear();
    FissionScriptRegistryReport report;
    const std::string lang = normalizedLanguage(language);

    report.vanillaListPath = chooseVanillaListPath(files, lang);
    const auto baseContents = files.readRawBytes(report.vanillaListPath);
    if (!baseContents) {
        report.error = "FISSION scripts.lst was not found in the localized or default scripts directory";
        return report;
    }
    report.vanillaListFound = true;

    // FISSION increments the vanilla script count once for every line read,
    // including blank/comment-only lines. Those lines still reserve an index.
    std::string baseText(baseContents->begin(), baseContents->end());
    std::vector<FissionScriptEntry> slots(kScriptSlotCount);
    std::vector<bool> occupied(kScriptSlotCount, false);

    std::size_t start = 0;
    while (start < baseText.size()) {
        const std::size_t newline = baseText.find('\n', start);
        const std::size_t end = newline == std::string::npos ? baseText.size() : newline;
        std::string_view line(baseText.data() + start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }

        if (report.vanillaScriptCount >= kScriptSlotCount) {
            report.vanillaListValid = false;
            report.error = "FISSION scripts.lst exceeds the 4096-entry script table";
            clear();
            return report;
        }

        const ParsedScriptLine parsed = parseScriptLine(line);
        if (parsed.tooLong) {
            ++report.malformedEntries;
            report.vanillaListValid = false;
            report.error = "FISSION scripts.lst contains a script name longer than 13 characters";
            clear();
            return report;
        }

        const int index = report.vanillaScriptCount++;
        if (parsed.hasName) {
            FissionScriptEntry entry;
            entry.index = index;
            entry.name = parsed.name;
            entry.localVarsCount = parsed.localVarsCount;
            entry.vanilla = true;
            entry.listPath = report.vanillaListPath;
            entry.programPath = chooseProgramPath(files, entry.name, lang);
            entry.programAvailable = files.exists(entry.programPath);
            if (!entry.programAvailable) {
                ++report.missingProgramFiles;
            }
            slots[static_cast<std::size_t>(index)] = std::move(entry);
            occupied[static_cast<std::size_t>(index)] = true;
        }

        if (newline == std::string::npos) {
            break;
        }
        start = newline + 1;
    }

    if (report.vanillaScriptCount >= kScriptSlotCount) {
        // FISSION's modulo range for mod scripts would be zero-sized.
        report.error = "FISSION has no remaining script slots for mod scripts";
    } else {
        const auto modLists = sortedModListPaths(files);
        for (const auto& listPath : modLists) {
            ++report.modListFilesScanned;
            const auto contents = files.readRawBytes(listPath);
            if (!contents) {
                ++report.malformedEntries;
                continue;
            }

            const std::string modName = modNameFromListPath(listPath);
            const std::string text(contents->begin(), contents->end());
            std::size_t lineStart = 0;
            bool stopThisList = false;
            while (lineStart < text.size() && !stopThisList) {
                const std::size_t newline = text.find('\n', lineStart);
                const std::size_t end = newline == std::string::npos ? text.size() : newline;
                std::string_view line(text.data() + lineStart, end - lineStart);
                if (!line.empty() && line.back() == '\r') {
                    line.remove_suffix(1);
                }

                const ParsedScriptLine parsed = parseScriptLine(line);
                if (parsed.tooLong) {
                    ++report.malformedEntries;
                    break; // FISSION stops processing this supplementary list file.
                }
                if (parsed.hasName) {
                    ++report.modEntriesScanned;
                    const int index = makeScriptIndex(parsed.name, report.vanillaScriptCount);
                    const std::size_t slot = static_cast<std::size_t>(index);
                    if (occupied[slot]) {
                        const FissionScriptEntry& existing = slots[slot];
                        report.collisions.push_back({
                            index,
                            existing.name,
                            existing.modName,
                            parsed.name,
                            modName,
                            existing.listPath,
                            listPath,
                        });
                        // FISSION reports the collision and refuses the later script.
                    } else {
                        FissionScriptEntry entry;
                        entry.index = index;
                        entry.name = parsed.name;
                        entry.localVarsCount = parsed.localVarsCount;
                        entry.vanilla = false;
                        entry.modName = modName;
                        entry.listPath = listPath;
                        entry.programPath = chooseProgramPath(files, entry.name, lang);
                        entry.programAvailable = files.exists(entry.programPath);
                        if (!entry.programAvailable) {
                            ++report.missingProgramFiles;
                        }
                        slots[slot] = std::move(entry);
                        occupied[slot] = true;
                    }
                }

                if (newline == std::string::npos) {
                    break;
                }
                lineStart = newline + 1;
            }
        }
    }

    _vanillaScriptCount = report.vanillaScriptCount;
    for (int index = 0; index < kScriptSlotCount; ++index) {
        if (occupied[static_cast<std::size_t>(index)]) {
            _entries.push_back(std::move(slots[static_cast<std::size_t>(index)]));
        }
    }
    report.entriesLoaded = _entries.size();
    return report;
}

const FissionScriptEntry* FissionScriptRegistry::findByIndex(int index) const noexcept
{
    const auto it = std::lower_bound(_entries.begin(), _entries.end(), index,
        [](const FissionScriptEntry& entry, int value) { return entry.index < value; });
    return it != _entries.end() && it->index == index ? &*it : nullptr;
}

const FissionScriptEntry* FissionScriptRegistry::findByName(std::string_view name) const noexcept
{
    const auto it = std::find_if(_entries.begin(), _entries.end(), [name](const FissionScriptEntry& entry) {
        return equalsAsciiCaseInsensitive(entry.name, name);
    });
    return it != _entries.end() ? &*it : nullptr;
}

const std::vector<FissionScriptEntry>& FissionScriptRegistry::entries() const noexcept
{
    return _entries;
}

int FissionScriptRegistry::vanillaScriptCount() const noexcept
{
    return _vanillaScriptCount;
}

void FissionScriptRegistry::clear() noexcept
{
    _entries.clear();
    _vanillaScriptCount = 0;
}

} // namespace geck::fission
