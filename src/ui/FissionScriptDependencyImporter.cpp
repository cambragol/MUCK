#include "FissionScriptDependencyImporter.h"

#include "fission/FissionIds.h"
#include "project/FissionScriptProject.h"
#include "project/FissionScriptProjectStore.h"
#include "project/Project.h"

#include <QDir>
#include <QTemporaryDir>
#include <QUuid>

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace geck {
namespace {

namespace fs = std::filesystem;

struct PendingInstall {
    fs::path destination;
    std::string contents;
    bool mayReplace = false;
    std::optional<std::string> expectedOriginalContents;
};

struct CommittedInstall {
    fs::path destination;
    fs::path temporary;
    fs::path backup;
    bool backedUp = false;
    bool installed = false;
};

void setError(FissionScriptImportResult& result, std::string message)
{
    result.error = std::move(message);
}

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

bool validIdentifier(std::string_view value)
{
    if (value.empty() || !((value.front() >= 'A' && value.front() <= 'Z')
            || (value.front() >= 'a' && value.front() <= 'z') || value.front() == '_')) {
        return false;
    }
    return std::all_of(value.begin() + 1, value.end(), [](unsigned char ch) {
        return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')
            || (ch >= '0' && ch <= '9') || ch == '_';
    });
}

bool readFile(const fs::path& path, std::string& contents, std::string& error)
{
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(path, ec);
    if (ec || status.type() != fs::file_type::regular) {
        error = "Expected a regular file but could not read: " + path.generic_string();
        return false;
    }

    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "Could not open file: " + path.generic_string();
        return false;
    }
    contents.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    if (input.bad()) {
        error = "Could not read file: " + path.generic_string();
        return false;
    }
    return true;
}

bool writeFile(const fs::path& path, std::string_view contents, std::string& error)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) {
        error = "Could not create staging directory for '" + path.generic_string() + "': " + ec.message();
        return false;
    }
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        error = "Could not create staged file: " + path.generic_string();
        return false;
    }
    output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    output.flush();
    if (!output) {
        error = "Could not write staged file: " + path.generic_string();
        return false;
    }
    return true;
}

std::optional<fs::path> resolveSafePath(
    const project::Project& project,
    const fs::path& relativePath,
    std::string& error)
{
    if (relativePath.empty() || relativePath.is_absolute() || relativePath.has_root_name()) {
        error = "An import plan contains an absolute or empty target path.";
        return std::nullopt;
    }
    const auto resolved = project.workspace().resolveContentPath(relativePath.generic_string());
    if (!resolved || !project.workspace().isSafeContentPath(*resolved)) {
        error = "An import target path is not safely contained in the project: " + relativePath.generic_string();
        return std::nullopt;
    }
    return resolved;
}

bool lineIsDefineFor(const std::string& line, std::string_view symbol,
    std::size_t& valueStart, std::size_t& commentStart)
{
    std::size_t cursor = line.find_first_not_of(" \t");
    if (cursor == std::string::npos || line[cursor] != '#') {
        return false;
    }
    ++cursor;
    cursor = line.find_first_not_of(" \t", cursor);
    if (cursor == std::string::npos || line.compare(cursor, 6, "define") != 0) {
        return false;
    }
    cursor += 6;
    if (cursor < line.size() && (std::isalnum(static_cast<unsigned char>(line[cursor])) || line[cursor] == '_')) {
        return false;
    }
    cursor = line.find_first_not_of(" \t", cursor);
    if (cursor == std::string::npos) {
        return false;
    }
    const std::size_t nameStart = cursor;
    while (cursor < line.size()
        && (std::isalnum(static_cast<unsigned char>(line[cursor])) || line[cursor] == '_')) {
        ++cursor;
    }
    if (std::string_view(line).substr(nameStart, cursor - nameStart) != symbol) {
        return false;
    }
    if (cursor < line.size() && line[cursor] == '(') {
        return false;
    }
    valueStart = cursor;
    while (valueStart < line.size() && (line[valueStart] == ' ' || line[valueStart] == '\t')) {
        ++valueStart;
    }
    if (valueStart == line.size()) {
        return false;
    }

    commentStart = line.size();
    const std::size_t lineComment = line.find("//", valueStart);
    const std::size_t blockComment = line.find("/*", valueStart);
    if (lineComment != std::string::npos) commentStart = std::min(commentStart, lineComment);
    if (blockComment != std::string::npos) commentStart = std::min(commentStart, blockComment);
    while (commentStart > valueStart
        && (line[commentStart - 1] == ' ' || line[commentStart - 1] == '\t')) {
        --commentStart;
    }
    return commentStart > valueStart;
}

