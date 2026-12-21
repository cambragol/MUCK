#pragma once

#include "format/map/Map.h"
#include "editing/tools/ITool.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace geck {

/// Fallout 2's road laid with a brush, after the FOnline mapper's road brush (its Brush.inc, whose authors made
/// it free to use): hold the left button and drag. Every floor square the brush covers becomes road, and those
/// squares and the road already beside them are laid again by which of their four sides have road (and, for a
/// square with road all round, which corner lacks it), so a new road joins an old one and its edges, corners and
/// bends are Fallout 2's own road tiles. Narrow gaps and one-square dents beside the stroke are filled, since no
/// tile draws a road one square wide. [ and ] change the brush size; one stroke is one undo step.
namespace road {

    /// The square grid (100 x 100 floor squares).
    inline constexpr int GRID = 100;

    /// Fallout 2's road tiles by the part of a road they draw:
    ///  0 solid | 1 NW corner | 2,3 N side | 4 NE corner | 5,6 E side | 7 SE corner | 8,9 S side | 10 SW corner |
    ///  11,12 W side | 13..16 the inner corner of a bend, dirt at one vertex only: NW (left), NE (top), SE (right),
    ///  SW (bottom). A side names the edge with dirt beyond it; Fallout 2 has two tiles for each side.
    /// The sides and corners are road22-33 (asphalt into dirt); Fallout 2 has no such inner corners, and its own maps
    /// lay its rubble-edged ones (road10, 13, 16, 19) at a road's bends, so these do too.
    inline constexpr std::array<const char*, 17> TILES = { "road02", "road22", "road23", "road24", "road25", "road26",
        "road27", "road28", "road29", "road30", "road31", "road32", "road33", "road16", "road19", "road10", "road13" };

    /// Compass on the square grid, as a square is drawn: N = row-1 (its top-left edge on screen), E = col-1 (its
    /// top-right edge), S = row+1 (bottom-right), W = col+1 (bottom-left).
    inline constexpr std::array<int, 4> DX = { 0, -1, 0, 1 };
    inline constexpr std::array<int, 4> DY = { -1, 0, 1, 0 };

    inline bool inside(int col, int row) {
        return col >= 0 && row >= 0 && col < GRID && row < GRID;
    }

    /// Which of a side's two tiles a square gets: fixed per square, so laying it again changes nothing.
    inline int variant(int col, int row) {
        uint32_t h = static_cast<uint32_t>(col) * 73856093u ^ static_cast<uint32_t>(row) * 19349663u;
        h ^= h >> 13;
        h *= 0x5bd1e995u;
        h ^= h >> 15;
        return static_cast<int>((h >> 3) & 1u);
    }

    /// The corner tile for two neighbouring open sides.
    inline int cornerOf(int d1, int d2) {
        const int a = std::min(d1, d2);
        const int b = std::max(d1, d2);
        if (a == 0 && b == 3) {
            return 1; // N + W
        }
        if (a == 0 && b == 1) {
            return 4; // N + E
        }
        if (a == 1 && b == 2) {
            return 7; // E + S
        }
        return 10; // S + W
    }

