// Headless proof of the three touch behaviours the UI must have.
//
// No Cocos, no device: this compiles `src/UI/TouchModel.hpp` on its own and replays the
// exact event sequences the touch dispatcher delivers, through the same functions the
// shell and the popups call at runtime. Run it locally and in the `UI model tests` CI
// job; a defect here is a defect on the phone.

#include "TouchModel.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace axis::ui::model;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool ok, std::string const& what) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

void checkClose(float a, float b, std::string const& what, float eps = 0.001f) {
    check(std::fabs(a - b) <= eps,
          what + " (" + std::to_string(a) + " vs " + std::to_string(b) + ")");
}

// --- FAB -------------------------------------------------------------------

struct FabFixture {
    float winW = 1080.0f;
    float winH = 1920.0f;
    float designSize = 52.0f;
    FabScreenLayout layout;

    FabFixture() { layout = layoutFabScreen(winW, winH, designSize); }

    float radius() const { return layout.pxSize * 0.5f; }
    Point centre() const { return layout.center; }
    FabHit hitAt(Point c) const { return {c, radius(), kFabTouchSlop}; }
};

void testFabHitShape() {
    FabFixture fx;
    Point c = fx.centre();

    check(fabHitTest(fx.hitAt(c), c), "FAB: the centre of the ball is tappable");
    check(fabHitTest(fx.hitAt(c), {c.x + fx.radius() * 0.99f, c.y}),
          "FAB: the right edge of the drawn disc is tappable");
    check(fabHitTest(fx.hitAt(c), {c.x, c.y + fx.radius() * 0.99f}),
          "FAB: the top edge of the drawn disc is tappable (the old box left this dead)");
    check(fabHitTest(fx.hitAt(c), {c.x - fx.radius() * 0.99f, c.y}),
          "FAB: the left edge of the drawn disc is tappable");
    check(!fabHitTest(fx.hitAt(c), {c.x + fx.radius() + kFabTouchSlop + 1.0f, c.y}),
          "FAB: a point past the slop tolerance is not part of the hit shape");

    Rect hit = fabHitRect(fx.hitAt(c));
    checkClose(hit.x + hit.w * 0.5f, c.x, "FAB: hit rect is centred on the ball (x)");
    checkClose(hit.y + hit.h * 0.5f, c.y, "FAB: hit rect is centred on the ball (y)");
    checkClose(hit.w, 2.0f * (fx.radius() + kFabTouchSlop),
               "FAB: hit rect side covers the disc plus its slop");
    check(hit.x <= c.x - fx.radius() && hit.y <= c.y - fx.radius()
              && hit.x + hit.w >= c.x + fx.radius() && hit.y + hit.h >= c.y + fx.radius(),
          "FAB: the drawn circle is fully inside the hit rect");
}

void testFabDragChangesAndSaves() {
    FabFixture fx;
    Point start = fx.centre();

    struct Step { float dx, dy; char const* name; };
    Step steps[] = {
        {30.0f, 0.0f, "+x"},
        {-30.0f, 0.0f, "-x"},
        {0.0f, 30.0f, "+y"},
        {0.0f, -30.0f, "-y"},
        {24.0f, 18.0f, "+x+y"},
        {-24.0f, -18.0f, "-x-y"},
    };

    for (auto const& s : steps) {
        FabDrag drag;
        Point expected = FabDrag::clampCentre(fx.winW, fx.winH, fx.designSize,
                                              {start.x + s.dx, start.y + s.dy});
        check(drag.begin(7, start, start), std::string("FAB drag ")+s.name+": begin accepted");
        FabMoveResult mv = drag.move({start.x + s.dx, start.y + s.dy},
                                     fx.winW, fx.winH, fx.designSize, true);
        check(mv.handled, std::string("FAB drag ")+s.name+": move handled");
        check(mv.startedDrag, std::string("FAB drag ")+s.name+": crossing the slop starts a drag");
        checkClose(drag.position().x, expected.x,
                   std::string("FAB drag ")+s.name+": x follows the finger inside the screen");
        checkClose(drag.position().y, expected.y,
                   std::string("FAB drag ")+s.name+": y follows the finger inside the screen");

        FabEndResult end = drag.end({start.x + s.dx, start.y + s.dy},
                                    fx.winW, fx.winH, fx.designSize, true, false);
        check(end.handled && end.dragged, std::string("FAB drag ")+s.name+": end reports a drag");
        check(!end.tap, std::string("FAB drag ")+s.name+": a drag is not a tap");
        check(std::fabs(end.position.x - start.x) > 1.0f
                  || std::fabs(end.position.y - start.y) > 1.0f,
              std::string("FAB drag ")+s.name+": the saved position really changed");
        checkClose(end.position.x, expected.x,
                   std::string("FAB drag ")+s.name+": saved x");
        checkClose(end.position.y, expected.y,
                   std::string("FAB drag ")+s.name+": saved y");
        check(drag.phase() == FabPhase::Idle, std::string("FAB drag ")+s.name+": phase reset");
    }
}

