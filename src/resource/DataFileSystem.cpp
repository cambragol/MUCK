#include "DataFileSystem.h"

#include "util/GameDataPathResolver.h"
#include "reader/ReaderExceptions.h"
#include "resource/PathUtils.h"
#include "vfs/Dat2FileSystem.hpp"
#include "vfs/VfsppNativeFileSystem.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <iterator>
#include <regex>
#include <spdlog/spdlog.h>

namespace geck::resource {

DataFileSystem::DataFileSystem()
    : _vfs(std::make_shared<vfspp::VirtualFileSystem<vfspp::MultiThreadedPolicy>>()) {
}

void DataFileSystem::clear() {
    const std::scoped_lock lock(_mutex);
    _vfs = std::make_shared<vfspp::VirtualFileSystem<vfspp::MultiThreadedPolicy>>();
    _caseInsensitivePathIndex.clear();
    _caseInsensitivePathIndexDirty = true;
}

namespace {

    // ".dat" in any case: Fallout 1 ships MASTER.DAT and CRITTER.DAT.
    bool isDatArchive(const std::filesystem::path& path) {
        std::string ext = path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
        return ext == ".dat";
    }

    // Resolves a user-supplied data path to the directory or archive to mount. nullopt when it cannot
    // be used: a macOS .app without a recognised Fallout 2 layout, or an unresolvable path.
    //
    // An install mounts its loose `data` folder, not its root (util::looseDataDirectory): every lookup
    // here is data-relative ("proto/scenery/scenery.lst"), so mounting the root would hide those files
    // under "/data/..." and let the packaged DATs answer in their place.
    std::optional<std::filesystem::path> resolveMountRoot(const std::filesystem::path& path) {
        if (isDatArchive(path)) {
            return path;
        }
        if (auto resolved = util::resolveLooseDataDirectory(path)) {
            return resolved;
        }
        // Never fall through to mounting a raw .app root - NativeFileSystem would traverse Wine dosdevices
        // symlinks.
        if (path.extension() == ".app") {
            spdlog::warn("macOS bundle '{}' does not contain a recognized Fallout 2 data layout", path.string());
            return std::nullopt;
        }
        if (path.empty()) {
            spdlog::warn("Skipping unresolvable data path: {}", path.string());
            return std::nullopt;
        }
        return path;
    }

} // namespace

void DataFileSystem::addDataPath(const std::filesystem::path& path) {
    const std::scoped_lock lock(_mutex);
    const auto mountRoot = resolveMountRoot(path);
    if (!mountRoot) {
        return;
    }
    if (*mountRoot != path) {
        spdlog::info("Resolved data path '{}' to '{}'", path.string(), mountRoot->string());
    }

    std::error_code ec;
    vfspp::IFileSystemPtr fileSystem;
    if (std::filesystem::is_directory(*mountRoot, ec)) {
        // Mount only this directory's loose files; its master.dat/critter.dat are explicit data-path
        // entries of their own (see util::expandDataPaths) rather than silently nested-mounted here.
        fileSystem = std::make_shared<vfspp::NativeFileSystem<vfspp::MultiThreadedPolicy>>("/", mountRoot->string());
    } else if (isDatArchive(*mountRoot)) {
        fileSystem = std::shared_ptr<geck::GeckDat2FileSystem>(new geck::GeckDat2FileSystem("/", mountRoot->string()));
    } else {
        spdlog::error("Unsupported data location: {}", mountRoot->string());
        return;
    }

    const auto mountStart = std::chrono::steady_clock::now();
    if (!fileSystem->Initialize() || !fileSystem->IsInitialized()) {
        spdlog::error("Failed to initialize data path: {}", mountRoot->string());
        return;
    }
    // Mount duration is the dominant cold-start cost (DAT index parse / directory walk);
    // log it so slow startups are attributable per data path from the Log panel.
    spdlog::info("Mounted '{}' in {}ms", mountRoot->filename().string(),
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - mountStart).count());

    _vfs->AddFileSystem("/", fileSystem);
    _caseInsensitivePathIndexDirty = true;
}

