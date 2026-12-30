#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "format/frm/Frm.h"

namespace geck {
class Lst;
}

namespace geck::fission {
class FissionArtRegistry;
}

namespace geck::resource {

class ResourceRepository;
class DataFileSystem;

/// Maps an art/ path to its FRM type using the canonical directory prefixes.
/// Returns nullopt for paths that are not under a known art/ directory.
[[nodiscard]] std::optional<Frm::FRM_TYPE> frmTypeForArtPath(std::string_view path);

/// True if the filename ends in a Fallout FRM extension: the standard ".frm" or a
/// directional ".fr0"-".fr5" (used by split critter animations). This is the
/// canonical FRM-extension test; reuse it instead of re-deriving the extension set.
[[nodiscard]] bool hasFrmExtension(std::string_view filename);

class FrmResolver final {
public:
    FrmResolver(
        ResourceRepository& repository,
        DataFileSystem& files,
        fission::FissionArtRegistry& fissionArtRegistry);

    /// Resolves a FID to its art path. Vanilla indices use the original LST lookup;
    /// FISSION extended indices (FID bit 31) use the hashed art registry.
    [[nodiscard]] std::string resolve(uint32_t fid);

    /// Inverse of resolve(): derives a vanilla LST-based FID or a FISSION extended
    /// FID for an art/ path. The FID type byte is the engine FRM_TYPE ordinal.
    /// Returns nullopt when the path is absent from both registries. Critter
    /// resolution is animation-encoded and therefore only round-trips supported
    /// animation filenames.
    [[nodiscard]] std::optional<uint32_t> resolveFid(const std::string& artPath);

private:
    [[nodiscard]] std::string resolveFissionArt(uint32_t fid);
    [[nodiscard]] std::optional<uint32_t> resolveFissionArtFid(
        Frm::FRM_TYPE type,
        const std::string& normalizedPath,
        const std::string& filename);

    ResourceRepository& _repository;
    DataFileSystem& _files;
    fission::FissionArtRegistry& _fissionArtRegistry;
};

} // namespace geck::resource
