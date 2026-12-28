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

constexpr std::array<TargetProfile, 6> kTargetProfiles{{
    {
        TargetProfileId::FissionFallout1,
        "fission-fallout1",
        "FISSION - Fallout 1",
        GameId::Fallout1,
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
        GameId::Fallout2,
        RuntimeId::Fission,
        PackageKind::FissionMod,
        true,
        true,
        kFissionWorkspaceDirectories,
    },
    // Sonora and Nevada are distinct base-game targets running under FISSION.
    // They use Fallout 2's data family but can receive independent FISSION mods.
    {
        TargetProfileId::FissionSonora,
        "fission-sonora",
        "FISSION - Fallout Sonora",
        GameId::Fallout2,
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
        GameId::Fallout2,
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
        GameId::Fallout2,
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
        GameId::Fallout2,
        RuntimeId::Fallout2CE,
        PackageKind::TotalConversion,
        false,
        false,
        kWorkspaceDirectories,
    },
}};

} // namespace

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
