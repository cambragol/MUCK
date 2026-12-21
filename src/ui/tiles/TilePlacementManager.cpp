#include "TilePlacementManager.h"
#include "editor/TileChange.h"
#include "format/map/Map.h"
#include "format/map/Tile.h"
#include "selection/SelectionManager.h"
#include "editor/HexagonGrid.h"
#include "util/Constants.h"
#include "util/TileUtils.h"
#include <spdlog/spdlog.h>
#include <algorithm>

namespace geck {

TilePlacementManager::TilePlacementManager(TilePlacementContext& context)
    : _context(context) {
}

void TilePlacementManager::placeTileAtPosition(int tileIndex, sf::Vector2f worldPos, bool isRoof) {
    if (!_context.getMap()) {
        spdlog::warn("TilePlacementManager::placeTileAtPosition: No map loaded");
        return;
    }

    // Resolve the click to a tile with the SAME nearest-tile-centre projection the hover/
    // selection path uses (EditorWidget::getTileAtPosition -> screenToTileIndex), so the tile
    // that gets painted is exactly the tile under the cursor. The old path snapped to the
    // nearest hex and halved, which picks an adjacent tile away from tile centres — the painted
    // tile then disagreed with the highlighted one. screenToTileIndex applies the roof offset
    // internally, so no manual ROOF_OFFSET adjustment is needed here.
    const auto resolvedTile = screenToTileIndex(worldPos.x, worldPos.y, isRoof);
    if (!resolvedTile.has_value()) {
        spdlog::debug("TilePlacementManager::placeTileAtPosition: No valid position found");
        return;
    }
    int tileIndex_pos = *resolvedTile;

    auto& elevationTiles = _context.ensureElevationTiles(_context.getCurrentElevation());

    if (tileIndex_pos >= static_cast<int>(elevationTiles.size())) {
        spdlog::warn("TilePlacementManager::placeTileAtPosition: Tile index {} out of bounds",
            tileIndex_pos);
        return;
    }

    uint16_t before = isRoof ? elevationTiles[tileIndex_pos].getRoof() : elevationTiles[tileIndex_pos].getFloor();
    if (isRoof) {
        elevationTiles[tileIndex_pos].setRoof(tileIndex);
    } else {
        elevationTiles[tileIndex_pos].setFloor(tileIndex);
    }
    uint16_t after = isRoof ? elevationTiles[tileIndex_pos].getRoof() : elevationTiles[tileIndex_pos].getFloor();

    _context.updateTileSprite(tileIndex_pos, isRoof);

    _context.registerTileEdit("Place Tile", { { _context.getCurrentElevation(), tileIndex_pos, isRoof, before, after } });
}

void TilePlacementManager::fillAreaWithTile(int tileIndex, const sf::FloatRect& area, bool isRoof) {
    if (!_context.getMap()) {
        spdlog::warn("TilePlacementManager::fillAreaWithTile: No map loaded");
        return;
    }

    std::vector<int> tilesToFill = _context.getSelectionManager()->getTilesInAreaIncludingEmpty(area, isRoof);

    if (tilesToFill.empty()) {
        spdlog::debug("TilePlacementManager::fillAreaWithTile: No tiles found in area");
        return;
    }

    auto& elevationTiles = _context.ensureElevationTiles(_context.getCurrentElevation());

    std::vector<TileChange> changes;
    changes.reserve(tilesToFill.size());

    for (int tileIdx : tilesToFill) {
        if (tileIdx >= 0 && tileIdx < static_cast<int>(elevationTiles.size())) {
            uint16_t before = isRoof ? elevationTiles[tileIdx].getRoof() : elevationTiles[tileIdx].getFloor();
            if (isRoof) {
                elevationTiles[tileIdx].setRoof(tileIndex);
            } else {
                elevationTiles[tileIdx].setFloor(tileIndex);
            }
            uint16_t after = isRoof ? elevationTiles[tileIdx].getRoof() : elevationTiles[tileIdx].getFloor();
            changes.push_back({ _context.getCurrentElevation(), tileIdx, isRoof, before, after });

            _context.updateTileSprite(tileIdx, isRoof);
        }
    }

    if (!changes.empty()) {
        _context.registerTileEdit("Fill Tiles", changes);
    }
}

void TilePlacementManager::replaceSelectedTiles(int newTileIndex) {
    if (!_context.getMap()) {
        spdlog::warn("TilePlacementManager::replaceSelectedTiles: No map loaded");
        return;
    }

    const auto& selection = _context.getSelectionManager()->getCurrentSelection();

    std::vector<int> floorTileIndices = selection.getFloorTileIndices();
    std::vector<int> roofTileIndices = selection.getRoofTileIndices();

    if (floorTileIndices.empty() && roofTileIndices.empty()) {
        spdlog::debug("TilePlacementManager::replaceSelectedTiles: No tiles selected for replacement");
        return;
    }

    auto& elevationTiles = _context.ensureElevationTiles(_context.getCurrentElevation());

    std::vector<TileChange> changes;
    changes.reserve(floorTileIndices.size() + roofTileIndices.size());

    for (int tileIdx : floorTileIndices) {
        if (tileIdx >= 0 && tileIdx < static_cast<int>(elevationTiles.size())) {
            uint16_t before = elevationTiles[tileIdx].getFloor();
            elevationTiles[tileIdx].setFloor(newTileIndex);
            uint16_t after = elevationTiles[tileIdx].getFloor();
            changes.push_back({ _context.getCurrentElevation(), tileIdx, false, before, after });

            _context.updateTileSprite(tileIdx, false); // false = floor tile
        }
    }

    for (int tileIdx : roofTileIndices) {
        if (tileIdx >= 0 && tileIdx < static_cast<int>(elevationTiles.size())) {
            uint16_t before = elevationTiles[tileIdx].getRoof();
            elevationTiles[tileIdx].setRoof(newTileIndex);
            uint16_t after = elevationTiles[tileIdx].getRoof();
            changes.push_back({ _context.getCurrentElevation(), tileIdx, true, before, after });

            _context.updateTileSprite(tileIdx, true); // true = roof tile
        }
    }

    if (!changes.empty()) {
        _context.registerTileEdit("Replace Tiles", changes);
    }
}

bool TilePlacementManager::eraseTile(int tileIndex, bool isRoof) {
    if (!_context.getMap() || tileIndex < 0) {
        return false;
    }
    auto& elevationTiles = _context.ensureElevationTiles(_context.getCurrentElevation());
    if (tileIndex >= static_cast<int>(elevationTiles.size())) {
        return false;
    }
    const auto empty = static_cast<uint16_t>(Map::EMPTY_TILE);
    const uint16_t before = isRoof ? elevationTiles[tileIndex].getRoof() : elevationTiles[tileIndex].getFloor();
    if (before == empty) {
        return false;
    }
    if (isRoof) {
        elevationTiles[tileIndex].setRoof(empty);
    } else {
        elevationTiles[tileIndex].setFloor(empty);
    }
    _context.updateTileSprite(tileIndexToHexIndex(tileIndex), isRoof);
    _context.registerTileEdit(isRoof ? "Erase Roof" : "Erase Floor",
        { { _context.getCurrentElevation(), tileIndex, isRoof, before, empty } });
    return true;
}

bool TilePlacementManager::setTile(int tileIndex, uint16_t tileId, bool isRoof, const std::string& description) {
    if (!_context.getMap() || tileIndex < 0) {
        return false;
    }
    auto& elevationTiles = _context.ensureElevationTiles(_context.getCurrentElevation());
    if (tileIndex >= static_cast<int>(elevationTiles.size())) {
        return false;
    }
    const uint16_t before = isRoof ? elevationTiles[tileIndex].getRoof() : elevationTiles[tileIndex].getFloor();
    if (before == tileId) {
        return false;
    }
    if (isRoof) {
        elevationTiles[tileIndex].setRoof(tileId);
    } else {
        elevationTiles[tileIndex].setFloor(tileId);
    }
    _context.updateTileSprite(tileIndexToHexIndex(tileIndex), isRoof);
    _context.registerTileEdit(QString::fromStdString(description), { { _context.getCurrentElevation(), tileIndex, isRoof, before, tileId } });
    return true;
}

int TilePlacementManager::eraseSelectedTiles(bool isRoof) {
    if (!_context.getMap()) {
        return 0;
    }
    auto* selection = _context.getSelectionManager();
    const auto& state = selection->getCurrentSelection();
    const std::vector<int> selected = isRoof ? state.getRoofTileIndices() : state.getFloorTileIndices();
    if (selected.empty()) {
        return 0;
    }

    auto& elevationTiles = _context.ensureElevationTiles(_context.getCurrentElevation());
    const auto empty = static_cast<uint16_t>(Map::EMPTY_TILE);
    std::vector<TileChange> changes;
    changes.reserve(selected.size());
    for (int tileIdx : selected) {
        if (tileIdx < 0 || tileIdx >= static_cast<int>(elevationTiles.size())) {
            continue;
        }
        const uint16_t before = isRoof ? elevationTiles[tileIdx].getRoof() : elevationTiles[tileIdx].getFloor();
        if (before == empty) {
            continue;
        }
        if (isRoof) {
            elevationTiles[tileIdx].setRoof(empty);
        } else {
            elevationTiles[tileIdx].setFloor(empty);
        }
        changes.push_back({ _context.getCurrentElevation(), tileIdx, isRoof, before, empty });
        _context.updateTileSprite(tileIndexToHexIndex(tileIdx), isRoof);
    }

    // The erased squares leave the selection: an empty square is nothing to act on.
    selection->removeTilesFromSelection(selected, isRoof);
    if (!changes.empty()) {
        _context.registerTileEdit(isRoof ? "Erase Selected Roof" : "Erase Selected Floor", changes);
    }
    return static_cast<int>(changes.size());
}

void TilePlacementManager::setTilePlacementMode(bool enabled, int tileIndex, bool isRoof) {
    _tilePlacementMode = enabled;
    _tilePlacementIndex = tileIndex;
    _tilePlacementIsRoof = isRoof;
}

void TilePlacementManager::handleTilePlacement(sf::Vector2f worldPos, bool /*isRoof*/) {
    if (_tilePlacementMode && _tilePlacementIndex >= 0) {
        // If tiles are already selected, replace them instead of placing a new tile
        if (_context.getSelectionManager()->hasSelection()) {
            replaceSelectedTiles(_tilePlacementIndex);
        } else {
            // Use stored roof state instead of the parameter to ensure consistency
            placeTileAtPosition(_tilePlacementIndex, worldPos, _tilePlacementIsRoof);
        }
    }
}

void TilePlacementManager::handleTileAreaFill(sf::Vector2f startPos, sf::Vector2f endPos, bool /*isRoof*/) {
    if (_tilePlacementMode && _tilePlacementIndex >= 0) {
        // If tiles are already selected, replace them instead of area filling
        if (_context.getSelectionManager()->hasSelection()) {
            replaceSelectedTiles(_tilePlacementIndex);
        } else {
            float left = std::min(startPos.x, endPos.x);
            float top = std::min(startPos.y, endPos.y);
            float width = std::abs(endPos.x - startPos.x);
            float height = std::abs(endPos.y - startPos.y);
            sf::FloatRect fillArea({ left, top }, { width, height });
            fillAreaWithTile(_tilePlacementIndex, fillArea, _tilePlacementIsRoof);
        }
    } else {
        spdlog::warn("TilePlacementManager::handleTileAreaFill: Not in tile placement mode or no tile selected");
    }
}

void TilePlacementManager::resetState() {
    _tilePlacementMode = false;
    _tilePlacementIndex = -1;
    _tilePlacementIsRoof = false;
}

} // namespace geck
