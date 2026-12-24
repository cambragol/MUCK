#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>

#include "DataFileSystem.h"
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
    /// A critter FID override that needs art availability to choose its rotation
    /// requires the overload below; this overload refuses to guess in that case.
    [[nodiscard]] Pro* loadPro(uint32_t pid);

    /// Resolve a PID to its source .pro path using the same master/FISSION routing
    /// as loadPro(). This is useful for editor operations that need the raw file.
    [[nodiscard]] std::filesystem::path protoPath(uint32_t pid);

    /// Overload for FISSION prototype overrides that need to test art availability
    /// when selecting a critter death-animation rotation. The callback will be wired
    /// to the FISSION art registry when that asset family is integrated.
    [[nodiscard]] Pro* loadPro(uint32_t pid, const fission::FissionProtoLoadOptions& options);

    /// Rebuild the read-only FISSION prototype registry after adding/removing data
    /// layers. The first FISSION PID lookup also builds it lazily.
    [[nodiscard]] fission::FissionProtoRegistryReport rebuildFissionProtoRegistry();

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

    DataFileSystem _files;
    ResourceRepository _repository;
    FrmResolver _frmResolver;
    TextureManager _textures;
    fission::FissionProtoRegistry _fissionProtoRegistry;
    mutable std::mutex _fissionProtoRegistryMutex;
    bool _fissionProtoRegistryBuilt = false;
    uint64_t _fissionProtoRegistryGeneration = 0;
};

} // namespace geck::resource
