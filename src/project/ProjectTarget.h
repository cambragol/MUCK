#pragma once

#include <span>
#include <string_view>

namespace geck::project {

/// Underlying game data family. Fallout Sonora and Fallout Nevada use the
/// Fallout 2 data family but remain distinct target profiles.
enum class GameId {
    Fallout1,
    Fallout2,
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
/// FISSION targets create independently loadable mods. The original Fallout 2
/// and Fallout2CE targets create total-conversion packages, not independent mods.
struct TargetProfile {
    TargetProfileId id;
    std::string_view key;
    std::string_view displayName;
    GameId game;
    RuntimeId runtime;
    PackageKind packageKind;
    bool supportsFissionRegistries;
    bool supportsIndependentMods;
    std::span<const std::string_view> workspaceDirectories;
};

/// All target profiles currently supported by MUCK, in stable UI presentation order.
[[nodiscard]] std::span<const TargetProfile> targetProfiles() noexcept;

/// Return the profile for an ID, or nullptr if the ID is not supported.
[[nodiscard]] const TargetProfile* findTargetProfile(TargetProfileId id) noexcept;

/// Return the profile for its stable descriptor key, or nullptr if unsupported.
[[nodiscard]] const TargetProfile* findTargetProfile(std::string_view key) noexcept;

} // namespace geck::project