void testFabClamp() {
    FabFixture fx;
    Point start = fx.centre();
    Point target{1.0e5f, -1.0e5f};

    FabDrag drag;
    drag.begin(1, start, start);
    drag.move(target, fx.winW, fx.winH, fx.designSize, true);

    FabEndResult end = drag.end(target, fx.winW, fx.winH, fx.designSize, true, false);
    check(end.dragged, "FAB clamp: the gesture is a drag");
    auto expected = layoutFabScreen(fx.winW, fx.winH, fx.designSize, target.x, target.y);
    checkClose(end.position.x, expected.center.x, "FAB clamp: x clamped like layoutFabScreen");
    checkClose(end.position.y, expected.center.y, "FAB clamp: y clamped like layoutFabScreen");

    float half = fx.layout.pxSize * 0.5f;
    check(end.position.x - half >= -0.001f && end.position.x + half <= fx.winW + 0.001f,
          "FAB clamp: the ball stays horizontally on screen");
    check(end.position.y - half >= -0.001f && end.position.y + half <= fx.winH + 0.001f,
          "FAB clamp: the ball stays vertically on screen");

    // The title bar area must not become a place the ball can never leave.
    check(std::fabs(end.position.x - start.x) > 1.0f
              || std::fabs(end.position.y - start.y) > 1.0f,
          "FAB clamp: a far drag moves the ball instead of freezing it");
}

void testFabTapOpensMenu() {
    FabFixture fx;
    Point start = fx.centre();

    // A click: begin at the centre, a couple of pixels of finger jitter, release.
    FabDrag drag;
    check(drag.begin(3, start, start), "FAB tap: begin accepted");
    FabMoveResult mv = drag.move({start.x + 2.0f, start.y + 2.0f},
                                 fx.winW, fx.winH, fx.designSize, true);
    check(!mv.startedDrag, "FAB tap: jitter below 8 px does not start a drag");
    FabEndResult end = drag.end({start.x + 2.0f, start.y + 2.0f},
                                fx.winW, fx.winH, fx.designSize, true, false);
    check(end.tap, "FAB tap: a click is reported as a tap (so the menu opens)");
    check(!end.dragged, "FAB tap: a click does not move the ball");
    checkClose(end.position.x, start.x, "FAB tap: x unchanged");
    checkClose(end.position.y, start.y, "FAB tap: y unchanged");

    FabDrag cancelled;
    cancelled.begin(4, start, start);
    cancelled.move({start.x + 40.0f, start.y}, fx.winW, fx.winH, fx.designSize, true);
    FabEndResult c = cancelled.end({start.x + 40.0f, start.y},
                                   fx.winW, fx.winH, fx.designSize, true, true);
    check(!c.tap, "FAB tap: a cancelled click never opens the menu");

    FabDrag locked;
    locked.begin(5, start, start);
    FabMoveResult blocked = locked.move({start.x + 40.0f, start.y},
                                        fx.winW, fx.winH, fx.designSize, false);
    check(blocked.blocked, "FAB locked: dragging past the slop is refused");
    FabEndResult lockedEnd = locked.end({start.x + 40.0f, start.y},
                                        fx.winW, fx.winH, fx.designSize, false, false);
    check(!lockedEnd.dragged && !lockedEnd.tap,
          "FAB locked: a refused drag neither moves nor opens the menu");
    checkClose(lockedEnd.position.x, start.x, "FAB locked: position unchanged");
}