    /// The tile (an index into TILES) for a road square, from where road is around it.
    template <typename IsRoad>
    int resolve(const IsRoad& isRoad, int col, int row) {
        std::array<bool, 4> open{};
        int n = 0;
        for (int d = 0; d < 4; ++d) {
            open[d] = !isRoad(col + DX[d], row + DY[d]);
            n += open[d] ? 1 : 0;
        }
        const int v = variant(col, row);
        if (n == 1) {
            const int d = static_cast<int>(std::find(open.begin(), open.end(), true) - open.begin());
            return 2 + d * 3 + v;
        }
        if (n == 2) {
            std::array<int, 2> p{};
            int k = 0;
            for (int d = 0; d < 4; ++d) {
                if (open[d]) {
                    p[k++] = d;
                }
            }
            // two sides that meet are a corner; a strip one square wide has no tile of its own
            return p[1] - p[0] != 2 ? cornerOf(p[0], p[1]) : 0;
        }
        if (n == 3) { // the tip of a spur: a corner at one of its two ends
            int closed = 0;
            for (int d = 0; d < 4; ++d) {
                if (!open[d]) {
                    closed = d;
                }
            }
            return cornerOf((closed + 1 + v) & 3, (closed + 2 + v) & 3);
        }
        if (n == 0) { // road on all four sides: a bend when exactly one diagonal lacks it
            int missing = 0;
            int md = -1;
            for (int d = 0; d < 4; ++d) {
                const int e = (d + 1) & 3;
                if (!isRoad(col + DX[d] + DX[e], row + DY[d] + DY[e])) {
                    ++missing;
                    md = d;
                }
            }
            if (missing == 1) {
                return 13 + cornerOf(md, (md + 1) & 3) / 3; // corners 1, 4, 7, 10 -> inner 13..16
            }
        }
        return 0;
    }

    /// Grows a stroke's squares over the gaps beside it that no tile could draw: a square with the stroke on three
    /// sides, or on two opposite sides, and a square with road on all four sides but two or more corners empty.
    template <typename IsRoad>
    void closeGaps(const IsRoad& isRoadOnMap, std::set<int>& add) {
        const auto isRoad = [&](int col, int row) {
            return inside(col, row) && (add.contains(row * GRID + col) || isRoadOnMap(col, row));
        };
        for (int pass = 0; pass < 4; ++pass) {
            std::set<int> candidates;
            std::set<int> grow;
            for (const int key : add) {
                const int col = key % GRID;
                const int row = key / GRID;
                for (int oy = -2; oy <= 2; ++oy) {
                    for (int ox = -2; ox <= 2; ++ox) {
                        if (inside(col + ox, row + oy) && !isRoad(col + ox, row + oy)) {
                            candidates.insert((row + oy) * GRID + col + ox);
                        }
                    }
                }
            }
            for (const int key : candidates) {
                const int col = key % GRID;
                const int row = key / GRID;
                std::array<bool, 4> r{};
                int k = 0;
                for (int d = 0; d < 4; ++d) {
                    // only the stroke's own squares count: old road must not pull a gap shut (a bridge one square wide)
                    const int nc = col + DX[d];
                    const int nr = row + DY[d];
                    r[d] = inside(nc, nr) && add.contains(nr * GRID + nc);
                    k += r[d] ? 1 : 0;
                }
                if (k >= 3 || (r[0] && r[2]) || (r[1] && r[3])) {
                    grow.insert(key);
                }
            }
            for (const int key : add) {
                const int col = key % GRID;
                const int row = key / GRID;
                bool all4 = true;
                for (int d = 0; d < 4 && all4; ++d) {
                    all4 = isRoad(col + DX[d], row + DY[d]);
                }
                if (!all4) {
                    continue;
                }
                std::vector<int> missing;
                for (int d = 0; d < 4; ++d) {
                    const int e = (d + 1) & 3;
                    const int nc = col + DX[d] + DX[e];
                    const int nr = row + DY[d] + DY[e];
                    if (inside(nc, nr) && !isRoad(nc, nr)) {
                        missing.push_back(d);
                    }
                }
                if (missing.size() >= 2) {
                    const int d = missing[0];
                    const int e = (d + 1) & 3;
                    grow.insert((row + DY[d] + DY[e]) * GRID + col + DX[d] + DX[e]);
                }
            }
            if (grow.empty()) {
                break;
            }
            add.insert(grow.begin(), grow.end());
        }
    }

} // namespace road

class RoadBrushTool final : public ITool {
public:
    static constexpr std::string_view ID = "native.road-brush";
    static constexpr int MIN_SIZE = 1;
    static constexpr int MAX_SIZE = 7;