bool rewriteDefinition(
    std::string& contents,
    std::size_t lineNumber,
    std::string_view symbol,
    std::int64_t targetValue,
    std::string_view expectedExpression,
    std::string& error)
{
    if (lineNumber == 0) {
        error = "The definition line for '" + std::string(symbol) + "' is unavailable.";
        return false;
    }

    std::size_t lineStart = 0;
    for (std::size_t currentLine = 1; currentLine < lineNumber; ++currentLine) {
        const std::size_t newline = contents.find('\n', lineStart);
        if (newline == std::string::npos) {
            error = "The defining line for '" + std::string(symbol) + "' no longer exists in the staged file.";
            return false;
        }
        lineStart = newline + 1;
    }
    const std::size_t newline = contents.find('\n', lineStart);
    const std::size_t lineEnd = newline == std::string::npos ? contents.size() : newline;
    std::string line = contents.substr(lineStart, lineEnd - lineStart);
    const bool hasCarriageReturn = !line.empty() && line.back() == '\r';
    if (hasCarriageReturn) {
        line.pop_back();
    }

    std::size_t valueStart = 0;
    std::size_t commentStart = 0;
    if (!lineIsDefineFor(line, symbol, valueStart, commentStart)) {
        error = "The expected #define for '" + std::string(symbol)
            + "' was not found at its analyzed source line.";
        return false;
    }
    const auto trim = [](std::string_view value) {
        const std::size_t first = value.find_first_not_of(" \t");
        if (first == std::string_view::npos) return std::string_view{};
        const std::size_t last = value.find_last_not_of(" \t");
        return value.substr(first, last - first + 1);
    };
    if (!expectedExpression.empty()
        && trim(std::string_view(line).substr(valueStart, commentStart - valueStart)) != expectedExpression) {
        error = "The definition of '" + std::string(symbol) + "' changed after dependency analysis.";
        return false;
    }
    const std::string replacement = std::to_string(targetValue);
    line.replace(valueStart, commentStart - valueStart, replacement);
    if (hasCarriageReturn) line.push_back('\r');
    contents.replace(lineStart, lineEnd - lineStart, line);

    return true;
}

bool gvarRegistryContainsSymbol(std::string_view contents, std::string_view symbol)
{
    const std::string expected = lowerAscii(symbol);
    std::size_t offset = 0;
    while (offset < contents.size()) {
        const std::size_t newline = contents.find('\n', offset);
        std::string_view line = contents.substr(offset,
            newline == std::string_view::npos ? contents.size() - offset : newline - offset);
        offset = newline == std::string_view::npos ? contents.size() : newline + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        const std::size_t first = line.find_first_not_of(" \t");
        if (first == std::string_view::npos || line[first] == '#' || line.substr(first, 2) == "//") {
            continue;
        }
        const std::size_t equals = line.find('=', first);
        if (equals == std::string_view::npos) continue;
        std::size_t end = equals;
        if (end > first && line[end - 1] == ':') --end;
        while (end > first && (line[end - 1] == ' ' || line[end - 1] == '\t')) --end;
        if (lowerAscii(line.substr(first, end - first)) == expected) return true;
    }
    return false;
}

