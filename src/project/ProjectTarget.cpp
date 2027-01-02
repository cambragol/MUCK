#include "project/ProjectTarget.h"

#include <array>

namespace geck::project {
namespace {

constexpr std::array<std::string_view, 6> kWorkspaceDirectories{{
    "art",
    "data",
    "maps",
    "scripts",
    "sound",
    "text",
}};

constexpr std::array<std::string_view, 7> kFissionWorkspaceDirectories{{
    "art",
    "data",
    "MAPS",
    "proto",
    "scripts",
    "sound",
    "text",
}};

constexpr std::array<TargetGame, 4> kTargetGames{{
    { TargetGameId::Fallout1, "fallout1", "Fallout 1" },
    { TargetGameId::Fallout2, "fallout2", "Fallout 2" },
    { TargetGameId::FalloutSonora, "sonora", "Fallout Sonora" },
    { TargetGameId::FalloutNevada, "nevada", "Fallout Nevada" },
}};

constexpr std::array<TargetProfile, 6> kTargetProfiles{{
    {
        TargetProfileId::FissionFallout1,
        "fission-fallout1",
        "FISSION - Fallout 1",
        "fallout1",
        GameId::Fallout1,
        TargetGameId::Fallout1,
        RuntimeId::Fission,
        PackageKind::FissionMod,
        true,
        true,
        kFissionWorkspaceDirectories,
    },
    {
        TargetProfileId::FissionFallout2,
        "fission-fallout2",
        "FISSION - Fallout 2",
        "fallout2",
        GameId::Fallout2,
        TargetGameId::Fallout2,
        RuntimeId::Fission,
        PackageKind::FissionMod,
        true,
        true,
        kFissionWorkspaceDirectories,
    },
    // Sonora and Nevada use Fallout 2's engine/data family but are distinct base games.
    {
        TargetProfileId::FissionSonora,
        "fission-sonora",
        "FISSION - Fallout Sonora",
        "sonora",
        GameId::Fallout2,
        TargetGameId::FalloutSonora,
        RuntimeId::Fission,
        PackageKind::FissionMod,
        true,
        true,
        kFissionWorkspaceDirectories,
    },
    {
        TargetProfileId::FissionNevada,
        "fission-nevada",
        "FISSION - Fallout Nevada",
        "nevada",
        GameId::Fallout2,
        TargetGameId::FalloutNevada,
        RuntimeId::Fission,
        PackageKind::FissionMod,
        true,
        true,
        kFissionWorkspaceDirectories,
    },
    {
        TargetProfileId::Fallout2,
        "fallout2",
        "Fallout 2 - Total Conversion",
        "fallout2",
        GameId::Fallout2,
        TargetGameId::Fallout2,
        RuntimeId::Fallout2,
        PackageKind::TotalConversion,
        false,
        false,
        kWorkspaceDirectories,
    },
    {
        TargetProfileId::Fallout2CE,
        "fallout2-ce",
        "Fallout 2 CE - Total Conversion",
        "fallout2",
        GameId::Fallout2,
        TargetGameId::Fallout2,
        RuntimeId::Fallout2CE,
        PackageKind::TotalConversion,
        false,
        false,
        kWorkspaceDirectories,
    },
}};

} // namespace

std::span<const TargetGame> targetGames() noexcept
{
    return kTargetGames;
}

const TargetGame* findTargetGame(TargetGameId id) noexcept
{
    for (const TargetGame& game : kTargetGames) {
        if (game.id == id) {
            return &game;
        }
    }
    return nullptr;
}

const TargetGame* findTargetGame(std::string_view key) noexcept
{
    for (const TargetGame& game : kTargetGames) {
        if (game.key == key) {
            return &game;
        }
    }
    return nullptr;
}

std::span<const TargetProfile> targetProfiles() noexcept
{
    return kTargetProfiles;
}

const TargetProfile* findTargetProfile(TargetProfileId id) noexcept
{
    for (const TargetProfile& profile : kTargetProfiles) {
        if (profile.id == id) {
            return &profile;
        }
    }
    return nullptr;
}

const TargetProfile* findTargetProfile(std::string_view key) noexcept
{
    for (const TargetProfile& profile : kTargetProfiles) {
        if (profile.key == key) {
            return &profile;
        }
    }
    return nullptr;
}

} // namespace geck::project
