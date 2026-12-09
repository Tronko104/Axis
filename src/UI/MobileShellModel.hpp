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
#include <cctype>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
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

// Touch priorities inside the search sheet. Lower numbers are dispatched first. GD
// registers its text input at -500 with swallow enabled, ahead of every CCMenu, and its
// hit test is written for an unscaled node: on the shell's scaled stage a search field
// that keeps that priority eats every tap that lands outside its own box, which is why
// the switch of a result row did nothing. Both sides are therefore pinned: the sheet's
// menus sit ahead of the field, the field is pushed behind them as well, and the modal
// dismiss gate stays ahead of everything. The result switches also get an explicit hit
// layer that sits ahead of every other handler in the sheet (scroll layer included), so
// a tap on a switch never depends on which handler the popup let through.
inline constexpr int kSheetDismissTouchPriority = -1000;
inline constexpr int kSheetHitTouchPriority = -700;
inline constexpr int kSheetMenuTouchPriority = -600;
inline constexpr int kSheetInputTouchPriority = 0;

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
    // Safe Mode alone is protection, so it stays green. Safe Mode *with* a cheat on is
    // the one state that is neither clean nor an alarm: the badge, the telemetry dot and
    // the label under the rail turn orange, because progress is protected but a cheat
    // is still running.
    if (safe && s.viewCount > 0) s.role = StatusRole::Warning;
    else if (safe) s.role = StatusRole::Success;
    else if (s.viewCount > 0) s.role = StatusRole::Danger;
    else s.role = StatusRole::Success;
    return s;
}

