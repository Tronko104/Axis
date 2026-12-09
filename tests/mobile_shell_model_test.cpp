// Headless tests for the Axis mobile shell's decision logic.
//
// Build & run (no Geode, no cocos, no device):
//   g++ -std=c++20 -O2 -Wall -Wextra -Isrc/UI tests/mobile_shell_model_test.cpp -o /tmp/axis_model_tests
//   /tmp/axis_model_tests
//
// These exercise the exact functions the shell calls, so a regression in the
// Active Modules sheet, the rail badge, the telemetry strip or the floating ball
// fails here instead of only on a phone.

#include "MobileShellModel.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace axis::ui::model;

namespace {

int g_failures = 0;
int g_checks = 0;

void check(bool ok, char const* expr, char const* file, int line) {
    ++g_checks;
    if (!ok) {
        ++g_failures;
        std::printf("FAIL %s:%d  %s\n", file, line, expr);
    }
}

#define CHECK(cond) check((cond), #cond, __FILE__, __LINE__)

template <typename A, typename B>
void checkEq(A const& a, B const& b, char const* expr, char const* file, int line) {
    ++g_checks;
    if (!(a == b)) {
        ++g_failures;
        std::printf("FAIL %s:%d  %s\n", file, line, expr);
    }
}

#define CHECK_EQ(a, b) checkEq((a), (b), #a " == " #b, __FILE__, __LINE__)

using Pairs = std::vector<std::pair<std::string, std::string>>;

// ---------------------------------------------------------------------------
// Active status: the rail badge, the telemetry strip and the sheet must agree.
// ---------------------------------------------------------------------------
void testActiveStatus() {
    // Nothing active, no protection.
    {
        auto s = computeActiveStatus(0, false, false);
        CHECK_EQ(s.viewCount, std::size_t{0});
        CHECK_EQ(railBadgeText(s), std::string{"OK"});
        CHECK_EQ(std::string{telemetryText(s)}, std::string{"Live"});
        CHECK(s.role == StatusRole::Success);
    }
    // Nothing active, safe mode on.
    {
        auto s = computeActiveStatus(0, false, true);
        CHECK_EQ(railBadgeText(s), std::string{"SAFE"});
        CHECK_EQ(std::string{telemetryText(s)}, std::string{"Safe"});
        CHECK(s.role == StatusRole::Success);
    }
    // Two cheats active, no protection: badge counts them, strip says Mod.
    {
        auto s = computeActiveStatus(2, false, false);
        CHECK_EQ(s.viewCount, std::size_t{2});
        CHECK_EQ(railBadgeText(s), std::string{"2"});
        CHECK_EQ(std::string{telemetryText(s)}, std::string{"Mod"});
        CHECK(s.role == StatusRole::Danger);
    }
    // Cheats active with safe mode on: protection AND a running cheat is the orange
    // state - progress is protected, but the session is not clean either.
    {
        auto s = computeActiveStatus(3, false, true);
        CHECK_EQ(railBadgeText(s), std::string{"3"});
        CHECK_EQ(std::string{telemetryText(s)}, std::string{"Safe"});
        CHECK(s.role == StatusRole::Warning);
    }
    // Replay only: the sheet draws one Bot Playback row, so the badge counts 1
    // and the strip leaves "Live" behind.
    {
        auto s = computeActiveStatus(0, true, false);
        CHECK_EQ(s.viewCount, std::size_t{1});
        CHECK_EQ(railBadgeText(s), std::string{"1"});
        CHECK_EQ(std::string{telemetryText(s)}, std::string{"Mod"});
    }
    // Replay plus cheats.
    {
        auto s = computeActiveStatus(4, true, false);
        CHECK_EQ(s.viewCount, std::size_t{5});
        CHECK_EQ(railBadgeText(s), std::string{"5"});
    }
    // Badge never grows past two digits (58px pill).
    {
        auto s = computeActiveStatus(150, false, false);
        CHECK_EQ(railBadgeText(s), std::string{"99"});
        CHECK_EQ(railBadgeText(s).size(), std::size_t{2});
    }
    // Coherence: "Live" is only ever shown when the sheet has nothing to list.
    for (std::size_t cheats = 0; cheats <= 3; ++cheats) {
        for (int bot = 0; bot < 2; ++bot) {
            for (int safe = 0; safe < 2; ++safe) {
                auto s = computeActiveStatus(cheats, bot != 0, safe != 0);
                bool live = std::string{telemetryText(s)} == "Live";
                CHECK(live == (s.viewCount == 0 && !s.safe));
                bool idleBadge = railBadgeText(s) == "OK" || railBadgeText(s) == "SAFE";
                CHECK(idleBadge == (s.viewCount == 0));
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Auto Safe Mode: one warning per cheat streak, re-armed by a clean slate.
// ---------------------------------------------------------------------------
void testAutoSafeWarning() {
    // The first flagged hack of a streak always warns, even if a previous streak
    // already spent its warning.
    CHECK(shouldWarnAutoSafe(true, false));
    CHECK(shouldWarnAutoSafe(true, true));
    // Later hacks in the same streak stay silent.
    CHECK(shouldWarnAutoSafe(false, false));
    CHECK(!shouldWarnAutoSafe(false, true));
}

// ---------------------------------------------------------------------------
// Sheet rows: every active key gets a row, catalogue labels win, order is kept.
// ---------------------------------------------------------------------------
void testResolveActiveModules() {
    Pairs catalog{
        {"level.noclip", "Noclip"},
        {"speedhack.enabled", "Speedhack"},
        {"display.physics_tps", "TPS Bypass"},
    };

    // Empty state: nothing active, nothing listed (no stale rows after Disable All).
    CHECK(resolveActiveModules({}, catalog).empty());

    // Catalogue wins over the config display name.
    {
        Pairs active{{"level.noclip", "Noclip (config)"}, {"display.physics_tps", "Physics TPS"}};
        auto rows = resolveActiveModules(active, catalog);
        CHECK_EQ(rows.size(), std::size_t{2});
        CHECK_EQ(rows[0].key, std::string{"level.noclip"});
        CHECK_EQ(rows[0].label, std::string{"Noclip"});
        CHECK_EQ(rows[1].label, std::string{"TPS Bypass"});
    }

    // A key with no catalogue entry keeps the name Config reports instead of
    // disappearing (the old catalogue-only loop dropped it entirely).
    {
        Pairs active{{"level.cbf", "Click Between Frames"}};
        auto rows = resolveActiveModules(active, catalog);
        CHECK_EQ(rows.size(), std::size_t{1});
        CHECK_EQ(rows[0].label, std::string{"Click Between Frames"});
    }

    // Ordering follows the state source, so two rebuilds look identical.
    {
        Pairs active{{"speedhack.enabled", "Speedhack"}, {"level.noclip", "Noclip"}};
        auto rows = resolveActiveModules(active, catalog);
        CHECK_EQ(rows.size(), std::size_t{2});
        CHECK_EQ(rows[0].key, std::string{"speedhack.enabled"});
        CHECK_EQ(rows[1].key, std::string{"level.noclip"});
    }

    // Disabling everything empties both the list and the action bar.
    {
        bool hasActive = false;
        auto layout = computeSheetLayout(4, 295.0f, 410.0f, hasActive);
        CHECK(!layout.showDisableAll);
        CHECK(resolveActiveModules({}, catalog).empty());
    }
}

// ---------------------------------------------------------------------------
// Sheet geometry: the action bar only exists when it can do something.
// ---------------------------------------------------------------------------
void testSheetLayout() {
    constexpr float panelW = 295.0f;
    constexpr float panelH = 410.0f;

    // Search / theme / profiles keep the full body and no action bar.
    // Measured prototype body: 47 .. 409 from the panel top, so 362 tall with a
    // 1px bottom border and no reserved action band.
    for (int kind = 1; kind <= 3; ++kind) {
        auto l = computeSheetLayout(kind, panelW, panelH, true);
        CHECK(!l.showDisableAll);
        CHECK_EQ(l.bottomBar, 1.0f);
        CHECK_EQ(l.scrollY, 1.0f);
        CHECK_EQ(l.bodyH, panelH - 48.0f);
        CHECK_EQ(l.bodyH, 362.0f);
        CHECK_EQ(l.bodyW, 265.0f);
    }

    // Active Modules with something active: the measured action button is 36 tall
    // and sits 13 above the panel bottom, so the list ends 49 above it.
    {
        auto l = computeSheetLayout(4, panelW, panelH, true);
        CHECK(l.showDisableAll);
        CHECK_EQ(l.bottomBar, 49.0f);
        CHECK_EQ(l.scrollY, 49.0f);
        CHECK_EQ(l.bodyH, panelH - 96.0f);
        CHECK_EQ(l.bodyH, 314.0f);
        CHECK_EQ(l.scrollY + l.bodyH + 47.0f, panelH); // body top is 47 from the top edge
        CHECK(l.bodyH > 100.0f);
    }

    // Active Modules without active rows: no empty button, no wasted band.
    {
        auto l = computeSheetLayout(4, panelW, panelH, false);
        CHECK(!l.showDisableAll);
        CHECK_EQ(l.bottomBar, 1.0f);
        CHECK_EQ(l.scrollY, 1.0f);
        CHECK_EQ(l.bodyH, 362.0f);
    }
}

// ---------------------------------------------------------------------------
// Rail geometry: nine sections fit above the status badge.
// ---------------------------------------------------------------------------
void testRailLayout() {
    float const brandY = 410.0f - 9.0f - 36.0f; // 365
    auto r = computeRailLayout(brandY, 9);
    CHECK_EQ(r.regionTop, brandY - 7.0f);
    CHECK_EQ(r.regionBot, 56.0f);
    CHECK(r.itemH >= 28.0f && r.itemH <= 36.0f);
    CHECK_EQ(r.pitch * 9.0f, r.regionTop - r.regionBot);

    // Last item bottom stays above the badge (badge spans y = 9 .. 45).
    float const lastBottom = r.regionTop - 9.0f * r.pitch + (r.pitch - r.itemH) * 0.5f;
    CHECK(lastBottom >= 45.0f + 8.0f);
    CHECK(lastBottom >= r.regionBot);

    // More sections squeeze but never collapse below the 28px floor.
    auto many = computeRailLayout(brandY, 14);
    CHECK_EQ(many.itemH, 28.0f);
    auto none = computeRailLayout(brandY, 0);
    CHECK(none.pitch > 0.0f);
}

// ---------------------------------------------------------------------------
// Floating ball: hidden for the whole shell lifetime, restored on every close.
// ---------------------------------------------------------------------------
void testFabLayout() {
    auto def = axis::ui::model::layoutFab(840.0f, 430.0f);
    CHECK_EQ(def.rect.x, 16.0f);
    CHECK_EQ(def.rect.y, 198.0f);
    CHECK_EQ(def.rect.w, 52.0f);
    CHECK_EQ(def.snapLeftCenterX - def.size * 0.5f, 12.0f);
    CHECK_EQ(def.snapRightCenterX - def.size * 0.5f, 776.0f);

    // A saved position outside the screen is clamped to the drag box.
    auto dragged = axis::ui::model::layoutFab(840.0f, 430.0f, 52.0f, 5000.0f, 5000.0f);
    CHECK_EQ(dragged.center.x, 802.0f);
    CHECK_EQ(dragged.center.y, 392.0f);
    CHECK_EQ(axis::ui::model::fabDesignSize(120.0f), 68.0f);
    CHECK_EQ(axis::ui::model::fabDesignSize(10.0f), 40.0f);

    // Status dot: 11 unit box, 4 units in from the corner, 2 unit ring inside it.
    auto dot = axis::ui::model::fabDotGeometry(52.0f);
    CHECK_EQ(dot.offset.x, 22.0f);
    CHECK_EQ(dot.radius - dot.ring, 3.5f);
}

void testFabScreen() {
    // The scale the shell applies to the whole design stage, from the window size.
    CHECK_EQ(designScaleFor(1680.0f, 860.0f), 2.0f);
    CHECK_EQ(designScaleFor(840.0f, 430.0f), 1.0f);
    // It follows the tighter of the two ratios, then the 0.30 .. 4.0 clamp.
    CHECK_EQ(designScaleFor(1680.0f, 430.0f), 1.0f);
    CHECK_EQ(designScaleFor(400.0f, 200.0f), 200.0f / 430.0f);
    CHECK_EQ(designScaleFor(100.0f, 100.0f), 0.30f);
    CHECK_EQ(designScaleFor(20000.0f, 20000.0f), 4.0f);

    // Composed exactly like the design layout, multiplied once by that scale.
    auto design = axis::ui::model::layoutFab(840.0f, 430.0f);
    auto screen = axis::ui::model::layoutFabScreen(1680.0f, 860.0f);
    CHECK_EQ(screen.designScale, 2.0f);
    CHECK_EQ(screen.size, 52.0f);
    CHECK_EQ(screen.pxSize, 104.0f);
    CHECK_EQ(screen.rect.x, design.rect.x * 2.0f);
    CHECK_EQ(screen.rect.y, design.rect.y * 2.0f);
    CHECK_EQ(screen.rect.w, design.rect.w * 2.0f);
    CHECK_EQ(screen.rect.h, design.rect.h * 2.0f);
    CHECK_EQ(screen.center.x, design.center.x * 2.0f);
    CHECK_EQ(screen.center.y, design.center.y * 2.0f);
    CHECK_EQ(screen.snapLeftCenterX, design.snapLeftCenterX * 2.0f);
    CHECK_EQ(screen.snapRightCenterX, design.snapRightCenterX * 2.0f);

    // The values the prototype shows with its stage measured at 2x (1680 x 860).
    CHECK_EQ(screen.rect.x, 32.0f);
    CHECK_EQ(screen.rect.y, 396.0f);
    CHECK_EQ(screen.rect.w, 104.0f);
    CHECK_EQ(screen.dotRect.x, 117.0f);
    CHECK_EQ(screen.dotRect.y, 481.0f);
    CHECK_EQ(screen.dotRect.w, 22.0f);
    CHECK_EQ(screen.dotRect.h, 22.0f);

    // The dot keeps its relation to the corner: 4 units in, 11 unit box, 2 unit ring.
    CHECK_EQ(screen.dotOffset.x, design.dot.offset.x * 2.0f);
    CHECK_EQ(screen.dotOffset.y, design.dot.offset.y * 2.0f);
    CHECK_EQ(screen.dotRadius, design.dot.radius * 2.0f);
    CHECK_EQ(screen.dotRing, design.dot.ring * 2.0f);
    // Its centre sits 4 design units (8 screen pixels) inside the squircle's corner.
    CHECK_EQ(screen.dotRect.x + screen.dotRect.w * 0.5f, screen.rect.x + screen.rect.w - 8.0f);
    CHECK_EQ(screen.dotRect.y + screen.dotRect.h * 0.5f, screen.rect.y + screen.rect.h - 8.0f);

    // The drag box and the snap edges scale with the rest of the stage.
    CHECK_EQ(screen.snapLeftCenterX - screen.pxSize * 0.5f, 24.0f);
    CHECK_EQ(screen.snapRightCenterX - screen.pxSize * 0.5f, 1552.0f);

    // A centre given in screen pixels is clamped in screen pixels, not design units.
    auto placed = axis::ui::model::layoutFabScreen(1680.0f, 860.0f, 52.0f, 1620.0f, 900.0f);
    CHECK_EQ(placed.center.x, 1604.0f);
    CHECK_EQ(placed.center.y, 784.0f);
    auto kept = axis::ui::model::layoutFabScreen(1680.0f, 860.0f, 52.0f, 800.0f, 400.0f);
    CHECK_EQ(kept.center.x, 800.0f);
    CHECK_EQ(kept.center.y, 400.0f);

    // A larger configured size goes through the same composition (120 -> 68 -> 136 px).
    auto big = axis::ui::model::layoutFabScreen(1680.0f, 860.0f, 120.0f);
    CHECK_EQ(big.size, 68.0f);
    CHECK_EQ(big.pxSize, 136.0f);
    CHECK_EQ(big.rect.w, 136.0f);
}

void testFloatingBall() {
    // Every combination of the three inputs.
    for (int ctx = 0; ctx < 2; ++ctx) {
        for (int popup = 0; popup < 2; ++popup) {
            for (int hidden = 0; hidden < 2; ++hidden) {
                bool vis = floatingBallVisible(ctx != 0, popup != 0, hidden != 0);
                CHECK(vis == (ctx != 0 && popup == 0 && hidden == 0));
            }
        }
    }

    // Opening the shell hides it even before the popup reports itself open.
    CHECK(!floatingBallVisible(true, false, true));
    // Both reasons together.
    CHECK(!floatingBallVisible(true, true, true));
    // Closing the shell restores it as soon as the popup is gone, including in
    // the frame where the flag is already cleared but update() has not run.
    CHECK(floatingBallVisible(true, false, false));
    // A different popup still hides it while the shell is closed.
    CHECK(!floatingBallVisible(true, true, false));
    // Out of a level it never shows.
    CHECK(!floatingBallVisible(false, false, false));
}

// ---------------------------------------------------------------------------
// Telemetry slots: the prototype's measured flex rule (12 padding, 23 lead, 12 gap)
// ---------------------------------------------------------------------------
void testTelemetrySlots() {
    // Text widths measured in the browser for the shipped strip content.
    std::vector<float> widths{25.2f, 44.1f, 44.1f, 63.0f};
    auto slots = telemetrySlots(widths);
    CHECK_EQ(slots.size(), std::size_t{4});
    auto near = [](float a, float b) { return a > b - 0.06f && a < b + 0.06f; };
    CHECK(near(slots[0], 23.0f));   // state word starts after dot + gap + padding
    CHECK(near(slots[1], 60.2f));   // measured 179.2 - 119 (bar left)
    CHECK(near(slots[2], 116.3f));  // measured 235.3 - 119
    CHECK(near(slots[3], 172.4f));  // measured 291.41 - 119

    // The rule is width-driven, so a wider "Best" label pushes nothing: it is last.
    auto wider = telemetrySlots({25.2f, 44.1f, 44.1f, 80.0f});
    CHECK(near(wider[3], 172.4f));
    // Every gap is exactly the measured 12.
    for (std::size_t i = 1; i < slots.size(); ++i) {
        float prevRight = slots[i - 1] + widths[i - 1];
        CHECK(near(slots[i] - prevRight, 12.0f));
    }
    CHECK(telemetrySlots({}).empty());
}

// ---------------------------------------------------------------------------
// The reference list the CI compares against the measured fixture.
// ---------------------------------------------------------------------------
void testLayoutReference() {
    auto ref = layoutReference();
    CHECK(ref.size() >= 30); // every measured constant is exported
    for (auto const& [key, value] : ref) {
        CHECK(!key.empty());
        CHECK(value > 0.0f);
    }
    // Spot-check the values that drive the screenshots' geometry.
    auto find = [&](std::string const& k) {
        for (auto const& [key, value] : ref) if (key == k) return value;
        return -1.0f;
    };
    CHECK_EQ(find("sheet.row.h"), 42.0f);
    CHECK_EQ(find("sheet.row.gap"), 10.0f);
    CHECK_EQ(find("sheet.close.centerFromRight"), 29.0f);
    CHECK_EQ(find("rail.badge.h"), 36.0f);
    CHECK_EQ(find("telemetry.gap"), 12.0f);
    CHECK_EQ(find("rail.regionBot") - (find("rail.badge.y") + find("rail.badge.h")), badgeClearance());
    CHECK(badgeClearance() >= 8.0f);
}

// The sheet rows are placed by the shell's Column: a 12-unit pad, then one entry per
// row, flipped by flipStack. This mirrors that arithmetic (it is what the shell runs)
// and proves it lands on the same rects layoutSheet() reports, which are the ones
// compared with the prototype.
static void testSheetRowStack() {
    constexpr float panelX = 10.0f, panelY = 10.0f;
    constexpr float panelW = 295.0f, panelH = 410.0f;
    const float rowH = axis::ui::model::layout::kSheetRowH;
    const float gap = axis::ui::model::layout::kSheetRowGap;
    const int rows = 2;

    auto lay = axis::ui::model::computeSheetLayout(4, panelW, panelH, true);
    auto rects = axis::ui::model::layoutSheet(4, rows, true, panelW, panelH, panelX, panelY);

    // Column::add order: pad (gap 0), then rows with the sheet gap.
    std::vector<float> top{0.0f};
    float cursor = axis::ui::model::kSheetBodyPadTop;
    float lastGap = 0.0f;
    for (int i = 0; i < rows; ++i) {
        top.push_back(cursor);
        cursor += rowH + gap;
        lastGap = gap;
    }
    float total = std::max(0.0f, cursor - lastGap);
    float bodyTopAbs = panelY + lay.scrollY + lay.bodyH; // column top edge
    float columnBottom = bodyTopAbs - total;

    CHECK_EQ(static_cast<float>(rects.rows.size()), static_cast<float>(rows));
    for (int i = 0; i < rows; ++i) {
        float bottom = columnBottom + axis::ui::model::stackedBottomFromTop(total, top[static_cast<std::size_t>(i + 1)], rowH);
        CHECK(std::fabs(bottom - rects.rows[static_cast<std::size_t>(i)].y) < 0.01f);
        CHECK(std::fabs(rects.rows[static_cast<std::size_t>(i)].x - (panelX + axis::ui::model::kSheetBorder + axis::ui::model::kSheetRowInsetX)) < 0.01f);
        CHECK(std::fabs(rects.rows[static_cast<std::size_t>(i)].w - (panelW - 2.0f * axis::ui::model::kSheetBorder - 2.0f * axis::ui::model::kSheetRowInsetX)) < 0.01f);
    }
    // The prototype stacks rows 10 apart and starts 12 below the body top.
    CHECK_EQ(rects.rows[0].y - rects.rows[1].y, rowH + gap);
    CHECK_EQ(bodyTopAbs - (rects.rows[0].y + rowH), axis::ui::model::kSheetBodyPadTop);
}

} // namespace

static void dumpRect(char const* key, axis::ui::model::Rect const& r) {
    std::printf("rect.%s=%.2f,%.2f,%.2f,%.2f\n", key, r.x, r.y, r.w, r.h);
}

// Composite rects of every control the shell places, in stage coordinates (the same
// frame the prototype was measured in), produced by the layout code the shell runs.
static void dumpRects() {
    auto sheet = axis::ui::model::layoutSheet(4, 2, true);
    dumpRect("sheet.panel", sheet.panel);
    dumpRect("sheet.head", sheet.head);
    dumpRect("sheet.close", sheet.close);
    dumpRect("sheet.body", sheet.body);
    dumpRect("sheet.content", sheet.content);
    dumpRect("sheet.action", sheet.action);
    dumpRect("sheet.row0", sheet.rows[0]);
    dumpRect("sheet.row1", sheet.rows[1]);

    auto rail = axis::ui::model::layoutRail(axis::ui::model::kWindowH - 10.0f - axis::ui::model::layout::kRailLogoH, 9,
                                  axis::ui::model::kWindowOriginX, axis::ui::model::kWindowOriginY);
    dumpRect("rail.badge", rail.badge);
    dumpRect("rail.logo", rail.logo);

    // The prototype's own label widths, fed to the slot rule the shell uses.
    auto tele = axis::ui::model::layoutTelemetry(axis::ui::model::kWindowOriginX + axis::ui::model::layout::kRailW + 1.0f,
                                       axis::ui::model::kWindowOriginY + 1.0f, axis::ui::model::kTelemetryW,
                                       {36.2f, 44.1f, 44.1f, 63.0f});
    dumpRect("telemetry.bar", tele.bar);
    for (std::size_t i = 0; i < tele.items.size(); ++i) {
        std::printf("slot.telemetry.%zu=%.2f\n", i,
                    tele.items[i].x - tele.bar.x - axis::ui::model::kTelemetryBlockInset);
    }

    // FAB on the 840 x 430 design stage: default spot, drag clamp, snap targets, dot.
    auto fab = axis::ui::model::layoutFab(840.0f, 430.0f);
    dumpRect("fab.rect", fab.rect);
    dumpRect("fab.dot", {fab.rect.x + fab.size * 0.5f + fab.dot.offset.x - fab.dot.radius,
                         fab.rect.y + fab.size * 0.5f + fab.dot.offset.y - fab.dot.radius,
                         fab.dot.radius * 2.0f, fab.dot.radius * 2.0f});
    std::printf("bounds.fab.clamp=%.2f,%.2f,%.2f,%.2f\n",
                fab.minCenter.x - fab.size * 0.5f, fab.minCenter.y - fab.size * 0.5f,
                fab.maxCenter.x - fab.size * 0.5f, fab.maxCenter.y - fab.size * 0.5f);
    std::printf("fab.snap.left=%.2f\n", fab.snapLeftCenterX - fab.size * 0.5f);
    std::printf("fab.snap.right=%.2f\n", fab.snapRightCenterX - fab.size * 0.5f);
    std::printf("fab.size=%.2f\n", fab.size);

    // The same FAB composed at the runtime scale of the shell. A 1680 x 860 window is the
    // 840 x 430 stage at exactly 2x, which is what the prototype shows when its stage is
    // scaled by 2 before measuring.
    auto fabScreen = axis::ui::model::layoutFabScreen(1680.0f, 860.0f);
    dumpRect("fab.screen.rect", fabScreen.rect);
    dumpRect("fab.screen.dot", fabScreen.dotRect);
    std::printf("fab.screen.scale=%.2f\n", fabScreen.designScale);
    std::printf("fab.screen.size=%.2f\n", fabScreen.pxSize);

    std::printf("ball.visible=%d\n", axis::ui::model::floatingBallVisible(true, false, true) ? 1 : 0);
}

// ---------------------------------------------------------------------------
// Hack-options popup: every decoration stays on its row and inside the sheet.
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// The classic 44 x 25 switch used by the option rows: right aligned on its row,
// inside it, and clear of the star and the gear glyphs.
// ---------------------------------------------------------------------------
void testRowSwitch() {
    float const w = popup::kBodyW;
    float const h = popup::kToggleRowH;
    auto sw = popup::rowSwitch(w, h);
    CHECK(std::abs(sw.w - (layout::kSwitchW * popup::kSwitchScale)) < 0.01f);
    CHECK(std::abs(sw.h - (layout::kSwitchH * popup::kSwitchScale)) < 0.01f);
    CHECK(std::abs((sw.x + sw.w) - (w - popup::kSwitchRight)) < 0.01f);
    CHECK(sw.x >= 0.0f && sw.x + sw.w <= w);
    CHECK(sw.y >= 0.0f && sw.y + sw.h <= h);

    // Placed exactly as the row builders place them: gear 34 left of the switch, star
    // another 30 left of that, both drawn in a 28 unit chip.
    float const gearX = sw.x - 34.0f;
    float const starX = gearX - 30.0f;
    auto gear = popup::rowChip(gearX, h);
    auto star = popup::rowChip(starX, h);
    CHECK(!rectsOverlap(star, gear));
    CHECK(!rectsOverlap(gear, sw));
    CHECK(!rectsOverlap(star, sw));
    CHECK(star.x + star.w <= gear.x);
    CHECK(gear.x + gear.w <= sw.x);
    CHECK(star.x >= 0.0f);

    // The tap target covers the switch and still fits inside the row.
    auto hit = popup::rowSwitchHit(w, h);
    CHECK(hit.x <= sw.x && hit.y <= sw.y);
    CHECK(hit.x + hit.w >= sw.x + sw.w);
    CHECK(hit.y + hit.h >= sw.y + sw.h);
    CHECK(hit.x >= 0.0f && hit.x + hit.w <= w);
    CHECK(hit.y >= 0.0f && hit.y + hit.h <= h);

    // A narrow row (the favourites sheet: 265 x 50) and a row too small for the switch.
    auto fav = popup::rowSwitch(265.0f, 50.0f);
    CHECK(std::abs((fav.x + fav.w) - (265.0f - popup::kSwitchRight)) < 0.01f);
    CHECK(std::abs(fav.y - ((50.0f - fav.h) * 0.5f)) < 0.01f);
    auto favHit = popup::rowSwitchHit(265.0f, 50.0f);
    CHECK(favHit.y >= 0.0f && favHit.y + favHit.h <= 50.0f);
    CHECK_EQ(popup::rowSwitch(40.0f, 42.0f).x, 0.0f);
    CHECK_EQ(popup::rowSwitchHit(40.0f, 42.0f).y >= 0.0f, true);
}

// ---------------------------------------------------------------------------
// Search matching: strict per token, label first. The old subsequence scan over
// "label desc section key" matched nearly everything, so the 22-row cap filled up
// with unrelated modules and the searched hack never appeared.
// ---------------------------------------------------------------------------
void testSearchRank() {
    CHECK_EQ(searchRank("", "Noclip", "Makes the player invincible.", "gameplay", "level.noclip"), 1);
    CHECK(searchRank("nocli", "Noclip", "Makes the player invincible.", "gameplay", "level.noclip") > 0);
    CHECK(searchRank("clip", "Noclip", "", "", "level.noclip") > 0);       // inside the label
    CHECK(searchRank("NOCLIP", "Noclip", "", "", "level.noclip") > 0);      // case-insensitive
    CHECK(searchRank("invincible", "Noclip", "Makes the player invincible.", "", "") > 0);
    CHECK(searchRank("zigzag", "Noclip", "Makes the player invincible.", "", "") == 0);

    // "speed hack" must find "Speedhack": the compact form is compared too.
    CHECK(searchRank("speed hack", "Speedhack", "Modify engine speed", "speed", "speedhack.enabled") > 0);
    CHECK(searchRank("speedhack", "Speedhack", "", "", "") > 0);
    // A short prefix of one word is enough, a random subsequence is not.
    CHECK(searchRank("traj", "Show Trajectory", "", "", "") > 0);
    CHECK(searchRank("ncp", "Noclip", "", "", "") == 0);
    // Every token has to land somewhere.
    CHECK(searchRank("noclip invincible", "Noclip", "Makes the player invincible.", "", "") > 0);
    CHECK(searchRank("noclip zzz", "Noclip", "Makes the player invincible.", "", "") == 0);
    // The key and the section are searchable too.
    CHECK(searchRank("level.noclip", "Noclip", "", "", "level.noclip") > 0);
    CHECK(searchRank("bypass", "Unlock Icons", "", "bypass", "bypass.unlock_icons") > 0);

    // An exact label outranks a longer one that merely contains the word.
    int exact = searchRank("noclip", "Noclip", "", "", "level.noclip");
    int longer = searchRank("noclip", "Noclip Accuracy HUD", "", "", "level.noclip_limits");
    CHECK(exact > longer);
    CHECK(longer > 0);
}

// ---------------------------------------------------------------------------
// The search sheet's controls must beat the search field in the touch dispatcher.
// GD registers its text input at -500 with swallow enabled, ahead of every CCMenu, so a
// field left there eats every tap outside its own box (the switch of a result row did
// nothing). The sheet's menus are lifted above it, the field is pushed behind them, and
// the result switches get an explicit hit layer ahead of the whole band: GD's popup
// forces its own priorities on the handlers inside it, so one mechanism alone could not
// be trusted. The layer's rects are checked in the shell test; this pins the ordering.
// ---------------------------------------------------------------------------
void testSearchTouchPriorities() {
    CHECK_EQ(layout::kSheetDismissTouchPriority, -1000);
    CHECK_EQ(layout::kSheetHitTouchPriority, -700);
    CHECK_EQ(layout::kSheetMenuTouchPriority, -600);
    CHECK_EQ(layout::kSheetInputTouchPriority, 0);
    // Lower numbers are dispatched first: the gate before every control, the switch hit
    // layer before the menus and the field, and GD's own input (-500) behind both.
    CHECK(layout::kSheetDismissTouchPriority < layout::kSheetHitTouchPriority);
    CHECK(layout::kSheetHitTouchPriority < layout::kSheetMenuTouchPriority);
    CHECK(layout::kSheetHitTouchPriority < -500);
    CHECK(layout::kSheetMenuTouchPriority < -500);
    CHECK(layout::kSheetMenuTouchPriority < layout::kSheetInputTouchPriority);
    CHECK(layout::kSheetDismissTouchPriority < layout::kSheetInputTouchPriority);
}

void testPopupLayout() {
    // The row surface starts at the row's origin and is exactly as wide as the row.
    auto surface = popup::rowSurface(popup::kBodyW, popup::kToggleRowH);
    CHECK_EQ(surface.x, 0.0f);
    CHECK_EQ(surface.y, 0.0f);
    CHECK_EQ(surface.w, popup::kBodyW);
    CHECK_EQ(surface.h, popup::kToggleRowH);

    // The switch sits fully inside the row, 11 units from its right edge.
    auto sw = popup::rowSwitch(popup::kBodyW, popup::kToggleRowH);
    CHECK(std::abs(sw.w - 44.0f * 0.92f) < 0.01f);
    CHECK(std::abs(sw.h - 25.0f * 0.92f) < 0.01f);
    CHECK(sw.x > 0.0f);
    CHECK(sw.y > 0.0f);
    CHECK(std::abs((sw.x + sw.w) - (popup::kBodyW - 11.0f)) < 0.01f);
    CHECK(sw.x + sw.w <= popup::kBodyW);
    CHECK(sw.y + sw.h <= popup::kToggleRowH);

    // The header action (the hack star) is 29 from the right and 22 from the top, and
    // never leaves the sheet; it also stays clear of the scrolling body below the head.
    auto chip = popup::headerChip();
    CHECK_EQ(chip.w, popup::kHeaderChipSize);
    CHECK_EQ(chip.h, popup::kHeaderChipSize);
    CHECK(std::abs(chip.x + chip.w - (popup::kSheetW - 29.0f)) < 0.01f);
    CHECK(std::abs(chip.y + chip.h - (popup::kSheetH - 22.0f)) < 0.01f);
    CHECK(chip.x >= 0.0f && chip.x + chip.w <= popup::kSheetW);
    CHECK(chip.y >= 0.0f && chip.y + chip.h <= popup::kSheetH);
    CHECK(chip.y + chip.h >= popup::kSheetH - popup::kHeadH);

    // The body is inset 12 on both sides and the sheet's head leaves room for the chip.
    CHECK(std::abs((popup::kSheetW - popup::kBodyW) * 0.5f - 12.0f) < 0.01f);
    CHECK(popup::kHeaderChipSize + popup::kHeaderChipTop <= popup::kSheetH - popup::kHeadH);

    // The footer sits below the scrolling body, fully inside the sheet, and its two
    // buttons split the same 680 units the rows use without overlapping.
    auto strip = popup::footer();
    auto cancel = popup::footerButton(0);
    auto save = popup::footerButton(1);
    CHECK(strip.y >= 0.0f && strip.y + strip.h <= popup::kSheetH);
    CHECK(strip.y + strip.h <= popup::kBodyBottom);
    CHECK(popup::kBodyBottom + popup::kBodyH <= popup::kSheetH - popup::kHeadH);
    CHECK(std::abs(strip.x - (popup::kSheetW - popup::kBodyW) * 0.5f) < 0.01f);
    CHECK(std::abs(cancel.w + save.w + popup::kFooterGap - popup::kBodyW) < 0.01f);
    CHECK(save.x >= cancel.x + cancel.w);
    CHECK(save.x + save.w <= strip.x + strip.w + 0.01f);
    CHECK(std::abs(cancel.y - save.y) < 0.01f);
    CHECK(std::abs(cancel.h - popup::kFooterH) < 0.01f);
}

static void testSearchHistory() {
    using namespace axis::ui::model;
    CHECK(parseSearchHistory("").empty());
    CHECK(parseSearchHistory("noclip").size() == 1);
    auto two = parseSearchHistory("noclip|hitbox");
    CHECK(two.size() == 2 && two[0] == "noclip" && two[1] == "hitbox");
    // Empty fields (a trailing separator) never become a row.
    CHECK(parseSearchHistory("noclip||").size() == 1);

    // Newest first, trimmed, and one character is not worth remembering.
    std::string h = pushSearchHistory("", "  noclip  ");
    CHECK(h == "noclip");
    CHECK(pushSearchHistory(h, "n") == h);
    h = pushSearchHistory(h, "hitbox");
    CHECK(h == "hitbox|noclip");
    // Repeating an entry moves it to the front instead of duplicating it, case aside.
    h = pushSearchHistory(h, "Noclip");
    CHECK(h == "Noclip|hitbox");
    // Capped at four entries.
    h = pushSearchHistory(h, "speed");
    h = pushSearchHistory(h, "bot");
    h = pushSearchHistory(h, "labels");
    auto items = parseSearchHistory(h);
    CHECK(items.size() == 4);
    CHECK(items[0] == "labels" && items[1] == "bot");
}

static void testScrollFling() {
    using namespace axis::ui::model;
    // A tap or a nudge never coasts.
    CHECK(!flingWorthIt(0.0f));
    CHECK(!flingWorthIt(119.0f));
    CHECK(flingWorthIt(120.0f));
    CHECK(flingWorthIt(-900.0f));

    // Distance grows with the throw, and the bounds always win.
    // Mid-list a fast throw moves 0.18 points per point/s, from -800 to -980.
    CHECK(std::abs(flingTarget(-800.0f, 1000.0f, -1200.0f, 0.0f) - (-620.0f)) < 0.01f);
    // Already at the top: an upward throw cannot overshoot.
    CHECK(flingTarget(0.0f, 1000.0f, -500.0f, 0.0f) == 0.0f);
    CHECK(flingTarget(0.0f, -4000.0f, -500.0f, 0.0f) == -500.0f);
    CHECK(flingTarget(-400.0f, 9000.0f, -500.0f, 0.0f) == 0.0f);

    // Faster throws coast a little longer, clamped at both ends.
    CHECK(std::abs(flingDuration(0.0f) - 0.18f) < 0.001f);
    CHECK(flingDuration(9000.0f) <= 0.55f);
    CHECK(flingDuration(1000.0f) > flingDuration(200.0f));
}

static void dumpReference() {
    for (auto const& [key, value] : layoutReference()) {
        std::printf("%s=%.2f\n", key.c_str(), value);
    }
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string{argv[1]} == "--dump") {
        dumpReference();
        return 0;
    }
    if (argc > 1 && std::string{argv[1]} == "--dump-rects") {
        dumpRects();
        return 0;
    }

    testActiveStatus();
    testAutoSafeWarning();
    testResolveActiveModules();
    testSheetLayout();
    testRailLayout();
    testTelemetrySlots();
    testLayoutReference();
    testSheetRowStack();
    testFabLayout();
    testFabScreen();
    testFloatingBall();
    testPopupLayout();
    testSearchRank();
    testSearchTouchPriorities();
    testRowSwitch();
    testSearchHistory();
    testScrollFling();

    if (g_failures == 0) {
        std::printf("OK: %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("FAILED: %d of %d checks failed\n", g_failures, g_checks);
    return 1;
}
