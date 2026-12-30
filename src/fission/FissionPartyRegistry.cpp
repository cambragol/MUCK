#include "FissionPartyRegistry.h"

#include "FissionIds.h"
#include "FissionRegistryUtils.h"
#include "reader/IniParser.h"
#include "reader/TextParsing.h"
#include "resource/DataFileSystem.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace geck::fission {
namespace {

using ConfigSections = std::map<std::string, std::map<std::string, std::string>>;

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

std::filesystem::path relativeVfsPath(const std::filesystem::path& path)
{
    std::string value = path.generic_string();
    std::replace(value.begin(), value.end(), '\\', '/');
    while (!value.empty() && value.front() == '/') {
        value.erase(value.begin());
    }
    return std::filesystem::path(value).lexically_normal();
}

ConfigSections parseConfig(std::string_view contents)
{
    ConfigSections sections;
    std::string currentSection;
    std::istringstream input{ std::string(contents) };
    ini::parse(input,
        [&currentSection, &sections](const std::string& section) {
            currentSection = lowerAscii(section);
            sections.try_emplace(currentSection);
        },
        [&currentSection, &sections](const std::string& key, const std::string& value) {
            if (!currentSection.empty()) {
                sections[currentSection][key] = value;
            }
        });
    return sections;
}

const std::map<std::string, std::string>* findPartySection(
    const ConfigSections& sections,
    int sectionIndex)
{
    const std::string name = "party member " + std::to_string(sectionIndex);
    const auto it = sections.find(name);
    return it == sections.end() ? nullptr : &it->second;
}

bool getInt(
    const std::map<std::string, std::string>& fields,
    std::string_view key,
    int& value)
{
    const auto it = fields.find(std::string(key));
    if (it == fields.end()) {
        return false;
    }
    value = static_cast<int>(std::strtol(it->second.c_str(), nullptr, 0));
    return true;
}

int configInt(const std::string& value)
{
    return static_cast<int>(std::strtol(value.c_str(), nullptr, 0));
}

std::vector<std::string> parseStringList(
    const std::map<std::string, std::string>& fields,
    std::string_view key)
{
    const auto it = fields.find(std::string(key));
    if (it == fields.end()) {
        return {};
    }

    // Match strParseStrFromList(): comma-separated tokens, lowercase each
    // token, and skip leading ASCII spaces (but do not trim token tails).
    std::vector<std::string> values;
    std::size_t start = 0;
    while (start < it->second.size()) {
        while (start < it->second.size() && it->second[start] == ' ') {
            ++start;
        }
        const std::size_t end = it->second.find(',', start);
        const std::size_t stop = end == std::string::npos ? it->second.size() : end;
        if (stop > start) {
            values.push_back(lowerAscii(std::string_view(it->second).substr(start, stop - start)));
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return values;
}

std::vector<int> parseLevelPids(const std::map<std::string, std::string>& fields)
{
    std::vector<int> values;
    const auto it = fields.find("level_pids");
    if (it == fields.end()) {
        return values;
    }

    // Match strParseInt(): an empty comma-delimited token converts to zero,
    // and the runtime stores no more than PARTY_MEMBER_MAX_LEVEL (6) PIDs.
    std::size_t start = 0;
    while (start < it->second.size() && values.size() < 6) {
        while (start < it->second.size() && it->second[start] == ' ') {
            ++start;
        }
        const std::size_t end = it->second.find(',', start);
        const std::size_t stop = end == std::string::npos ? it->second.size() : end;
        const std::string token = it->second.substr(start, stop - start);
        values.push_back(std::atoi(token.c_str()));
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return values;
}

FissionPartyMemberEntry parseEntry(
    const std::map<std::string, std::string>& fields,
    int sectionIndex,
    int pid,
    bool vanilla,
    std::string modName,
    const std::filesystem::path& sourcePath)
{
    FissionPartyMemberEntry entry;
    entry.sectionIndex = sectionIndex;
    entry.sectionName = "Party Member " + std::to_string(sectionIndex);
    entry.pid = pid;
    entry.vanilla = vanilla;
    entry.modName = std::move(modName);
    entry.sourcePath = sourcePath;
    if (!entry.vanilla) {
        entry.overrideModName = entry.modName;
        entry.overrideSourcePath = sourcePath;
    }

    if (!entry.vanilla) {
        entry.stableId = makePartyMemberStableId(entry.modName, entry.sectionName);
    }

    entry.areaAttackModes = parseStringList(fields, "area_attack_mode");
    entry.attackWho = parseStringList(fields, "attack_who");
    entry.bestWeapons = parseStringList(fields, "best_weapon");
    entry.chemUse = parseStringList(fields, "chem_use");
    entry.distances = parseStringList(fields, "distance");
    entry.runAwayModes = parseStringList(fields, "run_away_mode");
    entry.dispositions = parseStringList(fields, "disposition");

    const auto levelUp = fields.find("level_up_every");
    if (levelUp != fields.end()) {
        entry.hasLevelUpEvery = true;
        entry.levelUpEvery = configInt(levelUp->second);

        const auto levelMinimum = fields.find("level_minimum");
        if (levelMinimum != fields.end()) {
            entry.hasLevelMinimum = true;
            entry.levelMinimum = configInt(levelMinimum->second);
        }
        entry.levelPids = parseLevelPids(fields);
    }

    return entry;
}

bool hasPrefix(std::string_view value, std::string_view prefix) noexcept
{
    return value.size() >= prefix.size()
        && value.substr(0, prefix.size()) == prefix;
}

std::vector<std::filesystem::path> partyModPaths(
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
        if (!hasPrefix(filename, "party_") || filename.size() <= 10
            || lowerAscii(filename.substr(filename.size() - 4)) != ".txt") {
            continue;
        }
        candidates.push_back(path);
    }

    return orderPathsByMountPriority(files, candidates);
}

std::string modNameFromPartyFile(const std::filesystem::path& path)
{
    const std::string filename = path.filename().string();
    constexpr std::string_view prefix = "party_";
    if (!hasPrefix(filename, prefix)) {
        return {};
    }

    const std::size_t dot = filename.find('.', prefix.size());
    if (dot == std::string::npos || dot == prefix.size()) {
        return {};
    }

    // FISSION copies the filename component into char modName[64].
    const std::size_t length = std::min<std::size_t>(dot - prefix.size(), 63);
    return filename.substr(prefix.size(), length);
}

void replacePartyMemberDescription(
    FissionPartyMemberEntry& existing,
    const FissionPartyMemberEntry& replacement)
{
    existing.areaAttackModes = replacement.areaAttackModes;
    existing.attackWho = replacement.attackWho;
    existing.bestWeapons = replacement.bestWeapons;
    existing.chemUse = replacement.chemUse;
    existing.distances = replacement.distances;
    existing.runAwayModes = replacement.runAwayModes;
    existing.dispositions = replacement.dispositions;
    existing.hasLevelUpEvery = replacement.hasLevelUpEvery;
    existing.levelUpEvery = replacement.levelUpEvery;
    existing.hasLevelMinimum = replacement.hasLevelMinimum;
    existing.levelMinimum = replacement.levelMinimum;
    existing.levelPids = replacement.levelPids;

    // Keep the original registry slot and save identity. The mod name and
    // source path are part of the stable-ID provenance; track the winning
    // description source separately.
    existing.overrideModName = replacement.modName;
    existing.overrideSourcePath = replacement.sourcePath;
}

bool hasStableIdCollision(
    const std::vector<FissionPartyMemberEntry>& entries,
    uint32_t stableId,
    const FissionPartyMemberEntry*& existing)
{
    for (const auto& entry : entries) {
        if (entry.vanilla || entry.stableId != stableId) {
            continue;
        }
        existing = &entry;
        return true;
    }
    return false;
}

} // namespace

FissionPartyRegistryReport FissionPartyRegistry::rebuild(const resource::DataFileSystem& files)
{
    clear();
    FissionPartyRegistryReport report;

    // DataFileSystem normally exposes the game data directory as its root, but
    // test and mod data trees may be mounted one level higher. Resolve both
    // layouts while keeping mod discovery beside the selected base file.
    auto vanillaBytes = files.readRawBytes(report.vanillaFilePath);
    if (!vanillaBytes) {
        report.vanillaFilePath = std::filesystem::path("data") / "party.txt";
        vanillaBytes = files.readRawBytes(report.vanillaFilePath);
    }
    if (!vanillaBytes) {
        report.error = "FISSION party.txt was not found in the mounted data paths";
        return report;
    }
    report.vanillaFileFound = true;

    const std::string vanillaContents(vanillaBytes->begin(), vanillaBytes->end());
    const ConfigSections vanillaSections = parseConfig(vanillaContents);
    for (int sectionIndex = 0;; ++sectionIndex) {
        const auto* fields = findPartySection(vanillaSections, sectionIndex);
        if (fields == nullptr) {
            break;
        }
        int pid = 0;
        if (!getInt(*fields, "party_member_pid", pid)) {
            break;
        }
        _entries.push_back(parseEntry(*fields, sectionIndex, pid, true, {}, report.vanillaFilePath));
        ++report.vanillaEntriesLoaded;
    }

    for (const auto& modPath : partyModPaths(files, report.vanillaFilePath.parent_path())) {
        ++report.modFilesScanned;
        const std::string modName = modNameFromPartyFile(modPath);
        if (modName.empty()) {
            continue;
        }

        const auto modBytes = files.readRawBytes(modPath);
        if (!modBytes) {
            continue;
        }
        const std::string modContents(modBytes->begin(), modBytes->end());
        const ConfigSections modSections = parseConfig(modContents);

        for (int sectionIndex = 0;; ++sectionIndex) {
            const auto* fields = findPartySection(modSections, sectionIndex);
            if (fields == nullptr) {
                break;
            }
            int pid = 0;
            if (!getInt(*fields, "party_member_pid", pid)) {
                break;
            }
            ++report.modSectionsScanned;

            FissionPartyMemberEntry candidate = parseEntry(
                *fields, sectionIndex, pid, false, modName, modPath);

            auto vanillaMatch = std::find_if(_entries.begin(), _entries.end(), [pid](const auto& entry) {
                return entry.vanilla && entry.sectionIndex != 0 && entry.pid == pid;
            });
            if (vanillaMatch != _entries.end()) {
                replacePartyMemberDescription(*vanillaMatch, candidate);
                ++report.vanillaPidOverrides;
                continue;
            }

            auto modMatch = std::find_if(_entries.begin(), _entries.end(), [pid](const auto& entry) {
                return !entry.vanilla && entry.pid == pid;
            });
            if (modMatch != _entries.end()) {
                replacePartyMemberDescription(*modMatch, candidate);
                ++report.modPidOverrides;
                continue;
            }

            const FissionPartyMemberEntry* existing = nullptr;
            if (hasStableIdCollision(_entries, candidate.stableId, existing)) {
                ++report.stableIdCollisions;
                report.collisions.push_back({
                    FissionPartyMemberCollision::Kind::StableId,
                    pid,
                    candidate.stableId,
                    existing->modName,
                    existing->sectionName,
                    existing->sourcePath,
                    candidate.modName,
                    candidate.sectionName,
                    candidate.sourcePath,
                });
                continue;
            }

            _entries.push_back(std::move(candidate));
            ++report.modEntriesLoaded;
        }
    }

    return report;
}

void FissionPartyRegistry::clear() noexcept
{
    _entries.clear();
}

const std::vector<FissionPartyMemberEntry>& FissionPartyRegistry::entries() const noexcept
{
    return _entries;
}

const FissionPartyMemberEntry* FissionPartyRegistry::findByPid(int pid) const noexcept
{
    // Section zero is FISSION's dummy vanilla entry and is deliberately excluded
    // from PID identity. A mod entry may legally reuse that PID, so prefer the
    // accepted mod entry before considering ordinary vanilla companions.
    const auto mod = std::find_if(_entries.begin(), _entries.end(), [pid](const auto& entry) {
        return !entry.vanilla && entry.pid == pid;
    });
    if (mod != _entries.end()) {
        return &*mod;
    }

    const auto vanilla = std::find_if(_entries.begin(), _entries.end(), [pid](const auto& entry) {
        return entry.vanilla && entry.sectionIndex != 0 && entry.pid == pid;
    });
    return vanilla == _entries.end() ? nullptr : &*vanilla;
}

const FissionPartyMemberEntry* FissionPartyRegistry::findByStableId(uint32_t stableId) const noexcept
{
    const auto it = std::find_if(_entries.begin(), _entries.end(), [stableId](const auto& entry) {
        return !entry.vanilla && entry.stableId == stableId;
    });
    return it == _entries.end() ? nullptr : &*it;
}

} // namespace geck::fission
