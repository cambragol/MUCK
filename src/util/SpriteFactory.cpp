#include "SpriteFactory.h"
#include "resource/GameResources.h"
#include "Constants.h"
#include "TileUtils.h"
#include "format/lst/Lst.h"
#include "format/frm/Frm.h"
#include "format/map/Map.h"
#include "format/map/Tile.h"

#include <spdlog/spdlog.h>

namespace geck {

sf::Sprite SpriteFactory::createTileSprite(
    resource::GameResources& resources,
    const std::string& texturePath,
    const ScreenPosition& screenPos,
    int yOffset,
    const sf::Color& color) {

    sf::Sprite sprite(resources.textures().get(texturePath));
    sprite.setPosition(sf::Vector2f(static_cast<float>(screenPos.x), static_cast<float>(screenPos.y) - yOffset));
    sprite.setColor(color);
    return sprite;
}

sf::Sprite SpriteFactory::createEmptyTileSprite(
    resource::GameResources& resources,
    const ScreenPosition& screenPos,
    int yOffset,
    const sf::Color& color) {

    return createTileSprite(resources, BLANK_TILE_PATH, screenPos, yOffset, color);
}

std::optional<std::string> SpriteFactory::drawableTilePath(resource::GameResources& resources, uint16_t tileId) {
    if (tileId == Map::EMPTY_TILE) {
        return std::nullopt;
    }

    if (tileId >= Tile::EXTENDED_ART_BASE) {
        if (tileId >= Tile::EXTENDED_ART_LIMIT) {
            return std::nullopt;
        }

        const uint32_t fid = 0x80000000u
            | (static_cast<uint32_t>(Frm::FRM_TYPE::TILE) << FileFormat::TYPE_MASK_SHIFT)
            | static_cast<uint32_t>(tileId - Tile::EXTENDED_ART_BASE);
        try {
            const std::string path = resources.frmResolver().resolve(fid);
            (void)resources.textures().get(path);
            return path;
        } catch (const std::exception& e) {
            spdlog::debug("SpriteFactory: FISSION tile {} has no art: {}", tileId, e.what());
            return std::nullopt;
        }
    }

    const auto* lst = resources.repository().load<Lst>("art/tiles/tiles.lst");
    if (lst == nullptr || tileId >= lst->list().size()) {
        return std::nullopt;
    }
    std::string path = TILES_PATH_PREFIX + lst->list()[tileId];
    try {
        (void)resources.textures().get(path);
    } catch (const std::exception& e) {
        spdlog::debug("SpriteFactory: tile {} ({}) has no art here: {}", tileId, path, e.what());
        return std::nullopt;
    }
    return path;
}

sf::Sprite SpriteFactory::createFloorTileSprite(
    resource::GameResources& resources,
    uint16_t tileId,
    const ScreenPosition& screenPos) {

    const auto path = drawableTilePath(resources, tileId);
    if (!path) {
        return createEmptyTileSprite(resources, screenPos);
    }
    return createTileSprite(resources, *path, screenPos);
}

sf::Sprite SpriteFactory::createRoofTileSprite(
    resource::GameResources& resources,
    uint16_t tileId,
    const ScreenPosition& screenPos) {

    const auto path = drawableTilePath(resources, tileId);
    if (!path) {
        return createEmptyTileSprite(resources, screenPos, ROOF_OFFSET, TileColors::transparent());
    }
    return createTileSprite(resources, *path, screenPos, ROOF_OFFSET);
}

} // namespace geck
