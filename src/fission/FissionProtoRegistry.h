#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "format/pro/Pro.h"

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

struct FissionProtoOverrides {
    std::optional<int> fid;
    std::optional<int> inventoryFid;
    std::optional<int> aiPacket;
    std::optional<int> script;
    std::optional<int> maleFid;
    std::optional<int> femaleFid;
};

struct FissionProtoEntry {
    uint32_t pid = 0;
    Pro::OBJECT_TYPE type = Pro::OBJECT_TYPE::ITEM;
    std::string modName;
    std::string protoName;
    std::filesystem::path listPath;
    std::filesystem::path protoPath;
    int messageOffset = 0;
    FissionProtoOverrides overrides;
};

struct FissionProtoCollision {
    uint32_t pid = 0;
    std::string existingModName;
    std::string existingProtoName;
    std::string rejectedModName;
    std::string rejectedProtoName;
};

struct FissionProtoRegistryReport {
    std::size_t listFilesScanned = 0;
    std::size_t entriesLoaded = 0;
    std::size_t missingProtoFiles = 0;
    std::size_t unreadableListFiles = 0;
    std::vector<FissionProtoCollision> collisions;
};

/**
 * Read-only index of the mod prototypes visible in a FISSION-compatible data VFS.
 *
 * FISSION discovers mod lists at proto/<type>/<type>_<modName>.lst. Each non-comment
 * list entry names a .pro file in the same directory; the runtime PID is generated
 * from modName:protoName, not read from the .pro header.
 */
class FissionProtoRegistry final {
public:
    /// Rebuild the registry from the currently mounted data paths.
    /// The scan order mirrors FISSION: item, critter, scenery, wall, tile, misc;
    /// list files are processed in mounted-source order, with case-insensitive
    /// filename order within each source.
    [[nodiscard]] FissionProtoRegistryReport rebuild(const resource::DataFileSystem& files);

    [[nodiscard]] const FissionProtoEntry* findByPid(uint32_t pid) const noexcept;
    [[nodiscard]] const FissionProtoEntry* findByName(
        std::string_view modName,
        std::string_view protoName,
        Pro::OBJECT_TYPE type) const noexcept;

    [[nodiscard]] const std::vector<FissionProtoEntry>& entries() const noexcept;
    void clear() noexcept;

private:
    std::vector<FissionProtoEntry> _entries;
    std::unordered_map<uint32_t, std::size_t> _byPid;
};

} // namespace geck::fission
