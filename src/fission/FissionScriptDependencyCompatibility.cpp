#include "FissionScriptDependencyCompatibility.h"

#include "resource/GameResources.h"
#include "fission/FissionIds.h"
#include "format/ai/AiPacket.h"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace geck::fission {
namespace {

std::optional<bool> sameVault13Game(resource::GameResources& source, resource::GameResources& target)
{
    const auto sourceBytes = source.files().readRawBytes("vault13.gam");
    const auto targetBytes = target.files().readRawBytes("vault13.gam");
    if (!sourceBytes || !targetBytes) {
        return std::nullopt;
    }
    return *sourceBytes == *targetBytes;
}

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

FissionScriptTargetDependency checkPrototype(
    const FissionScriptDependencyReference& reference,
    resource::GameResources& source,
    resource::GameResources& target)
{
    if (!reference.numericValue || *reference.numericValue < 0
        || static_cast<std::uint64_t>(*reference.numericValue) > std::numeric_limits<std::uint32_t>::max()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The prototype expression is not a valid 32-bit non-negative PID.");
    }

    const auto pid = static_cast<std::uint32_t>(*reference.numericValue);
    if (isModProtoPid(pid)) {
        const auto sourceEntries = source.fissionPrototypes();
        const auto sourceEntry = std::find_if(sourceEntries.begin(), sourceEntries.end(), [pid](const auto& entry) {
            return entry.pid == pid;
        });
        if (sourceEntry == sourceEntries.end()) {
            return makeResult(reference, FissionScriptTargetStatus::Unverified,
                "The source mod PID is not present in the mounted FISSION prototype registry.");
        }

        const auto targetEntries = target.fissionPrototypes(sourceEntry->modName);
        const auto targetEntry = std::find_if(targetEntries.begin(), targetEntries.end(), [&](const auto& entry) {
            return entry.type == sourceEntry->type && equalAsciiCaseInsensitive(entry.protoName, sourceEntry->protoName);
        });
        if (targetEntry == targetEntries.end()) {
            return makeResult(reference, FissionScriptTargetStatus::Missing,
                "The target has no prototype with the same mod name, prototype name, and object type.");
        }

        const auto sourceBytes = source.files().readRawBytes(sourceEntry->protoPath);
        if (!sourceBytes || sourceBytes->empty()) {
            return makeResult(reference, FissionScriptTargetStatus::Unverified,
                "The source mod PRO file could not be read for identity comparison.");
        }
        const auto targetBytes = target.files().readRawBytes(targetEntry->protoPath);
        if (!targetBytes || targetBytes->empty()) {
            return makeResult(reference, FissionScriptTargetStatus::Missing,
                "The matching target mod prototype is registered, but its PRO file cannot be read.", targetEntry->pid);
        }
        if (*sourceBytes != *targetBytes) {
            return makeResult(reference, FissionScriptTargetStatus::Different,
                "The matching target mod prototype has different PRO data; its name alone does not prove equivalent behavior.",
                targetEntry->pid);
        }
        if (targetEntry->pid == pid) {
            return makeResult(reference, FissionScriptTargetStatus::Compatible,
                "The same mod, prototype name, type, PID, and byte-identical PRO data exist in the target.",
                targetEntry->pid);
        }
        return makeResult(reference, FissionScriptTargetStatus::Remappable,
            "The same mod, prototype name, type, and byte-identical PRO data exist under a different target PID.",
            targetEntry->pid);
    }

    std::filesystem::path sourcePath;
    try {
        sourcePath = source.protoPath(pid);
    } catch (const std::exception& exception) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source could not resolve this vanilla prototype PID: " + std::string(exception.what()));
    }
    const auto sourceBytes = source.files().readRawBytes(sourcePath);
    if (!sourceBytes || sourceBytes->empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source vanilla PRO file could not be read at this PID.");
    }

    std::filesystem::path targetPath;
    try {
        targetPath = target.protoPath(pid);
    } catch (const std::exception& exception) {
        return makeResult(reference, FissionScriptTargetStatus::Missing,
            "The target could not resolve this vanilla prototype PID: " + std::string(exception.what()));
    }
    const auto targetBytes = target.files().readRawBytes(targetPath);
    if (!targetBytes || targetBytes->empty()) {
        return makeResult(reference, FissionScriptTargetStatus::Missing,
            "The target vanilla PRO file could not be read at this PID.");
    }
    if (*sourceBytes == *targetBytes) {
        return makeResult(reference, FissionScriptTargetStatus::Compatible,
            "The source and target vanilla PRO data are byte-identical at this PID.", pid);
    }
    return makeResult(reference, FissionScriptTargetStatus::Different,
        "The target resolves this vanilla PID, but its PRO data differs from the source. Numeric identity alone is unsafe.", pid);
}

