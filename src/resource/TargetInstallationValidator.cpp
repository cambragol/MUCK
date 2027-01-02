#include "resource/TargetInstallationValidator.h"

#include "project/ProjectTarget.h"
#include "resource/GameResources.h"
#include "resource/ResourceInitializer.h"
#include "resource/ResourcePaths.h"
#include "format/pal/Pal.h"
#include "util/GameDataPathResolver.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <system_error>
#include <utility>

namespace geck::resource {
namespace {

namespace fs = std::filesystem;

std::string lowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

bool isDirectory(const fs::path& path)
{
    std::error_code ec;
    return fs::is_directory(path, ec) && !ec;
}

bool isRegularFile(const fs::path& path)
{
    std::error_code ec;
    return fs::is_regular_file(path, ec) && !ec;
}

fs::path childCaseInsensitive(const fs::path& directory, std::string_view name)
{
    if (!isDirectory(directory)) {
        return {};
    }
    const std::string wanted = lowerAscii(std::string(name));
    std::error_code ec;
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        if (lowerAscii(it->path().filename().string()) == wanted) {
            return it->path();
        }
    }
    return {};
}

// A target installation can contain the original DAT archives or extracted resource
// layers. MUCK already supports both forms for external resource sources; project targets
// must accept the same layouts (master.dat/critter.dat files, master.dat/critter.dat
// directories, or conventional master/critter directories).
fs::path findResourceLayer(const fs::path& root, std::string_view archiveName, std::string_view directoryName)
{
    const fs::path archiveEntry = childCaseInsensitive(root, archiveName);
    if (isRegularFile(archiveEntry) || isDirectory(archiveEntry)) {
        return archiveEntry;
    }
    const fs::path directoryEntry = childCaseInsensitive(root, directoryName);
    return isDirectory(directoryEntry) ? directoryEntry : fs::path{};
}

bool hasBaseResourceLayers(const fs::path& root)
{
    return !findResourceLayer(root, "master.dat", "master").empty()
        && !findResourceLayer(root, "critter.dat", "critter").empty();
}

fs::path normalizeInstallationRoot(const fs::path& selectedPath, std::string& error)
{
    if (selectedPath.empty()) {
        error = "Choose the base game installation folder";
        return {};
    }

    std::error_code ec;
    fs::path selected = fs::absolute(selectedPath, ec).lexically_normal();
    if (ec) {
        error = "Could not resolve the selected installation path: " + ec.message();
        return {};
    }

    if (fs::is_regular_file(selected, ec) && !ec) {
        selected = selected.parent_path();
    }

    if (selected.extension() == ".app") {
        const auto resolved = util::resolveGameDataRoot(selected);
        if (!resolved) {
            error = "The selected macOS application bundle does not expose a supported Fallout data installation";
            return {};
        }
        selected = *resolved;
    }

    if (!isDirectory(selected)) {
        error = "The selected base game installation is not an existing folder";
        return {};
    }

    // Users may select the loose `data` folder or one of the extracted master/critter
    // layers. Store the installation root instead, provided both sibling base layers exist.
    const std::string selectedName = lowerAscii(selected.filename().string());
    if (selectedName == "data" || selectedName == "master" || selectedName == "master.dat"
        || selectedName == "critter" || selectedName == "critter.dat") {
        const fs::path parent = selected.parent_path();
        if (hasBaseResourceLayers(parent)) {
            selected = parent;
        }
    }

    ec.clear();
    const fs::path canonical = fs::canonical(selected, ec);
    if (ec || canonical.empty()) {
        error = "Could not resolve the selected installation folder: " + ec.message();
        return {};
    }
    return canonical;
}

std::vector<fs::path> makeDataPaths(const fs::path& root, std::string& error)
{
    const fs::path master = findResourceLayer(root, "master.dat", "master");
    const fs::path critter = findResourceLayer(root, "critter.dat", "critter");
    if (master.empty()) {
        error = "The selected installation is missing master.dat (or an extracted master resource directory)";
        return {};
    }
    if (critter.empty()) {
        error = "The selected installation is missing critter.dat (or an extracted critter resource directory)";
        return {};
    }

    std::vector<fs::path> paths;
    paths.reserve(10);
    paths.push_back(master);
    paths.push_back(critter);

    // Optional engine resource archives are part of the base installation when present.
    // Match the canonical DAT priority used elsewhere in MUCK: master, critter, f2_res, ce,
    // then patch000..patch999, followed by the loose data directory.
    for (const std::string_view archiveName : { "f2_res.dat", "ce.dat" }) {
        const std::string directoryName = std::string(archiveName.substr(0, archiveName.size() - 4));
        const fs::path archive = findResourceLayer(root, archiveName, directoryName);
        if (!archive.empty()) {
            paths.push_back(archive);
        }
    }

    std::vector<fs::path> patches;
    std::error_code ec;
    for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string filename = lowerAscii(it->path().filename().string());
        const bool namedPatch = filename.size() == 12 && filename.rfind("patch", 0) == 0
            && filename.substr(8) == ".dat"
            && std::all_of(filename.begin() + 5, filename.begin() + 8, [](unsigned char ch) {
                return std::isdigit(ch) != 0;
            });
        if (namedPatch && (isRegularFile(it->path()) || isDirectory(it->path()))) {
            patches.push_back(it->path());
        }
    }
    if (ec) {
        error = "Could not inspect the selected installation folder: " + ec.message();
        return {};
    }
    std::sort(patches.begin(), patches.end(), [](const fs::path& left, const fs::path& right) {
        return lowerAscii(left.filename().string()) < lowerAscii(right.filename().string());
    });
    paths.insert(paths.end(), patches.begin(), patches.end());

