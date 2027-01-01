#include "FissionAiRegistry.h"

#include "FissionIds.h"
#include "reader/IniParser.h"
#include "resource/DataFileSystem.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace geck::fission {
namespace {

constexpr int kMaxPacketNum = MOD_PACKET_BASE + MOD_PACKET_COUNT;
constexpr std::size_t kModNameBufferSize = 64;

constexpr std::array<std::string_view, 34> kRequiredFields = {
    "max_dist",
    "min_to_hit",
    "min_hp",
    "aggression",
    "secondary_freq",
    "called_freq",
    "font",
    "color",
    "outline_color",
    "chance",
    "run_start",
    "run_end",
    "move_start",
    "move_end",
    "attack_start",
    "attack_end",
    "miss_start",
    "miss_end",
    "hit_head_start",
    "hit_head_end",
    "hit_left_arm_start",
    "hit_left_arm_end",
    "hit_right_arm_start",
    "hit_right_arm_end",
    "hit_torso_start",
    "hit_torso_end",
    "hit_right_leg_start",
    "hit_right_leg_end",
    "hit_left_leg_start",
    "hit_left_leg_end",
    "hit_eyes_start",
    "hit_eyes_end",
    "hit_groin_start",
    "hit_groin_end",
};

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
    // FISSION's configGetInt() uses strtol(..., base=0). A present but
    // non-numeric value is still considered present and converts to zero.
    return static_cast<int>(std::strtol(value.c_str(), nullptr, 0));
}

bool hasRequiredFields(const ParsedSection& section, bool vanilla)
{
    if (vanilla && section.fields.find("packet_num") == section.fields.end()) {
        return false;
    }
    return std::all_of(kRequiredFields.begin(), kRequiredFields.end(), [&](std::string_view key) {
        return section.fields.find(std::string(key)) != section.fields.end();
    });
}

std::string modNameFromFilename(std::string_view filename)
{
    constexpr std::string_view prefix = "ai_";
    if (filename.size() <= prefix.size() + 4
        || filename.substr(0, prefix.size()) != prefix
        || filename.substr(filename.size() - 4) != ".txt") {
        return {};
    }

    const std::string_view suffix = filename.substr(prefix.size());
    const std::size_t dot = suffix.find('.');
    if (dot == std::string_view::npos || dot == 0) {
        return {};
    }
    return std::string(suffix.substr(0, std::min(dot, kModNameBufferSize - 1)));
}

struct ModAiFile {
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

bool isPreferredFile(const ModAiFile& candidate, const ModAiFile& current)
{
    if (candidate.mountOrder != current.mountOrder) {
        return candidate.mountOrder > current.mountOrder;
    }
    // The loose data directory is mounted as the VFS root. DATs retain the
    // internal "data/" prefix, so prefer the corresponding layout for a tie.
    const bool candidateMatches = candidate.sourceKind == resource::MountedSourceInfo::Kind::Directory
        ? !candidate.path.has_parent_path()
        : candidate.path.has_parent_path();
    const bool currentMatches = current.sourceKind == resource::MountedSourceInfo::Kind::Directory
        ? !current.path.has_parent_path()
        : current.path.has_parent_path();
    if (candidateMatches != currentMatches) {
        return candidateMatches;
    }
    return candidate.path.generic_string() < current.path.generic_string();
}

std::vector<ModAiFile> findModAiFiles(const resource::DataFileSystem& files)
{
    const auto mounts = files.mounts();
    std::unordered_map<std::string, ModAiFile> byFilename;

    for (const auto& listed : files.list("*")) {
        const std::string relative = relativeVfsPath(listed);
        const std::filesystem::path path(relative);
        const std::string filename = path.filename().string();

        // FISSION searches data/ai_*.txt. MUCK also mounts a loose data
        // directory as its VFS root, so both root and data/ layouts occur.
        const bool expectedParent = !path.has_parent_path()
            || (path.parent_path() == std::filesystem::path("data"));
        if (!expectedParent || filename.size() <= 7
            || filename.compare(0, 3, "ai_") != 0
            || filename.compare(filename.size() - 4, 4, ".txt") != 0) {
            continue;
        }

        const auto source = files.sourceInfo(path);
        ModAiFile candidate;
        candidate.path = path;
        candidate.filename = filename;
        candidate.mountOrder = mountOrderFor(source, mounts);
        if (source) {
            candidate.sourceKind = source->kind;
        }

        const std::string key = lowerAscii(filename);
        const auto existing = byFilename.find(key);
        if (existing == byFilename.end() || isPreferredFile(candidate, existing->second)) {
            byFilename[key] = std::move(candidate);
        }
    }

    std::vector<ModAiFile> result;
    result.reserve(byFilename.size());
    for (auto& [name, file] : byFilename) {
        (void)name;
        result.push_back(std::move(file));
    }

    // FISSION enumerates AI files from lower to higher mounted-source
    // priority. Within one source, xlistInitInLoadOrder sorts paths
    // case-insensitively; it never sorts across sources.
    std::sort(result.begin(), result.end(), [](const ModAiFile& left, const ModAiFile& right) {
        if (left.mountOrder != right.mountOrder) {
            return left.mountOrder < right.mountOrder;
        }
        const std::string leftPath = lowerAscii(left.path.generic_string());
        const std::string rightPath = lowerAscii(right.path.generic_string());
        if (leftPath != rightPath) {
            return leftPath < rightPath;
        }
        return left.path.generic_string() < right.path.generic_string();
    });
    return result;
}

void applyPacketFields(AiPacket& packet, const ParsedSection& section)
{
    const auto field = [&](std::string_view key) -> const std::string* {
        const auto it = section.fields.find(std::string(key));
        return it == section.fields.end() ? nullptr : &it->second;
    };

    if (const auto* value = field("aggression")) {
        packet.aggression = configInt(*value);
    }
    if (const auto* value = field("secondary_freq")) {
        packet.secondaryFreq = configInt(*value);
    }
    if (const auto* value = field("disposition")) {
        packet.disposition = *value;
    }
    if (const auto* value = field("run_away_mode")) {
        packet.runAwayMode = *value;
    }
    if (const auto* value = field("area_attack_mode")) {
        packet.areaAttackMode = *value;
    }
    if (const auto* value = field("best_weapon")) {
        packet.bestWeapon = *value;
    }
    if (const auto* value = field("distance")) {
        packet.distance = *value;
    }
}

} // namespace

