#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

class FissionMessageRegistry;

struct FissionQuestEntry {
    int slot = 0;
    int location = 0;
    int descriptionMessageId = 0;
    int gvar = 0;
    int displayThreshold = 0;
    int completedThreshold = 0;
    int modOffset = 0;
    bool vanilla = false;
    std::string modName;
    std::filesystem::path sourcePath;
    std::filesystem::path sourceMount;
    std::string sourceLabel;
};

struct FissionHolodiskEntry {
    int gvar = 0;
    int nameMessageId = 0;
    int descriptionMessageId = 0;
    bool vanilla = false;
    std::string modName;
    std::string blockKey;
    std::filesystem::path sourcePath;
    std::filesystem::path messagePath;
    std::filesystem::path sourceMount;
    std::string sourceLabel;
};

struct FissionQuestCollision {
    int slot = 0;
    std::string existingModName;
    std::string rejectedModName;
    int existingOffset = 0;
    int rejectedOffset = 0;
};

struct FissionPipboyRegistryReport {
    bool vanillaQuestFileFound = false;
    bool vanillaHolodiskFileFound = false;
    std::size_t vanillaQuestsLoaded = 0;
    std::size_t modQuestFilesScanned = 0;
    std::size_t modQuestEntriesScanned = 0;
    std::size_t modQuestEntriesLoaded = 0;
    std::size_t questCollisions = 0;
    std::size_t malformedQuestLines = 0;
    std::size_t vanillaHolodisksLoaded = 0;
    std::size_t modHolodiskFilesScanned = 0;
    std::size_t modHolodiskEntriesScanned = 0;
    std::size_t modHolodisksLoaded = 0;
    std::size_t missingHolodiskMessageFiles = 0;
    std::size_t invalidHolodiskMessageFiles = 0;
    std::size_t malformedHolodiskLines = 0;
    std::vector<FissionQuestCollision> collisions;
    std::string error;
};

/**
 * Read-only registry for FISSION Pip-Boy quest and holodisk metadata.
 *
 * Quests use fixed vanilla slots (0-199) and hashed mod slots (200-999).
 * Holodisks are an ordered list: vanilla entries first, followed by mod-file
 * entries in mounted-source order, with case-insensitive filename order within
 * each source. Their message blocks are loaded by FissionMessageRegistry and
 * are not parsed or allocated here.
 */
class FissionPipboyRegistry final {
public:
    [[nodiscard]] FissionPipboyRegistryReport rebuild(
        const resource::DataFileSystem& files,
        const FissionMessageRegistry& messages,
        std::string_view language = "english");

    [[nodiscard]] std::optional<FissionQuestEntry> findQuest(int slot) const;
    [[nodiscard]] std::vector<FissionQuestEntry> quests() const;
    [[nodiscard]] std::vector<FissionHolodiskEntry> holodisks() const;

    void clear();

private:
    std::map<int, FissionQuestEntry> _quests;
    std::vector<FissionHolodiskEntry> _holodisks;
    mutable std::mutex _mutex;
};

} // namespace geck::fission
