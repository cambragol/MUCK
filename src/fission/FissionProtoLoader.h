#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "format/pro/Pro.h"
#include "fission/FissionProtoRegistry.h"

namespace geck::resource {
class DataFileSystem;
}

namespace geck::fission {

/**
 * FISSION's buildFid() checks art availability when an overridden critter FID
 * refers to a knockdown/death animation. Supply a predicate that answers that
 * question for the target resource set. It is only required for that specific
 * case; all other FID overrides can be reproduced without it.
 */
struct FissionProtoLoadOptions {
    std::function<bool(uint32_t)> artExists;
};

/// Apply FISSION list-line compatibility properties while loading third-party
/// prototypes, and while migrating pre-v4 MUCK project metadata into native .pro fields.
/// New MUCK-authored prototypes store these values directly in their .pro files.
void applyFissionProtoOverrides(
    Pro& proto,
    const FissionProtoOverrides& overrides,
    const FissionProtoLoadOptions& options = {});

/**
 * Read a registered FISSION prototype through MUCK's existing PRO reader and
 * apply the runtime identity, message ID and list-line overrides that FISSION
 * applies in protoGetProto(). This does not modify the source file or registry.
 *
 * Throws when the registered file cannot be read, its stored PID type does not
 * match the registry entry, or an art-existence check is needed but unavailable.
 */
[[nodiscard]] std::unique_ptr<Pro> loadFissionProto(
    const FissionProtoEntry& entry,
    const resource::DataFileSystem& files,
    const FissionProtoLoadOptions& options = {});

} // namespace geck::fission
