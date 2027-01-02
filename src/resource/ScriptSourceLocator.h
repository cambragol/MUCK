#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace geck::resource {

class DataFileSystem;

/// A script's SSL source found inside a marked source-root directory (e.g. FRP scripts_src).
struct ScriptSourceInRoot {
    std::filesystem::path sourceRoot; // the marked root it was found under (the editor's workspace folder)
    std::filesystem::path file;       // native path to the <name>.ssl within that root
};

using ScriptSourceRootIndex = std::unordered_map<std::string, std::vector<ScriptSourceInRoot>>;

/// Find `<baseName>.ssl` (case-insensitive) anywhere under the given native source roots, searched
/// in order. The RP organizes sources by area (scripts_src/<area>/<name>.ssl) with the compiled
/// .int flat, so the match is by base name regardless of subdirectory — never by the source layout.
/// `.ssl.tmp` preprocessor artefacts are ignored. On a duplicate stem the lexicographically smallest
/// path wins (deterministic); pass `ambiguous` to learn a collision happened. nullopt when unmatched.
std::optional<ScriptSourceInRoot> findScriptSourceInRoots(const std::vector<std::filesystem::path>& sourceRoots,
    const std::string& baseName, bool* ambiguous = nullptr);

/// Find a script source under common source-tree directories at an external game root.
/// External game mounts may expose only their loose data/ directory to the VFS, while
/// source trees such as BIS_mapper/ or scripts_src/ live beside it.
std::optional<ScriptSourceInRoot> findScriptSourceInExternalRoot(const std::filesystem::path& externalRoot,
    const std::string& baseName, bool* ambiguous = nullptr);

/// A script file resolved through the VFS: where its winning copy lives and whether it can be
/// edited/overwritten in place.
struct ScriptFileLocation {
    std::filesystem::path vfsPath;  // VFS path with generic separators, e.g. "scripts/artemple.ssl"
    std::filesystem::path diskPath; // native path when the winning mount is a directory, else empty
    std::filesystem::path sourceRoot; // native root of the winning directory mount, else empty
    bool insideDat = false;         // the winning mount is a DAT archive (read-only)
};

using ScriptSourceIndex = std::unordered_map<std::string, std::vector<ScriptFileLocation>>;

/// The bare program name a scripts.lst entry denotes: "ARTEMPLE.INT ; comment" -> "artemple".
/// Lowercased, matching the path convention of the shipped DATs (and the derived
/// scripts/<name>.int / scripts/<name>.ssl probe paths). Empty when the entry is blank.
std::string scriptBaseName(const std::string& lstEntry);

/// The .ssl source for `baseName`, probing scripts/<base>.ssl then scripts/source/<base>.ssl
/// (both layouts appear in modder toolchains). nullopt when no mounted source exists.
std::optional<ScriptFileLocation> locateScriptSource(const DataFileSystem& files, const std::string& baseName);

/// Index matching SSL files from a mounted VFS in one enumeration. When `baseNames` is empty,
/// every mounted SSL is indexed; otherwise only the requested case-insensitive stems are kept.
/// This is intended for catalogue views that resolve many scripts at once.
ScriptSourceIndex indexScriptSources(const DataFileSystem& files,
    const std::vector<std::string>& baseNames = {});

/// Index SSL files under the common source-tree directories of one external game root.
/// Each tree is traversed once, rather than once per script name.
ScriptSourceRootIndex indexScriptSourcesInExternalRoot(
    const std::filesystem::path& externalRoot,
    const std::vector<std::string>& baseNames = {});

/// Find every mounted .ssl whose filename stem matches `baseName` (case-insensitive).
/// Unlike locateScriptSource(), this also searches source-tree layouts such as BIS_mapper
/// and scripts_src. Multiple results are returned so callers can reject ambiguous matches.
std::vector<ScriptFileLocation> findScriptSources(const DataFileSystem& files, const std::string& baseName);

} // namespace geck::resource