    const fs::path looseData = childCaseInsensitive(root, "data");
    paths.push_back(!looseData.empty() && isDirectory(looseData) ? looseData : root);
    return paths;
}

} // namespace

TargetInstallationValidation validateTargetInstallation(
    const std::filesystem::path& selectedPath,
    const project::TargetProfile& target)
{
    TargetInstallationValidation result;
    switch (target.baseGame) {
        case project::TargetGameId::Fallout1:
        case project::TargetGameId::Fallout2:
        case project::TargetGameId::FalloutSonora:
        case project::TargetGameId::FalloutNevada:
            break;
        default:
            result.error = "The selected project target has no supported base-game identity";
            return result;
    }
    std::string pathError;
    result.rootPath = normalizeInstallationRoot(selectedPath, pathError);
    if (result.rootPath.empty()) {
        result.error = std::move(pathError);
        return result;
    }

    result.dataPaths = makeDataPaths(result.rootPath, pathError);
    if (result.dataPaths.empty()) {
        result.error = std::move(pathError);
        return result;
    }

    GameResources validationResources;
    try {
        for (const fs::path& dataPath : result.dataPaths) {
            validationResources.files().addDataPath(dataPath);
        }
    } catch (const std::exception& exception) {
        result.error = std::string("MUCK could not mount the selected base-game resources: ") + exception.what();
        return result;
    }

    const auto mounts = validationResources.files().mounts();
    if (mounts.size() != result.dataPaths.size()) {
        result.error = "MUCK could not mount every base-game archive/data source. Check that the DAT files are readable and not corrupt.";
        return result;
    }

    constexpr std::array<std::string_view, 8> requiredLists{{
        ResourcePaths::Lst::ITEMS,
        ResourcePaths::Lst::CRITTERS,
        ResourcePaths::Lst::SCENERY,
        ResourcePaths::Lst::WALLS,
        ResourcePaths::Lst::TILES,
        ResourcePaths::Lst::MISC,
        ResourcePaths::Lst::INTERFACE,
        ResourcePaths::Lst::INVENTORY,
    }};
    for (const std::string_view listPath : requiredLists) {
        if (!validationResources.files().exists(fs::path(listPath))) {
            result.missingResources.emplace_back(listPath);
        }
    }
    if (!validationResources.files().exists(fs::path(ResourcePaths::Pal::COLOR))) {
        result.missingResources.emplace_back(ResourcePaths::Pal::COLOR);
    }

    if (!result.missingResources.empty()) {
        std::string message = "The installation mounted, but it is missing required game resources:";
        for (const std::string& missing : result.missingResources) {
            message += "\n- " + missing;
        }
        result.error = std::move(message);
        return result;
    }

    // A file can exist in a DAT index yet still be truncated or malformed. Parse all
    // essential lists with the same initializer used by the editor before accepting it.
    try {
        ResourceInitializer::loadEssentialLstFiles(validationResources);
        if (validationResources.repository().load<Pal>(ResourcePaths::Pal::COLOR) == nullptr) {
            result.error = "The installation's color.pal could not be parsed";
            return result;
        }
    } catch (const std::exception& exception) {
        result.error = std::string("The installation's required game resources could not be read or parsed: ")
            + exception.what();
        return result;
    }

    // The target profile is intentionally part of this call even though structural
    // validation is shared. It prevents callers from validating an installation before
    // they have resolved which profile's base game is expected.
    (void)target;
    result.valid = true;
    return result;
}

} // namespace geck::resource
