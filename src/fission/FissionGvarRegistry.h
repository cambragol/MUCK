#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

struct FissionGvarEntry {
    int index = -1;
    std::string modName;
    std::string symbol; // Empty for vanilla entries: FISSION loads only their values and positions.
    int defaultValue = 0;
    bool vanilla = false;
    std::filesystem::path sourcePath;
};

struct FissionGvarCollision {
    int index = -1;
    std::string existingModName;
    std::string existingSymbol;
    std::string rejectedModName;
    std::string rejectedSymbol;
    std::filesystem::path existingPath;
    std::filesystem::path rejectedPath;
};

struct FissionGvarRegistryReport {
    bool vanillaFileFound = false;
    bool vanillaSectionFound = false;
    int vanillaCount = 0;
    std::size_t modFilesScanned = 0;
    std::size_t modEntriesScanned = 0;
    std::size_t entriesLoaded = 0;
    std::size_t malformedModEntries = 0;
    std::vector<FissionGvarCollision> collisions;
    std::string error;
};

/**
 * Read-only representation of FISSION's vanilla and mod GVAR assignments.
 *
 * Vanilla entries retain their positional indices from vault13.gam's
 * GAME_GLOBAL_VARS section. Mod entries use makeGvarIndex(modName, symbol),
 * with filename-sorted processing and first-definition-wins collision handling.
 * The registry records defaults and identities only; it does not emulate the
 * game's mutable global-variable array or save-game state.
 */
class FissionGvarRegistry final {
public:
    [[nodiscard]] FissionGvarRegistryReport rebuild(const resource::DataFileSystem& files);

    [[nodiscard]] const FissionGvarEntry* findByIndex(int index) const noexcept;
    [[nodiscard]] const FissionGvarEntry* findByName(
        std::string_view modName,
        std::string_view symbol) const noexcept;
    [[nodiscard]] const std::vector<FissionGvarEntry>& entries() const noexcept;
    [[nodiscard]] int vanillaCount() const noexcept;
    void clear() noexcept;

private:
    std::vector<FissionGvarEntry> _entries;
    std::unordered_map<int, std::size_t> _byIndex;
    int _vanillaCount = 0;
};

} // namespace geck::fission
