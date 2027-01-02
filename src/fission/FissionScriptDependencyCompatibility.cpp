#include "FissionScriptDependencyCompatibility.h"

#include "resource/GameResources.h"
#include "fission/FissionIds.h"
#include "format/ai/AiPacket.h"
#include "format/map/MapScript.h"
#include "format/pro/Pro.h"
#include "project/FissionProtoProject.h"
#include "project/FissionScriptProject.h"

#include <algorithm>
#include <deque>
#include <exception>
#include <filesystem>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace geck::fission {
namespace {

FissionScriptTargetDependency makeResult(
    const FissionScriptDependencyReference& reference,
    FissionScriptTargetStatus status,
    std::string detail,
    std::optional<std::int64_t> targetValue = std::nullopt)
{
    FissionScriptTargetDependency result;
    result.symbol = reference.symbol;
    result.kind = reference.kind;
    result.status = status;
    result.sourceValue = reference.numericValue.value_or(0);
    result.targetValue = targetValue;
    result.detail = std::move(detail);
    return result;
}

bool equalAsciiCaseInsensitive(std::string_view left, std::string_view right)
{
    if (left.size() != right.size()) {
        return false;
    }
    return std::equal(left.begin(), left.end(), right.begin(), [](char a, char b) {
        const auto lower = [](unsigned char value) {
            return value >= 'A' && value <= 'Z' ? static_cast<unsigned char>(value + ('a' - 'A')) : value;
        };
        return lower(static_cast<unsigned char>(a)) == lower(static_cast<unsigned char>(b));
    });
}

bool sameFissionProtoOverrides(
    const FissionProtoOverrides& left,
    const FissionProtoOverrides& right)
{
    return left.fid == right.fid
        && left.inventoryFid == right.inventoryFid
        && left.aiPacket == right.aiPacket
        && left.script == right.script
        && left.maleFid == right.maleFid
        && left.femaleFid == right.femaleFid;
}

std::optional<std::uint32_t> proposeTargetPrototypePid(
    std::string_view sourceProtoName,
    Pro::OBJECT_TYPE type,
    std::string_view targetModName,
    resource::GameResources& target,
    FissionScriptTargetStatus& proposalStatus,
    std::string& detail)
{
    if (targetModName.empty() || sourceProtoName.empty()) {
        proposalStatus = FissionScriptTargetStatus::Unverified;
        detail = "A target mod name or source prototype name is unavailable, so a FISSION mod PID cannot be proposed.";
        return std::nullopt;
    }

    const std::string protoName = project::makeFissionProtoName(sourceProtoName);

    // Refresh the registry for the currently mounted target before proposing a
    // name. GameResources may have built its cached registry before a target
    // project's loose prototype files were mounted or refreshed.
    const auto registryReport = target.rebuildFissionProtoRegistry();
    if (registryReport.unreadableListFiles != 0) {
        proposalStatus = FissionScriptTargetStatus::Unverified;
        detail = "The target FISSION prototype lists could not all be read; a collision-free name cannot be confirmed.";
        return std::nullopt;
    }

    const auto allEntries = target.fissionPrototypes();
    const auto existing = std::find_if(allEntries.begin(), allEntries.end(), [&](const auto& entry) {
        return equalAsciiCaseInsensitive(entry.modName, targetModName)
            && entry.type == type
            && equalAsciiCaseInsensitive(entry.protoName, protoName);
    });
    if (existing != allEntries.end()) {
        proposalStatus = FissionScriptTargetStatus::Unverified;
        detail = "The target project already has a prototype with the proposed name and type. Its PRO data must be compared and reviewed before reusing it.";
        return std::nullopt;
    }

    const std::uint32_t candidatePid = makeProtoPid(targetModName, protoName, type);
    const auto collision = std::find_if(allEntries.begin(), allEntries.end(), [candidatePid](const auto& entry) {
        return entry.pid == candidatePid;
    });
    if (collision != allEntries.end()) {
        proposalStatus = FissionScriptTargetStatus::Unverified;
        detail = "The deterministic target PID collides with an existing FISSION prototype. A distinct target prototype name must be chosen during the import review.";
        return std::nullopt;
    }

    detail = "The source PRO can be adopted into the target mod as '" + protoName
        + "' with a new FISSION PID. Its source vanilla-list slot must not be reused.";
    return candidatePid;
}

FissionScriptTargetDependency checkPrototype(
    const FissionScriptDependencyReference& reference,
    resource::GameResources& source,
    resource::GameResources& target,
    std::string_view targetModName)
{
    if (!reference.numericValue || *reference.numericValue < 0
        || static_cast<std::uint64_t>(*reference.numericValue) > std::numeric_limits<std::uint32_t>::max()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The prototype expression is not a valid 32-bit non-negative PID.");
    }

    const auto pid = static_cast<std::uint32_t>(*reference.numericValue);
    std::filesystem::path sourcePath;
    std::filesystem::path targetPath;
    std::string sourceProtoName;
    Pro::OBJECT_TYPE sourceType = Pro::typeOfPid(pid);

    if (isModProtoPid(pid)) {
        const auto sourceEntries = source.fissionPrototypes();
        const auto sourceEntry = std::find_if(sourceEntries.begin(), sourceEntries.end(), [pid](const auto& entry) {
            return entry.pid == pid;
        });
        if (sourceEntry == sourceEntries.end()) {
            return makeResult(reference, FissionScriptTargetStatus::Unverified,
                "The source mod PID is not present in the mounted FISSION prototype registry.");
        }
        sourcePath = sourceEntry->protoPath;
        sourceProtoName = sourceEntry->protoName;
        sourceType = sourceEntry->type;

        const auto sourceBytes = source.files().readRawBytes(sourcePath);
        if (!sourceBytes || sourceBytes->empty()) {
            return makeResult(reference, FissionScriptTargetStatus::Unverified,
                "The source mod PRO file could not be read for identity comparison.");
        }

        const auto sameSourceModEntries = target.fissionPrototypes(sourceEntry->modName);
        const auto sameSourceMod = std::find_if(sameSourceModEntries.begin(), sameSourceModEntries.end(), [&](const auto& entry) {
            return entry.type == sourceEntry->type
                && equalAsciiCaseInsensitive(entry.protoName, sourceEntry->protoName);
        });
        if (sameSourceMod != sameSourceModEntries.end()) {
            const auto targetBytes = target.files().readRawBytes(sameSourceMod->protoPath);
            const bool sameRuntimeSettings = sameSourceMod->messageOffset == sourceEntry->messageOffset
                && sameFissionProtoOverrides(sameSourceMod->overrides, sourceEntry->overrides);
            if (targetBytes && *targetBytes == *sourceBytes && sameRuntimeSettings) {
                const auto status = sameSourceMod->pid == pid
                    ? FissionScriptTargetStatus::Compatible : FissionScriptTargetStatus::Remappable;
                return makeResult(reference, status,
                    "The same source mod prototype identity, byte-identical PRO data, message allocation, and FISSION overrides exist in the target.",
                    sameSourceMod->pid);
            }
            if (equalAsciiCaseInsensitive(sourceEntry->modName, targetModName)) {
                return makeResult(reference, FissionScriptTargetStatus::Different,
                    "The target already registers this prototype name in the same mod namespace, but its PRO data, message allocation, or FISSION overrides differ.",
                    sameSourceMod->pid);
            }
        }
    } else {
        try {
            sourcePath = source.protoPath(pid);
        } catch (const std::exception& exception) {
            return makeResult(reference, FissionScriptTargetStatus::Unverified,
                "The source could not resolve this vanilla prototype PID: " + std::string(exception.what()));
        }
        sourceProtoName = sourcePath.stem().string();
        const auto sourceBytes = source.files().readRawBytes(sourcePath);
        if (!sourceBytes || sourceBytes->empty()) {
            return makeResult(reference, FissionScriptTargetStatus::Unverified,
                "The source vanilla PRO file could not be read at this PID.");
        }

        try {
            targetPath = target.protoPath(pid);
        } catch (const std::exception&) {
            targetPath.clear();
        }
        if (!targetPath.empty()) {
            const auto targetBytes = target.files().readRawBytes(targetPath);
            if (targetBytes && *targetBytes == *sourceBytes) {
                return makeResult(reference, FissionScriptTargetStatus::Compatible,
                    "The source and target resolve byte-identical PRO data at this vanilla PID.", pid);
            }
        }
    }

    if (targetModName.empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Different,
            "The target does not contain byte-identical PRO data at this PID, and no target mod namespace was supplied for a safe remap.",
            targetPath.empty() ? std::nullopt : std::optional<std::int64_t>(pid));
    }

