#!/usr/bin/env python3
"""Check the icon assets the mobile shell draws.

The shell picks an icon density from the size it is about to draw (`-hd` / `-uhd`
next to the base file), so a wrong or missing variant shows up as a blurred or
missing symbol on a phone. Every icon the shell references must ship

  * all three densities, square and power-of-two (64 / 128 / 256), so the base
    variant already covers the drawn size and mipmaps would be legal if a driver
    ever needs them;
  * white RGB with an alpha mask, because the shell tints them with setColor;
  * the same shape at every density, so a stale variant cannot drift.

Usage: icon_assets_test.py [icons-dir]
Exit code 0 when every check passes, 1 otherwise.
"""

import pathlib
import re
import struct
import sys
import zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
ICONS = ROOT / "resources" / "icons"
SIZES = {"": 64, "-hd": 128, "-uhd": 256}
MIN_COVERAGE = 0.004
MAX_COVERAGE = 0.90
MIN_IOU = 0.90


def read_png(path):
    data = path.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path} is not a PNG")
    pos, idat, w, h, depth, ctype = 8, b"", 0, 0, 8, 6
    while pos < len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        kind = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", body[:10])
        elif kind == b"IDAT":
            idat += body
        elif kind == b"IEND":
            break
    if depth != 8 or ctype != 6:
        raise ValueError(f"{path} is not 8-bit RGBA (depth {depth}, type {ctype})")
    raw = zlib.decompress(idat)
    stride = w * 4
    out = bytearray(h * stride)
    prev = bytearray(stride)
    p = 0
    for y in range(h):
        filt = raw[p]
        p += 1
        line = bytearray(raw[p:p + stride])
        p += stride
        if filt == 1:
            for i in range(4, stride):
                line[i] = (line[i] + line[i - 4]) & 0xFF
        elif filt == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 0xFF
        elif filt == 3:
            for i in range(stride):
                a = line[i - 4] if i >= 4 else 0
                line[i] = (line[i] + ((a + prev[i]) >> 1)) & 0xFF
        elif filt == 4:
            for i in range(stride):
                a = line[i - 4] if i >= 4 else 0
                b = prev[i]
                c = prev[i - 4] if i >= 4 else 0
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 0xFF
        out[y * stride:(y + 1) * stride] = line
        prev = line
    return w, h, out


def alpha_mask(px, w, h, size, threshold=128):
    """Box-downsample the alpha channel to `size` and threshold it."""
    mask = bytearray(size * size)
    scale = w / size
    for oy in range(size):
        y0, y1 = int(oy * scale), max(int(oy * scale) + 1, int((oy + 1) * scale + 0.5))
        for ox in range(size):
            x0, x1 = int(ox * scale), max(int(ox * scale) + 1, int((ox + 1) * scale + 0.5))
            total = count = 0
            for y in range(y0, min(y1, h)):
                for x in range(x0, min(x1, w)):
                    total += px[(y * w + x) * 4 + 3]
                    count += 1
            if count and total / count >= threshold:
                mask[oy * size + ox] = 1
    return mask


def iou(a, b):
    inter = union = 0
    for x, y in zip(a, b):
        if x or y:
            union += 1
            if x and y:
                inter += 1
    return inter / union if union else 1.0


def referenced_names():
    names = set()
    for path in (ROOT / "src").rglob("*.cpp"):
        for match in re.finditer(r'"(axis_ic_[a-z0-9_]+\.png)"', path.read_text(errors="ignore")):
            names.add(match.group(1)[:-4])
    return names


def main(argv):
    icons = pathlib.Path(argv[1]) if len(argv) > 1 else ICONS
    failures = []
    checks = 0

    names = referenced_names()
    checks += 2
    if not names:
        failures.append("no axis_ic_*.png reference was found in src/, so nothing is audited")
    checks += 1
    if not icons.is_dir():
        print(f"FAILED: {icons} is not a directory")
        return 1

    shipped = sorted({p.name.rsplit("-hd", 1)[0].rsplit("-uhd", 1)[0].replace(".png", "")
                      for p in icons.glob("axis_ic_*.png")})
    for name in sorted(names - set(shipped)):
        failures.append(f"{name}: referenced by the shell but not shipped")

    for name in sorted(names & set(shipped)):
        masks = {}
        for suffix, expected in SIZES.items():
            checks += 1
            path = icons / f"{name}{suffix}.png"
            if not path.exists():
                failures.append(f"{name}{suffix}: missing ({expected}x{expected} expected)")
                continue
            try:
                w, h, px = read_png(path)
            except ValueError as exc:
                failures.append(f"{name}{suffix}: {exc}")
                continue
            checks += 1
            if (w, h) != (expected, expected):
                failures.append(f"{name}{suffix}: {w}x{h}, expected {expected}x{expected}")
                continue
            checks += 1
            if w & (w - 1):
                failures.append(f"{name}{suffix}: {w} is not a power of two")
            opaque = lit = 0
            coloured = 0
            for i in range(w * h):
                r, g, b, a = px[i * 4:i * 4 + 4]
                if a > 8:
                    lit += 1
                    if a > 248:
                        opaque += 1
                    if r != 255 or g != 255 or b != 255:
                        coloured += 1
            coverage = lit / (w * h)
            checks += 3
            if coverage < MIN_COVERAGE:
                failures.append(f"{name}{suffix}: {coverage:.1%} alpha coverage, the icon looks empty")
            if coverage > MAX_COVERAGE:
                failures.append(f"{name}{suffix}: {coverage:.1%} alpha coverage, the icon is a solid block")
            if coloured:
                failures.append(
                    f"{name}{suffix}: {coloured} non-white texels; the shell tints icons with setColor")
            if opaque == 0:
                failures.append(f"{name}{suffix}: no fully opaque texels, the strokes never reach full alpha")
            masks[suffix] = alpha_mask(px, w, h, 64)

        # The same shape at every density: compare the base with each variant.
        if "" in masks:
            for suffix in ("-hd", "-uhd"):
                if suffix not in masks:
                    continue
                checks += 1
                score = iou(masks[""], masks[suffix])
                if score < MIN_IOU:
                    failures.append(
                        f"{name}{suffix}: shape differs from the base density (IoU {score:.2f} < {MIN_IOU})")

    if failures:
        print(f"FAILED: {len(failures)} icon asset problems")
        for failure in failures:
            print(f"  - {failure}")
        return 1

    print(f"OK: {checks} icon asset checks passed ({len(names & set(shipped))} icons x 3 densities)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
