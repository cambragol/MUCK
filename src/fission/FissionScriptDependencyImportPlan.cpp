#include "FissionScriptDependencyImportPlan.h"

#include "fission/FissionIds.h"
#include "format/pro/Pro.h"
#include "project/FissionProtoProjectStore.h"
#include "project/FissionScriptProject.h"
#include "project/FissionScriptProjectStore.h"
#include "project/Project.h"
#include "resource/GameResources.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <iomanip>
#include <fstream>
#include <iterator>
#include <limits>
#include <set>
#include <sstream>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace geck::fission {
namespace {

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (unsigned char ch : value) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<unsigned char>(ch + ('a' - 'A'));
        }
        result.push_back(static_cast<char>(ch));
    }
    return result;
}

std::string gvarBaseSymbol(std::string_view symbol)
{
    constexpr std::string_view prefix = "GVAR_";
    if (symbol.size() >= prefix.size() && symbol.substr(0, prefix.size()) == prefix) {
        symbol.remove_prefix(prefix.size());
    }
    return std::string(symbol);
}

std::optional<std::string> targetGvarSymbol(
    std::string_view modName,
    std::string_view sourceSymbol,
    std::int64_t targetIndex)
{
    const std::string base = gvarBaseSymbol(sourceSymbol);
    for (unsigned suffix = 0; suffix < 256; ++suffix) {
        std::string candidate = base;
        if (suffix != 0) {
            candidate += "_MUCK_" + std::to_string(suffix);
        }
        if (static_cast<std::int64_t>(makeGvarIndex(modName, candidate)) == targetIndex) {
            return candidate;
        }
    }
    return std::nullopt;
}

std::string protoTypeKey(Pro::OBJECT_TYPE type)
{
    switch (type) {
    case Pro::OBJECT_TYPE::ITEM: return "item";
    case Pro::OBJECT_TYPE::CRITTER: return "crit";
    case Pro::OBJECT_TYPE::SCENERY: return "scen";
    case Pro::OBJECT_TYPE::WALL: return "wall";
    case Pro::OBJECT_TYPE::TILE: return "tile";
    case Pro::OBJECT_TYPE::MISC: return "misc";
    }
    return {};
}

project::FissionProtoType projectProtoType(Pro::OBJECT_TYPE type)
{
    switch (type) {
    case Pro::OBJECT_TYPE::ITEM: return project::FissionProtoType::Item;
    case Pro::OBJECT_TYPE::CRITTER: return project::FissionProtoType::Critter;
    case Pro::OBJECT_TYPE::SCENERY: return project::FissionProtoType::Scenery;
    case Pro::OBJECT_TYPE::WALL: return project::FissionProtoType::Wall;
    case Pro::OBJECT_TYPE::TILE: return project::FissionProtoType::Tile;
    case Pro::OBJECT_TYPE::MISC: return project::FissionProtoType::Misc;
    }
    return project::FissionProtoType::Item;
}

std::optional<std::string> externalPrototypeSourceKey(
    resource::GameResources& source,
    const std::filesystem::path& sourceVfsPath,
    Pro::OBJECT_TYPE type)
{
    const auto sourceInfo = source.files().sourceInfo(sourceVfsPath);
    if (!sourceInfo || sourceInfo->sourcePath.empty()) {
        return std::nullopt;
    }

    std::filesystem::path mountPath = sourceInfo->sourcePath;
    std::error_code pathError;
    mountPath = std::filesystem::weakly_canonical(mountPath, pathError);
    if (pathError) {
        mountPath = sourceInfo->sourcePath.lexically_normal();
    }

    std::string identity = mountPath.generic_string();
    identity += "|" + sourceVfsPath.lexically_normal().generic_string();
    identity += "|" + std::to_string(static_cast<unsigned>(type));

    std::uint64_t hash = 14695981039346656037ull;
    for (unsigned char ch : identity) {
        hash ^= ch;
        hash *= 1099511628211ull;
    }

    std::ostringstream result;
    result << std::hex << std::setfill('0') << std::setw(16) << hash;
    return result.str();
}

std::string planItemKindName(FissionScriptImportPlanItemKind kind)
{
    switch (kind) {
    case FissionScriptImportPlanItemKind::GlobalVariable: return "GVAR";
    case FissionScriptImportPlanItemKind::Prototype: return "PRO";
    case FissionScriptImportPlanItemKind::Script: return "SSL script";
    case FissionScriptImportPlanItemKind::IncludeFile: return "Include";
    case FissionScriptImportPlanItemKind::SymbolRewrite: return "Symbol rewrite";
    }
    return "Resource";
}