    FissionScriptTargetStatus proposalStatus = FissionScriptTargetStatus::Remappable;
    std::string detail;
    const auto targetPid = proposeTargetPrototypePid(
        sourceProtoName, sourceType, targetModName, target, proposalStatus, detail);
    if (!targetPid) {
        return makeResult(reference, proposalStatus, std::move(detail));
    }
    return makeResult(reference, proposalStatus, std::move(detail), *targetPid);
}

FissionScriptTargetDependency checkGlobalVariable(
    const FissionScriptDependencyReference& reference,
    resource::GameResources& source,
    resource::GameResources& target,
    std::string_view targetModName,
    bool targetRegistryReady)
{
    if (!reference.numericValue || *reference.numericValue < 0
        || *reference.numericValue > std::numeric_limits<int>::max()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The GVAR expression is not a valid non-negative registry index.");
    }
    if (targetModName.empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "A target mod name is required to propose a project-owned FISSION GVAR mapping.");
    }
    if (!targetRegistryReady) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The target FISSION GVAR registry could not be fully loaded from vault13.gam. A collision-free target index cannot be proposed safely.");
    }

    const int sourceIndex = static_cast<int>(*reference.numericValue);
    std::string targetSymbol = reference.symbol;
    constexpr std::string_view prefix = "GVAR_";
    if (targetSymbol.size() >= prefix.size()
        && equalAsciiCaseInsensitive(std::string_view(targetSymbol).substr(0, prefix.size()), prefix)) {
        targetSymbol.erase(0, prefix.size());
    }
    if (targetSymbol.empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source GVAR symbol is empty after removing the SSL GVAR_ prefix.");
    }

    // The source header is the symbolic identity. FISSION's vanilla vault13.gam
    // registry stores positional slots and defaults, but does not retain symbols,
    // so source.fissionGvar() is useful only for recovering an initial value.
    const auto sourceEntry = source.fissionGvar(sourceIndex);
    const std::optional<int> sourceDefault = sourceEntry
        ? std::optional<int>(sourceEntry->defaultValue) : std::nullopt;

    if (const auto existing = target.fissionGvarByName(targetModName, targetSymbol)) {
        std::string detail = "Reuse the target mod GVAR '" + targetSymbol + "' at index "
            + std::to_string(existing->index) + ".";
        if (sourceDefault) {
            detail += " Source initial value: " + std::to_string(*sourceDefault) + ".";
            if (existing->defaultValue != *sourceDefault) {
                detail += " The target default differs and needs review.";
            }
        } else {
            detail += " The source initial value could not be recovered from the mounted vault13.gam; review the target default.";
        }
        auto status = existing->index == sourceIndex
            ? FissionScriptTargetStatus::Compatible : FissionScriptTargetStatus::Remappable;
        if (sourceDefault && existing->defaultValue != *sourceDefault) {
            status = FissionScriptTargetStatus::Unverified;
        }
        return makeResult(reference, status, std::move(detail), existing->index);
    }

    // Mod GVARs are deterministic hashes of targetModName:symbol in the range
    // 4096..8191. Probe suffixes if an existing mod claims the preferred slot.
    for (unsigned suffix = 0; suffix < 256; ++suffix) {
        std::string candidateSymbol = targetSymbol;
        if (suffix != 0) {
            candidateSymbol += "_MUCK_" + std::to_string(suffix);
        }
        const auto candidateIndex = static_cast<int>(makeGvarIndex(targetModName, candidateSymbol));
        const auto occupant = target.fissionGvar(candidateIndex);
        if (occupant) {
            if (!occupant->vanilla
                && equalAsciiCaseInsensitive(occupant->modName, targetModName)
                && equalAsciiCaseInsensitive(occupant->symbol, candidateSymbol)) {
                const auto existing = target.fissionGvar(candidateIndex);
                auto status = candidateIndex == sourceIndex
                    ? FissionScriptTargetStatus::Compatible : FissionScriptTargetStatus::Remappable;
                std::string detail = "Reuse the existing target mod GVAR '" + candidateSymbol + "'.";
                if (sourceDefault && existing && existing->defaultValue != *sourceDefault) {
                    status = FissionScriptTargetStatus::Unverified;
                    detail += " Its initial value differs from the source and needs review.";
                } else if (!sourceDefault) {
                    detail += " The source initial value is unavailable and the target default needs review.";
                }
                return makeResult(reference, status, std::move(detail), candidateIndex);
            }
            continue;
        }

        std::string detail = "Add '" + candidateSymbol + "' to data/gvar_"
            + std::string(targetModName) + ".txt";
        if (sourceDefault) {
            detail += " with source initial value " + std::to_string(*sourceDefault) + ".";
        } else {
            detail += "; the source initial value is unavailable, so the modder must choose a default before import (zero is only a suggestion, not an assumed value).";
        }
        detail += " The FISSION target index will be " + std::to_string(candidateIndex) + ".";
        return makeResult(reference, FissionScriptTargetStatus::Remappable,
            std::move(detail), candidateIndex);
    }

    return makeResult(reference, FissionScriptTargetStatus::Unverified,
        "No collision-free target mod GVAR slot was found after probing alternate symbols.");
}

