#include "FrmResolver.h"

#include "ResourceRepository.h"
#include "DataFileSystem.h"
#include "fission/FissionArtRegistry.h"

#include "format/frm/Frm.h"
#include "format/lst/Lst.h"
#include "util/Constants.h"
#include "resource/CritterFrmResolver.h"
#include "resource/ResourcePaths.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>

namespace geck::resource {
namespace {

    struct TypeArtListDescription {
        std::string_view prefixPath;
        std::string_view lstFilePath;
    };

    constexpr std::array<TypeArtListDescription, 11> frmTypeDescriptions = { {
        { ResourcePaths::Directories::ITEMS, ResourcePaths::Lst::ITEMS },
        { ResourcePaths::Directories::CRITTERS, ResourcePaths::Lst::CRITTERS },
        { ResourcePaths::Directories::SCENERY, ResourcePaths::Lst::SCENERY },
        { ResourcePaths::Directories::WALLS, ResourcePaths::Lst::WALLS },
        { ResourcePaths::Directories::TILES, ResourcePaths::Lst::TILES },
        { ResourcePaths::Directories::MISC, ResourcePaths::Lst::MISC },
        { ResourcePaths::Directories::INTERFACE, ResourcePaths::Lst::INTERFACE },
        { ResourcePaths::Directories::INVENTORY, ResourcePaths::Lst::INVENTORY },
        { ResourcePaths::Directories::HEADS, ResourcePaths::Lst::HEADS },
        { ResourcePaths::Directories::BACKGROUND, ResourcePaths::Lst::BACKGROUND },
        { ResourcePaths::Directories::SKILLDEX, ResourcePaths::Lst::SKILLDEX },
    } };

    std::string trimmed(std::string_view text) {
        const auto first = text.find_first_not_of(" \t\r\n");
        if (first == std::string_view::npos) {
            return {};
        }
        const auto last = text.find_last_not_of(" \t\r\n");
        return std::string(text.substr(first, last - first + 1));
    }

    bool equalsIgnoreCase(std::string_view a, std::string_view b) {
        return a.size() == b.size()
            && std::equal(a.begin(), a.end(), b.begin(), [](char lhs, char rhs) {
                   return std::tolower(static_cast<unsigned char>(lhs)) == std::tolower(static_cast<unsigned char>(rhs));
               });
    }

    // A critters.lst entry is the sprite's name and the engine's own fields ("hmwarr,11,1"). The engine reads the name
    // up to the first of these characters, whatever its length (art.cc, artReadList), and so does this: Fallout's own
    // are all six letters, a mod's need not be.
    std::string critterBaseName(std::string_view entry) {
        return std::string(entry.substr(0, entry.find_first_of(" ,;\t\r\n")));
    }

    std::string headAnimationName(const std::string& baseName, uint32_t animation, uint32_t weaponCode)
    {
        static constexpr char head1[] = "gggnnnbbbgnb";
        static constexpr char head2[] = "vfngfbnfvppp";
        if (animation >= sizeof(head1) - 1) {
            return {};
        }

        std::string filename = baseName;
        filename.push_back(head1[animation]);
        if (head2[animation] == 'f') {
            filename.push_back('f');
            filename += std::to_string(weaponCode);
        } else {
            filename.push_back(head2[animation]);
        }
        filename += ".frm";
        return filename;
    }

    std::string pathForArtFilename(Frm::FRM_TYPE type, const std::string& filename)
    {
        const auto typeIndex = static_cast<std::size_t>(type);
        if (typeIndex >= frmTypeDescriptions.size()) {
            return {};
        }
        return std::string(frmTypeDescriptions[typeIndex].prefixPath) + filename;
    }

    uint32_t makeExtendedFid(Frm::FRM_TYPE type, int index)
    {
        if (index < 4096 || index >= 8192) {
            return 0;
        }
        return 0x80000000u
            | (static_cast<uint32_t>(type) << FileFormat::TYPE_MASK_SHIFT)
            | static_cast<uint32_t>(index - 4096);
    }

