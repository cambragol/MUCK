#pragma once

#include "format/map/Map.h"
#include "editing/tools/ITool.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_set>

namespace geck {

/// Tile eraser: click, or hold the left button and drag, to empty the floor (or the roof) of
/// every square the cursor crosses; one stroke is one undo entry, as the Fill Brush's. The hover
/// shows the tile the square under the cursor would lose, tinted red and drawn over everything,
/// so a roof can be seen going too. A square that is already empty is left alone.
///
/// Host-agnostic like FillBrushTool: the editor injects the projection, the map read and the
/// undoable erase, so the stroke mechanics are unit-testable without an editor. One instance is
/// registered per layer (FLOOR_ID, ROOF_ID).
class EraseTilesTool final : public ITool {
public:
    static constexpr std::string_view FLOOR_ID = "native.erase-floor";
    static constexpr std::string_view ROOF_ID = "native.erase-roof";

    struct Host {
        /// The square under a world position on the layer (std::nullopt when off-map); the same
        /// projection tile placement uses.
        std::function<std::optional<int>(sf::Vector2f worldPos, bool isRoof)> resolveTile;
        /// The square's tile id now, on the elevation being edited (Map::EMPTY_TILE when empty).
        std::function<uint16_t(int tileIndex, bool isRoof)> tileAt;
        /// Empty one square (undoable; buffered into the open stroke batch).
        std::function<void(int tileIndex, bool isRoof)> eraseTile;
        /// Stroke = undo batch. beginStroke/endStroke are called strictly paired.
        std::function<void(const std::string& description)> beginStroke;
        std::function<void()> endStroke;
        bool isRoof = false;
    };

    explicit EraseTilesTool(Host host)
        : _host(std::move(host)) {
    }

    bool isRoof() const { return _host.isRoof; }
    bool strokeActive() const { return _strokeActive; }

    std::string_view id() const override { return _host.isRoof ? ROOF_ID : FLOOR_ID; }

    std::string_view statusHint() const override {
        return _host.isRoof ? "Click: erase the roof here\nDrag: erase a path\nEsc / right-click: done"
                            : "Click: erase the floor here\nDrag: erase a path\nEsc / right-click: done";
    }

    void onDeactivate() override {
        finishStroke(); // a release can be lost off-widget: never strand an open batch
    }

    bool onMousePressed(const ToolMouseEvent& event) override {
        if (event.button != sf::Mouse::Button::Left) {
            return false; // an unconsumed right-click is the host's cancel path
        }
        _strokeActive = true;
        _erasedThisStroke.clear();
        _host.beginStroke(_host.isRoof ? "Erase Roof" : "Erase Floor");
        eraseAt(event.worldPos);
        return true;
    }

    bool onMouseMoved(const ToolMouseEvent& event) override {
        if (_strokeActive) {
            eraseAt(event.worldPos);
        }
        return true; // the eraser owns the cursor while active; the hover comes from buildPreview
    }

    bool onMouseReleased(const ToolMouseEvent& event) override {
        if (event.button != sf::Mouse::Button::Left || !_strokeActive) {
            return false;
        }
        finishStroke();
        return true;
    }

    ToolPreviewSpec buildPreview(const ToolMouseEvent& event) override {
        ToolPreviewSpec spec;
        if (!_host.resolveTile || !_host.tileAt) {
            return spec;
        }
        const auto tile = _host.resolveTile(event.worldPos, _host.isRoof);
        if (!tile) {
            return spec;
        }
        const uint16_t now = _host.tileAt(*tile, _host.isRoof);
        if (now != static_cast<uint16_t>(Map::EMPTY_TILE)) {
            auto& layer = _host.isRoof ? spec.roofTiles : spec.floorTiles;
            layer.push_back({ *tile, now, /*erase*/ true });
        }
        return spec;
    }

private:
    void eraseAt(sf::Vector2f worldPos) {
        if (!_host.resolveTile || !_host.tileAt || !_host.eraseTile) {
            return;
        }
        const auto tile = _host.resolveTile(worldPos, _host.isRoof);
        // Dedupe on the square, so a stroke crossing back over erased ground adds nothing.
        if (!tile || !_erasedThisStroke.insert(*tile).second) {
            return;
        }
        if (_host.tileAt(*tile, _host.isRoof) != static_cast<uint16_t>(Map::EMPTY_TILE)) {
            _host.eraseTile(*tile, _host.isRoof);
        }
    }

    void finishStroke() {
        if (!_strokeActive) {
            return;
        }
        _strokeActive = false;
        _erasedThisStroke.clear();
        if (_host.endStroke) {
            _host.endStroke();
        }
    }

    Host _host;
    bool _strokeActive = false;
    std::unordered_set<int> _erasedThisStroke;
};

} // namespace geck
