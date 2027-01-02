#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <cstddef>
#include <exception>
#include <initializer_list>

#include "format/map/Map.h"
#include "pattern/Pattern.h"
#include "resource/GameResources.h"
#include "resource/MapCompleteness.h"
#include "project/ProjectDescriptor.h"
#include "project/ProjectTarget.h"

namespace geck::pattern {

enum class ProjectPatternCompatibilityStatus {
    Compatible,
    UnknownOrigin,
    DifferentSourceGame,
    MissingProjectDependency,
    InvalidOriginMetadata,
};

struct ProjectPatternCompatibility {
    ProjectPatternCompatibilityStatus status = ProjectPatternCompatibilityStatus::UnknownOrigin;
    std::string message;

    [[nodiscard]] bool compatible() const noexcept {
        return status == ProjectPatternCompatibilityStatus::Compatible;
    }
};

namespace detail {

inline bool sameIdentifier(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) return false;
    return std::equal(left.begin(), left.end(), right.begin(), [](unsigned char a, unsigned char b) {
        if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b - 'A' + 'a');
        return a == b;
    });
}

} // namespace detail

/// Decide whether a stamp's numeric resource references belong to the active project target.
/// Resource existence is checked separately against the project's effective GameResources set.
/// A source mod must be the current project or a declared dependency; matching numeric IDs alone
/// are never treated as proof of compatibility.
inline ProjectPatternCompatibility checkProjectPatternCompatibility(
    const Pattern& pattern, const project::ProjectDescriptor& descriptor) {
    if (!pattern.origin || pattern.origin->sourceGameKey.empty()) {
        return { ProjectPatternCompatibilityStatus::UnknownOrigin,
            "This stamp has no source-game metadata. Its numeric IDs cannot be safely interpreted for this project." };
    }

    const PatternOrigin& origin = *pattern.origin;
    const bool hasProjectId = !origin.sourceProjectId.empty();
    const bool hasProjectName = !origin.sourceProjectInternalName.empty();
    if (hasProjectId != hasProjectName) {
        return { ProjectPatternCompatibilityStatus::InvalidOriginMetadata,
            "This stamp has incomplete project provenance. Its source project identity cannot be verified." };
    }
    if (!origin.sourceTargetProfileKey.empty()) {
        const project::TargetProfile* sourceTarget = project::findTargetProfile(origin.sourceTargetProfileKey);
        if (sourceTarget == nullptr || !detail::sameIdentifier(sourceTarget->sourceGameKey, origin.sourceGameKey)) {
            return { ProjectPatternCompatibilityStatus::InvalidOriginMetadata,
                "This stamp's source target profile is unknown or conflicts with its declared source game." };
        }
    }

    const project::TargetProfile* target = project::findTargetProfile(descriptor.target);
    if (target == nullptr || !detail::sameIdentifier(origin.sourceGameKey, target->sourceGameKey)) {
        const std::string targetName = target == nullptr ? "the active target" : std::string(target->displayName);
        return { ProjectPatternCompatibilityStatus::DifferentSourceGame,
            "This stamp was authored for '" + origin.sourceGameKey
                + "', not " + targetName + ". It is a reference stamp, not directly placeable." };
    }

    const std::string& sourceMod = origin.sourceProjectInternalName;
    if (!sourceMod.empty()) {
        const bool sameProjectName = detail::sameIdentifier(sourceMod, descriptor.internalName);
        const bool sameProjectId = detail::sameIdentifier(origin.sourceProjectId, descriptor.projectId);
        if (sameProjectName && sameProjectId) {
            return { ProjectPatternCompatibilityStatus::Compatible, {} };
        }
        const bool dependency = std::any_of(descriptor.dependencies.begin(), descriptor.dependencies.end(),
            [&sourceMod](const std::string& name) { return detail::sameIdentifier(name, sourceMod); });
        if (!sameProjectName && dependency) {
            return { ProjectPatternCompatibilityStatus::Compatible, {} };
        }
        const std::string message = sameProjectName
            ? std::string("This stamp was authored in a different project workspace with the same mod name. ")
                + "Its project identity does not match the active project."
            : "This stamp uses resources from project mod '" + sourceMod
                + "', which is neither this project nor one of its declared dependencies.";
        return { ProjectPatternCompatibilityStatus::MissingProjectDependency, message };
    }

    return { ProjectPatternCompatibilityStatus::Compatible, {} };
}

/// Count unresolved prototype, object-art and tile references against the exact effective
/// resource set used by a project (Project + Target & Dependencies). A zero result is required
/// before a project stamp may be placed or registered for script use.
inline std::size_t unavailableProjectPatternReferences(
    const Pattern& pattern, resource::GameResources& resources) {
    std::size_t missing = 0;
    for (const PatternVariant& variant : pattern.variants) {
        for (const PatternObject& object : variant.objects) {
            try {
                if (resources.loadPro(object.proPid) == nullptr) {
                    ++missing;
                }
            } catch (const std::exception&) {
                ++missing;
            }
            if (!resource::objectArtDraws(resources, object.frmPid)) {
                ++missing;
            }
        }
        for (const auto* layer : { &variant.floor, &variant.roof }) {
            for (const PatternTile& tile : *layer) {
                if (tile.tileId != Map::EMPTY_TILE && !resource::tileDraws(resources, tile.tileId)) {
                    ++missing;
                }
            }
        }
    }
    return missing;
}

} // namespace geck::pattern