void testFabSecondTouchIgnored() {
    FabFixture fx;
    Point start = fx.centre();
    FabDrag drag;
    drag.begin(11, start, start);
    check(!drag.begin(12, start, start), "FAB: a second concurrent touch cannot start a gesture");
    FabMoveResult mv = drag.move({start.x + 40.0f, start.y}, fx.winW, fx.winH, fx.designSize, true);
    check(mv.handled, "FAB: the first touch keeps the gesture");
    drag.end({start.x + 40.0f, start.y}, fx.winW, fx.winH, fx.designSize, true, false);
}

// --- Speed presets ---------------------------------------------------------

struct MockScroll {
    int id = 0;
    bool enabled = true;
    std::vector<bool> calls;
    void setTouchEnabled(bool value) {
        enabled = value;
        calls.push_back(value);
    }
};

// A stand-in for the ancestor chain: `scrolls` are the ScrollLayer ancestors, `others`
// are ordinary parents that must never be switched off.
struct MockChain {
    std::vector<MockScroll> scrolls;
    int others = 0;

    template <class F>
    void forEachScroll(F&& fn) {
        for (auto& s : scrolls) fn(s);
    }
};

void testSpeedPresets(std::vector<float> const& presets) {
    const float rowW = 300.0f;
    SpeedChipRow row = speedChipRow(presets.size(), rowW);
    check(row.chips.size() == presets.size() + 1, "chips: one item per preset plus the + chip");
    checkClose(row.chips.back().x, rowW - row.addW, "chips: the + chip sits at the right edge");
    checkClose(row.chips.back().w, row.addW, "chips: the + chip keeps its width");

    for (std::size_t i = 0; i < presets.size(); ++i) {
        Rect const& c = row.chips[i];
        checkClose(c.y, 0.0f, "chips: bottom aligned");
        checkClose(c.h, row.height, "chips: hit box covers the full useful height");
        check(c.w > 0.0f, "chips: positive width");
        checkClose(c.x, static_cast<float>(i) * (row.chipW + row.gap),
                   "chips: laid out left to right without drifting");

        Point centre = rectCentre(c);
        check(speedChipIndexAt(row, centre) == static_cast<int>(i),
              "chips: the centre of chip " + std::to_string(i) + " hits that chip");
        check(speedChipIndexAt(row, {c.x + 1.0f, c.h - 1.0f}) == static_cast<int>(i),
              "chips: the top-left corner of chip " + std::to_string(i) + " is live");
        check(speedChipIndexAt(row, {c.x + c.w - 1.0f, c.y + 1.0f}) == static_cast<int>(i),
              "chips: the bottom-right corner of chip " + std::to_string(i) + " is live");

        // Tapping the centre applies exactly this preset, and the speed slider above
        // reflects it through the shared fraction.
        SpeedPresetState state;
        state.value = 1.0f;
        check(applySpeedPreset(state, presets, static_cast<int>(i)),
              "chips: applying chip " + std::to_string(i) + " succeeds");
        checkClose(state.value, presets[i], "chips: the applied multiplier is the chip's value");
        float frac = sliderFraction(state.value, 0.05f, 5.0f);
        checkClose(sliderValueAt(frac, 0.05f, 5.0f), presets[i],
                   "chips: the slider position round-trips the applied value");
        check(speedChipLabel(presets[i]) == speedChipLabel(state.value),
              "chips: the label matches the applied value");

        if (i + 1 < presets.size()) {
            float gapX = c.x + c.w + row.gap * 0.5f;
            check(speedChipIndexAt(row, {gapX, c.h * 0.5f}) == -1,
                  "chips: the gap after chip " + std::to_string(i) + " is not a target");
        }
    }

    check(speedChipIndexAt(row, {rowW - 1.0f, row.height * 0.5f})
              == static_cast<int>(row.addIndex()),
          "chips: the + chip is tappable at its centre");
    check(speedChipIndexAt(row, {rowW + 5.0f, row.height * 0.5f}) == -1,
          "chips: a point past the row hits nothing");

    SpeedPresetState after;
    check(!applySpeedPreset(after, presets, static_cast<int>(presets.size())),
          "chips: the + chip does not apply a preset value");
}

