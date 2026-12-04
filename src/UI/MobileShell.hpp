#pragma once

#include <functional>
#include <string>

// ============================================================================
// Axis Mobile — Android landscape shell
// ----------------------------------------------------------------------------
// Layout: near-black stage, slim icon rail with the 9 sections, title bar with
// search and close, one full-width scrolling column of grouped cards, live
// status bar at the bottom and centred overlays (search / theme / profiles /
// active modules).
//
// The shell lives in MobileShell.cpp, everything else (floating ball, macro
// studio, rich option popups, frame stepper overlay) stays in MobileUI.cpp.
// ============================================================================

#include <Geode/Geode.hpp>

namespace axis::ui {

// Opens the rich per-hack options popup owned by MobileUI.cpp (no-op when the
// key has no dedicated options panel).
void openHackOptionsPopup(std::string const& key, std::string const& title);

// True when that popup exists for the key, so the shell's gear can open it instead
// of expanding the inline drawer.
bool hasHackOptionsPopup(std::string const& key);

// Numeric keyboard entry for the Speed Multiplier (0.05x .. 5.00x), applied through
// the callback the shell passes in.
void openSpeedValueEditor(std::function<void(float)> onApply);

// Lifecycle of the new mobile shell popup.
void openMobileShell();
void closeMobileShell();
bool isMobileShellOpen();

// Raw node of the currently open shell (nullptr when closed).
cocos2d::CCNode* mobileShellNode();

} // namespace axis::ui
