#include "FissionArtRegistry.h"

#include "FissionIds.h"
#include "resource/DataFileSystem.h"

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cctype>
#include <limits>
#include <sstream>
#include <spdlog/spdlog.h>
#include <string>
#include <utility>

namespace geck::fission {
namespace {

constexpr std::size_t kFissionArtFilenameSize = 32;
constexpr std::size_t kFissionArtLineSize = 512;

struct ArtCategoryInfo {
    ArtType type;
    const char* name;
};

constexpr ArtCategoryInfo kArtCategories[] = {
    { ArtType::ITEM, "items" },
    { ArtType::CRITTER, "critters" },
    { ArtType::SCENERY, "scenery" },
    { ArtType::WALL, "walls" },
    { ArtType::TILE, "tiles" },
    { ArtType::MISC, "misc" },
    { ArtType::INTERFACE, "intrface" },
    { ArtType::INVENTORY, "inven" },
    { ArtType::HEAD, "heads" },
    { ArtType::BACKGROUND, "backgrnd" },
    { ArtType::SKILLDEX, "skilldex" },
};

char asciiLower(char value)
{
    const unsigned char c = static_cast<unsigned char>(value);
    if (c >= 'A' && c <= 'Z') {
        return static_cast<char>(c + ('a' - 'A'));
    }
    return static_cast<char>(c);
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (char c : value) {
        result.push_back(asciiLower(c));
    }
    return result;
}

bool equalsIgnoreCase(std::string_view left, std::string_view right)
{
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (asciiLower(left[i]) != asciiLower(right[i])) {
            return false;
        }
    }
    return true;
}

std::string normalizePath(std::string value)
{
    std::replace(value.begin(), value.end(), '\\', '/');
    while (!value.empty() && value.front() == '/') {
        value.erase(value.begin());
    }
    return std::filesystem::path(value).lexically_normal().generic_string();
}

std::string trim(std::string_view value)
{
    const auto first = value.find_first_not_of(" \t\r\n\f\v");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n\f\v");
    return std::string(value.substr(first, last - first + 1));
}

bool parseInt(std::string_view text, int& value)
{
    const std::string trimmed = trim(text);
    if (trimmed.empty()) {
        return false;
    }
    const char* begin = trimmed.data();
    char* end = nullptr;
    errno = 0;
    const long parsed = std::strtol(begin, &end, 10);
    if (errno != 0 || end == begin || *end != '\0'
        || parsed < std::numeric_limits<int>::min() || parsed > std::numeric_limits<int>::max()) {
        return false;
    }
    value = static_cast<int>(parsed);
    return true;
}

void parseHeadMetadata(std::string_view line, FissionArtEntry& entry)
{
    const std::size_t comma1 = line.find(',');
    if (comma1 == std::string_view::npos) {
        return;
    }
    const std::size_t comma2 = line.find(',', comma1 + 1);
    const std::size_t comma3 = comma2 == std::string_view::npos
        ? std::string_view::npos : line.find(',', comma2 + 1);
    if (comma2 == std::string_view::npos || comma3 == std::string_view::npos) {
        return;
    }

    (void)parseInt(line.substr(comma1 + 1, comma2 - comma1 - 1), entry.goodFidgetCount);
    (void)parseInt(line.substr(comma2 + 1, comma3 - comma2 - 1), entry.neutralFidgetCount);

    const std::string_view afterBad = line.substr(comma3 + 1);
    const std::size_t tokenStart = afterBad.find_first_of(" \t\r\n\f\v");
    if (tokenStart == std::string_view::npos) {
        (void)parseInt(afterBad, entry.badFidgetCount);
        return;
    }
    (void)parseInt(afterBad.substr(0, tokenStart), entry.badFidgetCount);

    std::string_view rest = afterBad.substr(tokenStart);
    bool haveScript = false;
    while (!rest.empty()) {
        const std::size_t first = rest.find_first_not_of(" \t\r\n\f\v");
        if (first == std::string_view::npos) {
            break;
        }
        rest.remove_prefix(first);
        const std::size_t end = rest.find_first_of(" \t\r\n\f\v");
        const std::string_view token = rest.substr(0, end);
        const std::size_t equals = token.find('=');
        if (equals != std::string_view::npos) {
            const std::string_view key = token.substr(0, equals);
            const std::string_view value = token.substr(equals + 1);
            if (key == "npc_script") {
                entry.npcScript = std::string(value);
                haveScript = !entry.npcScript.empty();
            } else if (haveScript && key == "bg_gvar") {
                int parsed = 0;
                if (parseInt(value, parsed)) {
                    entry.backgroundGvarIndex = parsed;
                }
            } else if (haveScript && key == "background") {
                int parsed = 0;
                if (parseInt(value, parsed)) {
                    entry.staticBackgroundIndex = parsed;
                }
            }
        }
        if (end == std::string_view::npos) {
            break;
        }
        rest.remove_prefix(end);
    }
}

const ArtCategoryInfo* categoryForPath(const std::filesystem::path& path)
{
    const std::string parent = lowerAscii(path.parent_path().generic_string());
    for (const ArtCategoryInfo& category : kArtCategories) {
        if (parent == std::string("art/") + category.name) {
            return &category;
        }
    }
    return nullptr;
}

bool isModArtList(const std::filesystem::path& path, const ArtCategoryInfo& category)
{
    // Match art.cc: the list filename checks use strcmp/strncmp, so the
    // category prefix and .lst extension are case-sensitive.
    const std::string filename = path.filename().string();
    if (filename == "fission.lst") {
        return true;
    }

    const std::string prefix = std::string(category.name) + "_";
    if (!filename.starts_with(prefix) || filename.size() <= prefix.size() + 4) {
        return false;
    }

    return filename.ends_with(".lst");
}

std::string basenameWithoutExtension(std::string_view filename)
{
    const std::size_t slash = filename.find_last_of("/\\");
    if (slash != std::string_view::npos) {
        filename.remove_prefix(slash + 1);
    }

    // art.cc copies into char[FILENAME_LENGTH] before removing the extension.
    // Preserve that 31-character limit exactly.
    filename = filename.substr(0, kFissionArtFilenameSize - 1);
    const std::size_t dot = filename.find_last_of('.');
    if (dot != std::string_view::npos) {
        filename = filename.substr(0, dot);
    }
    return std::string(filename);
}

std::filesystem::path makeArtPath(ArtType type, const std::string& assetName)
{
    std::string category;
    for (const ArtCategoryInfo& info : kArtCategories) {
        if (info.type == type) {
            category = info.name;
            break;
        }
    }

    std::string path = "art/" + category + "/" + assetName;
    std::replace(path.begin(), path.end(), '\\', '/');

    // artBuildFilePath appends .frm only for root-level names. A name with a
    // subdirectory is treated as a complete relative path.
    if (assetName.find_first_of("/\\") == std::string::npos) {
        const std::string lower = lowerAscii(path);
        if (!lower.ends_with(".frm") && !lower.ends_with(".png")) {
            path += ".frm";
        }
    }
    return std::filesystem::path(path);
}

struct ArtListFile {
    std::filesystem::path path;
    ArtType type = ArtType::ITEM;
    std::size_t mountOrder = std::numeric_limits<std::size_t>::max();
    std::filesystem::path sourceMount;
    std::string sourceLabel;
    bool fissionList = false;
};

std::string comparableMountPath(const std::filesystem::path& path)
{
    return lowerAscii(path.lexically_normal().generic_string());
}

std::size_t findMountOrder(
    const std::vector<resource::MountedSourceInfo>& mounts,
    const std::filesystem::path& sourcePath)
{
    const std::string wanted = comparableMountPath(sourcePath);
    for (std::size_t i = mounts.size(); i > 0; --i) {
        if (comparableMountPath(mounts[i - 1].sourcePath) == wanted) {
            return i - 1;
        }
    }
    return std::numeric_limits<std::size_t>::max();
}

bool entryLess(const ArtListFile& left, const ArtListFile& right)
{
    if (left.mountOrder != right.mountOrder) {
        return left.mountOrder < right.mountOrder;
    }
    if (left.type != right.type) {
        return static_cast<unsigned>(left.type) < static_cast<unsigned>(right.type);
    }
    if (left.fissionList != right.fissionList) {
        return left.fissionList; // FISSION's category-wide list is processed first.
    }
    const std::string leftName = lowerAscii(left.path.filename().string());
    const std::string rightName = lowerAscii(right.path.filename().string());
    if (leftName != rightName) {
        return leftName < rightName;
    }
    return left.path.generic_string() < right.path.generic_string();
}

std::size_t categoryIndex(ArtType type)
{
    return static_cast<std::size_t>(type);
}

} // namespace