FissionScriptTargetDependency checkMap(
    const FissionScriptDependencyReference& reference,
    resource::GameResources& source,
    resource::GameResources& target)
{
    if (!reference.numericValue || *reference.numericValue < 0
        || *reference.numericValue > std::numeric_limits<int>::max()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The MAP expression is not a valid non-negative map index.");
    }
    const auto sourceMap = source.fissionMap(static_cast<int>(*reference.numericValue));
    if (!sourceMap || sourceMap->lookupName.empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source MAP index has no resolvable lookup_name identity.");
    }
    const auto targetMap = target.fissionMapByLookupName(sourceMap->lookupName);
    if (!targetMap) {
        return makeResult(reference, FissionScriptTargetStatus::Missing,
            "The target has no map with source lookup_name '" + sourceMap->lookupName + "'.");
    }
    if (targetMap->mapFileName != sourceMap->mapFileName) {
        return makeResult(reference, FissionScriptTargetStatus::Different,
            "The target has the same lookup_name, but it points to a different map filename ('"
                + targetMap->mapFileName + "' instead of '" + sourceMap->mapFileName + "').",
            targetMap->index);
    }

    const auto mapResourcePath = [](const FissionMapEntry& entry) {
        std::string filename = entry.mapFileName;
        if (filename.size() < 4 || filename.substr(filename.size() - 4) != ".map") {
            filename += ".map";
        }
        return std::filesystem::path("maps") / filename;
    };
    const auto sourceMapBytes = source.files().readRawBytes(mapResourcePath(*sourceMap));
    if (!sourceMapBytes || sourceMapBytes->empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source map registry identity is known, but its MAP file could not be read for comparison.");
    }
    const auto targetMapBytes = target.files().readRawBytes(mapResourcePath(*targetMap));
    if (!targetMapBytes || targetMapBytes->empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Missing,
            "The target map registry identity exists, but its MAP file is missing or unreadable.", targetMap->index);
    }
    if (*sourceMapBytes != *targetMapBytes) {
        return makeResult(reference, FissionScriptTargetStatus::Different,
            "The target map has the same lookup_name and filename, but its MAP data differs from the source.",
            targetMap->index);
    }
    if (targetMap->index == sourceMap->index) {
        return makeResult(reference, FissionScriptTargetStatus::Compatible,
            "The target contains the same lookup_name, filename, and byte-identical MAP data at the same index.",
            targetMap->index);
    }
    return makeResult(reference, FissionScriptTargetStatus::Remappable,
        "The same lookup_name, filename, and byte-identical MAP data exist in the target at a different index.",
        targetMap->index);
}

