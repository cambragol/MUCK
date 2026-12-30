#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

struct FissionScriptEntry {
    int index = -1; // 0-based scripts.lst program index; the SID type lives in a separate high byte.
    std::string name; // Script basename without .int; FISSION limits this to 13 characters.
    int localVarsCount = 0;
    bool vanilla = false;
    std::string modName; // Informational suffix from scripts_<modName>.lst; not part of the hash.
    std::filesystem::path listPath;
    std::filesystem::path programPath; // Localized .int if present, otherwise scripts/<name>.int.
    bool programAvailable = false;
};

struct FissionScriptCollision {
    int index = -1;
    std::string existingName;
    std::string existingModName;
    std::string rejectedName;
    std::string rejectedModName;
    std::filesystem::path existingListPath;
    std::filesystem::path rejectedListPath;
};

struct FissionScriptRegistryReport {
    bool vanillaListFound = false;
    bool vanillaListValid = true;
    std::filesystem::path vanillaListPath;
    int vanillaScriptCount = 0; // Physical records read, including unnamed/reserved lines.
    std::size_t modListFilesScanned = 0;
    std::size_t modEntriesScanned = 0;
    std::size_t entriesLoaded = 0;
    std::size_t missingProgramFiles = 0;
    std::size_t malformedEntries = 0;
    std::vector<FissionScriptCollision> collisions;
    std::string error;
};

/**
 * Read-only representation of FISSION's scripts.lst and scripts_<mod>.lst loading.
 *
 * Vanilla script indices are their zero-based line positions in scripts.lst. Mod
 * script indices use makeScriptIndex(name, vanillaCount). FISSION processes
 * scripts_<mod>.lst files in mounted-source order. A repeated script name replaces
 * its metadata at the same stable index; a different name colliding at that index
 * is rejected rather than reassigned.
 * Compiled .int programs remain opaque resources and are resolved by their shared
 * scripts/<name>.int path (localized path first, then the default path).
 */
class FissionScriptRegistry final {
public:
    [[nodiscard]] FissionScriptRegistryReport rebuild(
        const resource::DataFileSystem& files,
        std::string_view language = "english");

    [[nodiscard]] const FissionScriptEntry* findByIndex(int index) const noexcept;
    [[nodiscard]] const FissionScriptEntry* findByName(std::string_view name) const noexcept;
    [[nodiscard]] const std::vector<FissionScriptEntry>& entries() const noexcept;
    [[nodiscard]] int vanillaScriptCount() const noexcept;
    void clear() noexcept;

private:
    std::vector<FissionScriptEntry> _entries;
    int _vanillaScriptCount = 0;
};

} // namespace geck::fission
