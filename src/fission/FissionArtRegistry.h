#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

enum class ArtType : uint8_t {
    ITEM = 0,
    CRITTER = 1,
    SCENERY = 2,
    WALL = 3,
    TILE = 4,
    MISC = 5,
    INTERFACE = 6,
    INVENTORY = 7,
    HEAD = 8,
    BACKGROUND = 9,
    SKILLDEX = 10,
};

struct FissionArtEntry {
    ArtType type = ArtType::ITEM;
    int index = 0;
    std::string assetName;      // Stored list token, truncated to FISSION's 31-byte slot.
    std::string assetBaseName;  // Basename used to calculate the stable index.
    std::filesystem::path sourceAssetPath;
    std::filesystem::path assetPath; // Resolved art path; PNG entries are registered but not yet decoded.
    std::filesystem::path listPath;
    std::filesystem::path sourceMount;
    std::string sourceLabel;
    // FISSION-specific metadata carried by art/heads/heads_<mod>.lst.
    // These fields remain unset/default for every other art category.
    int goodFidgetCount = 0;
    int neutralFidgetCount = 0;
    int badFidgetCount = 0;
    std::string npcScript;
    std::optional<int> backgroundGvarIndex;
    std::optional<int> staticBackgroundIndex;
};

struct FissionArtCollision {
    ArtType type = ArtType::ITEM;
    int index = 0;
    std::string previousAssetName;
    std::string previousListPath;
    std::string previousSource;
    std::string replacementAssetName;
    std::string replacementListPath;
    std::string replacementSource;
};

struct FissionArtRegistryReport {
    std::size_t listFilesScanned = 0;
    std::size_t entriesLoaded = 0;
    std::size_t remapDirectivesSkipped = 0;
    std::size_t unreadableListFiles = 0;
    std::vector<FissionArtCollision> collisions;
};

/**
 * Read-only index of FISSION's stable art slots.
 *
 * Mod art lists are read from art/<category>/fission.lst and
 * art/<category>/<category>_<mod>.lst. IDs are never changed to avoid
 * collisions: later mounted data layers replace earlier entries at the same
 * category/index, and every overwrite is reported.
 */
class FissionArtRegistry final {
public:
    [[nodiscard]] FissionArtRegistryReport rebuild(const resource::DataFileSystem& files);
    void clear();

    [[nodiscard]] std::optional<FissionArtEntry> findByIndex(ArtType type, int index) const;
    [[nodiscard]] std::optional<FissionArtEntry> findByPath(ArtType type, std::string_view path) const;
    [[nodiscard]] std::vector<FissionArtEntry> entriesForType(ArtType type) const;

private:
    using CategoryEntries = std::unordered_map<int, FissionArtEntry>;
    std::array<CategoryEntries, 11> _entries;
    mutable std::mutex _mutex;
};

[[nodiscard]] std::string_view artTypeName(ArtType type);

} // namespace geck::fission