// Auto Safe Mode warns once per cheat streak: the first flagged hack of a streak
// (one that started with no flagged hacks active) always warns, later toggles in the
// same streak stay silent, and disabling every cheat re-arms it.
inline bool shouldWarnAutoSafe(bool startedClean, bool alreadyWarned) {
    return startedClean || !alreadyWarned;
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

// --- Search ----------------------------------------------------------------
// The matcher the search sheet ranks with. It replaced a subsequence scan over the
// concatenated "label desc section key": that matched almost any module, so the old
// 22-row cap filled with unrelated entries and the searched hack never showed up.

inline std::string searchNormalise(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    bool pendingSpace = false;
    for (unsigned char c : in) {
        if (std::isalnum(c)) {
            if (pendingSpace && !out.empty()) out.push_back(' ');
            pendingSpace = false;
            out.push_back(static_cast<char>(std::tolower(c)));
        } else {
            pendingSpace = true;
        }
    }
    return out;
}

inline std::vector<std::string> searchTokens(std::string const& normalised) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : normalised) {
        if (c == ' ') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

inline std::string searchCompact(std::string const& normalised) {
    std::string out;
    out.reserve(normalised.size());
    for (char c : normalised) if (c != ' ') out.push_back(c);
    return out;
}

// Every query token must match somewhere; the score only decides the order, so the
// exact hit is on top instead of 20 modules that share a letter.
inline int searchRank(std::string_view query, std::string_view label, std::string_view desc,
                      std::string_view section, std::string_view key) {
    std::string const q = searchNormalise(query);
    if (q.empty()) return 1;
    std::string const lab = searchNormalise(label);
    std::string const det = searchNormalise(desc);
    std::string const sec = searchNormalise(section);
    std::string const ky = searchNormalise(key);
    std::string const labC = searchCompact(lab);
    std::string const kyC = searchCompact(ky);
    std::string const qC = searchCompact(q);
    int score = 0;
    for (auto const& token : searchTokens(q)) {
        int best = 0;
        if (lab.rfind(token, 0) == 0) best = 120;
        else if (lab.find(token) != std::string::npos) best = 90;
        else if (labC.find(token) != std::string::npos) best = 70;
        else if (det.find(token) != std::string::npos) best = 40;
        else if (ky.find(token) != std::string::npos || kyC.find(token) != std::string::npos) best = 30;
        else if (sec.find(token) != std::string::npos) best = 20;
        else return 0;
        score += best;
    }
    // Whole-label hits first ("noclip" beats "Noclip Accuracy HUD" only by a little,
    // but "speedhack" beats "Speedhack Speed" clearly).
    if (lab == q || labC == qC) score += 300;
    return score;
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

// ===========================================================================
// Composite rects
// ===========================================================================
// The functions above give the numbers; these compose them into the actual rects
// the shell places its controls at, so a native layout pass (no GPU, no game) can
// be compared control-by-control with the rects measured on the prototype.

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

// Two axes-aligned rects share area. Used to prove that a row's decorations (pill,
// star, gear) never sit on top of each other, which is not visible without a renderer.
inline bool rectsOverlap(Rect const& a, Rect const& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w &&
           a.y < b.y + b.h && b.y < a.y + a.h;
}

// Column stacking: a child added at `topOffset` from the container top ends up with
// this bottom edge once the stack is flipped to Cocos' bottom-left origin. Both the
// shell's Column and the sheet rects below use it.
inline float stackedBottomFromTop(float containerH, float topOffset, float itemH) {
    return containerH - topOffset - itemH;
}

// --- Hack-options popup (MobileUI.cpp) -------------------------------------
// The per-hack settings sheet is authored in the same 840 x 430 design space as the
// shell: a 660 x 372 panel whose scroll body is 636 x 268 at 12 units of inset, above
// a pinned 36-unit Cancel/Save footer. The
// geometry below is the only place its row surfaces, its switch and its close chip are
// computed. It used to be derived from the row host's content size and anchor point,
// and neither is trustworthy in Cocos: a CCMenu reports the window size as its content
// size, and CCMenu::initWithArray calls ignoreAnchorPointForPosition(true), so a menu
// is placed by its bottom-left corner whatever its anchor says. That is how the row
// highlights drifted a whole row-width to the right (leaving only the accent crescents
// at the sheet's clip edge) and why the close chip left the panel. Keep those nodes on
// these rects, added to a plain CCNode host.
namespace popup {

inline constexpr float kSheetW = 660.0f;
inline constexpr float kSheetH = 372.0f;
inline constexpr float kBodyW = 636.0f;
inline constexpr float kBodyH = 268.0f;
inline constexpr float kBodyBottom = 54.0f;
inline constexpr float kHeadH = 44.0f;

// The footer is pinned below the scrolling body: Cancel on the left, Save on the
// right. It replaces the single full-width Reset row that spent as much height as
// two real actions and pushed the sheet's exit into the scroll.
inline constexpr float kFooterH = 36.0f;
inline constexpr float kFooterGap = 8.0f;
inline constexpr float kFooterBottom = 10.0f;

inline constexpr float kToggleRowH = 42.0f;
inline constexpr float kSwitchScale = 0.92f;
// The switch's drawn right edge sits 11 units inside the row, like the shell's rows.
inline constexpr float kSwitchRight = layout::kSheetRowSwitchRight;

// The header's single action chip at the top-right. It used to be the X; now it is
// the star that pins the hack itself, because the footer owns closing.
inline constexpr float kHeaderChipSize = 30.0f;
inline constexpr float kHeaderChipRight = 29.0f;
inline constexpr float kHeaderChipTop = 22.0f;

// The row surface starts at the row's origin and is exactly as wide as the row.
inline Rect rowSurface(float width, float height) {
    return {0.0f, 0.0f, std::max(1.0f, width), std::max(1.0f, height)};
}

// The 44 x 25 switch, scaled like the shell's, inset from the row's right edge and
// vertically centred. `width`/`height` are the row's own size.
inline Rect rowSwitch(float width, float height) {
    float w = layout::kSwitchW * kSwitchScale;
    float h = layout::kSwitchH * kSwitchScale;
    return {std::max(0.0f, width - kSwitchRight - w),
            std::max(0.0f, (height - h) * 0.5f), w, h};
}

// The switch's tap target: the drawn capsule plus 6 units sideways and 5 above and
// below, clamped inside the row so it can never reach the row above or below.
inline Rect rowSwitchHit(float width, float height) {
    Rect s = rowSwitch(width, height);
    float x = std::max(0.0f, s.x - 6.0f);
    float y = std::max(0.0f, s.y - 5.0f);
    return {x, y,
            std::min(std::max(1.0f, width) - x, s.w + 12.0f),
            std::min(std::max(1.0f, height) - y, s.h + 10.0f)};
}

// The 28 x 28 chip a row's star or gear glyph is drawn in, centred on `centreX`.
inline Rect rowChip(float centreX, float rowH) {
    return {centreX - 14.0f, (rowH - 28.0f) * 0.5f, 28.0f, 28.0f};
}

// The header action chip, 29 units from the right edge and 22 below the top edge.
inline Rect headerChip(float sheetW = kSheetW, float sheetH = kSheetH) {
    return {std::max(0.0f, sheetW - kHeaderChipRight - kHeaderChipSize),
            std::max(0.0f, sheetH - kHeaderChipTop - kHeaderChipSize),
            kHeaderChipSize, kHeaderChipSize};
}

// The pinned footer strip and its two half-width buttons (0 = Cancel, 1 = Save).
inline Rect footer(float sheetW = kSheetW, float sheetH = kSheetH) {
    (void)sheetH;
    float inset = std::max(0.0f, (sheetW - kBodyW) * 0.5f);
    return {inset, kFooterBottom, kBodyW, kFooterH};
}

inline Rect footerButton(int index, float sheetW = kSheetW, float sheetH = kSheetH) {
    auto strip = footer(sheetW, sheetH);
    float w = (kBodyW - kFooterGap) * 0.5f;
    return {strip.x + static_cast<float>(index) * (w + kFooterGap), strip.y, w, strip.h};
}

} // namespace popup

// Stage / window geometry: the 840 x 430 stage carries a centred 808 x 410 window
// root at (16, 10); the rail and telemetry live in window coordinates.
inline constexpr float kWindowW = 808.0f;
inline constexpr float kWindowH = 410.0f;
inline constexpr float kWindowOriginX = 16.0f;
inline constexpr float kWindowOriginY = 10.0f;
inline constexpr float kTelemetryW = 735.0f; // mainAreaW() - 1
// .telemetry-bar padding-left and the dot + gap that shift the label inside its block.
inline constexpr float kTelemetryBarPad = 12.0f;
inline constexpr float kTelemetryBlockInset = layout::kTelemetryLead - kTelemetryBarPad;

// Sheet: stage-absolute rects (the sheet lives in the 840 x 430 stage).
inline constexpr float kSheetBorder = 1.0f;
inline constexpr float kSheetRowInsetX = 14.0f; // row inset inside the body container
inline constexpr float kSheetBodyPadTop = 12.0f;

struct SheetRects {
    Rect panel, head, close, body, content, action;
    std::vector<Rect> rows;
    bool hasAction = false;
};

inline SheetRects layoutSheet(int kind, std::size_t rowCount, bool hasActive,
                              float panelW = layout::kPanelW, float panelH = layout::kPanelH,
                              float originX = layout::kPanelX, float originY = layout::kPanelY) {
    SheetRects r;
    auto lay = computeSheetLayout(kind, panelW, panelH, hasActive);
    r.panel = {originX, originY, panelW, panelH};
    r.head = {originX + kSheetBorder, originY + panelH - layout::kSheetHeadH - kSheetBorder,
              panelW - 2.0f * kSheetBorder, layout::kSheetHeadH};
    r.close = {originX + panelW - layout::kSheetCloseCenterFromRight - layout::kSheetCloseSize * 0.5f,
               originY + panelH - 23.0f - layout::kSheetCloseSize * 0.5f,
               layout::kSheetCloseSize, layout::kSheetCloseSize};
    r.body = {originX + kSheetBorder, originY + lay.scrollY,
              panelW - 2.0f * kSheetBorder, lay.bodyH};
    r.content = {r.body.x + kSheetRowInsetX, r.body.y,
                 r.body.w - 2.0f * kSheetRowInsetX, r.body.h};
    r.hasAction = lay.showDisableAll;
    if (r.hasAction) {
        r.action = {r.content.x, originY + layout::kSheetActionBottom,
                    r.content.w, layout::kSheetActionH};
    }
    r.rows.reserve(rowCount);
    for (std::size_t i = 0; i < rowCount; ++i) {
        float topOffset = kSheetBodyPadTop +
                          static_cast<float>(i) * (layout::kSheetRowH + layout::kSheetRowGap);
        float bottom = r.content.y +
                       stackedBottomFromTop(r.content.h, topOffset, layout::kSheetRowH);
        r.rows.push_back({r.content.x, bottom, r.content.w, layout::kSheetRowH});
    }
    return r;
}

// Rail: window-relative rects (the rail is a child of the 808 x 410 window root).
inline constexpr float kRailItemW = 60.0f;
inline constexpr float kRailItemX = 6.0f;

struct RailRects {
    Rect logo, badge;
    std::vector<Rect> items;
    float clearance = 0.0f;
};

inline RailRects layoutRail(float brandY, int count, float originX, float originY) {
    RailRects r;
    auto l = computeRailLayout(brandY, count);
    r.logo = {originX + (layout::kRailW - layout::kRailLogoW) * 0.5f, originY + brandY,
              layout::kRailLogoW, layout::kRailLogoH};
    r.badge = {originX + layout::kRailBadgeX, originY + layout::kRailBadgeY,
               layout::kRailBadgeW, layout::kRailBadgeH};
    r.items.reserve(static_cast<std::size_t>(std::max(0, count)));
    for (int i = 0; i < count; ++i) {
        float y = l.regionTop - static_cast<float>(i + 1) * l.pitch + (l.pitch - l.itemH) * 0.5f;
        r.items.push_back({originX + kRailItemX, originY + y, kRailItemW, l.itemH});
    }
    r.clearance = (originY + l.regionBot) - (r.badge.y + r.badge.h);
    return r;
}

// Telemetry: the bar plus one rect per item, cut from the measured slot rule.
struct TelemetryRects {
    Rect bar;
    std::vector<Rect> items;
};

inline TelemetryRects layoutTelemetry(float barX, float barY, float barW,
                                      std::vector<float> const& textWidths) {
    TelemetryRects r;
    r.bar = {barX, barY, barW, layout::kTelemetryH};
    auto slots = telemetrySlots(textWidths);
    r.items.reserve(slots.size());
    for (std::size_t i = 0; i < slots.size(); ++i) {
        r.items.push_back({barX + slots[i], barY, textWidths[i], layout::kTelemetryH});
    }
    return r;
}

// ===========================================================================
// Floating Axis button (FAB)
// ===========================================================================
// Design geometry of the overlay ball, in design units with a centre origin (the
// same convention MobileUI.cpp draws with). The prototype puts a 52 x 52 squircle
// at (16, 180) from the top-left of the 840 x 430 stage, clamps its top-left to
// [12, 840 - 52 - 12] x [12, 430 - 52 - 12] and snaps it to x = 12 or x = 776.
inline constexpr float kFabSize = 52.0f;
inline constexpr float kFabSizeMin = 40.0f;
inline constexpr float kFabSizeMax = 68.0f;
inline constexpr float kFabEdgePad = 12.0f;
inline constexpr float kFabDefaultLeft = 16.0f;
inline constexpr float kFabDefaultTop = 180.0f;
// Status dot: measured 11 x 11 (radius 5.5) at (58.5, 178.5) on the stage, i.e. its
// centre sits 4 design units inside the squircle's top-right corner, and its 2 unit
// ring is drawn inside that 11 unit box.
inline constexpr float kFabDotInset = 4.0f;
inline constexpr float kFabDotRadius = 5.5f;
inline constexpr float kFabDotRing = 2.0f;

struct Point {
    float x = 0.0f;
    float y = 0.0f;
};

struct FabDot {
    Point offset; // from the squircle centre, design units
    float radius = kFabDotRadius;
    float ring = kFabDotRing;
};

struct FabLayout {
    float size = kFabSize;
    Rect rect;          // bottom-left squircle rect, design units (y grows upwards)
    Point center;
    Point defaultCenter;
    Point minCenter, maxCenter; // drag clamp bounds for the centre
    float snapLeftCenterX = 0.0f, snapRightCenterX = 0.0f;
    FabDot dot;
};

inline float fabDesignSize(float configured) {
    return std::clamp(configured, kFabSizeMin, kFabSizeMax);
}

inline FabDot fabDotGeometry(float size) {
    float half = size * 0.5f;
    return {{half - kFabDotInset, half - kFabDotInset}, kFabDotRadius, kFabDotRing};
}

// screenW/screenH in design units; centreX/centreY < 0 means "use the default".
inline FabLayout layoutFab(float screenW, float screenH, float size = kFabSize,
                           float centreX = -1.0f, float centreY = -1.0f) {
    FabLayout r;
    r.size = fabDesignSize(size);
    float half = r.size * 0.5f;
    r.defaultCenter = {kFabDefaultLeft + half, screenH - kFabDefaultTop - half};
    float reach = half + kFabEdgePad;
    r.minCenter = {reach, reach};
    r.maxCenter = {std::max(reach, screenW - reach), std::max(reach, screenH - reach)};
    r.center = {centreX >= 0.0f ? centreX : r.defaultCenter.x,
                centreY >= 0.0f ? centreY : r.defaultCenter.y};
    r.center.x = std::clamp(r.center.x, r.minCenter.x, r.maxCenter.x);
    r.center.y = std::clamp(r.center.y, r.minCenter.y, r.maxCenter.y);
    r.rect = {r.center.x - half, r.center.y - half, r.size, r.size};
    r.snapLeftCenterX = kFabEdgePad + half;
    r.snapRightCenterX = screenW - kFabEdgePad - half;
    r.dot = fabDotGeometry(r.size);
    return r;
}

// --- The same geometry composed at the shell's runtime scale ---------------
// The shell scales the whole 840 x 430 design stage by
// min(winWidth / 840, winHeight / 430), clamped to 0.30 .. 4.0. The rects below are
// what the nodes end up with in screen pixels (the units Cocos positions in), so the
// multiplication itself is testable without a device.
inline constexpr float kDesignW = 840.0f;
inline constexpr float kDesignH = 430.0f;
inline constexpr float kScaleMin = 0.30f;
inline constexpr float kScaleMax = 4.0f;

// Parse/format helpers for the shell's search history, kept here (standard library only)
// so the list is testable without a renderer. History is newest-first, '|' separated.
inline std::vector<std::string> parseSearchHistory(std::string const& raw) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= raw.size()) {
        size_t sep = raw.find('|', start);
        std::string item = raw.substr(start, sep == std::string::npos ? std::string::npos : sep - start);
        if (!item.empty()) out.push_back(item);
        if (sep == std::string::npos) break;
        start = sep + 1;
    }
    return out;
}

