// Pure decision logic and layout constants for the Axis mobile shell.
//
// This header is deliberately dependency-free (standard library only): the shell,
// the floating ball, the rail badge and the sheets all ask these functions what to
// draw, and tests/mobile_shell_model_test.cpp compiles them on their own with a
// plain C++ compiler. Nothing here may pull in a game-engine or mod-loader header,
// or the harness can no longer run outside the game.
//
// Every number in `layout` below is a *measurement* taken from the design source
// `docs/ui/axis-mobile-prototype.html` in a real browser (Chromium, `#phoneStage`
// 840 x 430, Inter loaded): the values live in tests/layout_reference.json with the
// exact selectors and the command that produced them, and
// tests/layout_reference_test.py fails when these constants drift from it.

#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace axis::ui::model {

// --- Layout constants (measured from the prototype, in design units) -------

namespace layout {

// Window / stage
inline constexpr float kPanelX = 10.0f;
inline constexpr float kPanelY = 10.0f;
inline constexpr float kPanelW = 295.0f;
inline constexpr float kPanelH = 410.0f;

// Rail (.rail: 72 wide; .rail-logo 40 x 36; .rail-status 58 x 36 at x = 7.5)
inline constexpr float kRailW = 72.0f;
inline constexpr float kRailLogoW = 40.0f;
inline constexpr float kRailLogoH = 36.0f;
inline constexpr float kRailBadgeW = 58.0f;
inline constexpr float kRailBadgeH = 36.0f;
inline constexpr float kRailBadgeX = 7.0f;
inline constexpr float kRailBadgeY = 9.0f;
inline constexpr float kRailRegionBot = 56.0f; // floor for the 9 sections

// Sheet (.sheet-left 295 x 410, head 46, close 28 x 28, rows 42 with 10 gap)
inline constexpr float kSheetHeadH = 46.0f;
inline constexpr float kSheetCloseSize = 28.0f;
inline constexpr float kSheetCloseCenterFromRight = 29.0f;
inline constexpr float kSheetBodyTop = 47.0f;   // head bottom, border included
inline constexpr float kSheetBodyInsetX = 15.0f; // rows sit 15 from the panel edge
inline constexpr float kSheetRowH = 42.0f;
inline constexpr float kSheetRowGap = 10.0f;
inline constexpr float kSheetRowLabelInset = 11.0f;
inline constexpr float kSheetRowSwitchRight = 11.0f;
inline constexpr float kSheetActionH = 36.0f;
inline constexpr float kSheetActionBottom = 13.0f;
inline constexpr float kSheetBodyBottom = 1.0f;

// Telemetry (.telemetry-bar: 28 tall, 12 padding, 12 gap, dot 6 at x = 12)
inline constexpr float kTelemetryH = 28.0f;
inline constexpr float kTelemetryDotX = 12.0f;
inline constexpr float kTelemetryLead = 23.0f; // dot 6 + 5 gap + 12 padding
inline constexpr float kTelemetryGap = 12.0f;

// Shared widgets
inline constexpr float kSwitchW = 44.0f;
inline constexpr float kSwitchH = 25.0f;
inline constexpr float kChipH = 36.0f;
inline constexpr float kTopIconBtn = 34.0f;

} // namespace layout

// The measured values the shell actually uses, named the same way as in
// tests/layout_reference.json so the CI comparison is a plain key-by-key diff.
inline std::vector<std::pair<std::string, float>> layoutReference() {
    return {
        {"sheet.panel.w", layout::kPanelW},
        {"sheet.panel.h", layout::kPanelH},
        {"sheet.panel.x", layout::kPanelX},
        {"sheet.panel.y", layout::kPanelY},
        {"sheet.head.h", layout::kSheetHeadH},
        {"sheet.close.size", layout::kSheetCloseSize},
        {"sheet.close.centerFromRight", layout::kSheetCloseCenterFromRight},
        {"sheet.body.top", layout::kSheetBodyTop},
        {"sheet.row.h", layout::kSheetRowH},
        {"sheet.row.gap", layout::kSheetRowGap},
        {"sheet.row.labelInset", layout::kSheetRowLabelInset},
        {"sheet.row.switchRight", layout::kSheetRowSwitchRight},
        {"sheet.action.h", layout::kSheetActionH},
        {"sheet.action.bottom", layout::kSheetActionBottom},
        {"telemetry.h", layout::kTelemetryH},
        {"telemetry.dotX", layout::kTelemetryDotX},
        {"telemetry.lead", layout::kTelemetryLead},
        {"telemetry.gap", layout::kTelemetryGap},
        {"rail.w", layout::kRailW},
        {"rail.logo.w", layout::kRailLogoW},
        {"rail.logo.h", layout::kRailLogoH},
        {"rail.badge.w", layout::kRailBadgeW},
        {"rail.badge.h", layout::kRailBadgeH},
        {"rail.badge.x", layout::kRailBadgeX},
        {"rail.badge.y", layout::kRailBadgeY},
        {"rail.regionBot", layout::kRailRegionBot},
        {"switch.w", layout::kSwitchW},
        {"switch.h", layout::kSwitchH},
        {"chip.h", layout::kChipH},
        {"topbar.iconBtn", layout::kTopIconBtn},
    };
}

// --- Active-session status -------------------------------------------------
// One source of truth for the three places that report the same thing: the rail
// status badge, the telemetry strip and the "Active Modules" sheet.

enum class StatusRole { Success, Warning, Danger };