FissionScriptTargetDependency checkScript(
    const FissionScriptDependencyReference& reference,
    resource::GameResources& source,
    resource::GameResources& target)
{
    if (!reference.numericValue || *reference.numericValue < 0
        || *reference.numericValue > std::numeric_limits<int>::max()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The SCRIPT expression is not a valid non-negative script index.");
    }
    const auto sourceScript = source.fissionScript(static_cast<int>(*reference.numericValue));
    if (!sourceScript || sourceScript->name.empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source script index has no resolved script-name identity.");
    }
    if (!sourceScript->programAvailable) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source script is registered, but its compiled INT program is unavailable for comparison.");
    }

    const auto targetScript = target.fissionScriptByName(sourceScript->name);
    if (!targetScript || !targetScript->programAvailable) {
        return makeResult(reference, FissionScriptTargetStatus::Missing,
            "The target has no compiled script program named '" + sourceScript->name + "'.");
    }

    const auto sourceProgram = source.files().readRawBytes(sourceScript->programPath);
    if (!sourceProgram || sourceProgram->empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source script program could not be read for bytecode comparison.");
    }
    const auto targetProgram = target.files().readRawBytes(targetScript->programPath);
    if (!targetProgram || targetProgram->empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Missing,
            "The target script program is registered but its compiled INT file cannot be read.");
    }
    if (*sourceProgram != *targetProgram) {
        return makeResult(reference, FissionScriptTargetStatus::Different,
            "The target has a script with the same name, but its compiled INT differs from the source program.",
            targetScript->index);
    }
    if (targetScript->index == sourceScript->index) {
        return makeResult(reference, FissionScriptTargetStatus::Compatible,
            "The same script name and byte-identical INT program exist at the same index.", targetScript->index);
    }
    return makeResult(reference, FissionScriptTargetStatus::Remappable,
        "The same script name and byte-identical INT program exist at a different index.", targetScript->index);
}

