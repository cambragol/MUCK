#pragma once

#include <inttypes.h>
#include "util/Constants.h"

namespace geck {

class Tile {
public:
    // FISSION stores an extended floor/roof art index in the top bit of each
    // 16-bit tile word. Bits 12-14 remain the existing tile flags.
    static constexpr uint16_t ART_INDEX_MASK = 0x0FFF;
    static constexpr uint16_t FLAGS_MASK = 0x7000;
    static constexpr uint16_t EXTENDED_ART_FLAG = 0x8000;
    static constexpr uint16_t EXTENDED_ART_BASE = 4096;
    static constexpr uint16_t EXTENDED_ART_LIMIT = 8192;

private:
    uint16_t _floor;
    uint16_t _roof;

    static uint16_t decodeArtIndex(uint16_t tileWord);
    static uint16_t encodeArtIndex(uint16_t tileWord, uint16_t artIndex);

public:
    Tile(uint16_t floor, uint16_t roof);

    /// Decoded floor/roof art index (0-8191 for FISSION maps).
    uint16_t getFloor() const;
    uint16_t getRoof() const;

    /// Original 16-bit MAP words, including flags and the FISSION extension bit.
    uint16_t getFloorWord() const;
    uint16_t getRoofWord() const;

    [[nodiscard]] bool hasExtendedArt() const;

    /// Set a decoded art index while preserving the existing three tile flag bits.
    void setFloor(uint16_t newFloor);
    void setRoof(uint16_t newRoof);
};

} // namespace geck