std::optional<std::vector<uint8_t>> DataFileSystem::readRawBytes(const std::filesystem::path& path) const {
    const std::scoped_lock lock(_mutex);
    if (!_vfs) {
        return std::nullopt;
    }

    const std::filesystem::path vfsPath = normalizeVfsPath(path);
    const std::string requestedPath = PathUtils::toVfsPath(vfsPath);
    const std::string resolvedPath = resolveIndexedPathCaseInsensitive(requestedPath).value_or(requestedPath);
    try {
        vfspp::IFilePtr file = _vfs->OpenFile(resolvedPath, vfspp::IFile::FileMode::Read);
        if ((!file || !file->IsOpened()) && resolvedPath != requestedPath) {
            file = _vfs->OpenFile(requestedPath, vfspp::IFile::FileMode::Read);
        }
        if (!file || !file->IsOpened()) {
            return std::nullopt;
        }

        std::vector<uint8_t> data(file->Size());
        const size_t bytesRead = file->Read(data, file->Size());
        if (bytesRead != data.size()) {
            data.resize(bytesRead);
        }

        return data;
    } catch (const FileReaderException& e) {
        // A corrupt or truncated archive entry must not crash the app: surface it as "no data" so callers
        // degrade gracefully instead of letting the throw reach abort().
        spdlog::warn("DataFileSystem::readRawBytes: failed to read '{}': {}", path.string(), e.what());
        return std::nullopt;
    }
}

bool DataFileSystem::exists(const std::filesystem::path& path) const {
    const std::scoped_lock lock(_mutex);
    if (!_vfs) {
        return false;
    }

    const std::filesystem::path vfsPath = normalizeVfsPath(path);
    const std::string requestedPath = PathUtils::toVfsPath(vfsPath);
    const std::string resolvedPath = resolveIndexedPathCaseInsensitive(requestedPath).value_or(requestedPath);
    vfspp::IFilePtr file = _vfs->OpenFile(resolvedPath, vfspp::IFile::FileMode::Read);
    if (!file && resolvedPath != requestedPath) {
        file = _vfs->OpenFile(requestedPath, vfspp::IFile::FileMode::Read);
    }
    return file != nullptr;
}

std::vector<std::filesystem::path> DataFileSystem::list(const std::string& pattern) const {
    const std::scoped_lock lock(_mutex);
    if (!_vfs) {
        return {};
    }

    // Enumeration must expose the same effective path that exists(),
    // readRawBytes() and sourceInfo() resolve. vfspp::ListAllFiles() only
    // deduplicates exact spellings, so MAPS/foo.map and maps/foo.map from
    // different mounts otherwise appear as two resources even though MUCK's
    // resource lookup treats them as one case-insensitive virtual path.
    if (_caseInsensitivePathIndexDirty) {
        rebuildCaseInsensitivePathIndex();
    }

    std::vector<std::filesystem::path> files;
    files.reserve(_caseInsensitivePathIndex.size());
    for (const auto& [key, actualPath] : _caseInsensitivePathIndex) {
        (void)key;
        files.emplace_back(actualPath);
    }
    std::sort(files.begin(), files.end(), [](const auto& left, const auto& right) {
        return left.generic_string() < right.generic_string();
    });

    if (pattern == "*" || pattern.empty()) {
        return files;
    }

    std::string normalizedPattern = pattern;
    if (normalizedPattern.front() != '/') {
        normalizedPattern.insert(normalizedPattern.begin(), '/');
    }
    const std::regex regex(globToRegexPattern(normalizedPattern), std::regex_constants::icase);
    std::vector<std::filesystem::path> filtered;
    std::copy_if(files.begin(), files.end(), std::back_inserter(filtered),
        [&regex](const std::filesystem::path& file) {
            return std::regex_match(file.generic_string(), regex);
        });

    return filtered;
}

