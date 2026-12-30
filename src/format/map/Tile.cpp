#include "Tile.h"

namespace geck {

Tile::Tile(uint16_t floor, uint16_t roof)
    : _floor(floor)
    , _roof(roof) { }

uint16_t Tile::decodeArtIndex(uint16_t tileWord) {
    return static_cast<uint16_t>((tileWord & ART_INDEX_MASK)
        + ((tileWord & EXTENDED_ART_FLAG) != 0 ? EXTENDED_ART_BASE : 0));
}

uint16_t Tile::encodeArtIndex(uint16_t tileWord, uint16_t artIndex) {
    if (artIndex >= EXTENDED_ART_LIMIT) {
        return tileWord;
    }

    uint16_t result = tileWord & FLAGS_MASK;
    result |= artIndex & ART_INDEX_MASK;
    if (artIndex >= EXTENDED_ART_BASE) {
        result |= EXTENDED_ART_FLAG;
    }
    return result;
}

uint16_t Tile::getFloor() const {
    return decodeArtIndex(_floor);
}

uint16_t Tile::getRoof() const {
    return decodeArtIndex(_roof);
}

uint16_t Tile::getFloorWord() const {
    return _floor;
}

uint16_t Tile::getRoofWord() const {
    return _roof;
}

bool Tile::hasExtendedArt() const {
    return (_floor & EXTENDED_ART_FLAG) != 0 || (_roof & EXTENDED_ART_FLAG) != 0;
}

void Tile::setFloor(uint16_t newFloor) {
    _floor = encodeArtIndex(_floor, newFloor);
}

void Tile::setRoof(uint16_t newRoof) {
    _roof = encodeArtIndex(_roof, newRoof);
}

} // namespace geck
