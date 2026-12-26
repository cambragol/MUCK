#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

struct FissionPartyMemberEntry {
    int sectionIndex = -1;
    std::string sectionName;
    int pid = 0;
    uint32_t stableId = 0; // Zero for vanilla entries; mod entries use makePartyMemberStableId().
    bool vanilla = false;
    std::string modName;
    std::filesystem::path sourcePath;

    std::vector<std::string> areaAttackModes;
    std::vector<std::string> attackWho;
    std::vector<std::string> bestWeapons;
    std::vector<std::string> chemUse;
    std::vector<std::string> distances;
    std::vector<std::string> runAwayModes;
    std::vector<std::string> dispositions;

    bool hasLevelUpEvery = false;
    int levelUpEvery = 0;
    bool hasLevelMinimum = false;
    int levelMinimum = 0;
    std::vector<int> levelPids; // FISSION stores at most PARTY_MEMBER_MAX_LEVEL (6).
};

struct FissionPartyMemberCollision {
    enum class Kind {
        DuplicatePid,
        StableId,
    };

    Kind kind = Kind::DuplicatePid;
    int pid = 0;
    uint32_t stableId = 0;
    std::string existingModName;
    std::string existingSectionName;
    std::filesystem::path existingPath;
    std::string rejectedModName;
    std::string rejectedSectionName;
    std::filesystem::path rejectedPath;
};

struct FissionPartyRegistryReport {
    bool vanillaFileFound = false;
    std::filesystem::path vanillaFilePath = "party.txt";
    std::size_t vanillaEntriesLoaded = 0; // Includes section 0, which FISSION treats as a dummy entry for PID checks.
    std::size_t modFilesScanned = 0;
    std::size_t modSectionsScanned = 0;
    std::size_t modEntriesLoaded = 0;
    std::size_t duplicatePidsRejected = 0;
    std::size_t stableIdCollisions = 0;
    std::vector<FissionPartyMemberCollision> collisions;
    std::string error;
};

/**
 * Read-only view of FISSION's party.txt and party_<Mod>.txt companion definitions.
 *
 * Vanilla sections are consumed consecutively from [Party Member 0]. Mod files are
 * processed in the engine's final case-sensitive filename order, and sections are
 * consumed consecutively within each file. Mod PIDs are checked against vanilla
 * sections starting at index 1 (section 0 is deliberately excluded by FISSION),
 * then against previously accepted mod entries. Stable-ID collisions also keep
 * the first accepted definition; IDs are calculated by makePartyMemberStableId().
 */
class FissionPartyRegistry final {
public:
    [[nodiscard]] FissionPartyRegistryReport rebuild(const resource::DataFileSystem& files);
    void clear() noexcept;

    [[nodiscard]] const std::vector<FissionPartyMemberEntry>& entries() const noexcept;
    /// Resolve ordinary companion PIDs; dummy vanilla section 0 is excluded and accepted mod entries take precedence.
    [[nodiscard]] const FissionPartyMemberEntry* findByPid(int pid) const noexcept;
    [[nodiscard]] const FissionPartyMemberEntry* findByStableId(uint32_t stableId) const noexcept;

private:
    std::vector<FissionPartyMemberEntry> _entries;
};

} // namespace geck::fission
