#pragma once

#include <string>

// ============================================================================
// Axis Mobile 1.1 — Android landscape shell (prototype-driven UI)
// ----------------------------------------------------------------------------
// Layout: flat #050506 stage, slim left navigation rail (9 sections), compact
// topbar, two-column scrollable card grid, bottom telemetry bar and slide-over
// sheets (search / theme / profiles / active modules).
//
// The shell lives in MobileShell.cpp, everything else (floating ball, macro
// studio, rich option popups, frame stepper overlay) stays in MobileUI.cpp.
// ============================================================================

#include <Geode/Geode.hpp>

namespace axis::ui {

// Opens the rich per-hack options popup owned by MobileUI.cpp (no-op when the
// key has no dedicated options panel).
void openHackOptionsPopup(std::string const& key, std::string const& title);

// Lifecycle of the new mobile shell popup.
void openMobileShell();
void closeMobileShell();
bool isMobileShellOpen();

// Raw node of the currently open shell (nullptr when closed).
cocos2d::CCNode* mobileShellNode();

} // namespace axis::ui