    void rejectPngOverride(const DataFileSystem& files, const std::string& frmPath)
    {
        std::filesystem::path pngPath(frmPath);
        pngPath.replace_extension(".png");
        if (files.exists(pngPath)) {
            throw std::runtime_error(
                "FISSION PNG art override is present but PNG art decoding is not yet supported by MUCK: "
                + pngPath.generic_string());
        }
    }

} // namespace

bool hasFrmExtension(std::string_view filename) {
    if (filename.size() < 4) {
        return false;
    }
    std::string ext = trimmed(filename.substr(filename.size() - 4));
    std::transform(ext.begin(), ext.end(), ext.begin(),
        [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    return ext == ".frm" || ext == ".fr0" || ext == ".fr1" || ext == ".fr2"
        || ext == ".fr3" || ext == ".fr4" || ext == ".fr5";
}

std::optional<Frm::FRM_TYPE> frmTypeForArtPath(std::string_view path) {
    // frmTypeDescriptions is indexed in FRM_TYPE enum order, so the index is the type.
    for (size_t i = 0; i < frmTypeDescriptions.size(); ++i) {
        if (path.find(frmTypeDescriptions[i].prefixPath) != std::string_view::npos) {
            return static_cast<Frm::FRM_TYPE>(i);
        }
    }
    return std::nullopt;
}

FrmResolver::FrmResolver(
    ResourceRepository& repository,
    DataFileSystem& files,
    fission::FissionArtRegistry& fissionArtRegistry)
    : _repository(repository)
    , _files(files)
    , _fissionArtRegistry(fissionArtRegistry) {
}

std::string FrmResolver::resolve(uint32_t fid) {
    if ((fid & 0x80000000u) != 0) {
        return resolveFissionArt(fid);
    }

    auto baseId = fid & FileFormat::BASE_ID_MASK;
    // Mask to the 4 type bits (engine FID_TYPE == (fid & 0x0F000000) >> 24); a bare
    // shift would fold in the rotation bits (28-30) and misclassify rotated FIDs.
    auto type = static_cast<Frm::FRM_TYPE>((fid & FileFormat::TYPE_MASK) >> FileFormat::TYPE_MASK_SHIFT);

    if (type == Frm::FRM_TYPE::CRITTER) {
        baseId = fid & FileFormat::CRITTER_ID_MASK;
        type = static_cast<Frm::FRM_TYPE>((fid & FileFormat::TYPE_MASK) >> FileFormat::TYPE_MASK_SHIFT);
    }

    if (type == Frm::FRM_TYPE::MISC && baseId == WallBlockers::SCROLL_BLOCKER_BASE_ID) {
        return std::string(ResourcePaths::Frm::SCROLL_BLOCKER);
    }

    if (type == Frm::FRM_TYPE::WALL && baseId == 620) {
        return std::string(ResourcePaths::Frm::WALL_BLOCK);
    }

    if (type > Frm::FRM_TYPE::SKILLDEX) {
        throw std::runtime_error("Invalid FRM_TYPE");
    }

    const auto& typeDescription = frmTypeDescriptions[static_cast<size_t>(type)];
    auto* lst = _repository.load<Lst>(typeDescription.lstFilePath);
    if (!lst) {
        throw std::runtime_error(std::string("Failed to load LST resource: ") + std::string(typeDescription.lstFilePath));
    }

    if (baseId >= lst->list().size()) {
        throw std::runtime_error(
            std::string("LST ") + std::string(typeDescription.lstFilePath) + " size " + std::to_string(lst->list().size())
            + " <= frmID: " + std::to_string(baseId) + ", frmType: " + std::to_string(static_cast<unsigned>(type)));
    }

    const std::string& frmName = lst->list().at(baseId);
    if (type == Frm::FRM_TYPE::CRITTER) {
        return std::string(typeDescription.prefixPath) + critterBaseName(frmName) + Frm::STANDING_ANIMATION_SUFFIX;
    }
    if (type == Frm::FRM_TYPE::HEAD) {
        const uint32_t animation = (fid & 0x00FF0000u) >> 16;
        const uint32_t weaponCode = (fid & 0x0000F000u) >> 12;
        const std::string filename = headAnimationName(critterBaseName(frmName), animation, weaponCode);
        if (filename.empty()) {
            throw std::runtime_error("Invalid head animation in FID");
        }
        return pathForArtFilename(type, filename);
    }

    return std::string(typeDescription.prefixPath) + frmName;
}

std::string FrmResolver::resolveFissionArt(uint32_t fid)
{
    const auto typeValue = static_cast<uint32_t>((fid & FileFormat::TYPE_MASK) >> FileFormat::TYPE_MASK_SHIFT);
    if (typeValue >= 11) {
        throw std::runtime_error("Invalid FISSION art type in FID");
    }

    const auto type = static_cast<Frm::FRM_TYPE>(typeValue);
    const auto artType = static_cast<fission::ArtType>(typeValue);
    const int index = 4096 + static_cast<int>(fid & 0x0FFFu);
    const auto entry = _fissionArtRegistry.findByIndex(artType, index);
    if (!entry) {
        throw std::runtime_error(
            "FISSION art index " + std::to_string(index) + " is not registered for type "
            + std::string(fission::artTypeName(artType)));
    }

    if (!hasFrmExtension(entry->assetPath.filename().string())) {
        throw std::runtime_error(
            "FISSION art entry is not an FRM file; PNG art decoding is not yet supported by MUCK: "
            + entry->assetPath.generic_string());
    }

    if (type == Frm::FRM_TYPE::CRITTER) {
        const std::string filename = CritterFrmResolver::generateCritterFrmName(entry->assetName, fid);
        if (filename.empty()) {
            throw std::runtime_error("Invalid FISSION critter animation FID");
        }
        const std::string path = pathForArtFilename(type, filename);
        rejectPngOverride(_files, path);
        return path;
    }

    if (type == Frm::FRM_TYPE::HEAD) {
        const uint32_t animation = (fid & 0x00FF0000u) >> 16;
        const uint32_t weaponCode = (fid & 0x0000F000u) >> 12;
        const std::string filename = headAnimationName(entry->assetName, animation, weaponCode);
        if (filename.empty()) {
            throw std::runtime_error("Invalid FISSION head animation FID");
        }
        const std::string path = pathForArtFilename(type, filename);
        rejectPngOverride(_files, path);
        return path;
    }

    const std::string path = entry->assetPath.generic_string();
    rejectPngOverride(_files, path);
    return path;
}

std::optional<uint32_t> FrmResolver::resolveFissionArtFid(
    Frm::FRM_TYPE type,
    const std::string& normalizedPath,
    const std::string& filename)
{
    const auto artType = static_cast<fission::ArtType>(type);

    if (type == Frm::FRM_TYPE::CRITTER) {
        for (const auto& entry : _fissionArtRegistry.entriesForType(artType)) {
            if (!CritterFrmResolver::matchesCritterBase(entry.assetBaseName, filename)) {
                continue;
            }
            const uint32_t fid = CritterFrmResolver::deriveCritterFrmPid(
                entry.assetBaseName, filename, static_cast<uint32_t>(entry.index - 4096));
            if (fid != 0) {
                return fid | 0x80000000u;
            }
        }
        return std::nullopt;
    }

    if (type == Frm::FRM_TYPE::HEAD) {
        static constexpr char head1[] = "gggnnnbbbgnb";
        static constexpr char head2[] = "vfngfbnfvppp";
        for (const auto& entry : _fissionArtRegistry.entriesForType(artType)) {
            for (uint32_t animation = 0; animation < sizeof(head1) - 1; ++animation) {
                const uint32_t weaponEnd = head2[animation] == 'f' ? 16u : 1u;
                for (uint32_t weapon = 0; weapon < weaponEnd; ++weapon) {
                    const std::string expected = headAnimationName(entry.assetName, animation, weapon);
                    if (expected.empty()) {
                        continue;
                    }
                    const std::size_t slash = expected.find_last_of("/\\");
                    const std::string expectedFilename = slash == std::string::npos
                        ? expected : expected.substr(slash + 1);
                    if (equalsIgnoreCase(expectedFilename, filename)) {
                        const uint32_t indexBits = static_cast<uint32_t>(entry.index - 4096);
                        return 0x80000000u
                            | (static_cast<uint32_t>(type) << FileFormat::TYPE_MASK_SHIFT)
                            | (animation << 16)
                            | (weapon << 12)
                            | indexBits;
                    }
                }
            }
        }
        return std::nullopt;
    }

    const auto entry = _fissionArtRegistry.findByPath(artType, normalizedPath);
    if (!entry) {
        return std::nullopt;
    }
    return makeExtendedFid(type, entry->index);
}

std::optional<uint32_t> FrmResolver::resolveFid(const std::string& artPath) {
    if (artPath.empty()) {
        return std::nullopt;
    }

    std::string normalized = artPath;
    if (normalized.front() == '/') {
        normalized.erase(0, 1);
    }
    std::replace(normalized.begin(), normalized.end(), '\\', '/');

    const size_t lastSlash = normalized.find_last_of('/');
    const std::string filename = (lastSlash != std::string::npos) ? normalized.substr(lastSlash + 1) : normalized;

    if (!hasFrmExtension(filename)) {
        return std::nullopt;
    }

    for (size_t typeIndex = 0; typeIndex < frmTypeDescriptions.size(); ++typeIndex) {
        const auto& description = frmTypeDescriptions[typeIndex];
        if (!normalized.starts_with(description.prefixPath)) {
            continue;
        }

        const auto type = static_cast<Frm::FRM_TYPE>(typeIndex);

        // Preserve vanilla lookup precedence when a filename is present in both
        // the master list and a FISSION mod list.
        auto* lst = (_files.exists(description.lstFilePath))
            ? _repository.load<Lst>(std::string(description.lstFilePath))
            : nullptr;
        if (lst != nullptr) {
            const auto& entries = lst->list();
            for (size_t i = 0; i < entries.size(); ++i) {
                if (type == Frm::FRM_TYPE::CRITTER) {
                    const std::string baseName = critterBaseName(entries[i]);
                    if (!baseName.empty() && CritterFrmResolver::matchesCritterBase(baseName, filename)) {
                        const uint32_t fid = CritterFrmResolver::deriveCritterFrmPid(baseName, filename, static_cast<uint32_t>(i));
                        if (fid != 0) {
                            return fid;
                        }
                    }
                    continue;
                }

                if (type == Frm::FRM_TYPE::HEAD) {
                    static constexpr char head1[] = "gggnnnbbbgnb";
                    static constexpr char head2[] = "vfngfbnfvppp";
                    const std::string baseName = critterBaseName(entries[i]);
                    for (uint32_t animation = 0; animation < sizeof(head1) - 1; ++animation) {
                        const uint32_t weaponEnd = head2[animation] == 'f' ? 16u : 1u;
                        for (uint32_t weapon = 0; weapon < weaponEnd; ++weapon) {
                            const std::string expected = headAnimationName(baseName, animation, weapon);
                            if (equalsIgnoreCase(expected, filename)) {
                                return (static_cast<uint32_t>(type) << FileFormat::TYPE_MASK_SHIFT)
                                    | (animation << 16) | (weapon << 12) | static_cast<uint32_t>(i);
                            }
                        }
                    }
                    continue;
                }

                const std::string entry = trimmed(entries[i]);
                if (!entry.empty() && equalsIgnoreCase(entry, filename)) {
                    return (static_cast<uint32_t>(type) << FileFormat::TYPE_MASK_SHIFT) | static_cast<uint32_t>(i);
                }
            }
        }

        if (const auto fissionFid = resolveFissionArtFid(type, normalized, filename)) {
            return fissionFid;
        }

        // Path is under a known art directory but absent from its vanilla and FISSION lists.
        return std::nullopt;
    }

    return std::nullopt;
}

} // namespace geck::resource