bool pathExists(const std::filesystem::path& path, std::string& error)
{
    std::error_code ec;
    const bool exists = std::filesystem::exists(path, ec);
    if (ec) {
        error = "Could not inspect target path '" + path.generic_string() + "': " + ec.message();
        return true;
    }
    return exists;
}

bool sourceFileReadable(const std::filesystem::path& path)
{
    if (path.empty()) {
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        return false;
    }
    std::ifstream input(path, std::ios::binary);
    return input.good();
}

bool gvarFileContainsSymbol(
    const std::filesystem::path& path,
    std::string_view symbol,
    std::string& error)
{
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "The existing target GVAR registry cannot be read: " + path.generic_string();
        return false;
    }

    std::string line;
    while (std::getline(input, line)) {
        std::string_view candidate(line);
        while (!candidate.empty() && std::isspace(static_cast<unsigned char>(candidate.front()))) {
            candidate.remove_prefix(1);
        }
        if (candidate.empty() || candidate.front() == '#' || candidate.starts_with("//")) {
            continue;
        }
        const auto equals = candidate.find('=');
        if (equals == std::string_view::npos) {
            continue;
        }
        candidate = candidate.substr(0, equals);
        while (!candidate.empty() && std::isspace(static_cast<unsigned char>(candidate.back()))) {
            candidate.remove_suffix(1);
        }
        if (!candidate.empty() && candidate.back() == ':') {
            candidate.remove_suffix(1);
            while (!candidate.empty() && std::isspace(static_cast<unsigned char>(candidate.back()))) {
                candidate.remove_suffix(1);
            }
        }
        if (lowerAscii(candidate) == lowerAscii(symbol)) {
            return true;
        }
    }
    if (input.bad()) {
        error = "Could not read the existing target GVAR registry: " + path.generic_string();
    }
    return false;
}

} // namespace

std::size_t FissionScriptDependencyImportPlan::count(FissionScriptImportPlanItemKind kind) const noexcept
{
    return static_cast<std::size_t>(std::count_if(items.begin(), items.end(), [kind](const auto& item) {
        return item.kind == kind;
    }));
}

std::string FissionScriptDependencyImportPlan::toText() const
{
    std::string text = "FISSION SSL import plan\n\n";
    text += "Script: " + (scriptName.empty() ? std::string("(unresolved)") : scriptName) + "\n";
    text += "PRO dependency scan: " + std::string(prototypeScanComplete ? "complete" : "incomplete")
        + "; " + std::to_string(prototypeFilesInspected) + " PRO file(s) inspected; "
        + std::to_string(transitiveDependencyCount) + " transitive reference(s).\n";
    text += "Planned entries: " + std::to_string(items.size()) + "\n";
    text += "  GVAR registrations: " + std::to_string(count(FissionScriptImportPlanItemKind::GlobalVariable)) + "\n";
    text += "  Prototype files: " + std::to_string(count(FissionScriptImportPlanItemKind::Prototype)) + "\n";
    text += "  Script registrations: " + std::to_string(count(FissionScriptImportPlanItemKind::Script)) + "\n";
    text += "  Include files: " + std::to_string(count(FissionScriptImportPlanItemKind::IncludeFile)) + "\n";
    text += "  Header symbol rewrites: " + std::to_string(count(FissionScriptImportPlanItemKind::SymbolRewrite)) + "\n";
    text += "Execution: " + std::string(executionReady ? "ready" : "blocked; preview only") + "\n";

    text += "\nProposed operations:\n";
    for (const auto& item : items) {
        text += "  " + planItemKindName(item.kind) + ": " + item.identity;
        if (item.sourceValue) {
            text += " [source " + std::to_string(*item.sourceValue) + "]";
        }
        if (item.targetValue) {
            text += " -> " + std::to_string(*item.targetValue);
        }
        if (item.secondaryTargetValue) {
            text += " [message ID " + std::to_string(*item.secondaryTargetValue)
                + "/" + std::to_string(*item.secondaryTargetValue + 1) + "]";
        }
        if (item.initialValue) {
            text += " [default " + std::to_string(*item.initialValue) + "]";
        }
        if (!item.targetPath.empty()) {
            text += "\n    target: " + item.targetPath.generic_string();
        }
        if (!item.secondaryTargetPath.empty()) {
            text += "\n    registration: " + item.secondaryTargetPath.generic_string();
        }
        for (const auto& path : item.additionalTargetPaths) {
            text += "\n    related target: " + path.generic_string();
        }
        if (!item.sourcePath.empty()) {
            text += "\n    source: " + item.sourcePath.generic_string();
        }
        if (!item.detail.empty()) {
            text += "\n    " + item.detail;
        }
        text += "\n";
    }

    if (!warnings.empty()) {
        text += "\nWarnings / existing target state:\n";
        for (const auto& warning : warnings) {
            text += "  - " + warning + "\n";
        }
    }
    if (!blockers.empty()) {
        text += "\nExecution blockers / required review:\n";
        for (const auto& blocker : blockers) {
            text += "  - " + blocker + "\n";
        }
    }
    text += "\nPlan generation is read-only. No project files have been changed during planning.";
    return text;
}