FissionScriptTargetDependency checkIncomingScriptRegistration(
    const FissionScriptDependencyReference& reference,
    resource::GameResources& source,
    resource::GameResources& target,
    std::string_view targetModName,
    std::string_view incomingScriptName)
{
    if (!reference.numericValue || *reference.numericValue < 0
        || *reference.numericValue > std::numeric_limits<int>::max()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The SCRIPT expression is not a valid non-negative script index.");
    }

    const auto sourceScript = source.fissionScript(static_cast<int>(*reference.numericValue));
    if (!sourceScript || sourceScript->name.empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source script index has no resolved script-name identity.");
    }
    if (incomingScriptName.empty()
        || !equalAsciiCaseInsensitive(sourceScript->name, incomingScriptName)) {
        return checkScript(reference, source, target);
    }

    const auto registrationPath = project::fissionScriptListRelativePath(targetModName);
    if (!registrationPath) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The incoming SSL is the source script, but the target mod name cannot produce a valid FISSION script registration path.");
    }

    const auto registryReport = target.rebuildFissionScriptRegistry();
    if (!registryReport.vanillaListFound || !registryReport.vanillaListValid
        || !registryReport.error.empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The incoming SSL is the source script, but the target scripts.lst registry is unavailable or invalid; a target script index cannot be proposed.");
    }

    const auto existingTargetScript = target.fissionScriptByName(sourceScript->name);
    if (existingTargetScript) {
        if (existingTargetScript->programAvailable) {
            return checkScript(reference, source, target);
        }
        return makeResult(reference, FissionScriptTargetStatus::Remappable,
            "The target already registers this script name but has no compiled INT program. Compile the incoming SSL to provide it.",
            existingTargetScript->index);
    }

    const auto proposedIndex = project::fissionScriptIndex(
        sourceScript->name, registryReport.vanillaScriptCount);
    if (!proposedIndex) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source script name or target vanilla script count cannot produce a valid FISSION script index.");
    }

    const auto occupant = target.fissionScript(*proposedIndex);
    if (occupant) {
        return makeResult(reference, FissionScriptTargetStatus::Different,
            "The incoming script hashes to target index " + std::to_string(*proposedIndex)
                + ", which is occupied by the different script '" + occupant->name
                + "'. Rename or otherwise resolve this FISSION script-slot collision before import.",
            *proposedIndex);
    }

    return makeResult(reference, FissionScriptTargetStatus::Remappable,
        "This PRO references the SSL being imported. Add '" + sourceScript->name
            + "' to '" + *registrationPath
            + "' and compile the incoming SSL; the target script index will be "
            + std::to_string(*proposedIndex) + ".",
        *proposedIndex);
}

bool sameAiPacket(const geck::AiPacket& left, const geck::AiPacket& right)
{
    return equalAsciiCaseInsensitive(left.name, right.name)
        && left.aggression == right.aggression
        && left.disposition == right.disposition
        && left.runAwayMode == right.runAwayMode
        && left.areaAttackMode == right.areaAttackMode
        && left.bestWeapon == right.bestWeapon
        && left.distance == right.distance
        && left.secondaryFreq == right.secondaryFreq;
}