// Adds a query to a history string, newest first, de-duplicated (case-insensitive),
// capped at `limit` entries. Anything shorter than two characters is ignored.
inline std::string pushSearchHistory(std::string const& raw, std::string const& query, size_t limit = 4) {
    std::string q = query;
    while (!q.empty() && q.front() == ' ') q.erase(q.begin());
    while (!q.empty() && q.back() == ' ') q.pop_back();
    if (q.size() < 2) return raw;

    std::vector<std::string> items;
    std::string lowerQ = q;
    for (auto& c : lowerQ) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (auto const& item : parseSearchHistory(raw)) {
        std::string lower = item;
        for (auto& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (lower == lowerQ) continue;
        items.push_back(item);
        if (items.size() + 1 >= limit) break;
    }
    items.insert(items.begin(), q);
    std::string out;
    for (size_t i = 0; i < items.size() && i < limit; ++i) {
        if (i) out += '|';
        out += items[i];
    }
    return out;
}

inline float designScaleFor(float winW, float winH) {
    float s = std::min(winW / kDesignW, winH / kDesignH);
    return std::clamp(s, kScaleMin, kScaleMax);
}

struct FabScreenLayout {
    float designScale = 1.0f;
    float size = kFabSize; // design units, the configured size before scaling
    float pxSize = 0.0f;
    Point center;          // screen pixels
    Rect rect;             // squircle, screen pixels, y grows upwards
    Rect dotRect;          // status dot box, screen pixels
    Point dotOffset;       // from the squircle centre, screen pixels
    float dotRadius = 0.0f;
    float dotRing = 0.0f;
    float snapLeftCenterX = 0.0f, snapRightCenterX = 0.0f; // screen pixels
};

// winW/winH and centreX/centreY are screen pixels (centre < 0 means "default").
inline FabScreenLayout layoutFabScreen(float winW, float winH, float size = kFabSize,
                                       float centreX = -1.0f, float centreY = -1.0f) {
    float ds = designScaleFor(winW, winH);
    auto d = layoutFab(winW / ds, winH / ds, size,
                       centreX >= 0.0f ? centreX / ds : -1.0f,
                       centreY >= 0.0f ? centreY / ds : -1.0f);

    FabScreenLayout r;
    r.designScale = ds;
    r.size = d.size;
    r.pxSize = d.size * ds;
    r.center = {d.center.x * ds, d.center.y * ds};
    r.rect = {r.center.x - r.pxSize * 0.5f, r.center.y - r.pxSize * 0.5f, r.pxSize, r.pxSize};
    r.dotOffset = {d.dot.offset.x * ds, d.dot.offset.y * ds};
    r.dotRadius = d.dot.radius * ds;
    r.dotRing = d.dot.ring * ds;
    r.dotRect = {r.center.x + r.dotOffset.x - r.dotRadius,
                 r.center.y + r.dotOffset.y - r.dotRadius,
                 r.dotRadius * 2.0f, r.dotRadius * 2.0f};
    r.snapLeftCenterX = d.snapLeftCenterX * ds;
    r.snapRightCenterX = d.snapRightCenterX * ds;
    return r;
}

// ---- inertial scrolling ---------------------------------------------------
// The numbers behind the fling in ScrollFling.cpp: how fast a drag has to be to coast
// at all, how far it travels, and how long the ease-out runs. Kept here (standard
// library only) so the behaviour is covered by the headless tests.
inline bool flingWorthIt(float velocity) {
    return std::abs(velocity) >= 120.0f;
}

inline float flingTarget(float y, float velocity, float minY, float maxY) {
    // 0.18 is the coast distance per unit of velocity: a 2400 pt/s flick travels about
    // 430 points, a slow 300 pt/s drag about 54.
    float const lo = std::min(minY, maxY);
    float const hi = std::max(minY, maxY);
    return std::clamp(y + velocity * 0.18f, lo, hi);
}

inline float flingDuration(float velocity) {
    return std::clamp(0.18f + std::fabs(velocity) * 0.00025f, 0.18f, 0.55f);
}

} // namespace axis::ui::model