FissionAiRegistryReport FissionAiRegistry::rebuild(const resource::DataFileSystem& files)
{
    clear();
    FissionAiRegistryReport report;
    std::unordered_map<int, std::size_t> usedPacketNums;

    std::optional<std::vector<uint8_t>> vanillaBytes;
    for (const std::filesystem::path& path : { std::filesystem::path("data/ai.txt"), std::filesystem::path("ai.txt") }) {
        vanillaBytes = files.readRawBytes(path);
        if (vanillaBytes) {
            report.vanillaFilePath = path;
            break;
        }
    }
    if (!vanillaBytes) {
        report.error = "FISSION vanilla data/ai.txt was not found in the mounted data files";
        return report;
    }
    report.vanillaFileFound = true;

    const std::string vanillaText(vanillaBytes->begin(), vanillaBytes->end());
    const ParsedSections vanillaSections = parseSections(vanillaText);
    report.vanillaSectionsScanned = vanillaSections.size();

    const auto processSection = [&](const ParsedSection& section,
                                    bool vanilla,
                                    const std::string& modName,
                                    const std::filesystem::path& sourcePath,
                                    uint32_t messageBlockBaseId) {
        int packetNum = -1;
        if (vanilla) {
            const auto packetNumField = section.fields.find("packet_num");
            if (packetNumField == section.fields.end()) {
                ++report.malformedSections;
                return;
            }
            packetNum = configInt(packetNumField->second);
        } else {
            packetNum = makeCombatAiPacketNumber(modName, section.name);
        }

        if (packetNum < 0 || packetNum >= kMaxPacketNum) {
            ++report.malformedSections;
            return;
        }

        const auto existing = usedPacketNums.find(packetNum);
        if (existing != usedPacketNums.end()) {
            const FissionAiPacketEntry& winner = _entries[existing->second];
            report.collisions.push_back({
                packetNum,
                winner.packet.name,
                winner.modName,
                section.name,
                modName,
                winner.sourcePath,
                sourcePath,
            });
            return;
        }

        if (!hasRequiredFields(section, vanilla)) {
            ++report.malformedSections;
            return;
        }

        FissionAiPacketEntry entry;
        entry.packet.packetNum = packetNum;
        entry.packet.name = section.name;
        entry.fields = section.fields;
        applyPacketFields(entry.packet, section);
        entry.modName = modName;
        entry.vanilla = vanilla;
        entry.messageBlockBaseId = messageBlockBaseId;
        entry.sourcePath = sourcePath;

        usedPacketNums.emplace(packetNum, _entries.size());
        _byPacketNum.emplace(packetNum, _entries.size());
        _byName.emplace(nameKey(modName, section.name), _entries.size());
        _entries.push_back(std::move(entry));
        ++report.entriesLoaded;
        if (vanilla) {
            ++report.vanillaPacketsLoaded;
        } else {
            ++report.modPacketsLoaded;
        }
    };

    // Config's dictionary stores section keys case-insensitively and iterates
    // them in case-insensitive sorted order. parseSections preserves that order.
    for (const auto& [key, section] : vanillaSections) {
        (void)key;
        processSection(section, true, {}, report.vanillaFilePath, 0);
    }

    const std::vector<ModAiFile> modFiles = findModAiFiles(files);
    for (const ModAiFile& file : modFiles) {
        ++report.modFilesScanned;
        const std::string modName = modNameFromFilename(file.filename);
        if (modName.empty()) {
            ++report.invalidModFiles;
            continue;
        }

        const auto bytes = files.readRawBytes(file.path);
        if (!bytes) {
            ++report.unreadableModFiles;
            continue;
        }

        const uint32_t messageBlockBaseId = makeMessageBlockBaseId(
            MessageBlockType::COMBAT_AI, modName, "combatai");
        if (messageBlockBaseId == 0) {
            ++report.invalidModFiles;
            continue;
        }

        const std::string contents(bytes->begin(), bytes->end());
        const ParsedSections sections = parseSections(contents);
        report.modSectionsScanned += sections.size();
        for (const auto& [key, section] : sections) {
            (void)key;
            processSection(section, false, modName, file.path, messageBlockBaseId);
        }
    }

    return report;
}

const FissionAiPacketEntry* FissionAiRegistry::findByPacketNum(int packetNum) const noexcept
{
    const auto it = _byPacketNum.find(packetNum);
    return it == _byPacketNum.end() ? nullptr : &_entries[it->second];
}

const FissionAiPacketEntry* FissionAiRegistry::findByName(
    std::string_view modName,
    std::string_view sectionName) const
{
    const auto it = _byName.find(nameKey(modName, sectionName));
    return it == _byName.end() ? nullptr : &_entries[it->second];
}

const std::vector<FissionAiPacketEntry>& FissionAiRegistry::entries() const noexcept
{
    return _entries;
}

void FissionAiRegistry::clear() noexcept
{
    _entries.clear();
    _byPacketNum.clear();
    _byName.clear();
}

} // namespace geck::fission
