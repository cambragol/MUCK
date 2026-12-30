#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "format/pro/Pro.h"
#include "FissionIds.h"

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

// FISSION keeps different message lists for these systems. MAP includes both
// map-name and area-name blocks, just as gMapMessageList does in FISSION.
enum class FissionMessageList : uint8_t {
    MAP = 0,
    PROTO_ITEM,
    PROTO_CRITTER,
    PROTO_SCENERY,
    PROTO_WALL,
    PROTO_TILE,
    PROTO_MISC,
    PIPBOY,
    QUESTS,
    COMBAT_AI,
    WORLD_MAP,
    COUNT,
};

struct FissionMessageEntry {
    int id = 0;                    // Final runtime message ID, after block-base addition.
    int offset = 0;                // Number stored in the source .msg file.
    MessageBlockType blockType = MessageBlockType::PROTO;
    uint32_t blockBaseId = 0;
    std::string modName;
    std::string blockKey;
    std::string audio;
    std::string text;
    std::filesystem::path messagePath;
    std::filesystem::path sourceMount;
    std::string sourceLabel;
};

struct FissionMessageCollision {
    FissionMessageList list = FissionMessageList::MAP;
    int id = 0;
    std::filesystem::path previousPath;
    std::string previousModName;
    std::filesystem::path replacementPath;
    std::string replacementModName;
};

struct FissionMessageRegistryReport {
    std::size_t messageFilesScanned = 0;
    std::size_t messageFilesLoaded = 0;
    std::size_t messagesLoaded = 0;
    std::size_t missingMessageFiles = 0;
    std::size_t malformedMessageLines = 0;
    std::vector<FissionMessageCollision> collisions;
};

/**
 * Read-only registry for FISSION's mod message blocks.
 *
 * Message IDs are calculated with makeMessageBlockBaseId(); they are never
 * reassigned. Files which produce the same final ID replace the previous
 * entry, matching FISSION's MessageList behaviour. Discovery and processing
 * order follows FISSION's mounted-source enumeration; filenames are ordered
 * only within each mounted source.
 *
 * The source currently loads prototype, map/area, Pip-Boy, quest, combat-AI
 * and world-map mod message files. MOD_BLOCK_COMBAT is defined in FISSION's
 * allocator but has no corresponding active mod-message loader in the source
 * snapshot, so it is deliberately not guessed here.
 */
class FissionMessageRegistry final {
public:
    [[nodiscard]] FissionMessageRegistryReport rebuild(
        const resource::DataFileSystem& files,
        std::string_view language = "english");

    [[nodiscard]] std::optional<FissionMessageEntry> find(
        FissionMessageList list, int id) const;
    [[nodiscard]] std::vector<FissionMessageEntry> entries(FissionMessageList list) const;
    [[nodiscard]] bool hasLoadedFile(
        FissionMessageList list, const std::filesystem::path& path) const;

    void clear();

private:
    using MessageMap = std::map<int, FissionMessageEntry>;
    std::vector<MessageMap> _messages = std::vector<MessageMap>(static_cast<std::size_t>(FissionMessageList::COUNT));
    std::vector<std::pair<FissionMessageList, std::filesystem::path>> _loadedFiles;
    mutable std::mutex _mutex;
};

[[nodiscard]] std::optional<FissionMessageList> fissionProtoMessageList(Pro::OBJECT_TYPE type) noexcept;
[[nodiscard]] std::string_view fissionMessageListName(FissionMessageList list) noexcept;

} // namespace geck::fission