std::string_view artTypeName(ArtType type)
{
    for (const ArtCategoryInfo& category : kArtCategories) {
        if (category.type == type) {
            return category.name;
        }
    }
    return "unknown";
}

FissionArtRegistryReport FissionArtRegistry::rebuild(const resource::DataFileSystem& files)
{
    FissionArtRegistryReport report;
    std::array<CategoryEntries, 11> rebuiltEntries;

    const auto mounts = files.mounts();
    std::vector<ArtListFile> listFiles;
    std::unordered_map<std::string, bool> seenPaths;

    for (const std::filesystem::path& listedPath : files.list("*")) {
        const std::filesystem::path path(normalizePath(listedPath.generic_string()));
        const ArtCategoryInfo* category = categoryForPath(path);
        if (category == nullptr || !isModArtList(path, *category)) {
            continue;
        }

        const std::string pathKey = lowerAscii(path.generic_string());
        if (!seenPaths.emplace(pathKey, true).second) {
            continue;
        }

        ArtListFile listFile;
        listFile.path = path;
        listFile.type = category->type;
        listFile.fissionList = path.filename().string() == "fission.lst";

        if (const auto source = files.sourceInfo(path)) {
            listFile.sourceMount = source->sourcePath;
            listFile.sourceLabel = source->displayLabel;
            listFile.mountOrder = findMountOrder(mounts, source->sourcePath);
        }
        listFiles.push_back(std::move(listFile));
    }

    std::sort(listFiles.begin(), listFiles.end(), entryLess);
    report.listFilesScanned = listFiles.size();

    for (const ArtListFile& listFile : listFiles) {
        const auto bytes = files.readRawBytes(listFile.path);
        if (!bytes) {
            ++report.unreadableListFiles;
            spdlog::warn("FISSION art registry: could not read '{}'", listFile.path.generic_string());
            continue;
        }

        std::string content(bytes->begin(), bytes->end());
        std::istringstream stream(content);
        std::string line;
        while (std::getline(stream, line)) {
            if (line.size() >= kFissionArtLineSize) {
                line.resize(kFissionArtLineSize - 1);
            }
            line = trim(line);
            if (line.empty() || line.front() == '#') {
                continue;
            }

            // artSplitNameAndMeta: the first whitespace-delimited token is the filename.
            const std::size_t whitespace = line.find_first_of(" \t\r\n\f\v");
            std::string assetToken = line.substr(0, whitespace);
            const std::size_t comma = assetToken.find(',');
            if (comma != std::string::npos) {
                assetToken.resize(comma);
            }
            if (assetToken.empty()) {
                continue;
            }
            if (assetToken.front() == '@') {
                // @original=replacement is a vanilla-slot remap, not a hashed mod art entry.
                ++report.remapDirectivesSkipped;
                continue;
            }

            const std::string baseName = basenameWithoutExtension(assetToken);
            if (baseName.empty()) {
                continue;
            }

            // art.cc stores the full list token in char[FILENAME_LENGTH].
            std::string storedName = assetToken.substr(0, kFissionArtFilenameSize - 1);
            std::string sourceName = storedName;
            std::filesystem::path sourceAssetPath = makeArtPath(listFile.type, sourceName);
            std::filesystem::path resolvedAssetPath = sourceAssetPath;

            // Keep the FRM path here. FISSION PNG sheets need frame-layout and
            // inherited-offset metadata to become a usable Frm; MUCK's current
            // TextureManager can load ordinary images but cannot yet reconstruct
            // FISSION's PNG art structure. PNG overrides are handled in a later step.

            const int index = makeArtIndex(baseName);
            FissionArtEntry entry;
            entry.type = listFile.type;
            entry.index = index;
            entry.assetName = storedName;
            entry.assetBaseName = baseName;
            entry.sourceAssetPath = std::move(sourceAssetPath);
            entry.assetPath = std::move(resolvedAssetPath);
            entry.listPath = listFile.path;
            entry.sourceMount = listFile.sourceMount;
            entry.sourceLabel = listFile.sourceLabel;
            if (entry.type == ArtType::HEAD) {
                parseHeadMetadata(line, entry);
            }

            CategoryEntries& categoryEntries = rebuiltEntries[categoryIndex(entry.type)];
            const auto existing = categoryEntries.find(index);
            if (existing != categoryEntries.end()
                && lowerAscii(existing->second.assetBaseName) != lowerAscii(entry.assetBaseName)) {
                FissionArtCollision collision;
                collision.type = entry.type;
                collision.index = index;
                collision.previousAssetName = existing->second.assetName;
                collision.previousListPath = existing->second.listPath.generic_string();
                collision.previousSource = existing->second.sourceLabel;
                collision.replacementAssetName = entry.assetName;
                collision.replacementListPath = entry.listPath.generic_string();
                collision.replacementSource = entry.sourceLabel;
                report.collisions.push_back(collision);

                spdlog::warn(
                    "FISSION art slot overwritten: type={} index={} '{}' from '{}' -> '{}' from '{}'; keeping later processed list entry",
                    artTypeName(entry.type), entry.index,
                    collision.previousAssetName, collision.previousSource,
                    collision.replacementAssetName, collision.replacementSource);
            }

            // Never invent a replacement index. The later mounted list entry wins,
            // matching the data-layer override policy used by MUCK's VFS.
            categoryEntries[index] = std::move(entry);
            ++report.entriesLoaded;
        }
    }

    {
        const std::scoped_lock lock(_mutex);
        _entries = std::move(rebuiltEntries);
    }

    return report;
}