FissionScriptTargetDependency checkCombatAi(
    const FissionScriptDependencyReference& reference,
    resource::GameResources& source,
    resource::GameResources& target)
{
    if (!reference.numericValue || *reference.numericValue < 0
        || *reference.numericValue > std::numeric_limits<int>::max()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The combat-AI expression is not a valid non-negative packet number.");
    }
    const auto sourcePacket = source.fissionAiPacket(static_cast<int>(*reference.numericValue));
    if (!sourcePacket) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source combat-AI packet number could not be resolved.");
    }

    std::optional<FissionAiPacketEntry> targetPacket;
    if (sourcePacket->vanilla) {
        targetPacket = target.fissionAiPacket(sourcePacket->packet.packetNum);
    } else {
        targetPacket = target.fissionAiPacketByName(sourcePacket->modName, sourcePacket->packet.name);
    }
    if (!targetPacket) {
        return makeResult(reference, FissionScriptTargetStatus::Missing,
            "The target has no combat-AI packet with the source identity.");
    }
    if (!sameAiPacket(sourcePacket->packet, targetPacket->packet)) {
        return makeResult(reference, FissionScriptTargetStatus::Different,
            "The target combat-AI packet has the same lookup identity but different behavior settings.",
            targetPacket->packet.packetNum);
    }
    if (targetPacket->packet.packetNum == sourcePacket->packet.packetNum) {
        return makeResult(reference, FissionScriptTargetStatus::Compatible,
            "The target contains the same combat-AI packet settings at the same packet number.",
            targetPacket->packet.packetNum);
    }
    return makeResult(reference, FissionScriptTargetStatus::Remappable,
        "The same combat-AI packet identity and settings exist at a different packet number.",
        targetPacket->packet.packetNum);
}

struct PrototypeLinkedReference {
    FissionScriptDependencyReference reference;
    std::string field;
};

std::vector<PrototypeLinkedReference> prototypeLinkedReferences(
    const Pro& proto)
{
    std::vector<PrototypeLinkedReference> references;
    const auto addPrototype = [&](std::string field, std::int32_t pid) {
        if (pid < 0) {
            return;
        }
        FissionScriptDependencyReference reference;
        reference.symbol = field;
        reference.kind = FissionScriptDependencyKind::Prototype;
        reference.numericValue = pid;
        references.push_back({ std::move(reference), std::move(field) });
    };
    const auto addRegistryReference = [&](std::string field,
                                          FissionScriptDependencyKind kind,
                                          std::int64_t value) {
        FissionScriptDependencyReference reference;
        reference.symbol = field;
        reference.kind = kind;
        reference.numericValue = value;
        references.push_back({ std::move(reference), std::move(field) });
    };

    if (proto.type() == Pro::OBJECT_TYPE::ITEM) {
        switch (proto.itemType()) {
        case Pro::ITEM_TYPE::WEAPON:
            addPrototype("weapon.ammoPID", proto.weaponData.ammoPID);
            addPrototype("weapon.projectilePID", proto.weaponData.projectilePID);
            break;
        case Pro::ITEM_TYPE::MISC:
            addPrototype("misc.powerTypePid", proto.miscData.powerTypePid);
            break;
        case Pro::ITEM_TYPE::ARMOR:
        case Pro::ITEM_TYPE::CONTAINER:
        case Pro::ITEM_TYPE::DRUG:
        case Pro::ITEM_TYPE::AMMO:
        case Pro::ITEM_TYPE::KEY:
            break;
        }
    }

    switch (proto.type()) {
    case Pro::OBJECT_TYPE::ITEM:
    case Pro::OBJECT_TYPE::CRITTER:
    case Pro::OBJECT_TYPE::SCENERY:
    case Pro::OBJECT_TYPE::WALL:
        if (proto.commonItemData.SID != MapScript::NONE) {
            addRegistryReference("script.SID", FissionScriptDependencyKind::Script,
                static_cast<std::int64_t>(MapScript::sidIndex(proto.commonItemData.SID)));
        }
        break;
    case Pro::OBJECT_TYPE::TILE:
        if (proto.tileData.SID != MapScript::NONE) {
            addRegistryReference("script.SID", FissionScriptDependencyKind::Script,
                static_cast<std::int64_t>(MapScript::sidIndex(proto.tileData.SID)));
        }
        break;
    case Pro::OBJECT_TYPE::MISC:
        break;
    }

    if (proto.type() == Pro::OBJECT_TYPE::CRITTER) {
        addRegistryReference("critter.aiPacket", FissionScriptDependencyKind::CombatAi,
            static_cast<std::int64_t>(proto.critterData.aiPacket));
    }

    return references;
}