    struct Host {
        /// The floor square under a world position (std::nullopt when off-map).
        std::function<std::optional<int>(sf::Vector2f worldPos)> resolveTile;
        /// The square's floor tile id now, on the elevation being edited.
        std::function<uint16_t(int tileIndex)> tileAt;
        /// Lay a floor tile id (undoable; buffered into the open stroke batch).
        std::function<void(int tileIndex, uint16_t tileId)> setTile;
        /// A tiles.lst name ("road02") to its tile id, or -1 when the list has no such tile.
        std::function<int(const std::string& name)> tileIdByName;
        /// Stroke = undo batch. beginStroke/endStroke are called strictly paired.
        std::function<void(const std::string& description)> beginStroke;
        std::function<void()> endStroke;
        /// Told the brush size when [ or ] changes it.
        std::function<void(int size)> sizeChanged;
    };

    explicit RoadBrushTool(Host host)
        : _host(std::move(host)) {
    }

    std::string_view id() const override { return ID; }

    std::string_view statusHint() const override {
        return "Drag: lay road\n[ / ]: brush size\nEsc / right-click: done";
    }

    /// Looks the road tiles up in the data now mounted. False, with the names missing, when any is not there.
    bool loadTiles(std::vector<std::string>* missing = nullptr) {
        _ids.fill(-1);
        _roadIds.clear();
        std::vector<std::string> lacking;
        for (std::size_t i = 0; i < road::TILES.size(); ++i) {
            _ids[i] = _host.tileIdByName ? _host.tileIdByName(road::TILES[i]) : -1;
            if (_ids[i] < 0) {
                lacking.emplace_back(road::TILES[i]);
            }
        }
        // what counts as road already on the map: every road tile Fallout 2 (and the Restoration Project) lists
        for (int n = 1; n <= 39; ++n) {
            const std::string name = (n < 10 ? "road0" : "road") + std::to_string(n);
            for (const std::string& each : { name, name + "b" }) {
                if (const int id = _host.tileIdByName ? _host.tileIdByName(each) : -1; id >= 0) {
                    _roadIds.insert(static_cast<uint16_t>(id));
                }
            }
        }
        if (missing) {
            *missing = lacking;
        }
        _ready = lacking.empty();
        return _ready;
    }
    [[nodiscard]] bool ready() const { return _ready; }

    void setSize(int size) {
        _size = std::clamp(size, MIN_SIZE, MAX_SIZE);
    }
    [[nodiscard]] int size() const { return _size; }
    [[nodiscard]] bool strokeActive() const { return _strokeActive; }

    void onDeactivate() override {
        finishStroke(); // a release can be lost off-widget: never strand an open batch
    }

    bool onMousePressed(const ToolMouseEvent& event) override {
        if (event.button != sf::Mouse::Button::Left || !_ready) {
            return false; // an unconsumed right-click is the host's cancel path
        }
        _strokeActive = true;
        _last.reset();
        _host.beginStroke("Road Brush");
        strokeTo(event.worldPos);
        return true;
    }

    bool onMouseMoved(const ToolMouseEvent& event) override {
        if (_strokeActive) {
            strokeTo(event.worldPos);
        }
        return true;
    }

    bool onMouseReleased(const ToolMouseEvent& event) override {
        if (event.button != sf::Mouse::Button::Left || !_strokeActive) {
            return false;
        }
        finishStroke();
        return true;
    }

    bool onKeyPressed(const ToolKeyEvent& event) override {
        if (event.code != sf::Keyboard::Key::LBracket && event.code != sf::Keyboard::Key::RBracket) {
            return false;
        }
        setSize(_size + (event.code == sf::Keyboard::Key::RBracket ? 1 : -1));
        if (_host.sizeChanged) {
            _host.sizeChanged(_size);
        }
        return true;
    }

    ToolPreviewSpec buildPreview(const ToolMouseEvent& event) override {
        ToolPreviewSpec spec;
        if (!_ready || !_host.resolveTile) {
            return spec;
        }
        if (const auto tile = _host.resolveTile(event.worldPos)) {
            for (const int key : footprint(*tile % road::GRID, *tile / road::GRID)) {
                spec.floorTiles.push_back({ key, static_cast<uint16_t>(_ids[0]) });
            }
        }
        return spec;
    }

