// Touch behaviour the UI must get right, with no Cocos in it.
//
// The three defects this file exists for were all "plausible" in source and wrong on
// device: a floating button that could not be dragged, preset chips whose hit box
// covered half of the drawn chip, and a slider whose drag also scrolled the page. The
// drag maths, the hit shape, the chip layout and the pill fill live here so a plain
// compiler can drive them event by event (tests/touch_model_test.cpp) and so the shell
// and the popups call the same code instead of keeping two copies that drift.
//
// Coordinates are screen pixels in Cocos' bottom-left origin, the same space
// `layoutFabScreen` composes in; the chips and the pill are in their parent's local
// units.

#pragma once

#include "MobileShellModel.hpp"
#include "RoundedGeometry.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace axis::ui::model {

// ---------------------------------------------------------------------------
// Floating button: hit shape and drag state machine
// ---------------------------------------------------------------------------

// A drag starts once the finger has travelled this far. Below it the gesture is a tap
// and must open the menu instead of nudging the ball. 8 px was inside the jitter of a
// real thumb press, so taps kept being taken as tiny drags and the menu did not open.
inline constexpr float kFabTouchSlop = 14.0f;

struct FabHit {
    Point center;            // the drawn circle's centre, screen pixels
    float radius = 0.0f;     // the drawn circle's radius, screen pixels
    float slop = kFabTouchSlop;
};

// Inside the drawn disc plus the slop tolerance. The old hit test was a square sized
// from the ball's box, which left the top half of the circle dead because the node's
// anchor sat at its corner.
inline bool fabHitTest(FabHit const& hit, Point p) {
    float reach = hit.radius + hit.slop;
    float dx = p.x - hit.center.x;
    float dy = p.y - hit.center.y;
    return dx * dx + dy * dy <= reach * reach;
}

// The square the direct touch proxy covers: the circle plus the same slop, centred on
// the ball. Side = 2 * (radius + slop), so every pixel the hit test accepts is inside
// the layer that delivers the event.
inline Rect fabHitRect(FabHit const& hit) {
    float half = hit.radius + hit.slop;
    return {hit.center.x - half, hit.center.y - half, half * 2.0f, half * 2.0f};
}

enum class FabPhase {
    Idle,
    Pressed,
    Dragging,
};

struct FabMoveResult {
    bool handled = false;    // the phase was active for this touch
    bool startedDrag = false;
    bool blocked = false;    // the position is locked, the ball must not follow
};

struct FabEndResult {
    bool handled = false;
    bool dragged = false;
    bool tap = false;        // ended without a drag and without a blocked attempt
    Point position;          // final centre, clipped to the screen
};

// The same sequence the touch dispatcher delivers: begin (inside the circle), zero or
// more moves, then end or cancel. The state machine owns the phase, the grab offset and
// the clipped position, so a test can replay a gesture and check exactly what would be
// saved.
class FabDrag {
public:
    FabPhase phase() const { return m_phase; }
    int activeTouch() const { return m_activeTouch; }
    Point position() const { return m_position; }
    bool blockedNotified() const { return m_blockedNotified; }
    void markBlockedNotified() { m_blockedNotified = true; }

    bool begin(int touchId, Point touch, Point center) {
        if (m_phase != FabPhase::Idle) return false;
        m_phase = FabPhase::Pressed;
        m_activeTouch = touchId;
        m_pressOrigin = touch;
        m_position = center;
        m_grabOffset = {center.x - touch.x, center.y - touch.y};
        m_blockedNotified = false;
        return true;
    }

    FabMoveResult move(Point touch, float winW, float winH, float designSize, bool allowDrag) {
        FabMoveResult out;
        if (m_phase == FabPhase::Idle) return out;
        out.handled = true;

        float dx = touch.x - m_pressOrigin.x;
        float dy = touch.y - m_pressOrigin.y;
        if (m_phase == FabPhase::Pressed && dx * dx + dy * dy > kFabTouchSlop * kFabTouchSlop) {
            if (!allowDrag) {
                out.blocked = true;
                return out;
            }
            m_phase = FabPhase::Dragging;
            out.startedDrag = true;
        }
        if (m_phase == FabPhase::Dragging) {
            m_position = clampCentre(winW, winH, designSize,
                                     {touch.x + m_grabOffset.x, touch.y + m_grabOffset.y});
        }
        return out;
    }

    FabEndResult end(Point touch, float winW, float winH, float designSize,
                     bool allowDrag, bool cancelled) {
        FabEndResult out;
        if (m_phase == FabPhase::Idle) return out;
        out.handled = true;

        FabMoveResult mv = move(touch, winW, winH, designSize, allowDrag);
        out.dragged = (m_phase == FabPhase::Dragging);
        out.tap = !cancelled && !out.dragged && !mv.blocked && !m_blockedNotified;
        out.position = m_position;

        m_phase = FabPhase::Idle;
        m_activeTouch = -1;
        m_blockedNotified = false;
        return out;
    }