void DataFileSystem::refresh() {
    const std::scoped_lock lock(_mutex);
    if (!_vfs) {
        return;
    }

    const auto fileSystemsOpt = _vfs->GetFilesystems("/");
    if (!fileSystemsOpt) {
        return;
    }

    // A NativeFileSystem builds its listing once at Initialize() and Shutdown() wipes its base path, so
    // only a fresh instance picks up files written this session. Remove and re-add every mount in the
    // same order: directories are recreated and rescanned, immutable DAT mounts reused.
    std::vector<vfspp::IFileSystemPtr> mounts(fileSystemsOpt->get().begin(), fileSystemsOpt->get().end());

    for (const auto& fileSystem : mounts) {
        _vfs->RemoveFileSystem("/", fileSystem);
    }
    for (const auto& fileSystem : mounts) {
        const auto native = std::dynamic_pointer_cast<vfspp::NativeFileSystem<vfspp::MultiThreadedPolicy>>(fileSystem);
        if (!native) {
            _vfs->AddFileSystem("/", fileSystem); // DAT/other: immutable, reuse as-is
            continue;
        }
        auto fresh = std::make_shared<vfspp::NativeFileSystem<vfspp::MultiThreadedPolicy>>("/", native->BasePath());
        if (fresh->Initialize()) {
            _vfs->AddFileSystem("/", fresh);
        } else {
            spdlog::warn("DataFileSystem::refresh: failed to re-scan '{}'; keeping the stale mount", native->BasePath());
            _vfs->AddFileSystem("/", fileSystem); // keep the old mount rather than dropping the path
        }
    }
    _caseInsensitivePathIndexDirty = true;
}

namespace {

    // Classify a mounted filesystem into the source description exposed to callers.
    MountedSourceInfo describeMount(const vfspp::IFileSystemPtr& fileSystem) {
        if (auto datFs = std::dynamic_pointer_cast<geck::GeckDat2FileSystem>(fileSystem)) {
            const std::filesystem::path datPath(datFs->getDatPath());
            std::string label = datPath.filename().string();
            if (label.empty()) {
                label = datPath.generic_string();
            }
            return MountedSourceInfo{ MountedSourceInfo::Kind::Dat, datPath, "DAT (" + label + ")" };
        }

        if (auto nativeFs = std::dynamic_pointer_cast<vfspp::NativeFileSystem<vfspp::MultiThreadedPolicy>>(fileSystem)) {
            const std::filesystem::path nativePath(nativeFs->BasePath());
            std::string label = nativePath.filename().string();
            if (label.empty()) {
                label = nativePath.generic_string();
            }
            return MountedSourceInfo{ MountedSourceInfo::Kind::Directory, nativePath, "Folder (" + label + ")" };
        }

        return MountedSourceInfo{ MountedSourceInfo::Kind::Directory, std::filesystem::path(fileSystem->BasePath()), "VFS" };
    }

} // namespace

std::optional<MountedSourceInfo> DataFileSystem::sourceInfo(const std::filesystem::path& path) const {
    const std::scoped_lock lock(_mutex);
    if (!_vfs) {
        return std::nullopt;
    }

    const std::string requestedPath = normalizeVfsPath(path).generic_string();
    const std::string fullVfsPath = resolveIndexedPathCaseInsensitive(requestedPath).value_or(requestedPath);

    // Every mount is registered under the "/" alias and keys entries by virtual path, so the full VFS
    // path is the lookup key for DAT and native filesystems alike.
    const auto fileSystemsOpt = _vfs->GetFilesystems("/");
    if (!fileSystemsOpt) {
        return std::nullopt;
    }

    const auto& fileSystems = fileSystemsOpt->get();
    for (auto it = fileSystems.rbegin(); it != fileSystems.rend(); ++it) {
        const auto& fileSystem = *it;
        if (!fileSystem || !fileSystem->IsInitialized()) {
            continue;
        }

        if (!fileSystem->IsFileExists(fullVfsPath)) {
            continue;
        }

        return describeMount(fileSystem);
    }

    return std::nullopt;
}

