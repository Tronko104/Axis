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
    model = read(MODEL)
    config = read(CONFIG)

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
        for banned in ("getBool(e.key", "getBool(key", "isKeyFlaggedByRuleset("):
            check(banned not in fill_active,
                  f"fillActive must not filter the list with '{banned}'; the active set comes "
                  "from Config::getActiveCheatKeys() only")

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
        check("afterChange()" in disable_all,
              "Disable All must publish the new state through afterChange()")
        check("queueInMainThread" not in disable_all,
              "Disable All must not hand-roll the deferred rebuild; "
              "afterChange() -> scheduleActiveSheetRebuild() owns it")

    # The sheet-rebuild path is deferred and coalesced, so flipping a switch inside
    # the sheet cannot destroy the menu that is dispatching the click.
    check("void MobileShell::scheduleActiveSheetRebuild()" in shell,
          "scheduleActiveSheetRebuild() must exist")
    rebuild = body_of(shell, "void MobileShell::scheduleActiveSheetRebuild()")
    check(rebuild is not None and "openSheet(4)" in rebuild,
          "the deferred rebuild must reopen the Active Modules sheet")
    check(rebuild is not None and "m_sheetRebuildQueued" in rebuild,
          "the deferred rebuild must coalesce, not queue one rebuild per tap")
    check("m_bools[key] = false;" in config,
          "Config::disableAllFlaggedCheats must clear every registered cheat key")

    # --- floating ball lifecycle ---------------------------------------
    init_shell = body_of(shell, "bool MobileShell::initShell()")
    check(init_shell is not None, "MobileShell::initShell not found")
    check(init_shell is not None and "setFloatingButtonHidden(true)" in init_shell,
          "initShell must hide the floating ball")
    check(init_shell is not None and "this->scheduleActiveSheetRebuild();" in init_shell,
          "afterChange must go through scheduleActiveSheetRebuild()")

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