// --- Sliders ---------------------------------------------------------------

void testSliderFillGeometry() {
    const float trackW = 300.0f;
    const float trackH = 7.0f;
    const float ts[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};

    for (float t : ts) {
        float w = sliderFillWidth(trackW, t);
        checkClose(w, trackW * t, "fill: width is the real width for t=" + std::to_string(t));
        check(sliderFillVisible(w) == (w > 0.75f),
              "fill: visibility follows the width, not a scale factor, t=" + std::to_string(t));
        if (t == 0.0f) {
            check(pillOutline(w, trackH).empty(), "fill: t=0 draws nothing");
            continue;
        }

        auto pts = pillOutline(w, trackH);
        check(pts.size() >= 8, "fill: t=" + std::to_string(t) + " has a real outline");
        float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
        for (auto const& p : pts) {
            minX = std::min(minX, p.x);
            maxX = std::max(maxX, p.x);
            minY = std::min(minY, p.y);
            maxY = std::max(maxY, p.y);
        }
        checkClose(minX, 0.0f, "fill: starts at x=0, t=" + std::to_string(t));
        checkClose(maxX, w, "fill: ends at the real width, t=" + std::to_string(t));
        checkClose(minY, 0.0f, "fill: bottom edge, t=" + std::to_string(t));
        checkClose(maxY, trackH, "fill: top edge, t=" + std::to_string(t));

        // Radius = height / 2 means the widest x is a single apex at mid height: the
        // right cap is round. The left cap mirrors it at x = 0.
        bool rightApex = false;
        bool leftApex = false;
        for (auto const& p : pts) {
            if (std::fabs(p.x - maxX) < 0.001f && std::fabs(p.y - trackH * 0.5f) < 0.001f) {
                rightApex = true;
            }
            if (std::fabs(p.x - minX) < 0.001f && std::fabs(p.y - trackH * 0.5f) < 0.001f) {
                leftApex = true;
            }
        }
        check(rightApex, "fill: right cap is round (apex at h/2), t=" + std::to_string(t));
        check(leftApex, "fill: left cap is round (apex at h/2), t=" + std::to_string(t));
    }

    checkClose(sliderFraction(0.25f, 0.05f, 5.0f), (0.25f - 0.05f) / 4.95f,
               "slider: fraction for 0.25x");
    checkClose(sliderFraction(5.0f, 0.05f, 5.0f), 1.0f, "slider: fraction clamps at max");
    checkClose(sliderFraction(0.01f, 0.05f, 5.0f), 0.0f, "slider: fraction clamps at min");
    checkClose(snapSliderValue(0.3333f, 0.25f, 0.0f, 1.0f), 0.25f,
               "slider: values snap to the step");
}

void testScrollLock(std::string const& label, std::size_t scrollCount, int otherParents) {
    MockChain chain;
    for (std::size_t i = 0; i < scrollCount; ++i) chain.scrolls.push_back({static_cast<int>(i), true, {}});
    chain.others = otherParents;

    SliderDragLock lock;
    check(lock.begin(), label + ": beginning a drag acquires the lock");
    check(sliderDragActive(), label + ": a drag publishes the global gesture flag");
    check(setAncestorScrollsEnabled(chain, false) == static_cast<int>(scrollCount),
          label + ": every ancestor scroll layer is touched");
    for (auto const& s : chain.scrolls) {
        check(!s.enabled, label + ": scroll layer " + std::to_string(s.id) + " is disabled");
    }
    check(!lock.begin(), label + ": a second begin is not repeated");
    check(chain.scrolls.front().calls.size() == 1,
          label + ": begin toggles each ancestor exactly once");

    check(lock.release(), label + ": ending the drag releases the lock");
    check(!sliderDragActive(), label + ": release clears the global gesture flag");
    check(setAncestorScrollsEnabled(chain, true) == static_cast<int>(scrollCount),
          label + ": every ancestor scroll layer is restored on release");
    for (auto const& s : chain.scrolls) {
        check(s.enabled, label + ": scroll layer " + std::to_string(s.id) + " is enabled again");
    }
    check(!lock.release(), label + ": a duplicate release is harmless");

    // Cancellation must restore the page too, not leave it unscrollable.
    lock.begin();
    setAncestorScrollsEnabled(chain, false);
    check(lock.cancel(), label + ": cancel releases the lock");
    check(!sliderDragActive(), label + ": cancel clears the global gesture flag");
    setAncestorScrollsEnabled(chain, true);
    for (auto const& s : chain.scrolls) {
        check(s.enabled, label + ": cancel restored scroll layer " + std::to_string(s.id));
    }
    check(chain.others == otherParents, label + ": non-scroll parents are never toggled");
}