bool gvarRegistryHasIndexCollision(
    std::string_view contents,
    std::string_view modName,
    const std::vector<const fission::FissionScriptImportPlanItem*>& plannedEntries,
    std::string& conflictingSymbol)
{
    std::size_t offset = 0;
    while (offset < contents.size()) {
        const std::size_t newline = contents.find('\n', offset);
        std::string_view line = contents.substr(offset,
            newline == std::string_view::npos ? contents.size() - offset : newline - offset);
        offset = newline == std::string_view::npos ? contents.size() : newline + 1;
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);

        std::size_t start = 0;
        while (start < line.size() && std::isspace(static_cast<unsigned char>(line[start]))) ++start;
        if (start == line.size() || line[start] == '#'
            || (line[start] == '/' && start + 1 < line.size() && line[start + 1] == '/')) {
            continue;
        }
        const std::size_t equals = line.find('=', start);
        if (equals == std::string_view::npos) continue;
        std::size_t symbolEnd = equals;
        if (symbolEnd > start && line[symbolEnd - 1] == ':') --symbolEnd;
        while (symbolEnd > start && std::isspace(static_cast<unsigned char>(line[symbolEnd - 1]))) --symbolEnd;
        const std::string_view existingSymbol = line.substr(start, symbolEnd - start);
        if (existingSymbol.empty() || existingSymbol.size() >= 128) continue;

        const auto existingIndex = static_cast<std::int64_t>(
            fission::makeGvarIndex(modName, existingSymbol));
        for (const auto* planned : plannedEntries) {
            if (planned->targetValue && existingIndex == *planned->targetValue
                && lowerAscii(existingSymbol) != lowerAscii(planned->identity)) {
                conflictingSymbol.assign(existingSymbol);
                return true;
            }
        }
    }
    return false;
}

bool safeExistingRegularFile(const fs::path& path, bool allowMissing, std::string& error)
{
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(path, ec);
    if (ec == std::errc::no_such_file_or_directory
        || (!ec && status.type() == fs::file_type::not_found)) {
        if (allowMissing) return true;
        error = "A required project output is missing: " + path.generic_string();
        return false;
    }
    if (ec || status.type() != fs::file_type::regular) {
        error = "A project output path is not a regular file: " + path.generic_string();
        return false;
    }
    return true;
}

void rollbackInstalls(
    const std::vector<CommittedInstall>& committed,
    const std::vector<fs::path>& createdDirectories)
{
    for (auto it = committed.rbegin(); it != committed.rend(); ++it) {
        std::error_code ec;
        if (it->installed) {
            fs::remove(it->destination, ec);
        }
        ec.clear();
        fs::remove(it->temporary, ec);
        if (it->backedUp) {
            ec.clear();
            fs::rename(it->backup, it->destination, ec);
        }
    }
    for (const fs::path& directory : createdDirectories) {
        std::error_code ec;
        fs::remove(directory, ec);
    }
}

