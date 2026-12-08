#!/usr/bin/env python3
"""Desktop/Android hack parity.

The Android shell draws its pages from a hand-written catalogue
(`catalog()` in `src/UI/MobileShell.cpp`) and its search, Active Modules sheet
and favourites list rank that same catalogue. A row that is drawn on a page but
missing from the catalogue is therefore invisible to search, and a hack that
exists only in the desktop menu (`Theme::toggle` in `src/UI/*.cpp`) never
reaches Android at all. Fast Chests was exactly that bug.

Three contracts, all parsed from the sources (no hand-maintained list):

1. every toggle a shell page draws (`addToggle(...)`) has a catalogue entry;
2. every hack the desktop menu draws is reachable on Android: a catalogue
   entry, a toggle inside a hack's own options popup (`MobileUI.cpp`), or an
   explicit desktop-only exclusion below;
3. the catalogue itself is well formed: unique keys, section 0..8.

Adding a hack to the desktop menu without adding it to the shell now fails CI.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

KEY_RE = re.compile(
    r'"((?:level|cosmetic|creator|bypass|status|speedhack|replay|universal|'
    r'interface|home|cheat_safety|keybinds|display|utility)\.[a-z0-9_.]+)"'
)

# Settings that genuinely cannot exist on Android: desktop window/GL state,
# desktop theme, the updater and the mouse. Everything else has to be reachable
# in the mobile menu.
DESKTOP_ONLY = {
    "home.theme.dark_text": "desktop dashboard text palette",
    "home.auto_scale": "desktop window auto-scale",
    "home.auto_select": "desktop dashboard auto-select on open",
    "home.auto_update": "desktop updater",
    "home.indicator_dot": "desktop Axis button indicator",
    "universal.lock_cursor": "desktop mouse lock",
    "display.vsync": "desktop vertical sync",
    "display.fullscreen": "desktop fullscreen",
}

checks = 0
failures: list[str] = []


def check(ok: bool, message: str) -> None:
    global checks
    checks += 1
    if not ok:
        failures.append(message)


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8")


def desktop_hacks() -> dict[str, str]:
    """key -> label for every Theme::toggle the desktop menu draws."""
    hacks: dict[str, str] = {}
    for path in sorted((ROOT / "src/UI").glob("*.cpp")):
        src = path.read_text(encoding="utf-8")
        for m in re.finditer(r'Theme::toggle\(\s*"([^"]*)"\s*,\s*"([^"]+)"', src):
            hacks.setdefault(m.group(2), m.group(1))
    return hacks


def catalogue() -> dict[str, tuple[str, int]]:
    """key -> (label, section) from catalog() in MobileShell.cpp."""
    entries: dict[str, tuple[str, int]] = {}
    src = read("src/UI/MobileShell.cpp")
    for m in re.finditer(r'\{"([^"]+)",\s*"([^"]+)",\s*(\d+),\s*"([^"]*)"', src):
        label, key, section = m.group(1), m.group(2), int(m.group(3))
        if key in entries:
            check(False, f"catalogue lists {key} twice")
        entries[key] = (label, section)
    return entries


def declared_keys() -> set[str]:
    """Every config key Config.cpp declares (the defaults snapshot)."""
    return set(KEY_RE.findall(read("src/Core/Config.cpp")))


def toggles(rel: str) -> dict[str, str]:
    """key -> label for every literal addToggle(...) in a source file.

    The shell's page builders take (card, label, key); the MobileUI option
    builders take (label, key). Both signatures are parsed.
    """
    found: dict[str, str] = {}
    src = read(rel)
    for pattern in (
        r'addToggle\(\s*"([^"]+)"\s*,\s*"([^"]+)"',
        r'addToggle\(\s*[^,\n]+,\s*"([^"]+)"\s*,\s*"([^"]+)"',
    ):
        for m in re.finditer(pattern, src):
            found.setdefault(m.group(2), m.group(1))
    return found


def main() -> int:
    cat = catalogue()
    page_rows = toggles("src/UI/MobileShell.cpp")
    popup_rows = toggles("src/UI/MobileUI.cpp")
    desktop = desktop_hacks()
    declared = declared_keys()

    check(len(cat) > 100, f"catalogue parsed only {len(cat)} entries")
    check(len(desktop) > 100, f"desktop menu parsed only {len(desktop)} toggles")

    # 1. A drawn row must be searchable: search ranks the catalogue only.
    for key, label in sorted(page_rows.items()):
        check(key in cat, f"row '{label}' ({key}) is drawn on a page but missing from catalog()")

    # 2. Desktop parity.
    for key, label in sorted(desktop.items()):
        if key in DESKTOP_ONLY:
            continue
        check(
            key in cat or key in popup_rows,
            f"desktop hack '{label}' ({key}) is missing from the Android menu "
            f"and from every hack options popup",
        )

    # 3. No dead switches: a toggle without a Config default answers hasBool()
    #    false, so the row cannot even draw its state. `cosmetic.no_camera` was
    #    exactly that on the desktop menu.
    for key, label in sorted(desktop.items()):
        check(
            key in declared,
            f"desktop toggle '{label}' ({key}) has no Config default",
        )

    # 4. Catalogue shape and real keys.
    for key, (label, section) in sorted(cat.items()):
        check(0 <= section <= 8, f"catalogue entry '{label}' ({key}) has section {section}")
        check(bool(label.strip()), f"catalogue entry {key} has an empty label")
        check(key in declared, f"catalogue entry '{label}' ({key}) is not a declared config key")

    if failures:
        print("FAIL: desktop/Android parity", file=sys.stderr)
        for f in failures:
            print("  -", f, file=sys.stderr)
        print(f"({checks} checks, {len(failures)} failed)", file=sys.stderr)
        return 1

    print(
        f"OK: {checks} parity checks passed "
        f"({len(cat)} catalogue entries, {len(page_rows)} page rows, "
        f"{len(popup_rows)} popup toggles, {len(desktop)} desktop toggles, "
        f"{len(DESKTOP_ONLY)} desktop-only exclusions)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
