#include "resource/ExternalResourceSourceManager.h"

#include "resource/GameResources.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <limits>
#include <set>
#include <system_error>
#include <tuple>
#include <utility>

#include <spdlog/spdlog.h>

namespace geck::resource {
namespace {

void setError(std::string* error, std::string message)
{
    if (error != nullptr) {
        *error = std::move(message);
    }
}

std::string lowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::filesystem::path normalizePath(const std::filesystem::path& path)
{
    std::error_code ec;
    auto normalized = std::filesystem::weakly_canonical(path, ec);
    if (ec || normalized.empty()) {
        ec.clear();
        normalized = std::filesystem::absolute(path, ec);
        if (ec) {
            normalized = path;
        }
    }
    return normalized.lexically_normal();
}

void appendUnique(std::vector<std::filesystem::path>& paths, const std::filesystem::path& path)
{
    const std::filesystem::path normalized = normalizePath(path);
    if (std::find(paths.begin(), paths.end(), normalized) == paths.end()) {
        paths.push_back(normalized);
    }
}

bool isDirectory(const std::filesystem::path& path)
{
    std::error_code ec;
    return std::filesystem::is_directory(path, ec) && !ec;
}

bool isRegularFile(const std::filesystem::path& path)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec) && !ec;
}

bool isDat(const std::filesystem::path& path)
{
    return lowerAscii(path.extension().string()) == ".dat";
}

bool validSourceName(const std::string& name)
{
    if (name.empty() || name.size() > 128 || name == "." || name == ".."
        || name.find('/') != std::string::npos || name.find('\\') != std::string::npos) {
        return false;
    }
    return std::none_of(name.begin(), name.end(), [](unsigned char ch) {
        return ch < 0x20 || ch == 0x7f;
    });
}

bool validSourceId(const std::string& id)
{
    return !id.empty() && id.size() <= 64
        && std::none_of(id.begin(), id.end(), [](unsigned char ch) {
            return !((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
                || (ch >= '0' && ch <= '9') || ch == '-');
        });
}

std::optional<std::filesystem::path> findChildIgnoreCase(
    const std::filesystem::path& directory, std::string_view wantedName)
{
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec) || ec) {
        return std::nullopt;
    }
    const std::string wanted = lowerAscii(std::string(wantedName));
    for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        if (lowerAscii(it->path().filename().string()) == wanted) {
            return it->path();
        }
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> findRelativePathIgnoreCase(
    const std::filesystem::path& directory, const std::filesystem::path& relativePath)
{
    if (relativePath.empty() || relativePath.is_absolute()) {
        return std::nullopt;
    }

    std::filesystem::path current = directory;
    for (const auto& component : relativePath) {
        if (component.empty() || component == ".") {
            continue;
        }
        if (component == "..") {
            return std::nullopt;
        }
        const auto child = findChildIgnoreCase(current, component.string());
        if (!child) {
            return std::nullopt;
        }
        current = *child;
    }
    return current;
}

std::vector<std::filesystem::path> findDatArchives(const std::filesystem::path& directory)
{
    std::vector<std::filesystem::path> archives;
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec) || ec) {
        return archives;
    }
    for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        if (isRegularFile(it->path()) && isDat(it->path())) {
            archives.push_back(normalizePath(it->path()));
        }
    }
    const auto priority = [](const std::filesystem::path& path) {
        const std::string name = lowerAscii(path.filename().string());
        if (name == "master.dat") {
            return std::tuple<int, int, std::string>{ 0, 0, name };
        }
        if (name == "critter.dat") {
            return std::tuple<int, int, std::string>{ 1, 0, name };
        }
        if (name == "f2_res.dat") {
            return std::tuple<int, int, std::string>{ 2, 0, name };
        }
        if (name == "ce.dat") {
            return std::tuple<int, int, std::string>{ 3, 0, name };
        }
        if (name.size() == 12 && name.rfind("patch", 0) == 0 && name.substr(8) == ".dat"
            && std::all_of(name.begin() + 5, name.begin() + 8, [](unsigned char ch) { return std::isdigit(ch) != 0; })) {
            const int number = (name[5] - '0') * 100 + (name[6] - '0') * 10 + (name[7] - '0');
            return std::tuple<int, int, std::string>{ 4, number, name };
        }
        return std::tuple<int, int, std::string>{ 5, 0, name };
    };
    std::sort(archives.begin(), archives.end(), [&priority](const auto& left, const auto& right) {
        return priority(left) < priority(right);
    });
    return archives;
}

