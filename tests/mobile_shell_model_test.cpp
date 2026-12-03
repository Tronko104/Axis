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
        CHECK(s.role == StatusRole::Warning);
    }
    // Two cheats active, no protection: badge counts them, strip says Mod.
    {
        auto s = computeActiveStatus(2, false, false);
        CHECK_EQ(s.viewCount, std::size_t{2});
        CHECK_EQ(railBadgeText(s), std::string{"2"});
        CHECK_EQ(std::string{telemetryText(s)}, std::string{"Mod"});
        CHECK(s.role == StatusRole::Danger);
    }
    // Cheats active with safe mode on: both views keep the warning role.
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
    for (int kind = 1; kind <= 3; ++kind) {
        auto l = computeSheetLayout(kind, panelW, panelH, true);
        CHECK(!l.showDisableAll);
        CHECK_EQ(l.bottomBar, 0.0f);
        CHECK_EQ(l.scrollY, 12.0f);
        CHECK_EQ(l.bodyH, panelH - 68.0f);
        CHECK_EQ(l.bodyW, panelW - 28.0f);
    }

    // Active Modules with something active: row list shrinks, button sits below.
    {
        auto l = computeSheetLayout(4, panelW, panelH, true);
        CHECK(l.showDisableAll);
        CHECK_EQ(l.bottomBar, 46.0f);
        CHECK_EQ(l.scrollY, 58.0f);
        CHECK_EQ(l.bodyH, panelH - 114.0f);
        CHECK(l.scrollY + l.bodyH <= panelH - 46.0f); // never under the header rule
        CHECK(l.bodyH > 100.0f);
    }

    // Active Modules without active rows: no empty button, no wasted band.
    {
        auto l = computeSheetLayout(4, panelW, panelH, false);
        CHECK(!l.showDisableAll);
        CHECK_EQ(l.bottomBar, 0.0f);
        CHECK_EQ(l.scrollY, 12.0f);
        CHECK_EQ(l.bodyH, panelH - 68.0f);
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

} // namespace

int main() {
    testActiveStatus();
    testResolveActiveModules();
    testSheetLayout();
    testRailLayout();
    testFloatingBall();

    if (g_failures == 0) {
        std::printf("OK: %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("FAILED: %d of %d checks failed\n", g_failures, g_checks);
    return 1;
}