FissionScriptDependencyImportPlan FissionScriptDependencyImportPlanner::build(
    const FissionScriptDependencyAnalysis& analysis,
    const FissionScriptTargetCompatibility& compatibility,
    resource::GameResources& source,
    resource::GameResources& target,
    const project::Project& targetProject)
{
    FissionScriptDependencyImportPlan plan;
    const std::string modName = targetProject.descriptor().internalName;
    plan.previewable = analysis.complete && analysis.preprocessingSucceeded
        && analysis.sourceReadable && compatibility.evaluated;
    plan.prototypeScanComplete = compatibility.prototypeScanComplete;
    plan.prototypeFilesInspected = compatibility.prototypeFilesInspected;
    plan.transitiveDependencyCount = compatibility.transitiveDependencyCount;
    if (!plan.previewable) {
        plan.blockers.push_back("The source scan or target compatibility analysis is incomplete.");
        return plan;
    }
    if (!compatibility.prototypeScanComplete) {
        plan.blockers.push_back("The transitive PRO dependency scan is incomplete.");
    }

    const bool hasPrototypeImports = std::any_of(
        compatibility.dependencies.begin(), compatibility.dependencies.end(), [](const auto& dependency) {
            return dependency.kind == FissionScriptDependencyKind::Prototype
                && dependency.status == FissionScriptTargetStatus::Remappable;
        });
    std::optional<project::FissionProtoProject> protoProject;
    if (hasPrototypeImports) {
        std::string protoProjectError;
        protoProject = project::FissionProtoProjectStore::load(targetProject, &protoProjectError);
        if (!protoProject) {
            plan.blockers.push_back("Could not load the target prototype project: " + protoProjectError);
        }

        const auto targetProtoReport = target.rebuildFissionProtoRegistry();
        if (targetProtoReport.unreadableListFiles != 0 || targetProtoReport.missingProtoFiles != 0) {
            plan.blockers.push_back("The target FISSION prototype registry contains unreadable lists or missing PRO files.");
        }
        if (!targetProtoReport.collisions.empty()) {
            plan.blockers.push_back("The target FISSION prototype registry contains PID collisions; target identities need review.");
        }
    }

    const bool hasGvarDependencies = std::any_of(
        analysis.dependencies.begin(), analysis.dependencies.end(), [](const auto& dependency) {
            return dependency.kind == FissionScriptDependencyKind::GlobalVariable;
        });
    bool sourceGvarsReady = true;
    if (hasGvarDependencies) {
        const auto sourceGvarReport = source.rebuildFissionGvarRegistry();
        sourceGvarsReady = sourceGvarReport.vanillaFileFound
            && sourceGvarReport.vanillaSectionFound && sourceGvarReport.error.empty();
        if (!sourceGvarsReady) {
            plan.blockers.push_back("The source GVAR registry could not be rebuilt: " + sourceGvarReport.error);
        }
        if (!sourceGvarReport.collisions.empty() || sourceGvarReport.malformedModEntries != 0) {
            plan.blockers.push_back("The source GVAR registry contains collisions or malformed mod entries; source identities need review.");
        }

        const auto targetGvarReport = target.rebuildFissionGvarRegistry();
        if (!targetGvarReport.vanillaFileFound || !targetGvarReport.vanillaSectionFound
            || !targetGvarReport.error.empty()) {
            plan.blockers.push_back("The target GVAR registry is unavailable or invalid: " + targetGvarReport.error);
        }
        if (!targetGvarReport.collisions.empty() || targetGvarReport.malformedModEntries != 0) {
            plan.blockers.push_back("The target GVAR registry contains collisions or malformed mod entries; target identities need review.");
        }
    }

    const auto targetScriptReport = target.rebuildFissionScriptRegistry();
    const bool targetScriptsReady = targetScriptReport.vanillaListFound
        && targetScriptReport.vanillaListValid && targetScriptReport.error.empty();
    if (!targetScriptsReady) {
        plan.blockers.push_back("The target scripts.lst registry is unavailable or invalid: " + targetScriptReport.error);
    }
    if (!targetScriptReport.collisions.empty() || targetScriptReport.malformedEntries != 0) {
        plan.blockers.push_back("The target script registry contains collisions or malformed entries; target identities need review.");
    }
    if (targetScriptReport.missingProgramFiles != 0) {
        plan.warnings.push_back("The target script registry has "
            + std::to_string(targetScriptReport.missingProgramFiles)
            + " registered script entry(s) without an available .int program. This import does not modify those entries.");
    }
    std::string scriptProjectError;
    auto scriptProject = project::FissionScriptProjectStore::load(targetProject, &scriptProjectError);
    if (!scriptProject) {
        plan.blockers.push_back("Could not load the target script project: " + scriptProjectError);
    }

    std::set<std::tuple<FissionScriptDependencyKind, std::int64_t, std::string>> seenReferences;
    std::unordered_set<std::string> plannedProtoNames;
    std::unordered_set<std::string> plannedTargetPaths;
    std::unordered_map<std::string, std::filesystem::path> mappedIncludePaths;
    std::unordered_map<unsigned, std::size_t> plannedProtoCountsByType;

    auto addPathItem = [&](FissionScriptImportPlanItem item) {
        if (!item.targetPath.empty()) {
            const std::string key = lowerAscii(item.targetPath.generic_string());
            if (!plannedTargetPaths.insert(key).second) {
                plan.blockers.push_back("Two planned resources resolve to the same target path: " + item.targetPath.generic_string());
                return;
            }
            std::string pathError;
            if (!targetProject.workspace().isSafeContentPath(targetProject.workspace().rootPath() / item.targetPath)) {
                plan.blockers.push_back("The planned target path is not safely contained in the project: " + item.targetPath.generic_string());
                return;
            }
            const auto resolved = targetProject.workspace().resolveContentPath(item.targetPath.generic_string());
            if (!resolved) {
                plan.blockers.push_back("The planned target path could not be resolved: " + item.targetPath.generic_string());
                return;
            }
            if (pathExists(*resolved, pathError)) {
                plan.blockers.push_back(pathError.empty()
                    ? "The planned target path is already occupied: " + item.targetPath.generic_string()
                    : pathError);
                return;
            }
        }
        plan.items.push_back(std::move(item));
    };

    for (const auto& dependency : compatibility.dependencies) {
        const std::string referenceIdentity = dependency.kind == FissionScriptDependencyKind::GlobalVariable
            ? dependency.symbol : std::string{};
        if (!seenReferences.emplace(dependency.kind, dependency.sourceValue, referenceIdentity).second) {
            continue;
        }
        if (dependency.status == FissionScriptTargetStatus::Compatible) {
            continue;
        }
        if (dependency.status != FissionScriptTargetStatus::Remappable || !dependency.targetValue) {
            plan.blockers.push_back(std::string(fissionScriptTargetStatusName(dependency.status))
                + " dependency cannot be staged: " + dependency.symbol + " - " + dependency.detail);
            continue;
        }

        if (dependency.kind == FissionScriptDependencyKind::GlobalVariable) {
            if (!sourceGvarsReady || dependency.sourceValue < 0
                || dependency.sourceValue > std::numeric_limits<int>::max()) {
                plan.blockers.push_back("The source default value for " + dependency.symbol + " could not be resolved.");
                continue;
            }
            const auto sourceEntry = source.fissionGvar(static_cast<int>(dependency.sourceValue));
            const auto targetSymbol = targetGvarSymbol(modName, dependency.symbol, *dependency.targetValue);
            if (!sourceEntry || !targetSymbol) {
                plan.blockers.push_back("The GVAR identity or target symbol could not be recovered for " + dependency.symbol + ".");
                continue;
            }
            FissionScriptImportPlanItem item;
            item.kind = FissionScriptImportPlanItemKind::GlobalVariable;
            item.identity = *targetSymbol;
            item.sourceValue = dependency.sourceValue;
            item.targetValue = dependency.targetValue;
            item.initialValue = sourceEntry->defaultValue;

            const auto targetEntry = target.fissionGvar(static_cast<int>(*dependency.targetValue));
            if (targetEntry) {
                const bool sameIdentity = !targetEntry->vanilla
                    && lowerAscii(targetEntry->modName) == lowerAscii(modName)
                    && lowerAscii(targetEntry->symbol) == lowerAscii(*targetSymbol);
                if (!sameIdentity) {
                    plan.blockers.push_back("The proposed GVAR index is occupied by a different identity: "
                        + std::to_string(*dependency.targetValue) + ".");
                    continue;
                }
                item.detail = "Reuse the existing target GVAR registration. Its source default is "
                    + std::to_string(sourceEntry->defaultValue) + "; the existing target default is "
                    + std::to_string(targetEntry->defaultValue) + ". No GVAR file change is required.";
                plan.items.push_back(std::move(item));
                continue;
            }

            const auto relativePath = std::filesystem::path("data") / ("gvar_" + modName + ".txt");
            const auto resolved = targetProject.workspace().resolveContentPath(relativePath.generic_string());
            if (!resolved || !targetProject.workspace().isSafeContentPath(*resolved)) {
                plan.blockers.push_back("The target GVAR registry path is unsafe: " + relativePath.generic_string());
                continue;
            }
            item.targetPath = relativePath;
            item.detail = "Append '" + *targetSymbol + " := " + std::to_string(sourceEntry->defaultValue) + ";' to "
                + relativePath.generic_string() + ".";
            std::string pathError;
            const bool registryExists = pathExists(*resolved, pathError);
            if (!pathError.empty()) {
                plan.blockers.push_back(pathError);
                continue;
            }
            if (registryExists && gvarFileContainsSymbol(*resolved, *targetSymbol, pathError)) {
                plan.blockers.push_back("The target GVAR registry already contains '" + *targetSymbol
                    + "', but the mounted target registry did not resolve that identity. Manual review is required.");
                continue;
            }
            if (!pathError.empty()) {
                plan.blockers.push_back(pathError);
                continue;
            }
            // Keep the registry path on every new entry. The executor groups these
            // entries by path and appends them in one transaction.
            const bool firstRegistryEntry = plannedTargetPaths.insert(lowerAscii(relativePath.generic_string())).second;
            if (firstRegistryEntry && registryExists) {
                item.detail += " The existing file will be preserved and the line appended.";
            } else if (firstRegistryEntry) {
                item.detail += " The registry file will be created.";
            }
            plan.items.push_back(std::move(item));
            continue;
        }

        if (dependency.kind == FissionScriptDependencyKind::Prototype) {
            if (dependency.sourceValue < 0
                || static_cast<std::uint64_t>(dependency.sourceValue) > std::numeric_limits<std::uint32_t>::max()) {
                plan.blockers.push_back("Invalid source PID for " + dependency.symbol + ".");
                continue;
            }
            const auto sourcePid = static_cast<std::uint32_t>(dependency.sourceValue);
            std::filesystem::path sourcePath;
            Pro::OBJECT_TYPE type = Pro::typeOfPid(sourcePid);
            std::string sourceName;
            try {
                sourcePath = source.protoPath(sourcePid);
                if (isModProtoPid(sourcePid)) {
                    const auto entries = source.fissionPrototypes();
                    const auto entry = std::find_if(entries.begin(), entries.end(), [sourcePid](const auto& candidate) {
                        return candidate.pid == sourcePid;
                    });
                    if (entry == entries.end()) {
                        plan.blockers.push_back("The source mod prototype identity is missing for PID " + std::to_string(sourcePid) + ".");
                        continue;
                    }
                    type = entry->type;
                    sourceName = entry->protoName;
                } else {
                    sourceName = sourcePath.stem().string();
                }
                Pro* proto = source.loadPro(sourcePid);
                if (proto == nullptr || proto->type() != type) {
                    plan.blockers.push_back("The source PRO could not be loaded consistently: " + sourcePath.generic_string());
                    continue;
                }
            } catch (const std::exception& exception) {
                plan.blockers.push_back("The source PRO could not be resolved for PID " + std::to_string(sourcePid)
                    + ": " + exception.what());
                continue;
            }

            const auto sourceKey = externalPrototypeSourceKey(source, sourcePath, type);
            if (!sourceKey) {
                plan.blockers.push_back("The source mount identity could not be recovered for " + sourcePath.generic_string() + ".");
                continue;
            }
            if (protoProject) {
                const auto alreadyImported = std::find_if(protoProject->prototypes.begin(), protoProject->prototypes.end(), [&](const auto& entry) {
                    return entry.type == projectProtoType(type) && entry.sourceKey == *sourceKey;
                });
                if (alreadyImported != protoProject->prototypes.end()) {
                    plan.blockers.push_back("The source prototype is already registered in this project as '" + alreadyImported->protoName + "'.");
                    continue;
                }
            }

            const std::string protoName = project::makeFissionProtoName(sourceName);
            if (protoName.empty() || static_cast<std::int64_t>(makeProtoPid(modName, protoName, type)) != *dependency.targetValue) {
                plan.blockers.push_back("The proposed target PID does not match the deterministic project identity for " + sourcePath.filename().string() + ".");
                continue;
            }
            const std::string nameKey = std::to_string(static_cast<unsigned>(type)) + ":" + lowerAscii(protoName);
            if (!plannedProtoNames.insert(nameKey).second) {
                plan.blockers.push_back("Multiple source prototypes resolve to the same target prototype name '"
                    + protoName + "'. A distinct target identity must be selected before import.");
                continue;
            }
            if (protoProject) {
                const auto existingName = std::find_if(protoProject->prototypes.begin(), protoProject->prototypes.end(), [&](const auto& entry) {
                    return entry.type == projectProtoType(type) && lowerAscii(entry.protoName) == lowerAscii(protoName);
                });
                if (existingName != protoProject->prototypes.end()) {
                    plan.blockers.push_back("The target project already uses prototype name '" + protoName + "'.");
                    continue;
                }
            }
            const auto relativePath = project::fissionProtoRelativePath(projectProtoType(type), protoName);
            const auto listPath = project::fissionProtoListRelativePath(modName, projectProtoType(type));
            const auto messagePath = project::fissionProtoMessagesRelativePath(modName, projectProtoType(type));
            const auto metadataPath = targetProject.workspace().editorDataPath() / "fission_proto_project.json";
            if (!relativePath || !listPath || !messagePath
                || !targetProject.workspace().isSafeContentPath(metadataPath)) {
                plan.blockers.push_back("Could not safely generate all target project paths for source prototype '" + protoName + "'.");
                continue;
            }
            const auto listDestination = targetProject.workspace().resolveContentPath(*listPath);
            const auto messageDestination = targetProject.workspace().resolveContentPath(*messagePath);
            if (!listDestination || !messageDestination
                || !targetProject.workspace().isSafeContentPath(*listDestination)
                || !targetProject.workspace().isSafeContentPath(*messageDestination)) {
                plan.blockers.push_back("The target prototype list or message path is unsafe for '" + protoName + "'.");
                continue;
            }
            FissionScriptImportPlanItem item;
            item.kind = FissionScriptImportPlanItemKind::Prototype;
            item.identity = protoName;
            item.sourceValue = dependency.sourceValue;
            item.targetValue = dependency.targetValue;
            item.sourcePath = sourcePath;
            item.targetPath = *relativePath;
            item.secondaryTargetPath = *listPath;
            item.additionalTargetPaths.push_back(*messagePath);
            item.additionalTargetPaths.push_back(std::filesystem::path(".muck") / "fission_proto_project.json");
            item.detail = "Adopt the source PRO as a project-owned FISSION prototype. The project metadata, typed prototype list, and message file must be updated together. Art FIDs and FISSION override data still require field-by-field remapping before execution.";
            if (protoProject) {
                const std::string typeKey = protoTypeKey(type);
                const std::uint32_t messageBase = makeMessageBlockBaseId(
                    MessageBlockType::PROTO, modName, typeKey);
                if (messageBase == 0) {
                    plan.blockers.push_back("Could not reserve a FISSION prototype message block for '" + protoName + "'.");
                } else {
                    std::size_t existingCount = static_cast<std::size_t>(std::count_if(
                        protoProject->prototypes.begin(), protoProject->prototypes.end(), [&](const auto& entry) {
                            return entry.type == projectProtoType(type);
                        }));
                    const unsigned typeKeyValue = static_cast<unsigned>(type);
                    const std::size_t localIndex = existingCount + plannedProtoCountsByType[typeKeyValue]++;
                    const std::uint64_t messageId = static_cast<std::uint64_t>(messageBase)
                        + static_cast<std::uint64_t>(localIndex) * 2u;
                    if (messageId + 1u > std::numeric_limits<std::uint32_t>::max()) {
                        plan.blockers.push_back("Prototype message allocation overflowed for '" + protoName + "'.");
                    } else if (target.fissionProtoMessage(type, static_cast<int>(messageId))
                        || target.fissionProtoMessage(type, static_cast<int>(messageId + 1u))) {
                        plan.blockers.push_back("The proposed prototype message IDs are already occupied for '" + protoName + "'.");
                    } else {
                        item.secondaryTargetValue = static_cast<std::int64_t>(messageId);
                        item.detail += " Candidate paired name/description message IDs are "
                            + std::to_string(messageId) + " and " + std::to_string(messageId + 1u) + ".";
                    }
                }
            }
            addPathItem(std::move(item));
            continue;
        }

        if (dependency.kind == FissionScriptDependencyKind::Script) {
            if (dependency.sourceValue < 0 || dependency.sourceValue > std::numeric_limits<int>::max()) {
                plan.blockers.push_back("Invalid source script index for " + dependency.symbol + ".");
                continue;
            }
            const auto sourceScript = source.fissionScript(static_cast<int>(dependency.sourceValue));
            if (!sourceScript || sourceScript->name.empty()) {
                plan.blockers.push_back("The source script identity is unavailable for " + dependency.symbol + ".");
                continue;
            }
            if (sourceScript->localVarsCount < 0) {
                plan.blockers.push_back("The source script registration has an invalid negative local_vars count for "
                    + sourceScript->name + ".");
                continue;
            }
            const std::string incomingScriptName = analysis.sourceFile.stem().string();
            if (lowerAscii(sourceScript->name) != lowerAscii(incomingScriptName)) {
                plan.blockers.push_back("The dependency closure references a second script ('" + sourceScript->name
                    + "'). Its SSL source must be discovered and analyzed separately before this import can be staged.");
                continue;
            }
            plan.scriptName = sourceScript->name;
            const auto targetIndex = project::fissionScriptIndex(sourceScript->name, targetScriptReport.vanillaScriptCount);
            if (!targetScriptsReady || !targetIndex || static_cast<std::int64_t>(*targetIndex) != *dependency.targetValue) {
                plan.blockers.push_back("The proposed target script index does not match FISSION's target hash for '" + sourceScript->name + "'.");
                continue;
            }
            const auto relativePath = project::fissionScriptSourceRelativePath(sourceScript->name);
            const auto programPath = project::fissionScriptProgramRelativePath(sourceScript->name);
            const auto listPath = project::fissionScriptListRelativePath(modName);
            if (!relativePath || !programPath || !listPath) {
                plan.blockers.push_back("The incoming script name cannot be registered in the target project: " + sourceScript->name);
                continue;
            }
            if (scriptProject) {
                const auto existingScript = std::find_if(scriptProject->scripts.begin(), scriptProject->scripts.end(), [&](const auto& entry) {
                    return lowerAscii(entry.name) == lowerAscii(sourceScript->name);
                });
                if (existingScript != scriptProject->scripts.end()) {
                    plan.blockers.push_back("The target script project already contains a registration for '" + sourceScript->name + "'.");
                    continue;
                }
            }
            const auto registrationPath = targetProject.workspace().resolveContentPath(*listPath);
            const auto programDestination = targetProject.workspace().resolveContentPath(*programPath);
            const auto metadataPath = targetProject.workspace().editorDataPath() / "fission_script_project.json";
            if (!registrationPath || !targetProject.workspace().isSafeContentPath(*registrationPath)
                || !programDestination || !targetProject.workspace().isSafeContentPath(*programDestination)
                || !targetProject.workspace().isSafeContentPath(metadataPath)) {
                plan.blockers.push_back("The target script registration, program, or metadata path is unsafe for " + sourceScript->name + ".");
                continue;
            }
            std::string programPathError;
            if (pathExists(*programDestination, programPathError)) {
                plan.blockers.push_back(programPathError.empty()
                    ? "A compiled target .int file already occupies the proposed script path: " + *programPath
                    : programPathError);
                continue;
            }
            FissionScriptImportPlanItem item;
            if (!sourceFileReadable(analysis.sourceFile)) {
                plan.blockers.push_back("The incoming SSL source is no longer readable: " + analysis.sourceFile.generic_string());
                continue;
            }
            item.kind = FissionScriptImportPlanItemKind::Script;
            item.identity = sourceScript->name;
            item.sourceValue = dependency.sourceValue;
            item.targetValue = dependency.targetValue;
            item.localVarsCount = sourceScript->localVarsCount;
            item.sourcePath = analysis.sourceFile;
            item.targetPath = *relativePath;
            item.secondaryTargetPath = *listPath;
            item.additionalTargetPaths.push_back(*programPath);
            item.additionalTargetPaths.push_back(std::filesystem::path(".muck") / "fission_script_project.json");
            item.detail = "Add an editable script definition, update MUCK script metadata, regenerate the registration list, and compile the staged SSL after its resource symbols are remapped.";
            addPathItem(std::move(item));
            continue;
        }

        plan.blockers.push_back("The import planner does not yet support "
            + std::string(fissionScriptDependencyKindName(dependency.kind)) + " dependencies.");
    }

    if (plan.scriptName.empty()) {
        plan.blockers.push_back("No incoming script registration was found in the dependency closure.");
    } else {
        const auto scriptTarget = project::fissionScriptSourceRelativePath(plan.scriptName);
        if (scriptTarget) {
            mappedIncludePaths.emplace(analysis.sourceFile.lexically_normal().generic_string(), *scriptTarget);
        }
        for (const auto& include : analysis.includes) {
            if (include.activityKnown && !include.active) {
                continue;
            }
            if (include.status != FissionScriptInclude::Status::Resolved || include.resolvedFile.empty()) {
                plan.blockers.push_back("An active include cannot be staged: " + include.requestedPath);
                continue;
            }
            const auto parent = mappedIncludePaths.find(include.includingFile.lexically_normal().generic_string());
            if (parent == mappedIncludePaths.end()) {
                plan.blockers.push_back("The include target path cannot be derived for " + include.includingFile.generic_string() + ".");
                continue;
            }
            const std::filesystem::path targetParent(parent->second);
            const std::filesystem::path targetInclude = (targetParent.parent_path() / include.requestedPath).lexically_normal();
            if (targetInclude.empty() || targetInclude.is_absolute()
                || (!targetInclude.empty() && *targetInclude.begin() == "..")) {
                plan.blockers.push_back("The include path escapes the target project: " + include.requestedPath);
                continue;
            }
            const std::string sourceKey = include.resolvedFile.lexically_normal().generic_string();
            const auto existingMapping = mappedIncludePaths.find(sourceKey);
            if (existingMapping != mappedIncludePaths.end()
                && existingMapping->second != targetInclude) {
                plan.blockers.push_back("One source include resolves to multiple target paths: " + include.resolvedFile.generic_string());
                continue;
            }
            if (existingMapping == mappedIncludePaths.end()) {
                if (!sourceFileReadable(include.resolvedFile)) {
                    plan.blockers.push_back("The resolved include is no longer readable: " + include.resolvedFile.generic_string());
                    continue;
                }
                mappedIncludePaths.emplace(sourceKey, targetInclude);
                FissionScriptImportPlanItem item;
                item.kind = FissionScriptImportPlanItemKind::IncludeFile;
                item.identity = include.resolvedFile.filename().string();
                item.sourcePath = include.resolvedFile;
                item.targetPath = targetInclude;
                item.detail = "Copy the resolved active include while preserving its relative include layout.";
                addPathItem(std::move(item));
            }
        }
    }

    for (const auto& sourceReference : analysis.dependencies) {
        const auto targetReference = std::find_if(
            compatibility.dependencies.begin(), compatibility.dependencies.end(), [&](const auto& candidate) {
                return sourceReference.numericValue.has_value()
                    && !candidate.transitive && candidate.kind == sourceReference.kind
                    && candidate.symbol == sourceReference.symbol
                    && candidate.sourceValue == *sourceReference.numericValue;
            });
        if (targetReference == compatibility.dependencies.end()
            || targetReference->status != FissionScriptTargetStatus::Remappable
            || !targetReference->targetValue) {
            continue;
        }
        if (sourceReference.definitionLocationAmbiguous || sourceReference.definitionFile.empty()
            || sourceReference.definitionLine == 0 || sourceReference.definitionExpression.empty()) {
            plan.blockers.push_back("The definition for source symbol '" + sourceReference.symbol
                + "' is ambiguous or cannot be rewritten safely.");
            continue;
        }
        const auto targetDefinition = mappedIncludePaths.find(sourceReference.definitionFile.lexically_normal().generic_string());
        if (targetDefinition == mappedIncludePaths.end()) {
            plan.blockers.push_back("The defining include for source symbol '" + sourceReference.symbol + "' is not part of the staged include tree.");
            continue;
        }
        FissionScriptImportPlanItem item;
        item.kind = FissionScriptImportPlanItemKind::SymbolRewrite;
        item.identity = sourceReference.symbol;
        item.sourcePath = sourceReference.definitionFile;
        item.targetPath = targetDefinition->second;
        item.sourceValue = sourceReference.numericValue;
        item.targetValue = targetReference->targetValue;
        item.sourceLine = sourceReference.definitionLine;
        item.sourceExpression = sourceReference.definitionExpression;
        item.detail = "Rewrite the defining #define in the staged source/include copy only; the external source remains unchanged.";
        plan.items.push_back(std::move(item));
    }

    if (plan.count(FissionScriptImportPlanItemKind::Prototype) != 0) {
        plan.blockers.push_back("This import references PRO resources. PRO files, art FIDs, message blocks, and FISSION prototype overrides are not part of the first executable import pass.");
    }
    plan.executionReady = plan.blockers.empty()
        && plan.count(FissionScriptImportPlanItemKind::Script) == 1
        && !plan.items.empty();
    return plan;
}

} // namespace geck::fission