std::optional<std::filesystem::path> findExtractedLayerDirectory(
    const std::filesystem::path& root, std::string_view layerName)
{
    // Extracted Fallout/total-conversion layers may retain the archive suffix as
    // their directory name (master.dat/ and critter.dat/). Treat those exactly
    // like the conventional master/ and critter/ directories.
    const auto conventional = findChildIgnoreCase(root, layerName);
    if (conventional && isDirectory(*conventional)) {
        return conventional;
    }
    if (layerName == "master" || layerName == "critter") {
        const auto archiveNamed = findChildIgnoreCase(root, std::string(layerName) + ".dat");
        if (archiveNamed && isDirectory(*archiveNamed)) {
            return archiveNamed;
        }
    }
    return std::nullopt;
}

bool hasResourceDirectories(const std::filesystem::path& directory)
{
    const auto data = findChildIgnoreCase(directory, "data");
    return findExtractedLayerDirectory(directory, "master").has_value()
        || findExtractedLayerDirectory(directory, "critter").has_value()
        || (data && isDirectory(*data));
}

bool isPatchArchive(const std::filesystem::path& path)
{
    const std::string name = lowerAscii(path.filename().string());
    return name.size() == 12 && name.rfind("patch", 0) == 0 && name.substr(8) == ".dat"
        && std::all_of(name.begin() + 5, name.begin() + 8, [](unsigned char ch) {
            return std::isdigit(ch) != 0;
        });
}

bool hasEngineArchives(const std::filesystem::path& directory)
{
    for (const char* name : { "master.dat", "critter.dat", "patch000.dat" }) {
        const auto candidate = findChildIgnoreCase(directory, name);
        if (candidate && isRegularFile(*candidate)) {
            return true;
        }
    }
    return false;
}

