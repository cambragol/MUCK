#pragma once

#include "editing/tools/ITool.h"

#include <algorithm>
#include <functional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace geck {

/// Erases the objects under a round brush, after the FOnline mapper's eraser (its Brush.inc, whose authors made it
/// free to use): click, or hold the left button and drag. It takes only what is shown: hide a layer (walls,
/// critters, scroll blockers, the rest) and the eraser leaves it alone, the same rule a selection follows. The
/// hexes it reaches are marked red under the cursor. [ and ] change the size; one stroke is one undo step.
class EraserBrushTool final : public ITool {
public:
    static constexpr std::string_view ID = "native.eraser-brush";
    static constexpr int MAX_SIZE = 10;
    static constexpr float PIXELS_PER_SIZE = 16.0f;

    struct Host {
        /// Every hex whose centre lies within @p radius world pixels of @p centre.
        std::function<std::vector<int>(sf::Vector2f centre, float radius)> hexesNear;
        /// Remove every object shown on these hexes, on the elevation being edited (undoable; buffered into the
        /// open stroke batch). Returns how many went.
        std::function<int(const std::vector<int>& hexes)> eraseAtHexes;
        /// Stroke = undo batch. beginStroke/endStroke are called strictly paired.
        std::function<void(const std::string& description)> beginStroke;
        std::function<void()> endStroke;
        /// Told the size when [ or ] changes it.
        std::function<void(int size)> sizeChanged;
    };

    explicit EraserBrushTool(Host host)
        : _host(std::move(host)) {
    }

    std::string_view id() const override { return ID; }

    std::string_view statusHint() const override {
        return "Click / drag: erase what is shown\n[ / ]: brush size\nEsc / right-click: done";
    }

    void setSize(int size) { _size = std::clamp(size, 1, MAX_SIZE); }
    [[nodiscard]] int size() const { return _size; }
    [[nodiscard]] bool strokeActive() const { return _strokeActive; }
    /// Objects erased by the stroke now open (or the last one).
    [[nodiscard]] int erasedThisStroke() const { return _erased; }

    void onDeactivate() override {
        finishStroke();
    }

    bool onMousePressed(const ToolMouseEvent& event) override {
        if (event.button != sf::Mouse::Button::Left) {
            return false;
        }
        _strokeActive = true;
        _done.clear();
        _erased = 0;
        _host.beginStroke("Eraser Brush");
        eraseAround(event.worldPos);
        return true;
    }

    bool onMouseMoved(const ToolMouseEvent& event) override {
        if (_strokeActive) {
            eraseAround(event.worldPos);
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
        if (_host.hexesNear) {
            spec.markHexes = _host.hexesNear(event.worldPos, radius());
            spec.markErase = true;
        }
        return spec;
    }

    /// Size 1 reaches the hex under the cursor; each size more, one more ring.
    [[nodiscard]] float radius() const { return (static_cast<float>(_size) - 0.5f) * PIXELS_PER_SIZE; }

private:
    void eraseAround(sf::Vector2f worldPos) {
        if (!_host.hexesNear || !_host.eraseAtHexes) {
            return;
        }
        // a hex is cleared once a stroke: what it had is gone, and later passes find nothing new
        std::vector<int> fresh;
        for (const int hex : _host.hexesNear(worldPos, radius())) {
            if (_done.insert(hex).second) {
                fresh.push_back(hex);
            }
        }
        if (!fresh.empty()) {
            _erased += _host.eraseAtHexes(fresh);
        }
    }

    void finishStroke() {
        if (!_strokeActive) {
            return;
        }
        _strokeActive = false;
        _done.clear();
        if (_host.endStroke) {
            _host.endStroke();
        }
    }

    Host _host;
    int _size = 2;
    bool _strokeActive = false;
    int _erased = 0;
    std::unordered_set<int> _done;
};

} // namespace geck
