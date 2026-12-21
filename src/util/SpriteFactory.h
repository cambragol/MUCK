#pragma once

#include <SFML/Graphics.hpp>
#include <optional>
#include <string>
#include "TileUtils.h"

namespace geck {

namespace resource {
    class GameResources;
}

/**
 * @brief Factory class for creating commonly used sprites with consistent configuration
 */
class SpriteFactory {
public:
    /**
     * @brief Create a tile sprite at the specified screen position
     * @param texturePath Path to the texture resource
     * @param screenPos Screen position for the sprite
     * @param yOffset Optional Y-axis offset (e.g., for roof tiles)
     * @param color Optional color tint (default: white)
     * @return Configured sf::Sprite
     */
    [[nodiscard]] static sf::Sprite createTileSprite(
        resource::GameResources& resources,
        const std::string& texturePath,
        const ScreenPosition& screenPos,
        int yOffset = 0,
        const sf::Color& color = sf::Color::White);

    /**
     * @brief Create an empty/blank tile sprite
     * @param screenPos Screen position for the sprite
     * @param yOffset Optional Y-axis offset
     * @param color Optional color tint (default: transparent for empty tiles)
     * @return Configured sf::Sprite for empty tile
     */
    [[nodiscard]] static sf::Sprite createEmptyTileSprite(
        resource::GameResources& resources,
        const ScreenPosition& screenPos,
        int yOffset = 0,
        const sf::Color& color = sf::Color::Transparent);

    /**
     * @brief Create a floor tile sprite from tile ID
     * @param tileId Tile ID from the tiles.lst
     * @param screenPos Screen position
     * @return Configured floor tile sprite
     */
    [[nodiscard]] static sf::Sprite createFloorTileSprite(
        resource::GameResources& resources,
        uint16_t tileId,
        const ScreenPosition& screenPos);

    /**
     * @brief Create a roof tile sprite from tile ID
     * @param tileId Tile ID from the tiles.lst
     * @param screenPos Screen position
     * @return Configured roof tile sprite with proper offset
     */
    [[nodiscard]] static sf::Sprite createRoofTileSprite(
        resource::GameResources& resources,
        uint16_t tileId,
        const ScreenPosition& screenPos);

    /**
     * @brief The art path of floor/roof tile @p tileId, or nullopt when the mounted game can't draw it
     *
     * Nullopt for the empty tile, an id past the end of tiles.lst (a map made with the Restoration
     * Project's 4,077 tiles, opened on plain Fallout 2's 3,102), or a line naming art that isn't there.
     * The engine draws nothing for such a square (fallout2-ce art.cc artBuildFilePath, tile.cc
     * tileRenderFloor), so gecko shows it as an empty square and keeps the id in the map unchanged.
     */
    [[nodiscard]] static std::optional<std::string> drawableTilePath(resource::GameResources& resources, uint16_t tileId);

private:
    static constexpr const char* TILES_PATH_PREFIX = "art/tiles/";
};

} // namespace geck