    // Keeps the ball fully on screen with the same padding the layout uses.
    static Point clampCentre(float winW, float winH, float designSize, Point target) {
        auto fab = layoutFabScreen(winW, winH, designSize, target.x, target.y);
        return {fab.center.x, fab.center.y};
    }

private:
    FabPhase m_phase = FabPhase::Idle;
    int m_activeTouch = -1;
    Point m_pressOrigin;
    Point m_grabOffset;
    Point m_position;
    bool m_blockedNotified = false;
};

// ---------------------------------------------------------------------------
// Sliders: the fill pill and the ancestor-scroll lock
// ---------------------------------------------------------------------------

inline constexpr float kSliderFillHideBelow = 0.75f;

// Width of the accent fill for the fraction `t`. Real width, never a scale factor:
// scaling a full-width pill squashes its trailing cap into a square edge, which is the
// "cut" end the slider had on device.
inline float sliderFillWidth(float trackWidth, float t) {
    return std::max(0.0f, trackWidth * std::clamp(t, 0.0f, 1.0f));
}

inline bool sliderFillVisible(float fillWidth) {
    return fillWidth > kSliderFillHideBelow;
}

// A capsule whose caps have radius = height / 2. Drawn for every value, so both ends
// are round at 25 %, 50 % or 100 % instead of one end being stretched flat.
inline std::vector<geom::Pt> pillOutline(float w, float h) {
    if (w < 0.05f || h < 0.05f) return {};
    return geom::roundedRect(std::max(1.0f, w), std::max(1.0f, h), h * 0.5f);
}

inline float sliderFraction(float value, float minValue, float maxValue) {
    float span = std::max(0.0001f, maxValue - minValue);
    return std::clamp((value - minValue) / span, 0.0f, 1.0f);
}

inline float sliderValueAt(float t, float minValue, float maxValue) {
    return minValue + (maxValue - minValue) * std::clamp(t, 0.0f, 1.0f);
}

inline float snapSliderValue(float value, float step, float minValue, float maxValue) {
    float v = value;
    if (step > 0.0001f) v = std::round(v / step) * step;
    return std::clamp(v, minValue, maxValue);
}

// One drag at a time per slider. `begin` mutes the ancestor scroll layers; `release`
// and `cancel` unmute them, and both are idempotent so a duplicated end event can
// never leave the page unscrollable.
// True while any slider on screen is being dragged. Horizontal strips (the Quick
// Access bar) and anything else that scrolls by hand consult it, so a slider drag can
// never be stolen by a neighbouring swipe surface, not only by a ScrollLayer above it.
inline bool& sliderDragFlag() {
    static bool active = false;
    return active;
}
inline bool sliderDragActive() { return sliderDragFlag(); }

class SliderDragLock {
public:
    bool active() const { return m_locked; }

    bool begin() {
        if (m_locked) return false;
        m_locked = true;
        sliderDragFlag() = true;
        return true;
    }
    bool release() {
        if (!m_locked) return false;
        m_locked = false;
        sliderDragFlag() = false;
        return true;
    }
    bool cancel() { return release(); }

private:
    bool m_locked = false;
};

// Walks every scroll layer on the ancestor chain and switches its touch. The loop is
// here, not duplicated in each slider, so "all ancestors, no exceptions" is the only
// behaviour either class can have. `Ancestors` only has to provide
// `forEachScroll(fn)`, where `fn` receives something with `setTouchEnabled(bool)`;
// the game code adapts Cocos to that, the tests adapt a plain vector.
template <class Ancestors>
int setAncestorScrollsEnabled(Ancestors& ancestors, bool enabled) {
    int count = 0;
    ancestors.forEachScroll([&](auto& scroll) {
        scroll.setTouchEnabled(enabled);
        ++count;
    });
    return count;
}

// ---------------------------------------------------------------------------
// Speed Multiplier: preset chips and the value they apply
// ---------------------------------------------------------------------------

inline constexpr float kSpeedChipH = 30.0f;
inline constexpr float kSpeedChipGap = 5.0f;
inline constexpr float kSpeedAddChipW = 30.0f;

struct SpeedChipRow {
    std::vector<Rect> chips;  // one per preset, then the "+" chip
    float chipW = 0.0f;
    float height = kSpeedChipH;
    float gap = kSpeedChipGap;
    float addW = kSpeedAddChipW;

    std::size_t addIndex() const { return chips.empty() ? 0 : chips.size() - 1; }
};