void scanPrototypeDependencies(
    const std::vector<FissionScriptDependencyReference>& directReferences,
    resource::GameResources& source,
    resource::GameResources& target,
    std::string_view targetModName,
    std::string_view incomingScriptName,
    FissionScriptTargetCompatibility& result)
{
    constexpr std::size_t maximumPrototypeFiles = 4096;
    std::deque<std::uint32_t> pending;
    std::unordered_set<std::uint32_t> queuedOrVisited;
    std::unordered_set<std::uint32_t> reportedPrototypePids;
    std::set<std::pair<FissionScriptDependencyKind, std::int64_t>> reportedRegistryReferences;

    for (const auto& reference : directReferences) {
        if (reference.numericValue) {
            reportedRegistryReferences.emplace(reference.kind, *reference.numericValue);
        }
        if (reference.kind != FissionScriptDependencyKind::Prototype
            || !reference.numericValue
            || *reference.numericValue < 0
            || static_cast<std::uint64_t>(*reference.numericValue) > std::numeric_limits<std::uint32_t>::max()) {
            continue;
        }
        const auto pid = static_cast<std::uint32_t>(*reference.numericValue);
        reportedPrototypePids.insert(pid);
        if (queuedOrVisited.insert(pid).second) {
            pending.push_back(pid);
        }
    }

    while (!pending.empty()) {
        if (result.prototypeFilesInspected >= maximumPrototypeFiles) {
            result.prototypeScanComplete = false;
            result.warnings.push_back("The transitive PRO scan reached its 4096-file safety limit; remaining prototype links were not inspected.");
            break;
        }

        const std::uint32_t pid = pending.front();
        pending.pop_front();
        ++result.prototypeFilesInspected;

        std::filesystem::path sourcePath;
        try {
            sourcePath = source.protoPath(pid);
        } catch (const std::exception& exception) {
            result.prototypeScanComplete = false;
            result.warnings.push_back("Could not resolve source PRO PID " + std::to_string(pid)
                + " while scanning transitive dependencies: " + exception.what());
            continue;
        }

        Pro* proto = nullptr;
        try {
            // Load through GameResources so FISSION list overrides (notably
            // script SID and critter AI packet overrides) are reflected in the
            // effective source prototype being analyzed.
            proto = source.loadPro(pid);
        } catch (const std::exception& exception) {
            result.prototypeScanComplete = false;
            result.warnings.push_back("Could not load source PRO '" + sourcePath.generic_string()
                + "' while scanning transitive dependencies: " + exception.what());
            continue;
        }
        if (!proto) {
            result.prototypeScanComplete = false;
            result.warnings.push_back("Source PRO '" + sourcePath.generic_string()
                + "' returned no prototype data while scanning transitive dependencies.");
            continue;
        }
        if (proto->type() != Pro::typeOfPid(pid)) {
            result.prototypeScanComplete = false;
            result.warnings.push_back("Source PRO '" + sourcePath.generic_string()
                + "' has a type that does not match PID " + std::to_string(pid) + ".");
            continue;
        }

        const std::string prototypeName = sourcePath.stem().string();
        for (const auto& discovered : prototypeLinkedReferences(*proto)) {
            if (discovered.reference.kind == FissionScriptDependencyKind::Prototype) {
                if (!discovered.reference.numericValue
                    || *discovered.reference.numericValue < 0
                    || static_cast<std::uint64_t>(*discovered.reference.numericValue) > std::numeric_limits<std::uint32_t>::max()) {
                    continue;
                }
                const auto linkedPid = static_cast<std::uint32_t>(*discovered.reference.numericValue);
                if (reportedPrototypePids.insert(linkedPid).second) {
                    auto dependency = checkPrototype(discovered.reference, source, target, targetModName);
                    dependency.transitive = true;
                    dependency.viaPrototype = prototypeName;
                    dependency.viaField = discovered.field;
                    result.dependencies.push_back(std::move(dependency));
                    ++result.transitiveDependencyCount;
                }
                if (queuedOrVisited.insert(linkedPid).second) {
                    pending.push_back(linkedPid);
                }
                continue;
            }

            if (!discovered.reference.numericValue) {
                continue;
            }
            const auto key = std::make_pair(
                discovered.reference.kind, *discovered.reference.numericValue);
            if (!reportedRegistryReferences.insert(key).second) {
                continue;
            }

            FissionScriptTargetDependency dependency;
            switch (discovered.reference.kind) {
            case FissionScriptDependencyKind::Script:
                dependency = checkIncomingScriptRegistration(
                    discovered.reference, source, target, targetModName, incomingScriptName);
                break;
            case FissionScriptDependencyKind::CombatAi:
                dependency = checkCombatAi(discovered.reference, source, target);
                break;
            case FissionScriptDependencyKind::Prototype:
            case FissionScriptDependencyKind::GlobalVariable:
            case FissionScriptDependencyKind::MapVariable:
            case FissionScriptDependencyKind::Map:
            case FissionScriptDependencyKind::Message:
            case FissionScriptDependencyKind::Quest:
                continue;
            }
            dependency.transitive = true;
            dependency.viaPrototype = prototypeName;
            dependency.viaField = discovered.field;
            result.dependencies.push_back(std::move(dependency));
            ++result.transitiveDependencyCount;
        }
    }
}

} // namespace