bool installFiles(
    const project::Project& project,
    const std::vector<PendingInstall>& installs,
    std::vector<CommittedInstall>& committed,
    std::vector<fs::path>& createdDirectories,
    std::string& error)
{
    std::unordered_set<std::string> createdDirectoryKeys;
    const fs::path workspaceRoot = project.workspace().rootPath();
    const std::string transactionId = QUuid::createUuid().toString(QUuid::WithoutBraces).toStdString();
    for (const PendingInstall& install : installs) {
        if (!project.workspace().isSafeContentPath(install.destination)) {
            error = "A staged output path is no longer safely contained in the project: " + install.destination.generic_string();
            rollbackInstalls(committed, createdDirectories);
            return false;
        }
        std::error_code ec;
        fs::path directory = install.destination.parent_path();
        while (!directory.empty() && directory != workspaceRoot && directory != directory.root_path()) {
            ec.clear();
            const fs::file_status directoryStatus = fs::symlink_status(directory, ec);
            if (ec == std::errc::no_such_file_or_directory
                || (!ec && directoryStatus.type() == fs::file_type::not_found)) {
                const std::string key = directory.lexically_normal().generic_string();
                if (createdDirectoryKeys.insert(key).second) {
                    createdDirectories.push_back(directory);
                }
            } else {
                break;
            }
            directory = directory.parent_path();
        }
        ec.clear();
        fs::create_directories(install.destination.parent_path(), ec);
        if (ec) {
            error = "Could not create project output directory: " + ec.message();
            rollbackInstalls(committed, createdDirectories);
            return false;
        }

        const fs::file_status status = fs::symlink_status(install.destination, ec);
        const bool exists = !ec && status.type() != fs::file_type::not_found;
        if (ec != std::errc::no_such_file_or_directory && ec) {
            error = "Could not inspect project output '" + install.destination.generic_string() + "': " + ec.message();
            rollbackInstalls(committed, createdDirectories);
            return false;
        }
        ec.clear();
        if (exists && (!install.mayReplace || status.type() != fs::file_type::regular)) {
            error = "A project file appeared at an import destination after planning: " + install.destination.generic_string();
            rollbackInstalls(committed, createdDirectories);
            return false;
        }
        if (install.mayReplace) {
            if (exists != install.expectedOriginalContents.has_value()) {
                error = "The target project file changed while the import was being prepared: "
                    + install.destination.generic_string();
                rollbackInstalls(committed, createdDirectories);
                return false;
            }
            if (exists) {
                std::string currentContents;
                std::string readError;
                if (!readFile(install.destination, currentContents, readError)
                    || currentContents != *install.expectedOriginalContents) {
                    error = "The target project file changed while the import was being prepared: "
                        + install.destination.generic_string();
                    rollbackInstalls(committed, createdDirectories);
                    return false;
                }
            }
        }

        const fs::path temporaryPath = install.destination.parent_path()
            / (install.destination.filename().string() + ".tmp." + transactionId);
        const fs::path backupPath = install.destination.parent_path()
            / (install.destination.filename().string() + ".bak." + transactionId);
        {
            std::ofstream output(temporaryPath, std::ios::binary | std::ios::trunc);
            if (!output) {
                error = "Could not create temporary project output: " + temporaryPath.generic_string();
                rollbackInstalls(committed, createdDirectories);
                return false;
            }
            output.write(install.contents.data(), static_cast<std::streamsize>(install.contents.size()));
            output.flush();
            if (!output) {
                output.close();
                fs::remove(temporaryPath, ec);
                error = "Could not write temporary project output: " + temporaryPath.generic_string();
                rollbackInstalls(committed, createdDirectories);
                return false;
            }
        }

        CommittedInstall state;
        state.destination = install.destination;
        state.temporary = temporaryPath;
        state.backup = backupPath;
        if (exists) {
            fs::rename(install.destination, backupPath, ec);
            if (ec) {
                const std::string backupError = ec.message();
                std::error_code cleanupError;
                fs::remove(temporaryPath, cleanupError);
                error = "Could not preserve the existing project file before update: " + backupError;
                rollbackInstalls(committed, createdDirectories);
                return false;
            }
            state.backedUp = true;
        }
        committed.push_back(state);
        fs::rename(temporaryPath, install.destination, ec);
        if (ec) {
            error = "Could not install project output '" + install.destination.generic_string() + "': " + ec.message();
            rollbackInstalls(committed, createdDirectories);
            return false;
        }
        committed.back().installed = true;
    }
    return true;
}

void cleanupBackups(const std::vector<CommittedInstall>& committed)
{
    for (const CommittedInstall& install : committed) {
        if (install.backedUp) {
            std::error_code ec;
            fs::remove(install.backup, ec);
        }
    }
}

} // namespace

