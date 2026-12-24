#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "DataFileSystem.h"
#include "fission/FissionArtRegistry.h"
#include "fission/FissionMessageRegistry.h"
#include "fission/FissionProtoRegistry.h"
#include "FrmResolver.h"
#include "ResourceRepository.h"
#include "TextureManager.h"

namespace geck {
class Pro;
}

namespace geck::fission {
struct FissionProtoLoadOptions;
}

namespace geck::resource {

class GameResources final {
public:
    GameResources();

    [[nodiscard]] DataFileSystem& files();

    [[nodiscard]] ResourceRepository& repository();

    /// Resolve a master-game PID through its vanilla LST, or a FISSION mod PID
    /// through the hashed prototype registry. FISSION mod PIDs are identified by
    /// their reserved low-24-bit index range, exactly as in FISSION's pid_is_modded().
    /// FISSION critter FID overrides use the mounted art registry to check whether
    /// the requested animation exists before choosing a directional rotation.
    [[nodiscard]] Pro* loadPro(uint32_t pid);

    /// Resolve a PID to its source .pro path using the same master/FISSION routing
    /// as loadPro(). This is useful for editor operations that need the raw file.
    [[nodiscard]] std::filesystem::path protoPath(uint32_t pid);

    /// Overload for callers that need to supply a custom art-availability check
    /// when FISSION selects a critter death-animation rotation. The default overload
    /// uses the mounted FISSION art registry automatically.
    [[nodiscard]] Pro* loadPro(uint32_t pid, const fission::FissionProtoLoadOptions& options);

    /// Rebuild the read-only FISSION prototype registry after adding/removing data
    /// layers. The first FISSION PID lookup also builds it lazily.
    [[nodiscard]] fission::FissionProtoRegistryReport rebuildFissionProtoRegistry();

    /// Rebuild the read-only FISSION art registry after adding/removing data layers.
    /// The first FRM resolver access also builds it lazily.
    [[nodiscard]] fission::FissionArtRegistryReport rebuildFissionArtRegistry();

    /// Rebuild FISSION mod message blocks after adding/removing data layers.
    [[nodiscard]] fission::FissionMessageRegistryReport rebuildFissionMessageRegistry(
        std::string_view language = "english");

    /// Resolve a message in one of FISSION's separate runtime message lists.
    [[nodiscard]] std::optional<fission::FissionMessageEntry> fissionMessage(
        fission::FissionMessageList list, int id);

    /// Convenience lookup for the message list belonging to a prototype type.
    [[nodiscard]] std::optional<fission::FissionMessageEntry> fissionProtoMessage(
        Pro::OBJECT_TYPE type, int id);
    /// FISSION tile art entries as (hashed index, list name), sorted by index.
    [[nodiscard]] std::vector<std::pair<int, std::string>> fissionTileEntries();

    [[nodiscard]] FrmResolver& frmResolver();

    [[nodiscard]] TextureManager& textures();

    void clearCaches();
    void clearAllDataPaths();

private:
    struct FissionProtoLookup {
        fission::FissionProtoEntry entry;
        uint64_t generation = 0;
    };

    [[nodiscard]] FissionProtoLookup resolveFissionProto(uint32_t pid);
    void ensureFissionMessageRegistry();

    DataFileSystem _files;
    ResourceRepository _repository;
    fission::FissionArtRegistry _fissionArtRegistry;
    fission::FissionMessageRegistry _fissionMessageRegistry;
    FrmResolver _frmResolver;
    TextureManager _textures;
    fission::FissionProtoRegistry _fissionProtoRegistry;
    mutable std::mutex _fissionProtoRegistryMutex;
    bool _fissionProtoRegistryBuilt = false;
    uint64_t _fissionProtoRegistryGeneration = 0;
    mutable std::mutex _fissionArtRegistryMutex;
    bool _fissionArtRegistryBuilt = false;
    uint64_t _fissionArtRegistryGeneration = 0;
    mutable std::mutex _fissionMessageRegistryMutex;
    bool _fissionMessageRegistryBuilt = false;
    std::string _fissionMessageLanguage = "english";
};

} // namespace geck::resource