std::size_t FissionScriptTargetCompatibility::count(FissionScriptTargetStatus status) const noexcept
{
    return static_cast<std::size_t>(std::count_if(dependencies.begin(), dependencies.end(),
        [status](const auto& dependency) { return dependency.status == status; }));
}

FissionScriptTargetCompatibility FissionScriptDependencyCompatibilityAnalyzer::analyze(
    const FissionScriptDependencyAnalysis& analysis,
    resource::GameResources& source,
    resource::GameResources& target,
    std::string_view targetModName)
{
    FissionScriptTargetCompatibility result;
    result.evaluated = analysis.complete && analysis.preprocessingSucceeded && analysis.sourceReadable;
    if (!result.evaluated) {
        return result;
    }
    result.directDependencyCount = analysis.dependencies.size();

    bool targetGvarRegistryReady = true;
    const bool hasGvarReferences = std::any_of(
        analysis.dependencies.begin(), analysis.dependencies.end(), [](const auto& reference) {
            return reference.kind == FissionScriptDependencyKind::GlobalVariable;
        });
    if (hasGvarReferences) {
        const auto report = target.rebuildFissionGvarRegistry();
        targetGvarRegistryReady = report.vanillaFileFound
            && report.vanillaSectionFound
            && report.error.empty();
    }

    result.dependencies.reserve(analysis.dependencies.size());

    for (const auto& reference : analysis.dependencies) {
        switch (reference.kind) {
        case FissionScriptDependencyKind::Prototype:
            result.dependencies.push_back(checkPrototype(reference, source, target, targetModName));
            break;
        case FissionScriptDependencyKind::GlobalVariable:
            result.dependencies.push_back(checkGlobalVariable(
                reference, source, target, targetModName, targetGvarRegistryReady));
            break;
        case FissionScriptDependencyKind::Map:
            result.dependencies.push_back(checkMap(reference, source, target));
            break;
        case FissionScriptDependencyKind::Script:
            result.dependencies.push_back(checkScript(reference, source, target));
            break;
        case FissionScriptDependencyKind::MapVariable:
            result.dependencies.push_back(makeResult(reference, FissionScriptTargetStatus::Unverified,
                "Map variables are map-local; the analyzer does not yet associate this reference with a specific source map."));
            break;
        case FissionScriptDependencyKind::Message:
            result.dependencies.push_back(makeResult(reference, FissionScriptTargetStatus::Unverified,
                "Message references require message-list and block identity, which is not inferred from this symbol alone."));
            break;
        case FissionScriptDependencyKind::CombatAi:
            result.dependencies.push_back(checkCombatAi(reference, source, target));
            break;
        case FissionScriptDependencyKind::Quest:
            result.dependencies.push_back(makeResult(reference, FissionScriptTargetStatus::Unverified,
                "Quest references require source quest-name identity, which is not available from this numeric reference alone."));
            break;
        }
    }

    const std::string incomingScriptName = analysis.sourceFile.stem().string();
    scanPrototypeDependencies(
        analysis.dependencies, source, target, targetModName, incomingScriptName, result);
    return result;
}

const char* fissionScriptTargetStatusName(FissionScriptTargetStatus status) noexcept
{
    switch (status) {
    case FissionScriptTargetStatus::Compatible: return "Compatible";
    case FissionScriptTargetStatus::Remappable: return "Remappable";
    case FissionScriptTargetStatus::Missing: return "Missing";
    case FissionScriptTargetStatus::Different: return "Different";
    case FissionScriptTargetStatus::Unverified: return "Unverified";
    }
    return "Unverified";
}

} // namespace geck::fission