std::string trimAscii(std::string value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

bool safeRelativeModArchive(const std::string& name)
{
    if (name.empty() || name == "." || name == ".." || name.find_first_of(";#") != std::string::npos) {
        return false;
    }
    const std::filesystem::path relative(name);
    return !relative.is_absolute() && std::none_of(relative.begin(), relative.end(), [](const auto& part) {
        return part == "..";
    });
}

std::optional<std::filesystem::path> resolveModArchiveName(
    const std::filesystem::path& modsDirectory,
    std::string name,
    bool fissionFormat)
{
    name = trimAscii(std::move(name));
    if (name.empty() || lowerAscii(name) == "foc") {
        return std::nullopt;
    }

    if (fissionFormat && lowerAscii(std::filesystem::path(name).extension().string()) != ".dat") {
        if (!lowerAscii(name).starts_with("mod_")) {
            name = "mod_" + name;
        }
        name += ".dat";
    }
    if (!safeRelativeModArchive(name)) {
        return std::nullopt;
    }

    std::replace(name.begin(), name.end(), '\\', '/');
    const std::filesystem::path relative(name);
    const auto candidate = findRelativePathIgnoreCase(modsDirectory, relative);
    if (!candidate) {
        return std::nullopt;
    }
    if (fissionFormat) {
        // FISSION's enabled|datName form identifies an archive in mods/.
        if (!isRegularFile(*candidate) || !isDat(*candidate)) {
            return std::nullopt;
        }
    } else if (!isDirectory(*candidate) && (!isRegularFile(*candidate) || !isDat(*candidate))) {
        // Fallout 2's own mods_order.txt accepts either a DAT archive or a plain
        // directory, matching dbOpen() and MUCK's existing game-launch mount plan.
        return std::nullopt;
    }
    return normalizePath(*candidate);
}

void appendModArchives(ExternalResourceSourceLayout& layout, const std::filesystem::path& root)
{
    const auto modsDirectoryEntry = findChildIgnoreCase(root, "mods");
    if (!modsDirectoryEntry || !isDirectory(*modsDirectoryEntry)) {
        return;
    }
    const std::filesystem::path modsDirectory = *modsDirectoryEntry;

    const auto orderEntry = findChildIgnoreCase(modsDirectory, "mods_order.txt");
    if (orderEntry && isRegularFile(*orderEntry)) {
        std::ifstream orderFile(*orderEntry, std::ios::binary);
        if (!orderFile) {
            // A present order file is authoritative. Do not accidentally expose disabled
            // or unlisted archives by falling back to directory discovery when it cannot
            // be read.
            spdlog::warn("External resource source: could not read mod order file '{}'", orderEntry->string());
            return;
        }

        // Fallout 2's list is one relative DAT path per line. FISSION's list uses
        // enabled|datName, where datName maps to mods/mod_<datName>.dat. A present
        // list is authoritative: disabled and unlisted archives must not leak into
        // the reference source.
        std::set<std::string> appended;
        std::string line;
        while (std::getline(orderFile, line)) {
            line = trimAscii(std::move(line));
            if (line.empty() || line.front() == ';' || line.front() == '#') {
                continue;
            }
            const auto separator = line.find('|');
            const bool fissionFormat = separator != std::string::npos;
            std::string name = line;
            if (fissionFormat) {
                const std::string enabled = lowerAscii(trimAscii(line.substr(0, separator)));
                if (enabled != "1" && enabled != "true" && enabled != "enabled" && enabled != "yes") {
                    continue;
                }
                name = trimAscii(line.substr(separator + 1));
            }
            const auto archive = resolveModArchiveName(modsDirectory, std::move(name), fissionFormat);
            if (!archive) {
                continue;
            }
            const std::string key = lowerAscii(archive->generic_string());
            if (appended.insert(key).second) {
                appendUnique(layout.layers, *archive);
            }
        }
        if (orderFile.bad()) {
            spdlog::warn("External resource source: error while reading mod order file '{}'", orderEntry->string());
        }
        return;
    }

    // With no order file the engine discovers mods/*.dat in lexical filename order.
    auto archives = findDatArchives(modsDirectory);
    std::sort(archives.begin(), archives.end(), [](const auto& left, const auto& right) {
        return lowerAscii(left.filename().string()) < lowerAscii(right.filename().string());
    });
    for (const auto& archive : archives) {
        if (lowerAscii(archive.filename().string()) != "foc.dat") {
            appendUnique(layout.layers, archive);
        }
    }
}

void appendInstallLayers(
    ExternalResourceSourceLayout& layout,
    const std::filesystem::path& root,
    const std::vector<std::filesystem::path>& archives)
{
    layout.rootPath = normalizePath(root);

    const auto findArchive = [&archives, &root](std::string_view wanted) -> std::optional<std::filesystem::path> {
        const std::string folded = lowerAscii(std::string(wanted));
        const auto found = std::find_if(archives.begin(), archives.end(), [&folded](const auto& archive) {
            return lowerAscii(archive.filename().string()) == folded;
        });
        if (found != archives.end()) {
            return *found;
        }
        // Conversion installs may store an archive inside its matching extracted
        // layer directory rather than beside the layer directories.
        const std::string layerName = folded == "master.dat" ? "master"
            : (folded == "critter.dat" ? "critter" : "");
        if (!layerName.empty()) {
            const auto layer = findExtractedLayerDirectory(root, layerName);
            if (layer) {
                const auto nested = findChildIgnoreCase(*layer, wanted);
                if (nested && isRegularFile(*nested) && isDat(*nested)) {
                    return normalizePath(*nested);
                }
            }
        }
        return std::nullopt;
    };
    const auto findDirectory = [&root](std::string_view wanted) -> std::optional<std::filesystem::path> {
        if (wanted == "master" || wanted == "critter") {
            return findExtractedLayerDirectory(root, wanted);
        }
        const auto candidate = findChildIgnoreCase(root, wanted);
        return candidate && isDirectory(*candidate) ? candidate : std::nullopt;
    };

    // The source has its own Fallout-compatible lookup chain. Match the editor's
    // established order: master, critter, patch archives, other sibling DATs,
    // enabled mods, loose game data, then the deployed FOC overlay. Each entry is
    // mounted only into this source's private DataFileSystem.
    if (const auto master = findArchive("master.dat")) {
        appendUnique(layout.layers, *master);
    }
    if (const auto masterDirectory = findDirectory("master")) {
        appendUnique(layout.layers, *masterDirectory);
    }
    if (const auto critter = findArchive("critter.dat")) {
        appendUnique(layout.layers, *critter);
    }
    if (const auto critterDirectory = findDirectory("critter")) {
        appendUnique(layout.layers, *critterDirectory);
    }

    std::vector<std::filesystem::path> patches;
    for (const auto& archive : archives) {
        if (isPatchArchive(archive)) {
            patches.push_back(archive);
        }
    }
    std::sort(patches.begin(), patches.end(), [](const auto& left, const auto& right) {
        return lowerAscii(left.filename().string()) < lowerAscii(right.filename().string());
    });
    for (const auto& patch : patches) {
        appendUnique(layout.layers, patch);
    }

    // Some conversions ship additional top-level archives alongside the standard
    // Fallout archives. Keep them discoverable in a stable order, without changing
    // the relative priority of master/critter/patch archives.
    std::vector<std::filesystem::path> additionalArchives;
    for (const auto& archive : archives) {
        const std::string name = lowerAscii(archive.filename().string());
        if (name == "master.dat" || name == "critter.dat" || isPatchArchive(archive)) {
            continue;
        }
        additionalArchives.push_back(archive);
    }
    std::sort(additionalArchives.begin(), additionalArchives.end(), [](const auto& left, const auto& right) {
        return lowerAscii(left.filename().string()) < lowerAscii(right.filename().string());
    });
    for (const auto& archive : additionalArchives) {
        appendUnique(layout.layers, archive);
    }

    appendModArchives(layout, root);

    // DataFileSystem resolves an installation root to its loose data/ directory
    // when the engine archives are present. Mount the directory directly here so
    // source metadata and enumeration refer to the actual resource root. For an
    // install without data/, mounting root is the equivalent loose layer.
    if (const auto looseData = findDirectory("data")) {
        appendUnique(layout.layers, *looseData);
    } else {
        appendUnique(layout.layers, root);
    }

    if (const auto mods = findChildIgnoreCase(root, "mods"); mods && isDirectory(*mods)) {
        if (const auto foc = findChildIgnoreCase(*mods, "foc"); foc && isDirectory(*foc)) {
            appendUnique(layout.layers, *foc);
        }
    }
}

} // namespace