void FissionArtRegistry::clear()
{
    const std::scoped_lock lock(_mutex);
    for (auto& category : _entries) {
        category.clear();
    }
}

std::optional<FissionArtEntry> FissionArtRegistry::findByIndex(ArtType type, int index) const
{
    const std::size_t typeIndex = categoryIndex(type);
    if (typeIndex >= _entries.size()) {
        return std::nullopt;
    }

    const std::scoped_lock lock(_mutex);
    const auto& entries = _entries[typeIndex];
    const auto it = entries.find(index);
    return it == entries.end() ? std::nullopt : std::optional<FissionArtEntry>(it->second);
}

std::optional<FissionArtEntry> FissionArtRegistry::findByPath(ArtType type, std::string_view path) const
{
    const std::string wanted = lowerAscii(normalizePath(std::string(path)));
    const std::size_t typeIndex = categoryIndex(type);
    if (typeIndex >= _entries.size()) {
        return std::nullopt;
    }

    const std::scoped_lock lock(_mutex);
    for (const auto& [index, entry] : _entries[typeIndex]) {
        (void)index;
        if (lowerAscii(normalizePath(entry.assetPath.generic_string())) == wanted) {
            return entry;
        }
    }
    return std::nullopt;
}

std::vector<FissionArtEntry> FissionArtRegistry::entriesForType(ArtType type) const
{
    const std::size_t typeIndex = categoryIndex(type);
    if (typeIndex >= _entries.size()) {
        return {};
    }

    const std::scoped_lock lock(_mutex);
    std::vector<FissionArtEntry> result;
    result.reserve(_entries[typeIndex].size());
    for (const auto& [index, entry] : _entries[typeIndex]) {
        (void)index;
        result.push_back(entry);
    }
    std::sort(result.begin(), result.end(), [](const FissionArtEntry& left, const FissionArtEntry& right) {
        return left.index < right.index;
    });
    return result;
}

} // namespace geck::fission
