#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

enum class FissionGameVersion {
    Fallout1,
    Fallout2,
};

inline constexpr std::size_t FISSION_ELEVATOR_LEVEL_MAX = 4;
inline constexpr std::size_t FISSION_AUTOMATIC_ELEVATOR_MAX = 32;

struct FissionElevatorLevel {
    char key = '\0';
    std::string mapLookupName;
    int mapIndex = -1;
    int elevation = 0;
    int tile = -1;
    int gaugePosition = 0;
    bool hasGaugePosition = false;
};

struct FissionElevatorEntry {
    int id = -1;
    int legacyId = -1;
    std::string name;
    int backgroundFrmId = -1;
    int panelFrmId = -1;
    int levelCount = 0;
    std::array<FissionElevatorLevel, FISSION_ELEVATOR_LEVEL_MAX> levels{};

    // FISSION seeds these IDs from its compiled-in Fallout 1/2 tables. The
    // editor mirrors those values so LegacyId overrides have a real target.
    bool vanilla = false;
    bool hardcodedDefinition = false;
    bool modAdded = false;
    bool modOverridden = false;
    std::string modName;
    std::string sectionName;
    std::string lastOverrideMod;
    std::string lastOverrideSection;
    std::filesystem::path sourcePath;
};

struct FissionAutomaticElevatorAppearance {
    std::string artworkName;
    // Raw configured interface art IDs. The engine validates these against
    // intrface.lst and the actual FRM before applying them at runtime.
    std::array<int, 3> backgroundFrmIds { -1, -1, -1 };
    std::array<int, 3> panelFrmIds { -1, -1, -1 };
    std::filesystem::path sourcePath;
};

struct FissionElevatorCollision {
    int id = -1;
    std::string existingModName;
    std::string existingSectionName;
    std::string replacingModName;
    std::string replacingSectionName;
    std::filesystem::path existingPath;
    std::filesystem::path replacingPath;
};

struct FissionElevatorRegistryReport {
    bool vanillaFileFound = false;
    std::filesystem::path vanillaFilePath;
    std::size_t hardcodedElevatorsSeeded = 0;
    std::size_t vanillaSectionsScanned = 0;
    std::size_t vanillaDefinitionsLoaded = 0;
    std::size_t modFilesScanned = 0;
    std::size_t modSectionsScanned = 0;
    std::size_t modElevatorsAdded = 0;
    std::size_t modOverridesApplied = 0;
    std::size_t automaticSectionsLoaded = 0;
    std::size_t malformedSections = 0;
    std::size_t missingOverrideTargets = 0;
    std::size_t unreadableModFiles = 0;
    std::size_t idReplacements = 0;
    std::vector<FissionElevatorCollision> collisions;
    std::string error;
};

/// Read-only representation of FISSION's hardcoded and configured elevators.
/// Explicit definitions and overrides follow elevator.cc. Legacy sfall
/// elevator.ini remains a separate, settings-selected compatibility input.
class FissionElevatorRegistry final {
public:
    [[nodiscard]] FissionElevatorRegistryReport rebuild(
        const resource::DataFileSystem& files,
        FissionGameVersion version = FissionGameVersion::Fallout2);

    [[nodiscard]] const FissionElevatorEntry* findById(int id) const noexcept;
    [[nodiscard]] const FissionElevatorEntry* findByName(
        std::string_view modName,
        std::string_view sectionName) const;
    [[nodiscard]] const std::vector<FissionElevatorEntry>& entries() const noexcept;
    [[nodiscard]] const std::vector<FissionAutomaticElevatorAppearance>& automaticAppearances() const noexcept;
    [[nodiscard]] FissionGameVersion gameVersion() const noexcept;
    void clear() noexcept;

private:
    void rebuildIndexes();

    FissionGameVersion _gameVersion = FissionGameVersion::Fallout2;
    std::vector<FissionElevatorEntry> _entries;
    std::vector<FissionAutomaticElevatorAppearance> _automaticAppearances;
    std::unordered_map<int, std::size_t> _byId;
    std::unordered_map<std::string, std::size_t> _byName;
};

} // namespace geck::fission