struct ActiveStatus {
    // Rows the Active Modules sheet lists: every active cheat plus one row for a
    // running replay. Keeping this identical for the badge and the sheet is what
    // stops the badge from counting something the sheet does not show.
    std::size_t viewCount = 0;
    bool safe = false;
    StatusRole role = StatusRole::Success;
};

inline ActiveStatus computeActiveStatus(std::size_t cheatCount, bool botActive, bool safe) {
    ActiveStatus s;
    s.viewCount = cheatCount + (botActive ? 1u : 0u);
    s.safe = safe;
    if (s.viewCount > 0) s.role = safe ? StatusRole::Warning : StatusRole::Danger;
    else s.role = safe ? StatusRole::Warning : StatusRole::Success;
    return s;
}

// Rail badge: the active count, or the protection state when nothing is active.
inline std::string railBadgeText(ActiveStatus const& s) {
    if (s.viewCount > 0) return std::to_string(std::min<std::size_t>(99, s.viewCount));
    return s.safe ? "SAFE" : "OK";
}

// Telemetry strip: short word, never a count, so it stays readable at 10px.
inline char const* telemetryText(ActiveStatus const& s) {
    if (s.viewCount > 0) return s.safe ? "Safe" : "Mod";
    return s.safe ? "Safe" : "Live";
}

// --- Active Modules sheet rows ---------------------------------------------

struct ModuleEntry {
    std::string key;
    std::string label;
};

// `activeKeys` is exactly what Config::getActiveCheatKeys() returns; the catalogue
// only contributes the prettier label. A key that is active but not in the
// catalogue still gets a row, so the list can never be shorter than the state.
inline std::vector<ModuleEntry> resolveActiveModules(
    std::vector<std::pair<std::string, std::string>> const& activeKeys,
    std::vector<std::pair<std::string, std::string>> const& catalog) {
    std::vector<ModuleEntry> out;
    out.reserve(activeKeys.size());
    for (auto const& [key, displayName] : activeKeys) {
        std::string label = displayName;
        for (auto const& [catKey, catLabel] : catalog) {
            if (catKey == key) {
                label = catLabel;
                break;
            }
        }
        out.push_back({key, label});
    }
    return out;
}

// --- Sheet geometry --------------------------------------------------------

struct SheetLayout {
    bool showDisableAll = false;
    float bottomBar = 0.0f;
    float bodyW = 0.0f;
    float bodyH = 0.0f;
    float scrollY = 0.0f;
};

// kind: 1 = search, 2 = theme, 3 = profiles, 4 = active modules.
// The action bar exists only on the Active Modules sheet and only while something
// is active, otherwise it would offer to disable nothing. Measured prototype body:
// 47 .. 409 from the panel top, action button 36 tall sitting 13 above the bottom.
inline SheetLayout computeSheetLayout(int kind, float panelW, float panelH, bool hasActive) {
    SheetLayout l;
    l.showDisableAll = (kind == 4) && hasActive;
    l.bodyW = panelW - layout::kSheetBodyInsetX * 2.0f;
    l.bottomBar = l.showDisableAll
        ? (layout::kSheetActionBottom + layout::kSheetActionH)
        : layout::kSheetBodyBottom;
    l.scrollY = l.bottomBar;
    l.bodyH = panelH - layout::kSheetBodyTop - l.bottomBar;
    return l;
}

// X of every telemetry item, from the measured prototype rule: the strip pads 12,
// the state text starts at 23 (6px dot + 5px gap) and every following item is
// `gap` (12) after the previous item's real text width. Feeding it the widths the
// DOM measured reproduces 23 / 60.2 / 116.3 / 172.4 exactly.
inline std::vector<float> telemetrySlots(std::vector<float> const& textWidths) {
    std::vector<float> slots;
    slots.reserve(textWidths.size());
    float x = layout::kTelemetryLead;
    for (float w : textWidths) {
        slots.push_back(x);
        x += w + layout::kTelemetryGap;
    }
    return slots;
}

// --- Rail geometry ---------------------------------------------------------

struct RailLayout {
    float regionTop = 0.0f;
    float regionBot = 0.0f;
    float pitch = 0.0f;
    float itemH = 0.0f;
};

// Nine sections must fit between the brand tile and the status badge without the
// last one sliding underneath it: the badge is 36 tall at y = 9, so the region
// floor keeps `badgeClearance()` design units clear.
inline constexpr float badgeClearance() {
    return layout::kRailRegionBot - (layout::kRailBadgeY + layout::kRailBadgeH);
}

// The prototype scrolls its rail (9 x 44 does not fit in the visible 309 units),
// the shell deliberately compresses instead, so this returns the compressed pitch
// while the tests pin the "never under the badge" invariant.
inline RailLayout computeRailLayout(float brandY, int count) {
    RailLayout r;
    r.regionTop = brandY - 7.0f;
    r.regionBot = layout::kRailRegionBot;
    float regionH = std::max(1.0f, r.regionTop - r.regionBot);
    r.pitch = count > 0 ? regionH / static_cast<float>(count) : regionH;
    r.itemH = std::clamp(r.pitch - 2.0f, 28.0f, 36.0f);
    return r;
}

// --- Floating ball ---------------------------------------------------------

// The ball must never be drawn over the shell, and must come back on every close
// path. `shellHidden` is a hard override that survives the popup ordering (the
// shell hands the ball back before the popup reports itself closed).
inline bool floatingBallVisible(bool inContext, bool popupOpen, bool shellHidden) {
    return inContext && !popupOpen && !shellHidden;
}

} // namespace axis::ui::model