std::optional<std::string> DataFileSystem::resolveIndexedPathCaseInsensitive(const std::string& virtualPath) const {
    if (_caseInsensitivePathIndexDirty) {
        rebuildCaseInsensitivePathIndex();
    }

    std::string key = normalizeVfsPath(std::filesystem::path(virtualPath)).generic_string();
    std::transform(key.begin(), key.end(), key.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });

    const auto found = _caseInsensitivePathIndex.find(key);
    if (found == _caseInsensitivePathIndex.end()) {
        return std::nullopt;
    }
    return found->second;
}

void DataFileSystem::rebuildCaseInsensitivePathIndex() const {
    _caseInsensitivePathIndex.clear();
    if (!_vfs) {
        _caseInsensitivePathIndexDirty = false;
        return;
    }

    const auto fileSystemsOpt = _vfs->GetFilesystems("/");
    if (!fileSystemsOpt) {
        _caseInsensitivePathIndexDirty = false;
        return;
    }

    // Match the VFS's last-mounted-wins lookup order. If two sources contain the same
    // virtual path with different casing, the spelling from the highest-priority source
    // must be used when opening it through vfspp's case-sensitive native index.
    const auto& fileSystems = fileSystemsOpt->get();
    for (auto fileSystem = fileSystems.rbegin(); fileSystem != fileSystems.rend(); ++fileSystem) {
        if (!*fileSystem || !(*fileSystem)->IsInitialized()) {
            continue;
        }

        auto indexedFiles = (*fileSystem)->GetFilesList();
        // GetFilesList() order is not guaranteed for every filesystem backend.
        // Sorting makes the winner deterministic if one archive itself contains
        // duplicate paths that differ only by case. Across mounts, reverse mount
        // traversal still preserves the normal last-mounted-wins rule.
        std::sort(indexedFiles.begin(), indexedFiles.end(), [](const auto& left, const auto& right) {
            return left.VirtualPath() < right.VirtualPath();
        });
        for (const auto& fileInfo : indexedFiles) {
            const std::string actualPath = normalizeVfsPath(std::filesystem::path(fileInfo.VirtualPath())).generic_string();
            std::string key = actualPath;
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char ch) {
                return static_cast<char>(std::tolower(ch));
            });
            _caseInsensitivePathIndex.try_emplace(std::move(key), actualPath);
        }
    }

    _caseInsensitivePathIndexDirty = false;
}

std::vector<MountedSourceInfo> DataFileSystem::mounts() const {
    const std::scoped_lock lock(_mutex);
    if (!_vfs) {
        return {};
    }

    const auto fileSystemsOpt = _vfs->GetFilesystems("/");
    if (!fileSystemsOpt) {
        return {};
    }

    std::vector<MountedSourceInfo> result;
    for (const auto& fileSystem : fileSystemsOpt->get()) {
        if (!fileSystem || !fileSystem->IsInitialized()) {
            continue;
        }
        result.push_back(describeMount(fileSystem));
    }
    return result;
}

std::filesystem::path DataFileSystem::normalizeVfsPath(const std::filesystem::path& path) {
    std::filesystem::path normalized = path.generic_string();
    while (normalized.has_root_path() && normalized.generic_string().rfind("//", 0) == 0) {
        normalized = normalized.generic_string().substr(1);
    }

    std::string normalizedString = normalized.generic_string();
    if (normalizedString.empty() || normalizedString.front() != '/') {
        normalizedString.insert(normalizedString.begin(), '/');
    }

    return std::filesystem::path(normalizedString);
}

std::string DataFileSystem::globToRegexPattern(const std::string& pattern) {
    std::string regexPattern;
    regexPattern.reserve(pattern.size() * 2);
    regexPattern.push_back('^');

    for (char ch : pattern) {
        switch (ch) {
            case '*':
                regexPattern.append(".*");
                break;
            case '?':
                regexPattern.push_back('.');
                break;
            case '.':
            case '(':
            case ')':
            case '[':
            case ']':
            case '{':
            case '}':
            case '^':
            case '$':
            case '+':
            case '|':
            case '\\':
                regexPattern.push_back('\\');
                regexPattern.push_back(ch);
                break;
            default:
                regexPattern.push_back(ch);
                break;
        }
    }

    regexPattern.push_back('$');
    return regexPattern;
}

} // namespace geck::resource