std::optional<ExternalResourceSourceLayout> resolveExternalResourceSourceLayout(
    const std::filesystem::path& selectedPath,
    std::string* error)
{
    if (selectedPath.empty()) {
        setError(error, "Select an external folder or DAT archive.");
        return std::nullopt;
    }

    const std::filesystem::path selected = normalizePath(selectedPath);
    const bool selectedIsDirectory = isDirectory(selected);
    const bool selectedIsFile = isRegularFile(selected);
    if (!selectedIsDirectory && !selectedIsFile) {
        setError(error, "The selected external resource source does not exist or is not accessible: " + selected.string());
        return std::nullopt;
    }

    ExternalResourceSourceLayout layout;
    layout.selectedPath = selected;

    if (selectedIsFile) {
        if (!isDat(selected)) {
            setError(error, "External resource files must be mounted through their containing folder or a .DAT archive.");
            return std::nullopt;
        }

        std::filesystem::path root = selected.parent_path();
        auto siblingArchives = findDatArchives(root);
        bool parentHasEngineArchives = hasEngineArchives(root);
        bool parentHasLooseLayers = hasResourceDirectories(root);

        // Some total conversions keep each archive inside its matching extracted
        // layer (for example master/master.dat and critter/critter.dat), with data/
        // beside those folders. Selecting master.dat must resolve the installation,
        // not create an isolated source named "master" that exposes only that one
        // archive and misses the sibling critter/data resources.
        const std::string parentName = lowerAscii(root.filename().string());
        const bool selectedInsideNamedLayer = parentName == "master" || parentName == "master.dat"
            || parentName == "critter" || parentName == "critter.dat" || parentName == "data";
        if (selectedInsideNamedLayer && !root.parent_path().empty()) {
            const std::filesystem::path candidateRoot = root.parent_path();
            bool hasSiblingLayer = findExtractedLayerDirectory(candidateRoot, "master").has_value()
                || findExtractedLayerDirectory(candidateRoot, "critter").has_value();
            const auto dataDirectory = findChildIgnoreCase(candidateRoot, "data");
            hasSiblingLayer = hasSiblingLayer || (dataDirectory && isDirectory(*dataDirectory));
            if (hasSiblingLayer) {
                root = candidateRoot;
                siblingArchives = findDatArchives(root);
                for (const char* layerName : { "master", "critter" }) {
                    const auto layer = findExtractedLayerDirectory(root, layerName);
                    if (layer) {
                        const auto nestedArchives = findDatArchives(*layer);
                        for (const auto& archive : nestedArchives) {
                            appendUnique(siblingArchives, archive);
                        }
                    }
                }
                parentHasEngineArchives = hasEngineArchives(root) || !siblingArchives.empty();
                parentHasLooseLayers = hasResourceDirectories(root);
            }
        }

        if (parentHasEngineArchives
            || (!siblingArchives.empty() && parentHasLooseLayers)) {
            appendInstallLayers(layout, root, siblingArchives);
        } else if (siblingArchives.size() > 1) {
            // A folder of related conversion archives can be mounted as one private
            // source even when it is not a stock Fallout 2 installation.
            appendInstallLayers(layout, root, siblingArchives);
        } else {
            layout.rootPath = selected;
            appendUnique(layout.layers, selected);
        }
    } else {
        const std::string selectedName = lowerAscii(selected.filename().string());
        const std::filesystem::path parent = selected.parent_path();
        const auto parentArchives = findDatArchives(parent);
        const bool selectedIsKnownLayer = selectedName == "data"
            || selectedName == "master" || selectedName == "critter"
            || selectedName == "master.dat" || selectedName == "critter.dat";
        bool parentHasOtherLayers = false;
        for (const char* layerName : { "master", "critter", "data" }) {
            std::optional<std::filesystem::path> candidate;
            if (std::string_view(layerName) == "master" || std::string_view(layerName) == "critter") {
                candidate = findExtractedLayerDirectory(parent, layerName);
            } else {
                candidate = findChildIgnoreCase(parent, layerName);
                if (candidate && !isDirectory(*candidate)) {
                    candidate.reset();
                }
            }
            if (candidate && normalizePath(*candidate) != selected) {
                parentHasOtherLayers = true;
                break;
            }
        }

        if (selectedIsKnownLayer && (hasEngineArchives(parent) || !parentArchives.empty() || parentHasOtherLayers)) {
            appendInstallLayers(layout, parent, parentArchives);
        } else {
            const auto ownArchives = findDatArchives(selected);
            if (!ownArchives.empty() || hasResourceDirectories(selected)) {
                appendInstallLayers(layout, selected, ownArchives);
            } else {
                layout.rootPath = selected;
                appendUnique(layout.layers, selected);
            }
        }
    }

    if (layout.layers.empty()) {
        setError(error, "MUCK could not identify any readable resource layers in the selected source.");
        return std::nullopt;
    }
    if (error != nullptr) {
        error->clear();
    }
    return layout;
}

