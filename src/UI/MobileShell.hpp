#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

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

// ============================================================================
// Aurora primitives — the same tokens, typography and rounded surfaces the shell
// draws with, exposed so the per-hack option popups (MobileUI.cpp) are the same
// menu instead of a second, QOL-coloured one. Everything here reads the live
// config (accent, corner radius, animation speed), so a theme change reaches the
// popups too. Sizes are design pixels, exactly like the shell's.
// ============================================================================
namespace aurora {

cocos2d::ccColor3B accent();
cocos2d::ccColor3B text();
cocos2d::ccColor3B textDim();
cocos2d::ccColor3B textMuted();
cocos2d::ccColor3B border();
cocos2d::ccColor3B borderStrong();
cocos2d::ccColor3B borderSubtle();
cocos2d::ccColor3B bg();
cocos2d::ccColor3B bgElevated();
cocos2d::ccColor3B card();
cocos2d::ccColor3B drawer();
cocos2d::ccColor3B sheet();
cocos2d::ccColor3B success();
cocos2d::ccColor3B danger();
cocos2d::ccColor3B warning();

cocos2d::ccColor3B blend(cocos2d::ccColor3B a, cocos2d::ccColor3B b, float t);

float cornerRadius();
float cornerRadiusSm();
float animMult();
float designScale();

// Inter / JetBrains Mono label. weight: 0 Regular, 1 Medium, 2 SemiBold, 3 Bold,
// 4 Mono Medium, 5 Mono Bold. maxWidth shrinks the label to fit (0 = no limit).
cocos2d::CCLabelBMFont* label(std::string const& text, int weight, float px,
                              cocos2d::ccColor3B col, float maxWidth = 0.0f);

// Same typography, word-wrapped to `width` (used by the description panels).
cocos2d::CCLabelBMFont* labelWrapped(std::string const& text, int weight, float px,
                                     cocos2d::ccColor3B col, float width);

// Rounded surface with a crisp 1-unit border drawn as its own polygon.
cocos2d::CCNode* box(float w, float h, float radius,
                     cocos2d::ccColor3B fill, GLubyte fillAlpha = 255,
                     cocos2d::ccColor3B borderCol = {0, 0, 0}, GLubyte borderAlpha = 0,
                     float borderW = 1.0f);
cocos2d::CCDrawNode* circle(float diameter, cocos2d::ccColor3B col, GLubyte alpha = 255);

// The shell's top-centre toast pill (opaque capsule, status dot, Inter label),
// composed once so the shell and the option popup draw exactly the same toast. The
// content size is set; the caller positions and animates it.
cocos2d::CCNode* toast(std::string const& text, cocos2d::ccColor3B dotColor,
                       float maxTextWidth = 440.0f);

// Small red "CHEAT" pill. Shown on every hack registered as a cheat, always —
// including while the hack is off — so it is recognisable before it trips Auto Safe
// Mode. Replaces the old red naming convention.
cocos2d::CCNode* cheatBadge();

// A 52 x 26 ON/OFF pill. It exists because the drawn switch is invisible in two
// contexts the label path already handles correctly (the option sheets and the
// favourites list): a box and a label always render there, so the state is legible
// and the tap target is explicit.
cocos2d::CCNode* statePill(float w, float h, bool on);

// The shell's 44 x 25 tactile switch, reused by the option popups so they do not
// fall back to the stock GD toggler artwork.
class Switch : public cocos2d::CCNode {
public:
    static Switch* create();
    void setOn(bool on, bool animated);
    bool isOn() const { return m_on; }

protected:
    cocos2d::CCNode* m_track = nullptr;
    cocos2d::CCDrawNode* m_knob = nullptr;
    bool m_on = false;
    bool initSwitch();
};

} // namespace aurora


// Opens the rich per-hack options popup owned by MobileUI.cpp (no-op when the
// key has no dedicated options panel).
void openHackOptionsPopup(std::string const& key, std::string const& title);

// The same one-line description the options popups show, exposed so the star and
// info chips outside them (favourites rows) explain the hack instead of guessing.
std::string hackDescription(std::string const& key, std::string const& label);

// Opens the small info dialog for a hack from any surface (favourites rows).
void openHackInfoPopup(std::string const& key, std::string const& title);

// Modal confirmation in the shell's own chrome. Used by every destructive action the
// mobile menu offers (reset all, reset a hack's settings), so a mistap never wipes a
// configuration silently.
bool openConfirmPopup(std::string const& title, std::string const& message,
                      std::string const& confirmText, std::function<void()> onConfirm);

// Applies a hack toggle from an options popup through the shell's own mutator, so
// the Auto Safe Mode warning follows the same one-per-streak rule as the shell rows.
void applyHackToggle(std::string const& key, bool value);

// Re-applies the side effects of a bulk config change: the fast cache, the CBF hook
// settings and the floating button's visibility. Cancel and a reset write several keys
// without going through applyBool, so without this the config said one thing while the
// game still ran the old hooks (a cancelled Click Between Frames toggle kept its hooks
// on until the next change, and turning the floating button off in a reset left it up).
void resyncHackSideEffects();

// Refreshes the shell once after an options popup closes: one pass covers toggles
// (applyHackToggle) as well as sliders and cycles that write config directly.
void refreshAfterOptionsPopup();

// Shows a toast inside the open hack-options popup (returns false when none is
// open), so a message posted while that popup covers the shell stays visible.
bool showOptionsToast(std::string const& text, cocos2d::ccColor3B color);

// True when that popup exists for the key, so the shell's gear can open it instead
// of expanding the inline drawer.
bool hasHackOptionsPopup(std::string const& key);

// The HUD labels the shell exposes in its dedicated Labels section, in display
// order, as {label, config key} pairs. Implemented in MobileUI.cpp next to the
// label popup registry so both surfaces can never disagree.
std::vector<std::pair<std::string, std::string>> hudLabelEntries();

// Numeric keyboard entry for the Speed Multiplier (0.01x .. 100x, the range the
// speedhack cache accepts), applied through the callback the shell passes in.
void openSpeedValueEditor(std::function<void(float)> onApply);

// Numeric keyboard entry for the Physics TPS target. Unlike the slider it accepts
// any tick rate in 60..100000, matching the widened physics cache instead of
// snapping the user to the old 60..3600 presets.
void openTpsValueEditor(std::function<void(int)> onApply);

// Lifecycle of the new mobile shell popup.
void openMobileShell();
void closeMobileShell();
bool isMobileShellOpen();

// Raw node of the currently open shell (nullptr when closed).
cocos2d::CCNode* mobileShellNode();

} // namespace axis::ui
