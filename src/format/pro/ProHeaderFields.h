#pragma once

#include "format/pro/Pro.h"

namespace geck {

/**
 * @brief Single source of truth for the PRO file's fixed common header.
 *
 * Every proto begins with six 32-bit words. ProReader and ProWriter both traverse
 * them through this one function so the byte layout can't drift between read and
 * write. For TILE, FISSION names words four through six flags, extendedFlags and
 * SID; other types use the generic light-distance, light-intensity and flags fields.
 * `visit` receives each field in on-disk order, mutable when reading and const when
 * writing. All fields are big-endian 32-bit words regardless of signedness.
 */
template <class ProT, class Visit>
void visitProHeaderFields(ProT& pro, Visit&& visit) {
    visit(pro.header.PID);
    visit(pro.header.message_id);
    visit(pro.header.FID);

    // TILE's fixed 28-byte record uses the same six-word envelope as other
    // prototypes only in byte count, not field meaning. FISSION names these
    // three words flags, extendedFlags and SID. Keep them in TileData instead
    // of aliasing them to generic lighting/header fields.
    if (pro.type() == Pro::OBJECT_TYPE::TILE) {
        visit(pro.tileData.flags);
        visit(pro.tileData.extendedFlags);
        visit(pro.tileData.SID);
    } else {
        visit(pro.header.light_distance);
        visit(pro.header.light_intensity);
        visit(pro.header.flags);
    }
}

} // namespace geck