FissionScriptTargetDependency checkGlobalVariable(
    const FissionScriptDependencyReference& reference,
    resource::GameResources& source,
    resource::GameResources& target,
    const std::optional<bool>& baseTableMatches)
{
    if (!reference.numericValue || *reference.numericValue < 0
        || *reference.numericValue > std::numeric_limits<int>::max()) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The GVAR expression is not a valid non-negative registry index.");
    }

    const int index = static_cast<int>(*reference.numericValue);
    const auto sourceEntry = source.fissionGvar(index);
    if (!sourceEntry) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The source GVAR index could not be resolved in its mounted registry.");
    }

    if (!sourceEntry->vanilla) {
        // Mod GVAR indices are deterministic hashes of (mod name, symbol), but
        // resolve by identity first so the report can still explain a moved slot
        // if the allocator or target registry contents differ.
        const auto namedTarget = target.fissionGvarByName(sourceEntry->modName, sourceEntry->symbol);
        if (namedTarget) {
            if (namedTarget->index == index) {
                return makeResult(reference, FissionScriptTargetStatus::Compatible,
                    "The target contains the same mod GVAR identity at the same index.", namedTarget->index);
            }
            return makeResult(reference, FissionScriptTargetStatus::Remappable,
                "The same mod GVAR identity exists in the target at a different index.", namedTarget->index);
        }

        if (target.fissionGvar(index)) {
            return makeResult(reference, FissionScriptTargetStatus::Different,
                "The target uses this GVAR index for a different registered identity.");
        }
        return makeResult(reference, FissionScriptTargetStatus::Missing,
            "The target has no GVAR with the source mod and symbol identity.");
    }

    const auto targetEntry = target.fissionGvar(index);
    if (!targetEntry) {
        return makeResult(reference, FissionScriptTargetStatus::Missing,
            "The target GVAR registry does not contain this vanilla index.");
    }
    if (!targetEntry->vanilla) {
        return makeResult(reference, FissionScriptTargetStatus::Different,
            "The source uses a vanilla GVAR slot, but the target assigns that slot to a mod GVAR.");
    }

    if (baseTableMatches == true) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "Source and target vault13.gam files are byte-identical and the vanilla slot exists, but the runtime registry does not retain vanilla GVAR symbols. Matching table data is supporting evidence, not proof of symbolic identity.");
    }
    if (baseTableMatches == false) {
        return makeResult(reference, FissionScriptTargetStatus::Unverified,
            "The target has this vanilla GVAR slot, but its vault13.gam differs. The runtime registry does not retain vanilla symbolic names, so identity cannot be proven.");
    }
    return makeResult(reference, FissionScriptTargetStatus::Unverified,
        "The target has this vanilla GVAR slot, but one vault13.gam file is unavailable. Slot presence does not prove symbolic identity.");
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

} // namespace

std::size_t FissionScriptTargetCompatibility::count(FissionScriptTargetStatus status) const noexcept
{
    return static_cast<std::size_t>(std::count_if(dependencies.begin(), dependencies.end(),
        [status](const auto& dependency) { return dependency.status == status; }));
}

FissionScriptTargetCompatibility FissionScriptDependencyCompatibilityAnalyzer::analyze(
    const FissionScriptDependencyAnalysis& analysis,
    resource::GameResources& source,
    resource::GameResources& target)
{
    FissionScriptTargetCompatibility result;
    result.evaluated = analysis.complete && analysis.preprocessingSucceeded && analysis.sourceReadable;
    if (!result.evaluated) {
        return result;
    }

    const auto baseTableMatches = sameVault13Game(source, target);
    result.dependencies.reserve(analysis.dependencies.size());

    for (const auto& reference : analysis.dependencies) {
        switch (reference.kind) {
        case FissionScriptDependencyKind::Prototype:
            result.dependencies.push_back(checkPrototype(reference, source, target));
            break;
        case FissionScriptDependencyKind::GlobalVariable:
            result.dependencies.push_back(checkGlobalVariable(reference, source, target, baseTableMatches));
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