    /// The squares the brush covers with its centre on one square: size + 1 squares each way (no road tile draws
    /// a road one square wide).
    [[nodiscard]] std::vector<int> footprint(int col, int row) const {
        const int f = _size + 1;
        const int c0 = col - (f - 1) / 2;
        const int r0 = row - (f - 1) / 2;
        std::vector<int> out;
        for (int r = r0; r < r0 + f; ++r) {
            for (int c = c0; c < c0 + f; ++c) {
                if (road::inside(c, r)) {
                    out.push_back(r * road::GRID + c);
                }
            }
        }
        return out;
    }

    /// Lays road over the given squares as one dab of a stroke (also what a test drives).
    void layRoad(std::set<int> add) {
        const auto onMap = [this](int col, int row) {
            return road::inside(col, row) && isRoadTile(_host.tileAt(row * road::GRID + col));
        };
        road::closeGaps(onMap, add);
        // the stroke's squares, and road already beside them, which is laid again so the two join
        std::set<int> touch(add);
        for (const int key : add) {
            const int col = key % road::GRID;
            const int row = key / road::GRID;
            for (int oy = -1; oy <= 1; ++oy) {
                for (int ox = -1; ox <= 1; ++ox) {
                    const int nc = col + ox;
                    const int nr = row + oy;
                    if ((ox || oy) && road::inside(nc, nr) && onMap(nc, nr)) {
                        touch.insert(nr * road::GRID + nc);
                    }
                }
            }
        }
        const auto isRoad = [&](int col, int row) {
            return road::inside(col, row) && (add.contains(row * road::GRID + col) || onMap(col, row));
        };
        std::vector<std::pair<int, int>> plan; // square, tile, all worked out before any is laid
        plan.reserve(touch.size());
        for (const int key : touch) {
            plan.emplace_back(key, road::resolve(isRoad, key % road::GRID, key / road::GRID));
        }
        for (const auto& [key, which] : plan) {
            const auto id = static_cast<uint16_t>(_ids[static_cast<std::size_t>(which)]);
            if (_host.tileAt(key) != id) {
                _host.setTile(key, id);
            }
        }
    }

private:
    [[nodiscard]] bool isRoadTile(uint16_t id) const {
        return _roadIds.contains(id);
    }

    // a straight line of dabs on the square grid from the last square to this one, so a quick drag leaves no holes
    void strokeTo(sf::Vector2f worldPos) {
        if (!_host.resolveTile || !_host.tileAt || !_host.setTile) {
            return;
        }
        const auto tile = _host.resolveTile(worldPos);
        if (!tile) {
            return;
        }
        const int tx = *tile % road::GRID;
        const int ty = *tile / road::GRID;
        if (_last && _last->first == tx && _last->second == ty) {
            return;
        }
        int x = _last ? _last->first : tx;
        int y = _last ? _last->second : ty;
        const int dx = std::abs(tx - x);
        const int dy = std::abs(ty - y);
        const int sx = x < tx ? 1 : -1;
        const int sy = y < ty ? 1 : -1;
        int err = dx - dy;
        std::set<int> add;
        for (;;) {
            for (const int key : footprint(x, y)) {
                add.insert(key);
            }
            if (x == tx && y == ty) {
                break;
            }
            const int e2 = 2 * err;
            if (e2 > -dy) {
                err -= dy;
                x += sx;
            }
            if (e2 < dx) {
                err += dx;
                y += sy;
            }
        }
        _last = std::make_pair(tx, ty);
        layRoad(std::move(add));
    }

    void finishStroke() {
        if (!_strokeActive) {
            return;
        }
        _strokeActive = false;
        _last.reset();
        if (_host.endStroke) {
            _host.endStroke();
        }
    }

    Host _host;
    std::array<int, road::TILES.size()> _ids{};
    std::unordered_set<uint16_t> _roadIds;
    bool _ready = false;
    int _size = 2;
    bool _strokeActive = false;
    std::optional<std::pair<int, int>> _last;
};

} // namespace geck