// One row, one menu. Every rect is the full useful height and is used both to draw the
// chip and to place its item, so the tappable box cannot end up half a chip away from
// what is drawn.
inline SpeedChipRow speedChipRow(std::size_t count, float rowWidth,
                                 float height = kSpeedChipH,
                                 float gap = kSpeedChipGap,
                                 float addWidth = kSpeedAddChipW) {
    SpeedChipRow row;
    row.height = height;
    row.gap = gap;
    row.addW = addWidth;

    float chipsWidth = std::max(60.0f, rowWidth - addWidth - gap);
    float chipW = count > 0
        ? (chipsWidth - gap * static_cast<float>(count - 1)) / static_cast<float>(count)
        : chipsWidth;
    row.chipW = chipW;

    for (std::size_t i = 0; i < count; ++i) {
        row.chips.push_back({static_cast<float>(i) * (chipW + gap), 0.0f, chipW, height});
    }
    row.chips.push_back({rowWidth - addWidth, 0.0f, addWidth, height});
    return row;
}

// Index into `chips`, or -1 when the point falls in a gap. The add chip is the last one.
inline int speedChipIndexAt(SpeedChipRow const& row, Point p) {
    for (std::size_t i = 0; i < row.chips.size(); ++i) {
        auto const& c = row.chips[i];
        if (p.x >= c.x && p.x <= c.x + c.w && p.y >= c.y && p.y <= c.y + c.h) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

inline Point rectCentre(Rect const& r) {
    return {r.x + r.w * 0.5f, r.y + r.h * 0.5f};
}

// ---------------------------------------------------------------------------
// Speed Multiplier: the scrollable preset strip
// ---------------------------------------------------------------------------
// 12 saved values no longer fit next to each other on a 330 unit card, so the
// chips live in a horizontally scrollable strip with a fixed add chip at the end
// and a fixed edit button outside the scrolling area. Both rects are produced
// here so the draw code and the hit test cannot drift apart.
inline constexpr float kSpeedStripH = 38.0f;
inline constexpr float kSpeedStripChipW = 54.0f;
inline constexpr float kSpeedStripGap = 6.0f;
inline constexpr float kSpeedStripAddW = 34.0f;
inline constexpr float kSpeedStripTailW = 40.0f;

struct SpeedPresetLayout {
    std::vector<Rect> chips;      // saved values, left to right
    Rect add;                     // the "+" chip, last inside the scroll area
    Rect deleteBtn;               // fixed edit button, outside the scroll area
    float contentW = 0.0f;        // width of the scrollable content
    float viewW = 0.0f;           // width of the scroll viewport
    float height = kSpeedStripH;

    float maxScroll() const { return std::min(0.0f, viewW - contentW); }
};

inline SpeedPresetLayout speedPresetLayout(std::size_t count, float width,
                                           float height = kSpeedStripH,
                                           float chipW = kSpeedStripChipW,
                                           float gap = kSpeedStripGap,
                                           float addW = kSpeedStripAddW,
                                           float tailW = kSpeedStripTailW) {
    SpeedPresetLayout out;
    out.height = height;
    out.viewW = std::max(40.0f, width - tailW);

    float x = 1.0f;
    for (std::size_t i = 0; i < count; ++i) {
        out.chips.push_back({x, 2.0f, chipW, height - 4.0f});
        x += chipW + gap;
    }
    out.add = {x, 2.0f, addW, height - 4.0f};
    x += addW;
    out.contentW = std::max(out.viewW, x + 1.0f);
    out.deleteBtn = {width - tailW + 3.0f, 2.0f, tailW - 6.0f, height - 4.0f};
    return out;
}

// Index into the saved values, -1 for the add chip and -2 for a gap / the fixed
// edit button. `p` is in the strip's own coordinates (not scrolled).
inline int speedPresetIndexAt(SpeedPresetLayout const& layout, Point p, float scrollX) {
    if (p.y < 0.0f || p.y > layout.height) return -2;
    if (p.x >= layout.viewW) return -2;
    float x = p.x - scrollX;
    for (std::size_t i = 0; i < layout.chips.size(); ++i) {
        auto const& c = layout.chips[i];
        if (x >= c.x && x <= c.x + c.w) return static_cast<int>(i);
    }
    auto const& a = layout.add;
    if (x >= a.x && x <= a.x + a.w) return -1;
    return -2;
}

inline std::string speedChipLabel(float value) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2fx", value);
    return buf;
}

// What a tap on a preset does: the multiplier becomes exactly the chip's value, which
// the speed slider above reflects through `sliderFraction`.
struct SpeedPresetState {
    float value = 1.0f;
};

inline bool applySpeedPreset(SpeedPresetState& state, std::vector<float> const& presets,
                             int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= presets.size()) return false;
    state.value = presets[static_cast<std::size_t>(index)];
    return true;
}

} // namespace axis::ui::model