struct ExternalResourceSourceManager::Source {
    ExternalResourceSourceInfo info;
    std::unique_ptr<GameResources> resources;
};

ExternalResourceSourceManager::ExternalResourceSourceManager() = default;
ExternalResourceSourceManager::~ExternalResourceSourceManager() = default;

std::optional<ExternalResourceSourceInfo> ExternalResourceSourceManager::mount(
    const std::filesystem::path& selectedPath,
    std::string id,
    std::string name,
    std::string* error)
{
    if (!validSourceId(id)) {
        setError(error, "External resource source identity is invalid.");
        return std::nullopt;
    }

    std::string layoutError;
    const auto layout = resolveExternalResourceSourceLayout(selectedPath, &layoutError);
    if (!layout) {
        setError(error, std::move(layoutError));
        return std::nullopt;
    }

    for (const auto& source : _sources) {
        if (source->info.id == id) {
            if (source->info.rootPath == layout->rootPath && source->info.layers == layout->layers) {
                if (error) error->clear();
                return source->info;
            }
            setError(error, "An external resource source with this identity is already mounted.");
            return std::nullopt;
        }
        if (source->info.rootPath == layout->rootPath && source->info.layers == layout->layers) {
            if (error) error->clear();
            return source->info;
        }
    }

    if (name.empty()) {
        name = isDat(layout->rootPath)
            ? layout->rootPath.stem().string()
            : layout->rootPath.filename().string();
        if (name.empty()) {
            name = layout->selectedPath.stem().string();
        }
    }
    if (!validSourceName(name)) {
        setError(error, "External resource source name is invalid.");
        return std::nullopt;
    }

    if (lowerAscii(name) == "project" || lowerAscii(name) == "target & dependencies") {
        name += " (Reference)";
    }
    const std::string baseName = name;
    unsigned suffix = 2;
    const auto nameExists = [this](const std::string& candidate) {
        const std::string folded = lowerAscii(candidate);
        return std::any_of(_sources.begin(), _sources.end(), [&folded](const auto& source) {
            return lowerAscii(source->info.name) == folded;
        });
    };
    while (nameExists(name)) {
        name = baseName + " (" + std::to_string(suffix++) + ")";
    }

    auto resources = std::make_unique<GameResources>();
    try {
        for (const auto& layer : layout->layers) {
            const std::size_t previousMountCount = resources->files().mounts().size();
            resources->files().addDataPath(layer);
            if (resources->files().mounts().size() == previousMountCount) {
                setError(error, "MUCK could not mount external resource layer: " + layer.string());
                return std::nullopt;
            }
        }
        if (resources->files().mounts().empty()) {
            setError(error, "MUCK could not mount this folder or DAT archive as a resource source.");
            return std::nullopt;
        }

        (void)resources->rebuildFissionProtoRegistry();
        (void)resources->rebuildFissionArtRegistry();
        (void)resources->rebuildFissionMessageRegistry();
    } catch (const std::exception& exception) {
        setError(error, exception.what());
        return std::nullopt;
    }

    auto source = std::make_unique<Source>();
    source->info.id = std::move(id);
    source->info.name = std::move(name);
    source->info.selectedPath = layout->selectedPath;
    source->info.rootPath = layout->rootPath;
    source->info.layers = layout->layers;
    source->info.resources = resources.get();
    source->resources = std::move(resources);
    ExternalResourceSourceInfo result = source->info;
    _sources.push_back(std::move(source));
    if (error != nullptr) {
        error->clear();
    }
    spdlog::info("Mounted external reference source '{}' ({} layer(s))", result.name, result.layers.size());
    return result;
}