FissionScriptImportResult FissionScriptDependencyImporter::execute(
    const fission::FissionScriptDependencyImportPlan& plan,
    const project::Project& targetProject,
    const FissionScriptImportTargetValidator& validateTarget,
    bool replaceExistingProgram)
{
    FissionScriptImportResult result;
    if (!targetProject.isFissionMod()) {
        setError(result, "SSL dependency imports are only supported for FISSION mod projects.");
        return result;
    }
    if (plan.count(fission::FissionScriptImportPlanItemKind::Prototype) != 0) {
        setError(result, "This import contains PRO dependencies, which are not yet supported by the transactional importer.");
        return result;
    }
    if (!plan.previewable || !plan.executionReady || !plan.blockers.empty()) {
        setError(result, "The import plan is not execution-ready. Review its blockers before attempting an import.");
        return result;
    }

    const auto scriptItems = std::count_if(plan.items.begin(), plan.items.end(), [](const auto& item) {
        return item.kind == fission::FissionScriptImportPlanItemKind::Script;
    });
    if (scriptItems != 1 || plan.scriptName.empty()) {
        setError(result, "The first executable import pass requires exactly one root SSL script.");
        return result;
    }
    for (const auto& item : plan.items) {
        if (item.kind != fission::FissionScriptImportPlanItemKind::GlobalVariable
            && item.kind != fission::FissionScriptImportPlanItemKind::Script
            && item.kind != fission::FissionScriptImportPlanItemKind::IncludeFile
            && item.kind != fission::FissionScriptImportPlanItemKind::SymbolRewrite) {
            setError(result, "The import plan contains an unsupported dependency kind: " + item.identity);
            return result;
        }
    }

    std::string error;
    auto scriptProject = project::FissionScriptProjectStore::load(targetProject, &error);
    if (!scriptProject) {
        setError(result, "Could not load target FISSION script metadata: " + error);
        return result;
    }

    const auto scriptItem = std::find_if(plan.items.begin(), plan.items.end(), [](const auto& item) {
        return item.kind == fission::FissionScriptImportPlanItemKind::Script;
    });
    const auto expectedSourcePath = project::fissionScriptSourceRelativePath(plan.scriptName);
    const auto expectedProgramPath = project::fissionScriptProgramRelativePath(plan.scriptName);
    if (!expectedSourcePath || !expectedProgramPath || scriptItem->identity != plan.scriptName
        || scriptItem->targetPath != fs::path(*expectedSourcePath)) {
        setError(result, "The root SSL path or identity in the import plan is inconsistent.");
        return result;
    }
    if (!scriptItem->localVarsCount || *scriptItem->localVarsCount < 0) {
        setError(result, "The source script's local_vars count is missing or invalid; it cannot be registered safely.");
        return result;
    }

    const auto programPath = resolveSafePath(targetProject, fs::path(*expectedProgramPath), error);
    if (!programPath) {
        setError(result, std::move(error));
        return result;
    }
    if (!safeExistingRegularFile(*programPath, true, error)) {
        setError(result, std::move(error));
        return result;
    }
    std::optional<std::string> expectedExistingProgram;
    std::error_code programStatusError;
    const fs::file_status programStatus = fs::symlink_status(*programPath, programStatusError);
    const bool programExists = !programStatusError && programStatus.type() != fs::file_type::not_found;
    if (programStatusError != std::errc::no_such_file_or_directory && programStatusError) {
        setError(result, "Could not inspect the target compiled script path: " + programStatusError.message());
        return result;
    }
    if (programExists) {
        if (!replaceExistingProgram) {
            setError(result, "The target compiled script path is already occupied: " + expectedProgramPath.value());
            return result;
        }
        if (programStatus.type() != fs::file_type::regular) {
            setError(result, "The existing compiled script path is not a regular file: " + expectedProgramPath.value());
            return result;
        }
        std::string existingProgram;
        if (!readFile(*programPath, existingProgram, error)) {
            setError(result, "The existing compiled script could not be preserved: " + error);
            return result;
        }
        expectedExistingProgram = std::move(existingProgram);
    }

    if (lowerAscii(scriptItem->sourcePath.stem().string()) != lowerAscii(plan.scriptName)) {
        setError(result, "The source SSL filename does not match the script identity in the import plan.");
        return result;
    }

    const std::string metadataName = lowerAscii(plan.scriptName);
    if (std::any_of(scriptProject->scripts.begin(), scriptProject->scripts.end(), [&](const auto& entry) {
            return lowerAscii(entry.name) == metadataName;
        })) {
        setError(result, "The target script project already contains '" + plan.scriptName + "'.");
        return result;
    }

    QTemporaryDir temporary(QDir::tempPath() + QStringLiteral("/muck-fission-ssl-import-XXXXXX"));
    if (!temporary.isValid()) {
        setError(result, "Could not create a temporary workspace for the SSL import: "
            + temporary.errorString().toUtf8().toStdString());
        return result;
    }
    const fs::path stagingRoot = fs::path(temporary.path().toStdString()) / "project";
    project::Project stagingProject = project::Project::create(targetProject.descriptor(), stagingRoot);
    if (!stagingProject.createWorkspace(&error)) {
        setError(result, "Could not create the temporary import workspace: " + error);
        return result;
    }

    std::map<std::string, fs::path> stagedTargets;
    std::unordered_map<std::string, std::vector<const fission::FissionScriptImportPlanItem*>> gvarEntries;
    std::unordered_map<std::int64_t, std::string> plannedGvarIndices;
    for (const auto& item : plan.items) {
        if (item.kind == fission::FissionScriptImportPlanItemKind::Script
            || item.kind == fission::FissionScriptImportPlanItemKind::IncludeFile) {
            if (item.sourcePath.empty() || item.targetPath.empty()) {
                setError(result, "A source or target path is missing for import item '" + item.identity + "'.");
                return result;
            }
            const std::string key = lowerAscii(item.targetPath.generic_string());
            if (stagedTargets.contains(key)) {
                setError(result, "Two source files map to the same target path: " + item.targetPath.generic_string());
                return result;
            }
            const auto stagePath = resolveSafePath(stagingProject, item.targetPath, error);
            if (!stagePath) {
                setError(result, "Unsafe staged path: " + error);
                return result;
            }
            std::string contents;
            if (!readFile(item.sourcePath, contents, error)
                || !writeFile(*stagePath, contents, error)) {
                setError(result, std::move(error));
                return result;
            }
            stagedTargets.emplace(key, *stagePath);
        } else if (item.kind == fission::FissionScriptImportPlanItemKind::GlobalVariable
            && !item.targetPath.empty()) {
            if (!item.initialValue || !item.targetValue || !validIdentifier(item.identity)
                || *item.targetValue < 0 || *item.targetValue > std::numeric_limits<int>::max()
                || static_cast<std::int64_t>(fission::makeGvarIndex(targetProject.descriptor().internalName, item.identity)) != *item.targetValue) {
                setError(result, "A planned GVAR entry has an invalid identity, default, or target index: " + item.identity);
                return result;
            }
            const auto [indexIt, inserted] = plannedGvarIndices.emplace(*item.targetValue, lowerAscii(item.identity));
            if (!inserted && indexIt->second != lowerAscii(item.identity)) {
                setError(result, "Two imported GVAR identities resolve to the same target index: " + item.identity);
                return result;
            }
            gvarEntries[lowerAscii(item.targetPath.generic_string())].push_back(&item);
        }
    }

    for (const auto& item : plan.items) {
        if (item.kind != fission::FissionScriptImportPlanItemKind::SymbolRewrite) {
            continue;
        }
        if (!item.sourceValue || !item.targetValue || item.sourceLine == 0 || item.sourceExpression.empty()) {
            setError(result, "The symbol rewrite lacks a verified source value, target value, or definition line: " + item.identity);
            return result;
        }
        const std::string key = lowerAscii(item.targetPath.generic_string());
        const auto target = stagedTargets.find(key);
        if (target == stagedTargets.end()) {
            setError(result, "The defining source file is not part of the staged import: " + item.identity);
            return result;
        }
        std::string contents;
        if (!readFile(target->second, contents, error)
            || !rewriteDefinition(contents, item.sourceLine, item.identity,
                *item.targetValue, item.sourceExpression, error)
            || !writeFile(target->second, contents, error)) {
            setError(result, "Could not remap '" + item.identity + "': " + error);
            return result;
        }
    }

    result.compilation = FissionScriptCompiler::compile(stagingProject, plan.scriptName);
    if (!result.compilation.success) {
        setError(result, "The staged SSL failed to compile. No target project files were changed."
            + (result.compilation.error.empty() ? std::string() : " " + result.compilation.error));
        return result;
    }

    if (validateTarget) {
        if (!scriptItem->targetValue || *scriptItem->targetValue < 0
            || *scriptItem->targetValue > std::numeric_limits<int>::max()) {
            setError(result, "The planned target script index is missing or invalid.");
            return result;
        }
        std::vector<std::pair<int, std::string>> plannedSlots;
        for (const auto& [pathKey, entries] : gvarEntries) {
            (void)pathKey;
            for (const auto* entry : entries) {
                plannedSlots.emplace_back(static_cast<int>(*entry->targetValue), entry->identity);
            }
        }
        if (!validateTarget(plan.scriptName, static_cast<int>(*scriptItem->targetValue), plannedSlots, error)) {
            setError(result, "The mounted target registries changed or became invalid during import preparation: " + error);
            return result;
        }
    }

    std::vector<PendingInstall> installs;
    installs.reserve(stagedTargets.size() + gvarEntries.size() + 1);
    for (const auto& [key, stagePath] : stagedTargets) {
        (void)key;
        std::string contents;
        if (!readFile(stagePath, contents, error)) {
            setError(result, "Could not read compiled staging input: " + error);
            return result;
        }
        const fs::path relative = stagePath.lexically_relative(stagingRoot);
        const auto destination = resolveSafePath(targetProject, relative, error);
        if (!destination) {
            setError(result, "Unsafe final import path: " + error);
            return result;
        }
        if (!safeExistingRegularFile(*destination, true, error) || fs::exists(*destination)) {
            setError(result, error.empty()
                ? "An import destination is already occupied: " + relative.generic_string()
                : error);
            return result;
        }
        installs.push_back({ *destination, std::move(contents), false, std::nullopt });
    }

    std::string bytecode;
    if (!readFile(stagingRoot / fs::path(*expectedProgramPath), bytecode, error)) {
        setError(result, "The staged compiler output is missing: " + error);
        return result;
    }
    installs.push_back({ *programPath, std::move(bytecode), replaceExistingProgram, expectedExistingProgram });

    for (const auto& [pathKey, entries] : gvarEntries) {
        if (entries.empty()) continue;
        const fs::path relative = entries.front()->targetPath;
        if (lowerAscii(relative.generic_string()) != pathKey) {
            setError(result, "The planned GVAR registry path is inconsistent.");
            return result;
        }
        const auto destination = resolveSafePath(targetProject, relative, error);
        if (!destination) {
            setError(result, std::move(error));
            return result;
        }
        std::string contents;
        std::error_code ec;
        const fs::file_status status = fs::symlink_status(*destination, ec);
        const bool exists = !ec && status.type() != fs::file_type::not_found;
        if (ec != std::errc::no_such_file_or_directory && ec) {
            setError(result, "Could not inspect target GVAR registry: " + ec.message());
            return result;
        }
        if (exists) {
            if (status.type() != fs::file_type::regular || !readFile(*destination, contents, error)) {
                setError(result, error.empty() ? "The target GVAR registry is not a regular file." : error);
                return result;
            }
        }
        const std::optional<std::string> expectedOriginalContents = exists
            ? std::optional<std::string>(contents) : std::nullopt;
        if (!contents.empty() && contents.back() != '\n') contents.push_back('\n');
        std::string conflictingSymbol;
        if (gvarRegistryHasIndexCollision(contents, targetProject.descriptor().internalName,
                entries, conflictingSymbol)) {
            setError(result, "The target GVAR registry now contains a different identity with the planned hashed slot: "
                + conflictingSymbol + ". Rebuild the import plan before retrying.");
            return result;
        }
        std::unordered_set<std::string> appended;
        for (const auto* entry : entries) {
            const std::string symbolKey = lowerAscii(entry->identity);
            if (!appended.insert(symbolKey).second || gvarRegistryContainsSymbol(contents, entry->identity)) {
                setError(result, "The target GVAR registry already contains or repeats the planned identity: " + entry->identity);
                return result;
            }
            contents += entry->identity + " := " + std::to_string(*entry->initialValue) + ";\n";
        }
        PendingInstall gvarInstall{ *destination, std::move(contents), true, std::nullopt };
        gvarInstall.expectedOriginalContents = expectedOriginalContents;
        installs.push_back(std::move(gvarInstall));
    }

    project::FissionScriptDefinition importedScript;
    importedScript.name = plan.scriptName;
    importedScript.localVarsCount = *scriptItem->localVarsCount;
    importedScript.sourceAvailable = true;
    scriptProject->scripts.push_back(std::move(importedScript));

    std::vector<CommittedInstall> committed;
    std::vector<fs::path> createdDirectories;
    if (!installFiles(targetProject, installs, committed, createdDirectories, error)) {
        setError(result, "Could not commit the staged SSL import: " + error);
        return result;
    }

    if (!project::FissionScriptProjectStore::save(targetProject, *scriptProject, &error)) {
        rollbackInstalls(committed, createdDirectories);
        setError(result, "Could not commit FISSION script registration metadata; imported files were rolled back: " + error);
        return result;
    }

    cleanupBackups(committed);
    result.success = true;
    return result;
}

} // namespace geck
