// Pure decision logic for the Axis mobile shell.
//
// This header is deliberately dependency-free (standard library only): the shell,
// the floating ball and the rail badge all ask these functions what to draw, and
// tests/mobile_shell_model_test.cpp compiles them on their own with a plain C++
// compiler. Nothing here may pull in a game-engine or mod-loader header, or the
// harness can no longer run outside the game.

#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace axis::ui::model {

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
// is active, otherwise it would offer to disable nothing.
inline SheetLayout computeSheetLayout(int kind, float panelW, float panelH, bool hasActive) {
    SheetLayout l;
    l.bodyW = panelW - 28.0f;
    l.showDisableAll = (kind == 4) && hasActive;
    l.bottomBar = l.showDisableAll ? 46.0f : 0.0f;
    l.bodyH = panelH - 68.0f - l.bottomBar;
    l.scrollY = 12.0f + l.bottomBar;
    return l;
}

// --- Rail geometry ---------------------------------------------------------

struct RailLayout {
    float regionTop = 0.0f;
    float regionBot = 56.0f;
    float pitch = 0.0f;
    float itemH = 0.0f;
};

// Nine sections must fit between the brand tile and the status badge without the
// last one sliding underneath it: the badge is 36 tall at y = 9, so the region
// floor of 56 keeps 11 design units of clearance.
inline RailLayout computeRailLayout(float brandY, int count) {
    RailLayout r;
    r.regionTop = brandY - 7.0f;
    r.regionBot = 56.0f;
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
