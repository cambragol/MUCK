#include "ScriptSourceLocator.h"

#include "DataFileSystem.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace geck::resource {

namespace {

    std::string toLower(std::string s) {
        std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    // Every regular file under `root` whose lowercased filename equals `wantedFilename`. Uses the
    // error_code iterator overloads so an unreadable subtree is skipped rather than throwing.
    std::vector<std::filesystem::path> filesNamed(const std::filesystem::path& root,
        std::string_view wantedFilename) {
        std::vector<std::filesystem::path> matches;
        std::error_code ec;
        auto it = std::filesystem::recursive_directory_iterator(root,
            std::filesystem::directory_options::skip_permission_denied, ec);
        const std::filesystem::recursive_directory_iterator end;
        while (!ec && it != end) {
            if (it->is_regular_file(ec) && toLower(it->path().filename().string()) == wantedFilename) {
                matches.push_back(it->path());
            }
            it.increment(ec);
        }
        return matches;
    }

    std::optional<std::filesystem::path> resolveDirectoryIgnoreCase(
        const std::filesystem::path& root, const std::filesystem::path& relativePath) {
        std::error_code ec;
        if (!std::filesystem::is_directory(root, ec) || ec || relativePath.empty() || relativePath.is_absolute()) {
            return std::nullopt;
        }

        std::filesystem::path current = root;
        for (const auto& component : relativePath) {
            if (component.empty() || component == ".") {
                continue;
            }
            if (component == "..") {
                return std::nullopt;
            }

            const std::string wanted = toLower(component.string());
            bool found = false;
            std::filesystem::directory_iterator it(current, ec);
            const std::filesystem::directory_iterator end;
            for (; !ec && it != end; it.increment(ec)) {
                if (toLower(it->path().filename().string()) != wanted) {
                    continue;
                }
                std::error_code childError;
                if (!it->is_directory(childError) || childError) {
                    continue;
                }
                current = it->path();
                found = true;
                break;
            }
            if (!found) {
                return std::nullopt;
            }
        }
        return current;
    }

    std::optional<ScriptFileLocation> locateFirstExisting(const DataFileSystem& files,
        std::initializer_list<std::filesystem::path> vfsCandidates) {
        for (const std::filesystem::path& vfsPath : vfsCandidates) {
            if (!files.exists(vfsPath)) {
                continue;
            }
            ScriptFileLocation location;
            location.vfsPath = vfsPath;
            if (const auto info = files.sourceInfo(vfsPath);
                info && info->kind == MountedSourceInfo::Kind::Directory) {
                // sourceInfo() reports the winning mount's root; the file itself sits at
                // root/<vfs path>.
                location.sourceRoot = info->sourcePath;
                location.diskPath = info->sourcePath / vfsPath;
            } else {
                // A DAT mount, or an unresolvable source: treat as read-only either way.
                location.insideDat = true;
            }
            return location;
        }
        return std::nullopt;
    }

} // namespace

std::string scriptBaseName(const std::string& lstEntry) {
    std::string name = lstEntry;

    // scripts.lst comments should already be split off by the Lst reader; tolerate a raw line anyway.
    if (const std::size_t semicolon = name.find(';'); semicolon != std::string::npos) {
        name.erase(semicolon);
    }

    const auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
    name.erase(name.begin(), std::ranges::find_if_not(name, isSpace));
    name.erase(std::find_if_not(name.rbegin(), name.rend(), isSpace).base(), name.end());

    if (const std::size_t dot = name.rfind('.'); dot != std::string::npos) {
        name.erase(dot);
    }

    std::ranges::transform(name, name.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name;
}

std::optional<ScriptFileLocation> locateScriptSource(const DataFileSystem& files, const std::string& baseName) {
    if (baseName.empty()) {
        return std::nullopt;
    }
    return locateFirstExisting(files,
        { "scripts/" + baseName + ".ssl", "scripts/source/" + baseName + ".ssl" });
}

std::vector<ScriptFileLocation> findScriptSources(const DataFileSystem& files, const std::string& baseName) {
    std::vector<ScriptFileLocation> matches;
    if (baseName.empty()) {
        return matches;
    }

    const std::string wanted = toLower(baseName);
    for (const std::filesystem::path& listedPath : files.list("*")) {
        if (toLower(listedPath.extension().string()) != ".ssl"
            || toLower(listedPath.stem().string()) != wanted) {
            continue;
        }

        // DataFileSystem::list() returns root-qualified VFS paths (for example,
        // "/BIS_mapper/scripts/foo.ssl"). ScriptFileLocation exposes VFS paths
        // relative to the mounted root, and native paths must be joined using
        // that relative portion. Passing a root-qualified path to operator/ would
        // discard the mount's sourcePath and incorrectly produce a filesystem-root path.
        const std::filesystem::path relativePath = listedPath.has_root_path()
            ? listedPath.relative_path()
            : listedPath;

        ScriptFileLocation location;
        location.vfsPath = relativePath;
        if (const auto info = files.sourceInfo(listedPath);
            info && info->kind == MountedSourceInfo::Kind::Directory) {
            location.sourceRoot = info->sourcePath;
            location.diskPath = info->sourcePath / relativePath;
        } else {
            // A DAT source (or a source whose mount cannot be resolved) remains readable
            // through DataFileSystem but cannot be edited in place.
            location.insideDat = true;
        }
        matches.push_back(std::move(location));
    }
    return matches;
}

std::optional<ScriptSourceInRoot> findScriptSourceInRoots(const std::vector<std::filesystem::path>& sourceRoots,
    const std::string& baseName, bool* ambiguous) {
    if (ambiguous != nullptr) {
        *ambiguous = false;
    }
    if (baseName.empty()) {
        return std::nullopt;
    }

    const std::string wanted = toLower(baseName) + ".ssl";

    for (const std::filesystem::path& root : sourceRoots) {
        if (std::error_code ec; !std::filesystem::is_directory(root, ec)) {
            continue;
        }

        std::vector<std::filesystem::path> matches = filesNamed(root, wanted);
        if (matches.empty()) {
            continue;
        }
        // Pick the lexicographically smallest so the result is stable across filesystems
        // (recursive_directory_iterator order is unspecified). The RP has exactly one colliding
        // stem (waypnt: vault13 vs ncr), so this only bites there.
        std::ranges::sort(matches);
        if (ambiguous != nullptr && matches.size() > 1) {
            *ambiguous = true;
        }
        return ScriptSourceInRoot{ root, matches.front() };
    }

    return std::nullopt;
}

std::optional<ScriptSourceInRoot> findScriptSourceInExternalRoot(
    const std::filesystem::path& externalRoot, const std::string& baseName, bool* ambiguous) {
    if (ambiguous != nullptr) {
        *ambiguous = false;
    }
    if (externalRoot.empty() || baseName.empty()) {
        return std::nullopt;
    }

    // When an installation root contains engine DATs and a loose data/ directory,
    // ExternalResourceSourceManager mounts data/ rather than the installation root.
    // Several conversions keep their SSL source trees alongside data/, so those
    // directories must be searched independently of the runtime resource VFS.
    static const std::vector<std::filesystem::path> sourceDirectories = {
        "scripts",
        "scripts_src",
        "BIS_mapper",
        "data/scripts",
        "data/scripts_src",
        "data/BIS_mapper",
    };

    std::vector<ScriptSourceInRoot> matches;
    bool hasNestedAmbiguity = false;
    for (const auto& relativeDirectory : sourceDirectories) {
        const auto root = resolveDirectoryIgnoreCase(externalRoot, relativeDirectory);
        if (!root) {
            continue;
        }

        bool rootAmbiguous = false;
        const auto match = findScriptSourceInRoots({ *root }, baseName, &rootAmbiguous);
        hasNestedAmbiguity = hasNestedAmbiguity || rootAmbiguous;
        if (match) {
            matches.push_back(*match);
        }
    }

    if (matches.size() > 1 || hasNestedAmbiguity) {
        if (ambiguous != nullptr) {
            *ambiguous = true;
        }
        return std::nullopt;
    }
    if (matches.empty()) {
        return std::nullopt;
    }
    return matches.front();
}

} // namespace geck::resource
