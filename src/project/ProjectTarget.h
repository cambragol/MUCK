#pragma once

#include <span>
#include <string_view>

namespace geck::project {

/// Underlying engine/data family. Fallout Sonora and Fallout Nevada use Fallout 2's
/// data family, but they remain distinct base-game identities for project validation.
enum class GameId {
    Fallout1,
    Fallout2,
};

/// Actual game whose installation supplies a project's base resources.
enum class TargetGameId {
    Fallout1,
    Fallout2,
    FalloutSonora,
    FalloutNevada,
};

struct TargetGame {
    TargetGameId id;
    std::string_view key;
    std::string_view displayName;
};

enum class RuntimeId {
    Fission,
    Fallout2,
    Fallout2CE,
};

enum class PackageKind {
    FissionMod,
    TotalConversion,
};

enum class TargetProfileId {
    FissionFallout1,
    FissionFallout2,
    FissionSonora,
    FissionNevada,
    Fallout2,
    Fallout2CE,
};

/// A supported game/runtime combination and the kind of package it can produce.
/// `game` describes the shared engine/data family. `baseGame` and `sourceGameKey`
/// identify the actual game installation and numeric-resource namespace respectively.
/// FISSION Sonora/Nevada profiles therefore do not collapse into generic Fallout 2.
struct TargetProfile {
    TargetProfileId id;
    std::string_view key;
    std::string_view displayName;
    std::string_view sourceGameKey;
    GameId game;
    TargetGameId baseGame;
    RuntimeId runtime;
    PackageKind packageKind;
    bool supportsFissionRegistries;
    bool supportsIndependentMods;
    std::span<const std::string_view> workspaceDirectories;
};

/// Actual game identities supported as project base installations.
[[nodiscard]] std::span<const TargetGame> targetGames() noexcept;

/// Return a target game by ID/key, or nullptr when unsupported.
[[nodiscard]] const TargetGame* findTargetGame(TargetGameId id) noexcept;
[[nodiscard]] const TargetGame* findTargetGame(std::string_view key) noexcept;

/// All target profiles currently supported by MUCK, in stable UI presentation order.
[[nodiscard]] std::span<const TargetProfile> targetProfiles() noexcept;

/// Return the profile for an ID, or nullptr if the ID is not supported.
[[nodiscard]] const TargetProfile* findTargetProfile(TargetProfileId id) noexcept;

/// Return the profile for its stable descriptor key, or nullptr if unsupported.
[[nodiscard]] const TargetProfile* findTargetProfile(std::string_view key) noexcept;

} // namespace geck::project