// --- Speed preset strip ------------------------------------------------------

void testSpeedPresetStrip() {
    auto layout = speedPresetLayout(8, 330.0f);
    check(layout.chips.size() == 8, "strip: one rect per saved preset");
    for (size_t i = 1; i < layout.chips.size(); ++i) {
        auto const& a = layout.chips[i - 1];
        auto const& b = layout.chips[i];
        check(a.x + a.w <= b.x + 0.01f, "strip: chips never overlap");
    }
    check(layout.add.x >= layout.chips.back().x + layout.chips.back().w,
          "strip: the + chip follows the last value");
    check(layout.deleteBtn.x >= layout.viewW,
          "strip: the edit button sits outside the scrolling viewport");
    check(layout.contentW > layout.viewW, "strip: content overflows so the row scrolls");
    check(layout.maxScroll() < 0.0f, "strip: maxScroll is negative when content overflows");
    check(speedPresetLayout(2, 330.0f).maxScroll() == 0.0f,
          "strip: a short row does not scroll");

    auto first = speedPresetIndexAt(layout, {layout.chips[0].x + 1.0f, 4.0f}, 0.0f);
    check(first == 0, "strip: a point inside the first chip selects preset 0");
    // A short row keeps the + inside the viewport; with eight saved values it has
    // scrolled out of view, which is the point of the scroll.
    auto shortLayout = speedPresetLayout(2, 330.0f);
    check(shortLayout.add.x < shortLayout.viewW, "strip: a short row shows the + chip");
    auto add = speedPresetIndexAt(shortLayout, {shortLayout.add.x + 1.0f, 4.0f}, 0.0f);
    check(add == -1, "strip: a point inside the + chip is the add target");
    auto gap = speedPresetIndexAt(layout,
        {layout.chips[0].x + layout.chips[0].w + 1.0f, 4.0f}, 0.0f);
    check(gap == -2, "strip: the gap between chips selects nothing");
    auto scrolled = speedPresetIndexAt(layout, {1.0f, 4.0f}, -60.0f);
    check(scrolled == 1, "strip: the hit test follows the scroll offset");
    auto edit = speedPresetIndexAt(layout, {layout.viewW + 2.0f, 4.0f}, 0.0f);
    check(edit == -2, "strip: the edit button is not a chip");
}

} // namespace

int main() {
    testFabHitShape();
    testFabDragChangesAndSaves();
    testFabClamp();
    testFabTapOpensMenu();
    testFabSecondTouchIgnored();

    testSpeedPresets({0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f});
    testSpeedPresets({0.25f, 0.75f, 1.0f});
    testSpeedPresetStrip();

    testSliderFillGeometry();

    // Both slider classes go through the same lock and the same ancestor walk; the
    // configurations differ only in how many scroll layers sit above them.
    testScrollLock("shell slider", 2, 0);
    testScrollLock("popup slider", 3, 2);

    std::printf("%s: %d checks passed%s\n",
                g_failures == 0 ? "OK" : "FAILED", g_checks,
                g_failures == 0 ? "" : "");
    if (g_failures != 0) {
        std::printf("%d check(s) failed\n", g_failures);
        return 1;
    }
    return 0;
}
