#!/usr/bin/env python3
"""Executable contract checks for the mobile shell wiring.

The pure model tests (tests/mobile_shell_model_test.cpp) prove the decisions are
right; this file proves the shell actually asks those decisions and that every
lifecycle path keeps its promise. It is deliberately static (the shell cannot be
compiled without Geode), so it reads the sources and fails loudly when a future
edit re-inlines the magic numbers, re-adds a stale-source list, or forgets to give
the floating ball back.

Run: python3 tests/source_contract_test.py
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SHELL = ROOT / "src/UI/MobileShell.cpp"
MOBILE_UI = ROOT / "src/UI/MobileUI.cpp"
MODEL = ROOT / "src/UI/MobileShellModel.hpp"
CONFIG = ROOT / "src/Core/Config.cpp"
STATUS_HUD = ROOT / "src/Hacks/EPL/StatusHUD.cpp"
LEVEL_HACKS = ROOT / "src/Hacks/LevelAndReplay.cpp"

failures: list[str] = []
checks = 0


def read(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def check(ok: bool, message: str) -> None:
    global checks
    checks += 1
    if not ok:
        failures.append(message)


def body_of(src: str, marker: str) -> str | None:
    """Brace-matched body of the first definition containing `marker`."""
    start = src.find(marker)
    if start < 0:
        return None
    brace = src.find("{", start)
    if brace < 0:
        return None
    depth = 0
    for i in range(brace, len(src)):
        c = src[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                return src[brace : i + 1]
    return None


def main() -> int:
    shell = read(SHELL)
    mobile_ui = read(MOBILE_UI)
    ui = mobile_ui
    model = read(MODEL)
    config = read(CONFIG)
    status_hud = read(STATUS_HUD)
    level_hacks = read(LEVEL_HACKS)

    # --- model stays testable -------------------------------------------
    for banned in ("cocos2d", "Geode/"):
        check(banned not in model, f"MobileShellModel.hpp must stay dependency-free, found '{banned}'")

    # --- the shell asks the model instead of re-inlining it -------------
    build_rail = body_of(shell, "void MobileShell::buildRail()")
    check(build_rail is not None, "MobileShell::buildRail not found")
    check(build_rail is not None and "computeRailLayout(" in build_rail,
          "buildRail must use computeRailLayout() for the 9-section pitch")

    open_sheet = body_of(shell, "void MobileShell::openSheet(int kind)")
    check(open_sheet is not None, "MobileShell::openSheet not found")
    check(open_sheet is not None and "layoutSheet(" in open_sheet,
          "openSheet must use layoutSheet(), the composite geometry the rect test checks")
    check(open_sheet is not None and "sheetRects.close." in open_sheet,
          "the close button must take its rect from layoutSheet()")
    check(open_sheet is not None and "sheetRects.action." in open_sheet,
          "the Disable All button must take its rect from layoutSheet()")
    # The rail and the telemetry bar must not re-inline their measured rects.
    shell = read(SHELL)
    check("railRects.badge" in shell and "railRects.logo" in shell,
          "the rail badge and logo must take their rects from layoutRail()")
    check("model::layoutTelemetry(" in shell,
          "the telemetry labels must take their slots from layoutTelemetry()")
    check("model::stackedBottomFromTop(" in shell,
          "flipStack must use the shared stacking rule")
    mobile_ui = read(MOBILE_UI)
    check("model::layoutFabScreen(" in mobile_ui,
          "the FAB default position, drag clamp, snap targets and dot must come from layoutFabScreen()")
    check("model::designScaleFor(" in mobile_ui,
          "protoDesignScale must be the model's designScaleFor, not a second copy of the formula")
    check("win.width / 840.0f" not in mobile_ui,
          "the design scale formula must not be re-inlined in the shell")
    check("model::layoutFab(" not in mobile_ui,
          "the shell must compose the FAB at the runtime scale, not in design units")
    check("model::fabDesignSize(" in mobile_ui,
          "the FAB size clamp must come from fabDesignSize()")
    check("12.0f * protoDesignScale()" not in mobile_ui,
          "the FAB must not re-inline the 12 unit edge pad")
    check("kSheetBodyPadTop" in shell,
          "fillActive must pad the first row by kSheetBodyPadTop, like the prototype")
    check(open_sheet is not None and "panelH - 68.0f" not in open_sheet,
          "openSheet must not re-inline the sheet body height")
    # Rebuilding the sheet while it is open must not replay the slide-in.
    check(open_sheet is not None and "bool reopening = (m_sheetKind == kind);" in open_sheet,
          "openSheet must detect a rebuild of the same sheet")
    check(open_sheet is not None and "if (reopening)" in open_sheet,
          "a rebuilt sheet must stay in place instead of sliding in again")

    fill_active = body_of(shell, "void MobileShell::fillActive(")
    check(fill_active is not None, "MobileShell::fillActive not found")
    if fill_active:
        check("getActiveCheatKeys(" in fill_active,
              "fillActive must read Config::getActiveCheatKeys(), the same source as the badge")
        check("resolveActiveModules(" in fill_active,
              "fillActive must resolve rows through resolveActiveModules()")
        # The row list must not re-derive the active set: that is what made the old
        # sheet list two modules while the badge counted four.
        for banned in ("getBool(e.key", "getBool(key",
                       "if (!Config::get().isKeyFlaggedByRuleset",
                       "if (Config::get().isKeyFlaggedByRuleset"):
            check(banned not in fill_active,
                  f"fillActive must not filter the list with '{banned}'; the active set comes "
                  "from Config::getActiveCheatKeys() only")
        # The sheet must not use the old red-name convention: a registered cheat
        # carries the always-visible CHEAT tag, in every state.
        check("isRegisteredCheatKey(mod.key)" in fill_active and
              "aurora::cheatBadge()" in fill_active,
              "active rows must carry the CHEAT tag from the registered cheat list")
        check("flagged ? kDanger : kText" not in fill_active,
              "active rows must not use the removed red-name convention")

    refresh_rail = body_of(shell, "void MobileShell::refreshRail(")
    check(refresh_rail is not None, "MobileShell::refreshRail not found")
    check(refresh_rail is not None and "computeActiveStatus(" in refresh_rail,
          "refreshRail must derive the badge from computeActiveStatus()")

    refresh_tele = body_of(shell, "void MobileShell::refreshTelemetry()")
    check(refresh_tele is not None, "MobileShell::refreshTelemetry not found")
    check(refresh_tele is not None and "computeActiveStatus(" in refresh_tele,
          "refreshTelemetry must derive the strip from computeActiveStatus()")

    # The strip is read-only: the prototype opens the sheet from the rail badge only.
    tele = body_of(shell, "void MobileShell::buildTelemetry()")
    check(tele is not None, "MobileShell::buildTelemetry not found")
    check(tele is not None and "CCMenu::create" not in tele,
          "the telemetry strip must stay read-only (no CCMenu hit area)")

    # --- Active Modules: no stale state --------------------------------
    disable_all = body_of(shell, "void MobileShell::disableAllActiveModules()")
    check(disable_all is not None, "MobileShell::disableAllActiveModules not found")
    if disable_all:
        check("disableAllFlaggedCheats()" in disable_all,
              "Disable All must clear the registered cheats")
        check("afterChange(" in disable_all,
              "Disable All must publish the new state through afterChange()")
        check("queueInMainThread" not in disable_all,
              "Disable All must not hand-roll the deferred rebuild; "
              "afterChange() -> scheduleActiveSheetRebuild() owns it")

    # The sheet-rebuild path is deferred and coalesced, so flipping a switch inside
    # the sheet cannot destroy the menu that is dispatching the click.
    check("void MobileShell::scheduleActiveSheetRebuild(bool waitForSwitch)" in shell,
          "scheduleActiveSheetRebuild(bool waitForSwitch) must exist")
    rebuild = body_of(shell, "void MobileShell::scheduleActiveSheetRebuild(bool waitForSwitch)")
    reopen = body_of(shell, "void MobileShell::rebuildSheetAfterSwitch(cocos2d::CCNode*)")
    check(rebuild is not None and "rebuildSheetAfterSwitch" in rebuild and
          "kSwitchSettleSeconds" in rebuild and reopen is not None and
          "openSheet(kind)" in reopen,
          "the deferred rebuild must wait for the switch, then reopen the open sheet")
    check(rebuild is not None and "m_sheetRebuildQueued" in rebuild,
          "the deferred rebuild must coalesce, not queue one rebuild per tap")
    # The settle wait exists for a sliding switch knob, not for every control. A
    # segmented bar, a transport button, a profile card or a quick chip that waits
    # 0.34 s * animMult() (~0.5 s) reads as a tap that did not land.
    check("waitForSwitch ? kSwitchSettleSeconds * animMult() : 0.0f" in shell,
          "only a switch rebuild may wait for the knob; other controls repaint on the next tick")
    set_mode = body_of(shell, "void setReplayMode(int mode)")
    check(set_mode is not None and "afterChange(false)" in set_mode,
          "the Bot mode pill and transport must not wait for a switch that is not animating")
    # The top-bar Safe chip paints itself through refreshTopbarStates(); the page
    # rebuild it queues does not touch the top bar, so without the call the chip
    # stayed in its old colour until a sheet opened or closed.
    safe_chip = shell[shell.index('toggleLogged("cheat_safety.safe_mode", next, "Safe Mode")'):]
    safe_chip = safe_chip[:safe_chip.index("queueInMainThread")]
    check("refreshTopbarStates()" in safe_chip,
          "the top-bar Safe chip must repaint itself on the tap")
    fill_active = body_of(shell, "void MobileShell::fillActive(CCNode* body, float w)")
    check(fill_active is not None and "afterChange(false);" in fill_active,
          "an Active Modules row button must repaint on the next tick, not after the switch wait")
    check("m_bools[key] = false;" in config,
          "Config::disableAllFlaggedCheats must clear every registered cheat key")

    # --- floating ball lifecycle ---------------------------------------
    init_shell = body_of(shell, "bool MobileShell::initShell()")
    check(init_shell is not None, "MobileShell::initShell not found")
    check(init_shell is not None and "setFloatingButtonHidden(true)" in init_shell,
          "initShell must hide the floating ball")
    check(init_shell is not None and "this->scheduleActiveSheetRebuild(waitForSwitch);" in init_shell,
          "afterChange must go through scheduleActiveSheetRebuild(waitForSwitch)")

    # Every path that forgets the shell must also give the ball back. This covers
    # closeNow(), onClose(), onExit() and anything added later. The file-scope
    # declaration (`MobileShell* s_shell = nullptr;`) is not a teardown site.
    shell_forgets: list[tuple[int, int]] = []
    offset = 0
    for line_no, line in enumerate(shell.splitlines(keepends=True), start=1):
        if "MobileShell*" not in line and re.search(r"\bs_shell\s*=\s*nullptr\s*;", line):
            shell_forgets.append((line_no, offset))
        offset += len(line)
    check(len(shell_forgets) >= 3, f"expected at least 3 shell teardown sites, found {len(shell_forgets)}")
    for line_no, pos in shell_forgets:
        window = shell[max(0, pos - 600) : pos]
        check("setFloatingButtonHidden(false)" in window,
              f"teardown site at src/UI/MobileShell.cpp:{line_no} does not call "
              "setFloatingButtonHidden(false)")

    check("void MobileShell::onExit()" in shell,
          "MobileShell::onExit must exist so a scene change also restores the ball")
    on_exit = body_of(shell, "void MobileShell::onExit()")
    check(on_exit is not None and "setFloatingButtonHidden(false)" in on_exit,
          "onExit must restore the floating ball")

    # --- ball visibility decision ---------------------------------------
    check("floatingBallVisible(" in mobile_ui,
          "AxisOverlayButton must ask floatingBallVisible()")
    check(re.search(r"static\s+inline\s+bool\s+s_shellHidden", mobile_ui) is not None,
          "the shell-hidden flag must be static so a ball created while the shell is open starts hidden")

    # --- touch behaviour, wired to the tested model ---------------------
    # tests/touch_model_test.cpp proves the geometry and the state machine. These
    # checks prove the game code asks that model and cannot keep a second copy.
    touch_model = read(ROOT / "src/UI/TouchModel.hpp")
    for banned in ("cocos2d", "Geode/"):
        check(banned not in touch_model,
              f"TouchModel.hpp must stay dependency-free, found '{banned}'")

    check('#include "TouchModel.hpp"' in mobile_ui,
          "MobileUI.cpp must include the shared touch model")
    check('#include "TouchModel.hpp"' in shell,
          "MobileShell.cpp must include the shared touch model")

    # FAB: hit shape, drag state machine and saved position come from the model.
    fab_touch = body_of(mobile_ui, "bool handleTouch(CCTouch* touch, unsigned int touchEventType)")
    check(fab_touch is not None, "AxisOverlayButton::handleTouch not found")
    if fab_touch:
        check("model::fabHitTest(" in fab_touch,
              "the FAB hit test must be model::fabHitTest(), the shape the test verifies")
        check("model::FabHit" in fab_touch, "the FAB must build the model's hit descriptor")
        check("m_drag.begin(" in fab_touch, "the FAB drag must start through model::FabDrag::begin")
        check("m_drag.move(" in fab_touch, "the FAB drag must advance through model::FabDrag::move")
        check("m_drag.end(" in fab_touch, "the FAB drag must finish through model::FabDrag::end")
        check("m_world.x = end.position.x;" in fab_touch
              and "m_world.y = end.position.y;" in fab_touch,
              "the FAB must save the position the model reports on release")
        check("if (end.tap)" in fab_touch,
              "a tap without a drag must open the menu through end.tap")
    check("model::fabHitRect(" in mobile_ui,
          "the direct touch proxy must be sized from model::fabHitRect()")
    check("float reach = m_pxSize" not in mobile_ui,
          "the FAB must not re-inline the hit radius; it comes from model::fabHitTest")

    # Preset strip: the layout, the hit test and the delete target all come from the
    # model, and the drawn chip is the same rect the touch is resolved against.
    preset_row = body_of(shell, "CCNode* speedPresetRow(")
    check(preset_row is not None, "speedPresetRow not found")
    check("model::speedPresetLayout(" in shell,
          "the preset strip must lay out through model::speedPresetLayout()")
    check("model::speedPresetIndexAt(" in shell,
          "the preset strip must hit-test through model::speedPresetIndexAt()")
    check("setAncestorScrollsEnabled(this, false);" in shell,
          "a horizontal preset swipe must switch off the page scroll")
    check("box->setPosition({r.x, r.y});" in shell,
          "each chip must be drawn at the rect the hit test uses")
    check("addBox->setPosition({m_layout.add.x, m_layout.add.y});" in shell,
          "the + chip must be drawn at its layout rect")
    check("m_onRemove" in shell and "removeSpeedPreset(" in shell,
          "the strip must support deleting a saved preset")
    check("speedChipLabel" in shell, "the chip label must come from the model")

    # Sliders: both classes own the gesture through the same lock, and the fill is a
    # redrawn pill (never a scaled one).
    for source, name in ((shell, "shell SliderBar"), (mobile_ui, "popup AxisTouchSlider")):
        check("model::SliderDragLock m_scrollLock;" in source,
              f"{name} must own a model::SliderDragLock")
        check("if (m_scrollLock.begin()) setAncestorScrollsEnabled(this, false);" in source,
              f"{name} must mute its ancestor scroll layers on touch begin")
        check("if (m_scrollLock.release()) setAncestorScrollsEnabled(this, true);" in source,
              f"{name} must restore its ancestor scroll layers on release and cancel")
        check(source.count("setAncestorScrollsEnabled(this, true)") >= 2,
              f"{name} must restore the scroll layers on both end and cancel")

    for source, name in ((shell, "MobileShell.cpp"), (mobile_ui, "MobileUI.cpp")):
        check("model::setAncestorScrollsEnabled(chain, enabled);" in source,
              f"{name} must delegate the ancestor walk to the tested model")
        check("typeinfo_cast<ScrollLayer*>(p)" in source,
              f"{name} must filter the chain to scroll layers, not a hand-picked control")
        check("model::pillOutline(" in source,
              f"{name} must build slider fills from model::pillOutline (radius h/2)")
        check("model::sliderFillWidth(" in source,
              f"{name} must size slider fills by width, never by a scale factor")
        check("m_fill->setScaleX" not in source,
              f"{name} must never scale the slider fill")

    check("setScaleX" not in body_of(shell, "void refresh() {") if body_of(shell, "void refresh() {") else True,
          "the shell slider fill must not be scaled")
    check("setScaleX" not in body_of(mobile_ui, "void updateVisuals()") if body_of(mobile_ui, "void updateVisuals()") else True,
          "the popup slider fill must not be scaled")

    # --- hack menu stacking, reset, labels, rail, speed ------------------
    finalize = body_of(mobile_ui, "void finalize() {")
    check(finalize is not None and "createDefaultListLayout" not in finalize,
          "hack menus must stack their rows themselves, not leave them to the ScrollLayer layout")
    check("void attachRow(" in mobile_ui and "void layoutRows(" in mobile_ui,
          "every hack-menu row must be placed by attachRow/layoutRows")
    check("buildFooter" in mobile_ui and "Cancel" in mobile_ui and "Save" in mobile_ui,
          "every hack menu needs the pinned Cancel/Save footer")
    check("restoreSnapshots" in mobile_ui and "cancelAndClose" in mobile_ui
              and "saveAndClose" in mobile_ui,
          "Cancel must restore the values captured when the sheet opened, Save must keep them")
    check("model::popup::footerButton(" in mobile_ui,
          "the footer buttons must be placed by the tested model")
    check("m_defaultBools = m_bools;" in config and "resetAllToDefaults" in config,
          "Config must snapshot applyDefaults() and expose resetAllToDefaults()")
    check("Reset all settings to default" in shell,
          "the Interface page needs one global Reset all settings button")
    check("labelsOptionsBuilder" in mobile_ui and '"status.labels"' in mobile_ui,
          "the HUD Labels menu must be its own popup with its own builder")
    check("applySpeedValue" in shell,
          "speed presets must go through applySpeedValue so the mode is enabled")
    check(mobile_ui.count("applyHackToggle(") >= 2,
          "both option-popup toggle builders must go through the shell's applyHackToggle")
    check("refreshAfterOptionsPopup();" in mobile_ui,
          "closing an option popup must refresh the shell once for every kind of edit")
    check("showOptionsToast" in shell and "showOptionsToast" in mobile_ui,
          "toasts posted while an option popup is open must be drawn above that popup")
    options_init = body_of(mobile_ui, "bool initWithBuilder(")
    check(options_init is not None and "buildHeaderStar();" in options_init,
          "the sheet header must carry the hack's own star, not a close X")
    star_build = body_of(mobile_ui, "void buildHeaderStar()")
    check(star_build is not None and "model::popup::headerChip()" in star_build
              and "ignoreAnchorPointForPosition(false);" in star_build,
          "the header star chip must honour its anchor so it lands on headerChip()")
    star_z = re.search(r"m_sheet->addChild\(menu,\s*(\d+)\);", star_build or "")
    body_z = re.search(r"m_sheet->addChild\(scroll,\s*(\d+)\);", mobile_ui)
    check(bool(star_z and body_z and int(star_z.group(1)) > int(body_z.group(1))),
          "the header star must be drawn above the scrolling body")

    # Hack settings must never carry the hack's own on/off switch: that lives only in
    # the main menu. These three used to sit inside another hack's options sheet.
    options_start = mobile_ui.find("static OptionsBuilderFn makeNoclipOptions()")
    options_end = mobile_ui.find("static std::vector<SearchableHack> getAllSearchableHacks()")
    options_body = mobile_ui[options_start:options_end] if 0 <= options_start < options_end else ""
    for master in ('"level.smart_startpos"', '"cosmetic.startpos_reset_camera"',
                   '"status.noclip_accuracy"'):
        check(master not in options_body,
              f"hack settings must not toggle another hack ({master})")

    # The inline drawers must not be a back door either: a hack is switched on only
    # by its own row in the menu, never by a shortcut inside another hack's drawer.
    noclip_drawer = body_of(shell, "void MobileShell::addNoclipDrawer(") or ""
    hitbox_drawer = body_of(shell, "void MobileShell::addHitboxDrawer(") or ""
    sp_at = shell.find('isDrawerOpen("level.startpos_switcher")')
    startpos_drawer = shell[sp_at:sp_at + 1200] if sp_at >= 0 else ""
    check(bool(startpos_drawer), "the StartPos drawer block must exist")
    check('"status.noclip_accuracy"' not in noclip_drawer,
          "the Noclip drawer must not toggle the Noclip Accuracy hack")
    for master in ('"level.show_hitboxes_on_death"', '"level.show_hitboxes_trail"'):
        check(master not in hitbox_drawer,
              f"the Hitboxes drawer must not toggle another hack ({master})")
    for master in ('"level.smart_startpos"', '"cosmetic.startpos_reset_camera"'):
        check(master not in startpos_drawer,
              f"the StartPos drawer must not toggle another hack ({master})")

    # Noclip tint feedback: bright red HUD flash, and one short death flash (Eclipse
    # style) that is latched per death instead of staying lit through the pause.
    check(status_hud.count("{255, 48, 48}") == 2 and "{255, 100, 100}" not in status_hud,
          "the Noclip accuracy/deaths HUD labels must flash a bright red (#FF3030)")
    tint_fade = body_of(level_hacks, "static void updateNoclipTintFade(")
    check(tint_fade is not None and "bool& deadLatch" in level_hacks
              and "hold = 0.14f" in tint_fade and "dt * 8.0f" in tint_fade
              and "0.35f" not in tint_fade,
          "the death tint must be one short flash (0.14 s + fast fade), not held through the death pause")
    check(level_hacks.count("m_noclipTintDead") >= 4,
          "both the PlayLayer and the editor tint paths must latch the death flash")

    # --- cheat classification (Safe / Auto Safe Mode) ---------------------
    # The user's classification is the source of truth: only gameplay, input and
    # progress features are cheats. The Bypass tab (except Anti-Kick), the editor
    # bypasses, Auto Kill, Click Between Frames and everything around StartPos
    # Switcher are utility/QoL and must not trip Safe Mode. Show Hitboxes, Layout
    # Mode, Show Trajectory, 0% Practice Complete and Respawn Time are cheats again.
    for key in ("level.cbf", "level.auto_kill",
                "level.smart_startpos", "level.startpos_switcher",
                "creator.copy_hack", "creator.custom_object_bypass",
                "creator.default_song_bypass", "creator.verify_hack",
                "creator.free_scroll", "creator.level_edit", "creator.no_c_mark",
                "creator.toolbox_button_bypass", "bypass.challenge", "bypass.keymaster",
                "bypass.main_levels", "bypass.music_unlocker", "bypass.slider_limit",
                "bypass.text_length", "bypass.treasure_room", "bypass.unlock_icons",
                "bypass.unlock_shops", "bypass.unlock_vaults"):
        check(f'registerCheatKey("{key}"' not in config,
              f"{key} is a utility/editor/StartPos feature, not a cheat: it must not trip Safe Mode")
    for key in ("level.show_hitboxes", "level.show_layout", "level.show_trajectory",
                "level.0_practice_complete", "level.respawn_time", "bypass.anti_kick"):
        check(re.search(rf'registerCheatKey\("{re.escape(key)}", "[^"]+"\)', config) is not None,
              f"{key} is a cheat in every ruleset")
    for key in ("level.allow_pause_buffering", "level.collect_coins_practice",
                "level.replay_last_checkpoint"):
        check(re.search(rf'registerCheatKey\("{re.escape(key)}", "[^"]+", true\)', config) is not None,
              f"{key} is usage-dependent: it must be a conditional cheat (allowed on Leaderboards)")
    check('registerCheatKey("replay.block_inputs"' not in config,
          "replay.block_inputs defaults to true: registering it would flag every session")
    check('if (m_fast.replayState == 2) return true;' in config,
          "bot playback must stay a flagged cheat so Safe Mode protects the completion")
    # The desktop selector is a placeholder, so a config carrying Demon List /
    # Leaderboards / None must not leave Safe Mode flagging nothing.
    check('m_ints["config.version"] = 15;' in config.split('void Config::applyDefaults()')[1][:120],
          "applyDefaults must declare the newest config version (15)")
    ruleset_pin = re.search(r'if \(getInt\("cheat_safety\.ruleset", 0\) != static_cast<int>\(Ruleset::Axis\)\)'
                            r'\s*\{\s*m_ints\["cheat_safety\.ruleset"\] = static_cast<int>\(Ruleset::Axis\);', config)
    check(ruleset_pin is not None,
          "load() must pin a stale cheat_safety.ruleset back to Axis, or Safe Mode can silently flag nothing")

    check("m_favBtnHost" in shell and "fillFavourites" in shell and '"Favourites"' in shell,
          "the shell needs a top-bar entry point and a sheet for pinned favourite hacks")
    check("m_sheetKind == 5" in shell and "kind >= 2 && kind <= 5" in shell,
          "the favourites sheet must be one of the rebuildable sheets")
    check("sliderDragActive()" in shell,
          "the Quick Access strip must stand down while a slider is being dragged")
    check("ScrollLayer::create({kRailW, viewH})" in shell,
          "the navigation rail must scroll like the prototype instead of compressing")

    # --- navigation memory, grouping, search history --------------------
    check("void toggleLogged(" in shell and "s_undoFn" not in shell,
          "row toggles share one entry point and no undo chip is left behind")
    check(shell.count("toggleLogged(") >= 4,
          "all row toggle surfaces (page, search, favourites, active sheet) must use toggleLogged")

    check('setInt("home.last_section", clamped)' in shell
              and 'setFloat("home.last_scroll", layer->getPositionY())' in shell
              and 'getInt("home.last_section", 0)' in shell,
          "the shell must remember the page and offset and reopen on them")
    check("m_pendingSection == m_section" in shell,
          "the remembered offset may only be applied to the page it belongs to")

    check("sectionOf" in shell and "tracked(defs[sec].label" in shell,
          "the Active Modules sheet must group its rows by rail section")

    check("model::pushSearchHistory" in shell and "model::parseSearchHistory" in shell,
          "search history must be parsed/formatted by the tested model helpers")
    check("setEnterCallback" in shell and "rememberSearch(" in shell,
          "a query must be remembered on Enter and after a toggle from the results")
    check("input->focus()" in shell,
          "the search field must take focus when its sheet opens")

    check('toggleLogged("cheat_safety.safe_mode", next, "Safe Mode")' in shell,
          "the top-bar shield must toggle Safe Mode through toggleLogged")
    check("m_safeBtnHost" in shell and "safeX" in shell,
          "the top bar needs the quick Safe/Unsafe switch next to the search pill")

    # Descriptions are inline in the options sheet, and the per-setting and
    # per-row info glyphs are gone.
    check('addNote(desc)' in ui and "getHackDescription(m_hackKey" in ui,
          "the options sheet must print the hack description under its title")
    check("axis_ic_info" not in ui.split("class MobileContentBuilder")[1].split(
          "// Full-width row toggle + colour swatch")[0],
          "option rows must not carry an info glyph any more")
    page_rows = body_of(shell, "CCNode* moduleRow(")
    check(page_rows is not None and "axis_ic_info" not in page_rows,
          "page rows must not carry an info glyph: the description is printed under the name")

    # Destructive actions confirm first.
    check('openConfirmPopup("Reset all settings"' in shell,
          "Reset all settings must ask before wiping the config")
    check("bool openConfirmPopup" in ui,
          "the confirm dialog has to be reachable from the shell")
    confirm_body = body_of(ui, "bool initConfirm(")
    check(confirm_body is not None
              and "addChildAtPosition(cancelBtn" not in confirm_body
              and "addChildAtPosition(okBtn" not in confirm_body,
          "the confirm dialog places its buttons explicitly (a CCMenu ignores its anchor)")

    # Show Triggers is a cheat.
    check('registerCheatKey("level.show_triggers"' in config,
          "Show Triggers has to be registered as a cheat")

    # Inertial scrolling: opt-in, on both scroll surfaces, with tested numbers.
    check("armFling(scroll)" in shell and "armFling(railScroll)" in shell,
          "the page and the rail must coast after a flick")
    check(ui.count("armFling(") >= 2,
          "the sheet and the options popup must coast too")
    check('model::flingWorthIt' in (ROOT / "src/UI/ScrollFling.cpp").read_text(encoding="utf-8")
              and 'model::flingTarget' in (ROOT / "src/UI/ScrollFling.cpp").read_text(encoding="utf-8"),
          "the fling must use the tested model helpers")
    check("noteTouch(static_cast<int>(uIndex), t)" in ui,
          "the touch dispatcher hook must feed the fling on every touch")

    # The info dialog keeps its card clear of the close chip.
    check("aurora::box(292.0f, 74.0f, 12.0f" in ui,
          "the info card must not run under the close chip")

    # Slider tracks use the same pill outline as their fill.
    check("drawPillInto(track, m_w, 7.0f, kSliderTrk" in shell,
          "the shell slider track must be the same pill as its fill")
    check("redrawPill(trackDraw, m_width - 12.0f, 6.0f" in ui,
          "the popup slider track must be the same pill as its fill")

    # The option rows use the shell's own animated 44 x 25 switch, on the row
    # surface rather than on the row's CCMenu (where it came up empty on device),
    # and its geometry comes from the model so the taps stay inside the row.
    check("statePill" not in read(ROOT / "src/UI/MobileShell.hpp"),
          "the ON/OFF pill must be gone from the shell API")
    check("statePill" not in shell and "statePill" not in ui,
          "no surface may draw an ON/OFF pill")
    check(ui.count("aurora::Switch::create()") >= 2,
          "the option toggle rows must reuse the shell's animated switch")
    check(ui.count("model::popup::rowSwitch(") >= 2,
          "the option rows must place their switch through model::popup::rowSwitch")
    check(ui.count("model::popup::rowSwitchHit(") >= 2,
          "the option rows must take their tap target from model::popup::rowSwitchHit")
    check(ui.count("surface->addChild(toggle, 3)") >= 2,
          "the switch must sit on the row surface, like the favourites rows")
    check(ui.count("sw->setOn(newVal, true)") >= 2,
          "tapping a row must animate its switch")
    check("model::searchRank(m_query" in shell,
          "the search sheet must rank with the model's token matcher")
    check("kMaxResults = 40" in shell and "shown >= 22" not in shell,
          "the search sheet must not truncate a broad query to 22 rows")
    check("searchRank(\"speed hack\"" in (ROOT / "tests" / "mobile_shell_model_test.cpp").read_text(),
          "the model test must pin the space-insensitive search match")

    # GD's text input registers at -500 with swallow enabled, ahead of every CCMenu, so
    # the sheet's menus are lifted above it and the field is also pushed behind them. Both
    # moves happen on the next frame: inside the opening tap the dispatcher is locked, the
    # new handlers are still queued and a live setPriority dereferences a null handler.
    model_hpp = read(ROOT / "src/UI/MobileShellModel.hpp")
    check("kSheetDismissTouchPriority = -1000" in model_hpp and
          "kSheetHitTouchPriority = -700" in model_hpp and
          "kSheetMenuTouchPriority = -600" in model_hpp and
          "kSheetInputTouchPriority = 0" in model_hpp,
          "the sheet's touch priorities must live in the model: gate, hit layer, menus, field")
    check("void lowerSearchFieldBelowMenus(geode::WeakRef<TextInput> ref, int tries)" in shell and
          "dispatcher->findHandler(input)" in shell and
          "dispatcher->setPriority(model::layout::kSheetInputTouchPriority, input)" in shell,
          "the field must be lowered only after its handler is registered")
    check("void raiseSearchSheetMenus(geode::WeakRef<cocos2d::CCNode> ref, int tries)" in shell and
          "dispatcher->findHandler(menu)" in shell and
          "dispatcher->setPriority(model::layout::kSheetMenuTouchPriority, menu)" in shell,
          "the sheet's menus must be lifted above the search field, guarded by findHandler")
    check("setHandlerPriority" not in shell and "raiseMenusAboveSearchField" not in shell,
          "the shell must not move a just-created menu by handler priority: the dispatcher is locked during a tap")
    check("lowerSearchFieldBelowMenus(field, 3)" in shell and
          "raiseSearchSheetMenus(sheetRef, 4)" in shell and
          "raiseSearchSheetMenus(sheetRef, 3)" in shell and
          "queueInMainThread" in shell,
          "both moves must run on the next frame, after the dispatcher flushed its queue")
    fill_search = shell.split("void MobileShell::fillSearch(", 1)[1].split("\nvoid MobileShell::", 1)[0]
    check("rowHit" not in fill_search and "kSwW + 20.0f" in fill_search,
          "a search row's only hit box is its switch: a lifted full-row menu would swallow list drags")
    check("class SheetHitLayer : public cocos2d::CCLayer" in shell and
          "this->setTouchPriority(model::layout::kSheetHitTouchPriority)" in shell and
          "bool ccTouchBegan(cocos2d::CCTouch* touch, cocos2d::CCEvent*) override" in shell,
          "the result switches must own a touch layer ahead of the field and the scroll")
    check("SheetHitLayer::create(std::move(layerHits))" in fill_search and
          "pendingHits.push_back" in fill_search and
          "body->addChild(hitLayer, 60)" in fill_search,
          "every result switch must register its own hit rect inside the scroll content")
    check("if (sw) sw->setOn(!sw->isOn(), true);" in shell,
          "an Active Modules row must slide its own switch before the sheet rebuilds")
    check("if (favSwitch) favSwitch->setOn(nv, true);" in shell,
          "a favourites row must slide its own switch on both hit paths")
    check("this->schedulePageRebuildAfterSwitch(waitForSwitch);" in shell and
          "void MobileShell::schedulePageRebuildAfterSwitch(bool waitForSwitch)" in shell and
          "void MobileShell::rebuildPageAfterSwitch(cocos2d::CCNode*)" in shell and
          "float const delay = waitForSwitch ? kSwitchSettleSeconds * animMult() : 0.0f;" in shell and
          "this->stopActionByTag(kSwitchRebuildSheetTag)" in shell,
          "a rebuild that follows a toggle must wait for the switch animation to settle")
    check("setTouchPriority(model::layout::kSheetDismissTouchPriority)" in shell,
          "the dismiss gate must use the model's priority so the order cannot drift")
    check("if (auto input = shell->m_searchInput.lock()) input->unfocus();" in shell,
          "a search-result toggle must drop the keyboard on the next frame, after the switch animation starts")
    check("if (auto in = this->m_searchInput.lock()) in->unfocus();" in shell,
          "Enter must commit the query and drop the keyboard")
    check("testSearchTouchPriorities();" in (ROOT / "tests" / "mobile_shell_model_test.cpp").read_text(),
          "the model test must pin the gate < menu < field ordering")
    check(shell.count("ToggleSwitch::create()") >= 4,
          "the favourites and Active Modules rows must use the mod's classic switch")
    check("w - kSwW - model::layout::kSheetRowSwitchRight" in shell,
          "the list switches must sit 11 units from the row's right edge")
    check('addToggle("Enabled", m_hackKey)' in ui,
          "a hack's settings sheet must lead with its own on/off row")
    check("b.addToggleWithColor(\"Background\", \"level.show_layout.bg\"" not in ui and
          "b.addColor(\"Background\", \"level.show_layout.bg_color\"" in ui and
          "b.addColor(\"Ground\", \"level.show_layout.ground_color\"" in ui and
          "b.snapshotBool(\"level.show_layout.bg\")" in ui,
          "the Layout Mode popup must offer colours only, with the layer bools snapshotted")
    check("spec.starFallback = !hasDrawer;" in shell and
          "spec.starFallback && !spec.key.empty()" in shell and
          "toggleFavorite(k, l)" in shell and
          "spec.onPin = [this]" in shell and
          "axis_ic_star_fill.png" in shell,
          "a page row without settings must show the pin star in the chip slot")
    check("config_rows_overlap" not in ui, "overlap helper must live in the model")

    # A boolean key with no default answers hasBool() false until it is written once,
    # which is what hid the favourites switch and the per-hack on/off row.
    src = "".join(read(p) for p in (ROOT / "src").rglob("*.cpp"))
    src += "".join(read(p) for p in (ROOT / "src").rglob("*.hpp"))
    config = read(CONFIG)
    bool_defaults = set(re.findall(r'm_bools\["([^"]+)"\]', config))
    typed = set()
    for table in ("ints", "floats", "strings", "colors"):
        typed |= set(re.findall(r'm_' + table + r'\["([^"]+)"\]', config))
    bool_block = config.split("Declared here so hasBool()", 1)[1]
    block = bool_block.split("for (auto const* key : {", 1)[1].split("}) {", 1)[0]
    loop_keys = set(re.findall(r'"([a-z][a-z0-9]*(?:\.[a-z0-9_]+)+)"', block))
    uses = set()
    for fn in ("getBool", "setBool", "applyBool", "toggleLogged", "hasBool"):
        uses |= set(re.findall(fn + r'\(\s*"([^"]+)"', src))
    missing = sorted(k for k in uses if k not in bool_defaults and k not in typed and k not in loop_keys)
    check(not missing, f"every boolean key needs a default (missing: {missing[:6]})")
    check(len(loop_keys) > 100,
          "the boolean defaults block must declare the whole boolean surface")
    check("if (!m_bools.contains(key)) continue;" in config,
          "Disable All must only clear boolean keys, never write a bool for a float")

    # --- Overlay/simulation ownership: no raw pointers past their layer ---
    hitboxes = read(ROOT / "src/Hacks/Hitboxes.cpp")
    check("geode::WeakRef<GJBaseGameLayer> owner;" in hitboxes and
          "geode::WeakRef<CCDrawNode> node;" in hitboxes and
          "geode::WeakRef<GameObject> deathObject;" in hitboxes and
          "CCDrawNode* node = nullptr" not in hitboxes,
          "hitbox overlay entries must own the layer, node and death object through WeakRefs")
    check("HitboxLayerData* findHitboxLayer(GJBaseGameLayer* layer)" in hitboxes and
          "if (owner && owner.data() == layer)" in hitboxes and
          "s_hitboxLayers.erase(it);" in hitboxes and
          "if (owner && owner.data() == layer) {\n            if (CCDrawNode* node = liveOverlayNode(it->second))" in hitboxes and
          "std::unordered_map<GJBaseGameLayer*, HitboxLayerData> s_hitboxLayers;" in hitboxes,
          "a stale hitbox entry must be dropped before a reused layer address can touch old nodes")
    check("hitboxLayerFor(layer).deathObject = geode::WeakRef<GameObject>(obj);" in hitboxes and
          "if (auto deathRef = data.deathObject.lock())" in hitboxes and
          "if (existing->getParent() == parent)" in hitboxes and
          "purgeDeadHitboxLayers();" in hitboxes,
          "hitbox records must lock WeakRefs, purge dead layers and rebuild the node when its parent changes")
    check("std::unordered_set<GameObject*> liveObjects;" in hitboxes and
          "void refreshLiveObjects(GJBaseGameLayer* layer, HitboxLayerData& data)" in hitboxes and
          "CCArray* objects = layer ? layer->m_objects : nullptr;" in hitboxes and
          "bool isLiveLayerObject(HitboxLayerData const& data, GameObject* obj)" in hitboxes,
          "the hitbox overlay must validate every section object against the layer's retained object array")
    check("if (!isLiveLayerObject(data, obj)) {\n                ++skipped;\n                return;\n            }" in hitboxes and
          "s_candidates.push_back(obj);" in hitboxes and
          "for (GameObject* obj : s_candidates) {\n            renderCandidate(obj);\n        }" in hitboxes and
          "if (isLiveLayerObject(data, deathRef.data()))" in hitboxes and
          "data.deathObject = geode::WeakRef<GameObject>();" in hitboxes and
          'log::info("[Hitboxes] skipped {} object(s) that are no longer in the layer\'s object list", skipped);' in hitboxes,
          "hitbox objects must be collected only after validation and drawn from the validated list")
    check("layer->m_sectionSizes[sec]" in hitboxes and
          "static_cast<std::size_t>(recorded) < limit" in hitboxes,
          "hitbox section scans must stop at the layer's recorded section size")
    trajectory = read(ROOT / "src/Hacks/Trajectory.cpp")
    check("geode::WeakRef<GJBaseGameLayer> owner;" in trajectory and
          "geode::WeakRef<CCDrawNode> drawNode;" in trajectory and
          "geode::WeakRef<PlayerObject> simP1;" in trajectory and
          "PlayerObject::create(1, 1, layer, root, false)" in trajectory and
          "root->addChild(sim);" in trajectory and
          "int const hit = layer->checkCollisions(sim, kStepDt, true);" in trajectory,
          "the trajectory preview must follow the same WeakRef ownership and ignoreDamage simulation rules")
    level_hacks = read(LEVEL_HACKS)
    creator_cosmetic = read(ROOT / "src/Hacks/CreatorAndCosmetic.cpp")
    check("void collisionCheckObjects(PlayerObject* player, std::vector<GameObject*>* sectionObjects, int objectCount, float dt)" in level_hacks and
          "type == GameObjectType::Solid || type == GameObjectType::Hazard" in level_hacks and
          "type == GameObjectType::Breakable || type == GameObjectType::Slope" in level_hacks and
          "type == GameObjectType::AnimatedHazard" in level_hacks and
          "kept.push_back(obj)" in level_hacks and
          "GJBaseGameLayer::collisionCheckObjects(player, &kept, static_cast<int>(kept.size()), dt);" in level_hacks,
          "hidden-copy collision checks may only test physical objects, never portals, rings, coins or triggers")
    check("void destroyObject(GameObject* object)" in level_hacks and
          "void pickupItem(EffectGameObject* object)" in level_hacks and
          "void playerTouchedTrigger(PlayerObject* player, EffectGameObject* object)" in level_hacks and
          "GJBaseGameLayer::destroyObject(object);" in level_hacks and
          "GJBaseGameLayer::pickupItem(object);" in level_hacks and
          "GJBaseGameLayer::playerTouchedTrigger(player, object);" in level_hacks and
          "if (player && (isInputBufferSimPlayer(player) || isTrajectorySimPlayer(player))) {" in creator_cosmetic,
          "a hidden copy stepping must never destroy, collect or trigger a real level object")

    # --- Input Buffer (declared input assist) ---------------------------
    # The buffer may only delay a real click: it never presses a button the player
    # did not press, never moves one earlier, and stands down for macro work.
    input_buffer = read(ROOT / "src/Hacks/InputBuffer.cpp")
    check("void handleButton(bool down, int button, bool isPlayer1)" in input_buffer,
          "InputBuffer must observe handleButton, the path a real click takes")
    check("void processQueuedButtons(float dt, bool clearInputQueue)" in input_buffer and
          "m_queuedButtons.erase(" in input_buffer,
          "InputBuffer must look at m_queuedButtons before the base call and may only remove a click it moves")
    queue_fn = input_buffer.split("void processQueuedButtons(", 1)[1].split("// The physics clock", 1)[0]
    check("m_queuedButtons.clear(" not in input_buffer and
          "m_queuedButtons.erase(" in queue_fn and
          'if (onEvent(cmd.m_isPush, idx, "queue"))' in queue_fn,
          "the queue may only lose the single command this buffer moves, never the whole queue (CBF)")
    check("fast.replayState == 0" in input_buffer,
          "the buffer must stand down while a macro is recorded or played")
    check("void processCommands(float dt, bool isHalfTick, bool isLastTick)" in input_buffer,
          "InputBuffer must clock itself on processCommands, the physics step")
    # See every click: priority before CBF / Nova / basu, and both observation paths.
    check('setHookPriority("GJBaseGameLayer::handleButton", geode::Priority::First)' in input_buffer and
          'setHookPriority("GJBaseGameLayer::processQueuedButtons", geode::Priority::First)' in input_buffer and
          'setHookPriority("GJBaseGameLayer::processCommands", geode::Priority::First)' in input_buffer,
          "the input hooks must run before other input mods")
    check('setHookPriorityBeforePre("GJBaseGameLayer::handleButton", "syzzi.click_between_frames")' in input_buffer and
          'setHookPriorityBeforePre("GJBaseGameLayer::handleButton", "basu.input-buffer")' in input_buffer and
          'setHookPriorityBeforePre("GJBaseGameLayer::handleButton", "alquerez.nova")' in input_buffer,
          "Axis must hook handleButton ahead of CBF, basu.input-buffer and Nova")
    check('onEvent(down, slotIndex(!isPlayer1), "hook")' in input_buffer and
          'onEvent(cmd.m_isPush, idx, "queue")' in input_buffer,
          "clicks must be seen both in handleButton and in the command queue")
    check("if (down == s.held) return false;" in input_buffer,
          "a click seen in both places must be a harmless duplicate")
    # Delivery: through the game's handleButton, verify the player got it, fall back direct.
    check("pl->handleButton(down, 1, idx == 0)" in input_buffer and
          "holdsJump(p) != down" in input_buffer and
          "p->pushButton(PlayerButton::Jump)" in input_buffer and
          "m_fields->directMode = true;" in input_buffer,
          "a buffered click must go through handleButton, be checked, and fall back to the player directly")
    check("bool holdsJump(PlayerObject* p)" in input_buffer and
          "GJBaseGameLayer::handleButton(true, 1, isPlayer1)" not in input_buffer,
          "delivery must check m_holdingButtons and never synthesize a press through the game queue")
    check("s.pending = true" in input_buffer and "if (!p->m_isOnGround)" in input_buffer and
          "rings == 0 && !s.pending" in input_buffer and "m_touchingRings" in input_buffer,
          "a ground press must be remembered and sent at the next landing or orb")
    air_block = input_buffer.split("// Ground modes: an air press is remembered", 1)[1].split("// A press that can act right now", 1)[0]
    check("return false;" in air_block and "return true;" not in air_block,
          "an air press is remembered passively so CBF keeps its timestamp")
    check("predictShift(p, idx, window, true, holdEstimate(s), m_fields->simDt)" in input_buffer and
          "scheduleMoved(s, step, shift)" in input_buffer and
          "press moved {} steps forward (predictive, step {})" in input_buffer and
          "if (rings > 0) return false;" in input_buffer,
          "a plain ground press must use the hidden-copy prediction and move forward only when it would die; orb presses stay raw")
    check("int holdEstimate(Slot const& s)" in input_buffer and "holdEstimate(s)" in input_buffer and
          "std::nth_element" in input_buffer and "clearSlot(s, p)" in input_buffer,
          "predictive mode must simulate a tap with the player's recent median hold, kept across deaths")
    check("copyAttributes(src)" in input_buffer and "saveToCheckpoint(cp)" in input_buffer and
          "m_stateJumpBuffered" in input_buffer and "m_jumpBuffered" in input_buffer and
          "ghost->updateRotation(dt)" in input_buffer and
          "int const hit = layer->checkCollisions(ghost, dt, true)" in input_buffer and
          "if (hit != 0 || s_simDied || ghost->m_isDead) break;" in input_buffer,
          "the hidden copy must be a full clone stepped in the game's order with the collision result as the death signal and ignoreDamage on")
    check("float const stepDt = dt * 60.0f;" in input_buffer and
          "m_fields->simDt = stepDt;" in input_buffer and
          "float const stepDt = std::clamp(dt, 0.02f, 2.0f);" in input_buffer and
          "ghost->update(dt)" in input_buffer and
          "runGhost(this, p, ghost, shift, hold, horizon, stepDt)" in input_buffer,
          "the hidden copy must advance with the game's physics step in 60 fps units, not with 1/240 seconds")
    check("geode::Ref<cocos2d::CCLayer> ghostRoot" in input_buffer and
          "cocos2d::CCLayer::create()" in input_buffer and
          "root->setVisible(false)" in input_buffer and
          "layer->addChild(root)" in input_buffer and
          "root->addChild(ghost)" in input_buffer and
          "PlayerObject::create(1, 1, layer, root, false)" in input_buffer and
          "kDefaultSimDt = 0.25f" in input_buffer,
          "the hidden copy must live in an invisible container parented to the layer, never count as a real player, and default to a 240 TPS step of 0.25")
    check("s.movedClick" in input_buffer and
          "s.movedHold = std::max(1, step - s.pressStart)" in input_buffer and
          "s.syntheticReleaseAt = step + std::max(1, s.movedHold)" in input_buffer and
          "void preStep()" in input_buffer and "preStep();" in input_buffer,
          "a moved press must keep the player's hold length and reach the game before the planned step")
    check("int const configured = std::clamp(window, 1, kMaxWindow);" in input_buffer and
          "int const horizon = ground ? kGroundHorizon : std::clamp(configured + 24, 32, 72);" in input_buffer and
          "for (int shift = 1; shift <= configured; ++shift)" in input_buffer and
          "if (ret >= horizon)" in input_buffer and
          "bestRet >= base + 3" in input_buffer and
          "kPredictionBudgetMs" in input_buffer and
          "kMaxShift" not in input_buffer and
          "prediction: press now is safe" in input_buffer and
          "prediction skipped: hidden copy unavailable" in input_buffer and
          "prediction: press now dies after {} steps, shift +{} is safe" in input_buffer,
          "prediction must search the whole configured window, take the first shift that reaches the horizon, keep the budget and log the result")
    check("if (predictionAllowed(fast)) {\n            int const shift = predictShift(p, idx, window, true, holdEstimate(s), m_fields->simDt);" in input_buffer,
          "ground prediction must turn off with Noclip and basu without disabling the landing buffer")
    level_hacks = read(LEVEL_HACKS)
    check("isInputBufferSimPlayer(player)" in input_buffer and
          "isInputBufferSimPlayer(player)" in level_hacks and
          "bool isInputBufferSimPlayer(PlayerObject* player);" in read(ROOT / "src/Hacks/Hacks.hpp"),
          "the predictive copy's death must be caught in both destroyPlayer hooks and never touch the real attempt")
    check("inputBufferStats()" in shell and "Buffer Activity" in shell and
          "stats.hookEvents" in shell,
          "the section must show the live counters (hook events included) so a silent buffer is visible")
    check("isInputBufferOtherModActive()" in shell and 'basu.input-buffer' in shell and
          "Axis stands down" not in shell,
          "the section must say basu only turns prediction off, never that Axis stands down")
    check("predictShift(" in input_buffer and "delayTicks" in input_buffer,
          "predictive mode must search forward shifts only")
    check("if (shift > 0)" in input_buffer and "scheduledPress" in input_buffer,
          "a click may only be delayed when the hidden copy survives the shift")
    check("axis-input-buffer-sim" in input_buffer and "setVisible(false)" in input_buffer,
          "the predictive copy must be a hidden player, never a second visible one")
    # Logging: every press and release, with TPS and game tick.
    check('{} {} via {} | tps {} gameTick {} step {}' in input_buffer and
          "m_gameState.m_commandIndex" in input_buffer and "m_fields->tps" in input_buffer,
          "every click log line must carry direction, path, TPS and game tick")
    check("early press held back" in input_buffer and "held press sent" in input_buffer and
          "early press expired" in input_buffer,
          "the log must show held, sent and expired clicks")
    check("click seen but the buffer is off" in input_buffer and "inactiveReason()" in input_buffer,
          "a click the buffer did not use must log the reason")
    # Noclip: prediction off, buffer still works.
    check("return !fast.noclip && !otherBufferModLoaded();" in input_buffer and
          "Noclip is on: prediction is off" in input_buffer,
          "Noclip must turn off prediction only; the landing buffer and min hold keep working")
    # CBF: no stand-down, all strategies still available.
    check("isCbfActive() ? 1 : 0" in input_buffer and
          "Click Between Frames is active: real clicks are left untouched" in input_buffer and
          "!isCbfActive()" not in input_buffer and "!cbf" not in input_buffer,
          "CBF must not disable buffering: real clicks pass untouched and buffered clicks use handleButton")
    # Settings changes must be visible: the context banner comes back on every change and
    # a press whose strategy is off says so, so CBF on with the wrong strategy cannot hide
    # why nothing moved.
    check("struct ContextKey" in input_buffer and
          "s_contextSet && now == s_context" in input_buffer and
          "s_announced" not in input_buffer and
          "s_cbfNote" not in input_buffer and
          "s_noclipNote" not in input_buffer and
          "s_basuNote" not in input_buffer,
          "the Input Buffer context banner must print again whenever window, strategies, CBF, Noclip or basu change")
    check("strategy is off: presses are left as made (ground {}, flight {})" in input_buffer and
          'flight ? "in-flight" : "on-ground"' in input_buffer,
          "a press whose strategy is off must log that it was left as made, with the live ground/flight values")
    # basu.input-buffer: never stands down; only prediction is off.
    check('"basu.input-buffer"' in input_buffer and
          "basu.input-buffer is loaded: prediction is off" in input_buffer and
          "otherBufferModLoaded()" in input_buffer and
          "if (!m_fields->directMode && otherBufferModLoaded())" in input_buffer and
          "otherBufferModActive" not in input_buffer and
          "the mod basu.input-buffer is enabled" not in input_buffer,
          "Axis must never stand down for basu.input-buffer; only prediction goes off and buffered clicks go straight to the player")
    # Attribution: MIT code from GMD-Buffer-Mod, licence shipped.
    check("GMD-Buffer-Mod" in input_buffer and "MIT License" in input_buffer and
          (ROOT / "LICENSES" / "MIT-GMD-Buffer-Mod.txt").is_file(),
          "the adapted MIT code must keep its attribution and licence text")
    check('registerCheatKey("level.input_buffer", "Input Buffer")' in config,
          "Input Buffer is an input assist and must trip Safe Mode")
    for key in ("level.input_buffer.window_tier", "level.input_buffer.window",
                "level.input_buffer.ground", "level.input_buffer.flight"):
        check(f'm_ints["{key}"]' in config, f"Input Buffer needs the default for {key}")
    check('f.inputBuffer = getBool("level.input_buffer"' in config and
          "f.inputBufferFlight = std::clamp" in config,
          "the Input Buffer settings must reach the hot-path cache")
    check('{"input",' in shell and "void MobileShell::buildInput(" in shell and
          "case 4: buildInput(col, cw); break;" in shell and
          "case 3: buildBot(col, cw); break;" in shell,
          "the Input Buffer must be a dedicated rail section with its own page after Bot")
    defs_block = shell[shell.index("std::vector<SectionDef> const& sections()"):]
    defs_block = defs_block[:defs_block.index("return defs;")]
    order = [defs_block.index(f'{{"{sid}"') for sid in ("home", "gameplay", "speedhack", "bot", "input", "cosmetic")]
    check(order == sorted(order),
          "the Input section must sit right after Bot (not at the top and not at the bottom of the rail)")
    check(shell.index('{"bot",') < shell.index('{"input",'),
          "Bot must come before Input in the rail")
    check('{"Input Buffer", "level.input_buffer", 4' in shell and
          '{"Block Inputs", "replay.block_inputs", 3' in shell,
          "search and Active Modules must use the new Input (4) and Bot (3) section numbers")
    check('"axis_ic_input_buffer.png"' in shell,
          "the Input Buffer section needs its own icon")
    check("cycleRow(" in shell and '"level.input_buffer.window_tier"' in shell and
          '"level.input_buffer.ground"' in shell and '"level.input_buffer.flight"' in shell,
          "the section must offer the window and both strategy choices")
    check("Input assist: runs made with this on do not count for leaderboards." in shell and
          "Input assist: runs made with this on do not count for leaderboards." in ui,
          "both surfaces must carry the fair-play note")
    check('{"Level", "Input Buffer", "level.input_buffer", makeInputBufferOptions()}' in ui,
          "the Input Buffer popup must be reachable from search and the row gear")

    # --- report ----------------------------------------------------------
    if failures:
        print(f"FAILED: {len(failures)} of {checks} contract checks")
        for f in failures:
            print(f"  - {f}")
        return 1
    print(f"OK: {checks} contract checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
