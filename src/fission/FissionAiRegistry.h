#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "format/ai/AiPacket.h"

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

struct FissionAiPacketEntry {
    AiPacket packet;
    // Preserve the complete source section so project-authored packets can be
    // cloned without losing animation, display, or engine-specific settings.
    std::map<std::string, std::string> fields;
    std::string modName; // Empty for vanilla entries.
    bool vanilla = false;
    uint32_t messageBlockBaseId = 0; // Zero for vanilla packets.
    std::filesystem::path sourcePath;
};

struct FissionAiCollision {
    int packetNum = -1;
    std::string existingName;
    std::string existingModName;
    std::string rejectedName;
    std::string rejectedModName;
    std::filesystem::path existingPath;
    std::filesystem::path rejectedPath;
};

struct FissionAiRegistryReport {
    bool vanillaFileFound = false;
    std::filesystem::path vanillaFilePath;
    std::size_t vanillaSectionsScanned = 0;
    std::size_t vanillaPacketsLoaded = 0;
    std::size_t modFilesScanned = 0;
    std::size_t modSectionsScanned = 0;
    std::size_t modPacketsLoaded = 0;
    std::size_t entriesLoaded = 0;
    std::size_t malformedSections = 0;
    std::size_t unreadableModFiles = 0;
    std::size_t invalidModFiles = 0;
    std::vector<FissionAiCollision> collisions;
    std::string error;
};

/// Read-only representation of FISSION's vanilla and mod combat AI packets.
/// Vanilla packet numbers come from packet_num; mod packet numbers are generated
/// from ai_<mod>.txt filenames and section names. Processing order and collision
/// handling match combat_ai.cc's aiInit/processAiConfig implementation.
class FissionAiRegistry final {
public:
    [[nodiscard]] FissionAiRegistryReport rebuild(const resource::DataFileSystem& files);

    [[nodiscard]] const FissionAiPacketEntry* findByPacketNum(int packetNum) const noexcept;
    [[nodiscard]] const FissionAiPacketEntry* findByName(
        std::string_view modName,
        std::string_view sectionName) const;
    [[nodiscard]] const std::vector<FissionAiPacketEntry>& entries() const noexcept;
    void clear() noexcept;

private:
    std::vector<FissionAiPacketEntry> _entries;
    std::unordered_map<int, std::size_t> _byPacketNum;
    std::unordered_map<std::string, std::size_t> _byName;
};

} // namespace geck::fission
