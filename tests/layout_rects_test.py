#!/usr/bin/env python3
"""Compare the shell's composite control rects with the rects measured on the prototype.

The dump comes from `mobile_shell_model_test --dump-rects`, which runs the same layout
code the shell uses to position its controls (sheet panel, header, close button, rows,
action button, rail badge and logo, telemetry bar and slots, ball visibility).

`tests/layout_reference.json` keeps the browser measurement in CSS stage coordinates
(y grows downwards). The dump is in Cocos stage coordinates (y grows upwards), so the
script converts each measured rect with y = stageH - y_css - h before comparing.

The `screen` section compares the same FAB composta at the shell's runtime scale
(designScale), measured on the prototype with its stage scaled by 2 in a 1680x860
window, so even that multiplication is a compared number and not device-only.

Usage: layout_rects_test.py <dump-file>
Exit code 0 when every rect matches within the recorded tolerance, 1 otherwise.
"""

import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent
FIXTURE = ROOT / "layout_reference.json"


def load_dump(path):
    values = {}
    for line in pathlib.Path(path).read_text().splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        key, _, raw = line.partition("=")
        parts = [p for p in raw.split(",")]
        try:
            values[key] = tuple(float(p) for p in parts)
        except ValueError:
            print(f"malformed dump line: {line}")
            return None
    return values


def main(argv):
    if len(argv) != 2:
        print("usage: layout_rects_test.py <dump-file>")
        return 2

    dump = load_dump(argv[1])
    if dump is None:
        return 1

    fixture = json.loads(FIXTURE.read_text())
    layout = fixture["rects"]
    raw = fixture["raw"]
    stage_h = fixture["conditions"]["stage"].split()[1].split("x")[1]
    stage_h = float(stage_h)
    tol = float(layout["tolerance"])

    failures = []
    checks = 0

    def compare_map(mapping, height):
        """Compare one {dump name: fixture measurement} map against the dump."""
        nonlocal checks
        for name, source in mapping.items():
            key = f"rect.{name}"
            if key not in dump:
                failures.append(f"{key}: missing from the dump")
                continue
            if source not in raw:
                failures.append(f"{key}: fixture has no measurement '{source}'")
                continue
            x, y, w, h = raw[source]
            # CSS stage coordinates grow downwards; the dump grows upwards.
            expected = (x, height - y - h, w, h)
            got = dump[key]
            for axis, want, have in zip(("x", "y", "w", "h"), expected, got):
                checks += 1
                if abs(want - have) > tol:
                    failures.append(
                        f"{name}.{axis}: shell places {have:.2f} but the prototype measured {want:.2f} "
                        f"(tolerance {tol})"
                    )

    compare_map(layout["map"], stage_h)

    # The FAB after designScale: the prototype measured with its stage scaled by 2 in a
    # 1680x860 window, so the flip uses that stage height.
    screen = layout.get("screen")
    if screen:
        compare_map(screen["map"], float(screen["stage"].split("x")[1]))

    # Absolute drag bounds (no y flip: the allowed interval is symmetric).
    for name, source in layout.get("bounds", {}).items():
        key = f"bounds.{name}"
        if key not in dump:
            failures.append(f"{key}: missing from the dump")
            continue
        got = dump[key]
        checks += len(got)
        for axis, want, have in zip(("minX", "minY", "maxX", "maxY"), raw[source], got):
            if abs(want - have) > tol:
                failures.append(
                    f"{name}.{axis}: shell places {have:.2f} but the prototype measured {want:.2f} "
                    f"(tolerance {tol})"
                )

    # Plain scalars (snap targets, configured size).
    for name, source in layout.get("scalars", {}).items():
        checks += 1
        if name not in dump:
            failures.append(f"{name}: missing from the dump")
            continue
        got = dump[name][0]
        if abs(raw[source] - got) > tol:
            failures.append(
                f"{name}: shell places {got:.2f} but the prototype measured {raw[source]:.2f} "
                f"(tolerance {tol})"
            )

    # Telemetry slots: the accumulation of the measured label widths and the 12-unit gap.
    items = raw["telemetry.items"]
    for index, item in enumerate(items[:4]):
        key = f"slot.telemetry.{index}"
        checks += 1
        if key not in dump:
            failures.append(f"{key}: missing from the dump")
            continue
        got = dump[key][0]
        if abs(item["x"] - got) > tol:
            failures.append(
                f"{key}: shell places {got:.2f} but the prototype measured {item['x']:.2f} "
                f"(tolerance {tol})"
            )

    # The ball must not be drawn over the open sheet (prototype: opacity 0,
    # pointer-events none, scale 0.65 on the FAB).
    checks += 1
    if "ball.visible" not in dump:
        failures.append("ball.visible: missing from the dump")
    else:
        got = int(dump["ball.visible"][0])
        want = int(layout["ballVisibleWhileShellOpen"])
        if got != want:
            failures.append(
                f"ball.visible: shell reports {got} while the sheet is open, the prototype shows it hidden ({want})"
            )

    if failures:
        print(f"FAILED: {len(failures)} composite rect mismatches")
        for failure in failures:
            print(f"  - {failure}")
        return 1

    print(f"OK: {checks} composite rect checks match the measured prototype (tolerance {tol})")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