bool ExternalResourceSourceManager::unmount(std::string_view sourceId)
{
    const auto found = std::find_if(_sources.begin(), _sources.end(), [sourceId](const auto& source) {
        return source->info.id == sourceId;
    });
    if (found == _sources.end()) {
        return false;
    }
    _sources.erase(found);
    return true;
}

void ExternalResourceSourceManager::clear()
{
    _sources.clear();
}

std::vector<ExternalResourceSourceInfo> ExternalResourceSourceManager::sources() const
{
    std::vector<ExternalResourceSourceInfo> result;
    result.reserve(_sources.size());
    for (const auto& source : _sources) {
        result.push_back(source->info);
    }
    return result;
}

std::optional<ExternalResourceSourceInfo> ExternalResourceSourceManager::find(std::string_view sourceId) const
{
    const auto found = std::find_if(_sources.begin(), _sources.end(), [sourceId](const auto& source) {
        return source->info.id == sourceId;
    });
    if (found == _sources.end()) {
        return std::nullopt;
    }
    return (*found)->info;
}

GameResources* ExternalResourceSourceManager::resources(std::string_view sourceId) const
{
    const auto found = std::find_if(_sources.begin(), _sources.end(), [sourceId](const auto& source) {
        return source->info.id == sourceId;
    });
    return found == _sources.end() ? nullptr : (*found)->resources.get();
}

std::optional<std::vector<std::uint8_t>> ExternalResourceSourceManager::readRawBytes(
    std::string_view sourceId, const std::filesystem::path& resourcePath) const
{
    GameResources* sourceResources = resources(sourceId);
    return sourceResources != nullptr
        ? sourceResources->files().readRawBytes(resourcePath)
        : std::nullopt;
}

} // namespace geck::resource
