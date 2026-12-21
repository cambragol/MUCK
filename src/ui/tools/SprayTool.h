#pragma once

#include "editing/tools/ITool.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <random>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace geck {

/// Sprays the object palette's piece around the cursor, after the FOnline mapper's spray brush (its Brush.inc,
/// whose authors made it free to use): hold the left button and drag. Each dab puts a few copies on random hexes
/// within the spread of the cursor, and a new dab comes every few hexes the cursor moves. A hex that already holds
/// an object is passed over, so a spray never stacks. [ and ] change the spread, Shift with them the number per
/// dab; one stroke is one undo step.
class SprayTool final : public ITool {
public:
    static constexpr std::string_view ID = "native.spray";
    static constexpr int MAX_SPREAD = 20; ///< in hexes
    static constexpr int MAX_COUNT = 10;  ///< copies per dab
    static constexpr float PIXELS_PER_SPREAD = 16.0f;

    struct Host {
        /// The hex under a world position (-1 off the map).
        std::function<int(sf::Vector2f worldPos)> hexAt;
        /// Every hex whose centre lies within @p radius world pixels of @p centre.
        std::function<std::vector<int>(sf::Vector2f centre, float radius)> hexesNear;
        /// Which of these hexes, on the elevation being edited, hold an object already (one pass over the map).
        std::function<std::unordered_set<int>(const std::vector<int>& hexes)> occupied;
        /// Place one copy of the proto (undoable; buffered into the open stroke batch). False when it can't.
        std::function<bool(uint32_t proPid, int hex)> place;
        /// Stroke = undo batch. beginStroke/endStroke are called strictly paired.
        std::function<void(const std::string& description)> beginStroke;
        std::function<void()> endStroke;
        /// Told the spread and the number per dab when a key changes them.
        std::function<void(int spread, int count)> settingsChanged;
    };

    explicit SprayTool(Host host, uint32_t seed = std::random_device{}())
        : _host(std::move(host))
        , _rng(seed) {
    }

    std::string_view id() const override { return ID; }

    std::string_view statusHint() const override {
        return "Drag: spray the palette's piece\n[ / ]: spread\nShift+[ / ]: how many\nEsc / right-click: done";
    }

    /// The piece to spray (the palette's selection), and its art for the hover ghost.
    void setObject(uint32_t proPid, uint32_t frmPid) {
        _proPid = proPid;
        _frmPid = frmPid;
    }
    [[nodiscard]] uint32_t proPid() const { return _proPid; }
    void setSpread(int spread) { _spread = std::clamp(spread, 1, MAX_SPREAD); }
    void setCount(int count) { _count = std::clamp(count, 1, MAX_COUNT); }
    [[nodiscard]] int spread() const { return _spread; }
    [[nodiscard]] int count() const { return _count; }
    [[nodiscard]] bool strokeActive() const { return _strokeActive; }
    /// Copies placed by the stroke now open (or the last one).
    [[nodiscard]] int placedThisStroke() const { return _placed; }

    void onDeactivate() override {
        finishStroke();
    }

    bool onMousePressed(const ToolMouseEvent& event) override {
        if (event.button != sf::Mouse::Button::Left || _proPid == 0) {
            return false;
        }
        _strokeActive = true;
        _used.clear();
        _placed = 0;
        _host.beginStroke("Spray");
        dab(event.worldPos);
        return true;
    }

    bool onMouseMoved(const ToolMouseEvent& event) override {
        if (_strokeActive && _host.hexAt) {
            const int hex = _host.hexAt(event.worldPos);
            if (hex >= 0) {
                const int moved = std::abs(hex % GRID - _lastDab % GRID) + std::abs(hex / GRID - _lastDab / GRID);
                if (_lastDab < 0 || moved >= std::max(2, _spread / 2)) {
                    dab(event.worldPos); // a new dab every few hexes of movement
                }
            }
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
        const int step = event.code == sf::Keyboard::Key::RBracket ? 1 : -1;
        if (event.modifiers.shift) {
            setCount(_count + step);
        } else {
            setSpread(_spread + step);
        }
        if (_host.settingsChanged) {
            _host.settingsChanged(_spread, _count);
        }
        return true;
    }

    ToolPreviewSpec buildPreview(const ToolMouseEvent& event) override {
        ToolPreviewSpec spec;
        if (_host.hexesNear) {
            spec.markHexes = _host.hexesNear(event.worldPos, radius());
        }
        if (_frmPid != 0 && event.hexIndex >= 0) {
            spec.objects.push_back({ _frmPid, event.hexIndex, 0 });
        }
        return spec;
    }

    /// One dab at a world position (also what a test drives): up to count copies on free hexes within the spread.
    void dab(sf::Vector2f worldPos) {
        if (!_host.hexesNear || !_host.place || _proPid == 0) {
            return;
        }
        if (_host.hexAt) {
            _lastDab = _host.hexAt(worldPos);
        }
        const std::vector<int> reach = _host.hexesNear(worldPos, radius());
        const std::unordered_set<int> taken = _host.occupied ? _host.occupied(reach) : std::unordered_set<int>{};
        std::vector<int> free;
        for (const int hex : reach) {
            if (!_used.contains(hex) && !taken.contains(hex)) {
                free.push_back(hex);
            }
        }
        std::shuffle(free.begin(), free.end(), _rng);
        int laid = 0;
        for (const int hex : free) {
            if (laid >= _count) {
                break;
            }
            _used.insert(hex);
            if (_host.place(_proPid, hex)) {
                ++laid;
                ++_placed;
            }
        }
    }

private:
    static constexpr int GRID = 200; // hexes per row

    [[nodiscard]] float radius() const { return static_cast<float>(_spread) * PIXELS_PER_SPREAD; }

    void finishStroke() {
        if (!_strokeActive) {
            return;
        }
        _strokeActive = false;
        _lastDab = -1;
        _used.clear();
        if (_host.endStroke) {
            _host.endStroke();
        }
    }

    Host _host;
    std::mt19937 _rng;
    uint32_t _proPid = 0;
    uint32_t _frmPid = 0;
    int _spread = 4;
    int _count = 3;
    bool _strokeActive = false;
    int _lastDab = -1;
    int _placed = 0;
    std::unordered_set<int> _used;
};

} // namespace geck
