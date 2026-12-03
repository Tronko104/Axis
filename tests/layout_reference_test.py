#!/usr/bin/env python3
"""Compare the shell's layout constants against the browser-measured prototype.

`tests/mobile_shell_model_test.cpp --dump` prints the values the shell actually
uses (they come from `src/UI/MobileShellModel.hpp`). `tests/layout_reference.json`
holds the same keys measured with getBoundingClientRect on the real prototype in
Chromium, together with the selectors, the viewport and the derivation of every
number. Any drift fails here, so a constant can no longer change silently.

Run: python3 tests/layout_reference_test.py /tmp/layout_dump.txt
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / "tests/layout_reference.json"


def main() -> int:
    if len(sys.argv) < 2:
        print("usage: layout_reference_test.py <dump file from --dump>")
        return 2

    fixture = json.loads(FIXTURE.read_text(encoding="utf-8"))
    expected: dict[str, float] = fixture["values"]
    tolerance = float(fixture.get("tolerance", 0.51))

    dump = Path(sys.argv[1])
    if not dump.is_file():
        print(f"FAILED: dump file not found: {dump}")
        return 1

    actual: dict[str, float] = {}
    for line in dump.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if not line or "=" not in line:
            continue
        key, _, raw = line.partition("=")
        try:
            actual[key.strip()] = float(raw)
        except ValueError:
            print(f"FAILED: unparsable dump line: {line!r}")
            return 1

    if not actual:
        print("FAILED: the dump is empty, the model exposed no layout reference")
        return 1

    failures: list[str] = []
    for key, want in expected.items():
        if key not in actual:
            failures.append(f"{key}: missing from the model (measured {want:g})")
            continue
        got = actual[key]
        if abs(got - want) > tolerance:
            failures.append(
                f"{key}: shell uses {got:g} but the prototype measured {want:g} "
                f"(tolerance {tolerance:g})"
            )

    for key in actual:
        if key not in expected:
            failures.append(f"{key}: constant is not backed by a measurement in layout_reference.json")

    if failures:
        print(f"FAILED: {len(failures)} layout constant(s) diverge from the measured prototype")
        for f in failures:
            print(f"  - {f}")
        return 1

    print(f"OK: {len(expected)} layout constants match the measured prototype "
          f"(source: {fixture['source']}, measured: {fixture['measuredAt']})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
