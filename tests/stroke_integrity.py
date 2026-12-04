#!/usr/bin/env python3
"""Judge whether the thin strokes survive at the size the phone draws them.

The session's image viewer is not usable here (it returns an empty result even for
untouched PNGs such as resources/fonts/Inter-Medium.png), so this script reads the
drawn image pixel by pixel and reports numbers that describe the strokes, plus an
ASCII render at 1x that a human (or an agent) can actually look at.

For each asset it renders three images at the real draw size:

  before     the art at `--rev`, sampled with GL_LINEAR and no mipmaps (2x2 texels
             per output pixel) - what an oversized texture looks like on the phone;
  after      the density the shell's picker loads now, area-filtered;
  reference  the largest density, area-filtered: the shape with no aliasing.

and measures, on the alpha channel:

  cov        share of pixels that carry ink (alpha > 16)
  holes      background pockets fully enclosed by ink (4-connected). A stroke that
             broke leaves the pocket open, a wall that vanished removes a pocket:
             this is the number that catches the old axis_ic_home.
  parts      ink components of at least 3 px (the glyph's strokes)
  debris     ink components smaller than 3 px (aliasing specks the eye reads as noise)
  hairs      runs of exactly 1 px of ink along a row inside the shape (a stroke that
             thinned to a single texel is the visual signature of 2x2 aliasing)
  smear      share of ink pixels in the mid-alpha band 32..200 (a wide grey halo
             instead of a crisp edge)
  row/col    RMSE of the row-sum and column-sum alpha profiles against the reference,
             in percent of the profile's peak

A render is reported as INTACT when it keeps the reference's holes and parts, adds no
debris, and its profile RMSE stays under PROFILE_TOL percent.

Usage:
    stroke_integrity.py [--rev <git rev>] [--scale 2.5] [--ascii NAME] [--limit N]
"""

import argparse
import pathlib
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from png_rgba import read_png, alpha_of, resample_rgba  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
RAIL_UNITS = 17.0
GLOW_UNITS = 58.0
CAPTION_UNITS = 8.8
PROFILE_TOL = 12.0
RAMP = " .:-=+*#%@"


def load_alpha(path):
    w, h, ch, px = read_png(path)
    return w, h, alpha_of(px, ch)


def area(alpha, size):
    w = h = int(round(len(alpha) ** 0.5))
    rgba = bytearray(w * h * 4)
    for i, a in enumerate(alpha):
        rgba[i * 4 + 3] = a
    out = resample_rgba(rgba, w, h, size)
    return bytearray(out[3::4])


def bilinear(alpha, size):
    """GL_LINEAR, 2x2 taps: the filter the shell uses without a mip chain."""
    w = h = int(round(len(alpha) ** 0.5))
    out = bytearray(size * size)
    for oy in range(size):
        for ox in range(size):
            fx = min(w - 1.001, max(0.0, (ox + 0.5) * w / size - 0.5))
            fy = min(h - 1.001, max(0.0, (oy + 0.5) * h / size - 0.5))
            x0, y0 = int(fx), int(fy)
            tx, ty = fx - x0, fy - y0
            acc = 0.0
            for dy, wy in ((0, 1 - ty), (1, ty)):
                for dx, wx in ((0, 1 - tx), (1, tx)):
                    acc += alpha[min(h - 1, y0 + dy) * w + min(w - 1, x0 + dx)] * wx * wy
            out[oy * size + ox] = int(acc + 0.5)
    return out


def old_alpha(rev, rel):
    data = subprocess.run(["git", "show", f"{rev}:{rel}"], cwd=ROOT,
                          check=True, capture_output=True).stdout
    tmp = pathlib.Path("/tmp") / ("si-old-" + pathlib.Path(rel).name)
    tmp.write_bytes(data)
    return load_alpha(tmp)


def components(mask, size, background=False):
    """4-connected components of a boolean grid; returns a list of sizes."""
    want = not background
    seen = bytearray(size * size)
    sizes = []
    for start in range(size * size):
        if seen[start] or (mask[start] > 0) != want:
            continue
        stack = [start]
        seen[start] = 1
        count = 0
        edge = False
        while stack:
            idx = stack.pop()
            count += 1
            y, x = divmod(idx, size)
            if y in (0, size - 1) or x in (0, size - 1):
                edge = True
            for ny, nx in ((y - 1, x), (y + 1, x), (y, x - 1), (y, x + 1)):
                if 0 <= ny < size and 0 <= nx < size:
                    j = ny * size + nx
                    if not seen[j] and (mask[j] > 0) == want:
                        seen[j] = 1
                        stack.append(j)
        sizes.append((count, edge))
    return sizes


def holes(alpha, size, threshold=64):
    """Background pockets that do not touch the border (a closed outline keeps its own)."""
    mask = bytearray(1 if a <= threshold else 0 for a in alpha)
    return sum(1 for count, edge in components(mask, size, background=True) if not edge and count > 1)


def profile_rmse(a, b, size):
    def sums(img):
        rows = [sum(img[y * size:(y + 1) * size]) for y in range(size)]
        cols = [sum(img[y * size + x] for y in range(size)) for x in range(size)]
        return rows, cols
    ra, ca = sums(a)
    rb, cb = sums(b)
    peak = max(1, max(ra + ca + rb + cb))
    err = 0.0
    count = 0
    for va, vb in list(zip(ra, rb)) + list(zip(ca, cb)):
        err += ((va - vb) / peak * 100.0) ** 2
        count += 1
    return (err / max(1, count)) ** 0.5


def describe(alpha, size):
    ink = [1 if a > 128 else 0 for a in alpha]
    cov = sum(1 for a in alpha if a > 16) / (size * size)
    comps = components(ink, size)
    parts = sum(1 for count, _ in comps if count >= 3)
    debris = sum(1 for count, _ in comps if count < 3)
    hairs = 0
    for y in range(size):
        run = 0
        for x in range(size):
            if ink[y * size + x]:
                run += 1
            else:
                if run == 1:
                    hairs += 1
                run = 0
        if run == 1:
            hairs += 1
    lit = sum(1 for a in alpha if a > 16)
    smear = sum(1 for a in alpha if 32 < a < 200) / max(1, lit)
    return {
        "cov": cov,
        "holes": holes(alpha, size),
        "parts": parts,
        "debris": debris,
        "hairs": hairs,
        "smear": smear,
    }


def ascii_art(alpha, size):
    lines = []
    for y in range(size):
        row = ""
        for x in range(size):
            a = alpha[y * size + x]
            row += RAMP[min(len(RAMP) - 1, a * len(RAMP) // 256)]
        lines.append(row)
    return lines


def assets(rev, scale):
    """(label, before alpha, after alpha, reference alpha, drawn px)"""
    rail = int(round(RAIL_UNITS * scale))
    out = []
    for path in sorted((ROOT / "resources" / "icons").glob("axis_ic_*.png")):
        if path.name.endswith(("-hd.png", "-uhd.png")):
            continue
        name = path.stem
        drawn = RAIL_UNITS * scale
        suffix = "" if drawn <= 64 else ("-hd" if drawn <= 128 else "-uhd")
        try:
            w, h, old = old_alpha(rev, f"resources/icons/{path.name}")
        except subprocess.CalledProcessError:
            continue
        w, h, new = load_alpha(ROOT / "resources" / "icons" / f"{name}{suffix}.png")
        w, h, ref = load_alpha(ROOT / "resources" / "icons" / f"{name}-uhd.png")
        out.append((name, bilinear(old, rail), area(new, rail), area(ref, rail), rail))

    glow_px = int(round(GLOW_UNITS * scale))
    w, h, old = old_alpha(rev, "resources/icons/axis_ui_glow.png")
    w, h, new = load_alpha(ROOT / "resources" / "icons" /
                           f"axis_ui_glow{'' if glow_px <= 64 else ('-hd' if glow_px <= 128 else '-uhd')}.png")
    w, h, ref = load_alpha(ROOT / "resources" / "icons" / "axis_ui_glow-uhd.png")
    out.append(("axis_ui_glow", bilinear(old, glow_px), area(new, glow_px), area(ref, glow_px), glow_px))

    # One narrow caption glyph: 48 px stem in the atlas drawn at 8.8 design units.
    fnt = (ROOT / "resources" / "fonts" / "Inter-Medium.fnt").read_text()
    rect = None
    for line in fnt.splitlines():
        if line.startswith("char id=69 "):  # 'E': straight stems, worst case for minification
            fields = dict(p.split("=", 1) for p in line.split()[1:])
            rect = tuple(int(fields[k]) for k in ("x", "y", "width", "height"))
    if rect:
        x, y, gw, gh = rect
        w, h, atlas = load_alpha(ROOT / "resources" / "fonts" / "Inter-Medium.png")
        side = max(gw, gh)
        crop = bytearray(side * side)
        for j in range(gh):
            for i in range(gw):
                crop[j * side + i] = atlas[(y + j) * w + (x + i)]
        glyph_px = max(4, int(round(side * CAPTION_UNITS * scale / 48.0)))
        out.append(("caption E", bilinear(crop, glyph_px), area(crop, glyph_px),
                    area(crop, glyph_px), glyph_px))
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--rev", default="da51e23", help="revision that holds the old art")
    parser.add_argument("--scale", type=float, default=2.5)
    parser.add_argument("--ascii", default="", help="print the 1x ASCII render of this asset")
    parser.add_argument("--limit", type=int, default=0, help="only print the first N rows")
    args = parser.parse_args()

    rows = assets(args.rev, args.scale)
    print(f"{len(rows)} assets at {int(round(RAIL_UNITS * args.scale))}px "
          f"(rail) / {int(round(GLOW_UNITS * args.scale))}px (glow), stage scale {args.scale}\n")
    print(f"{'asset':22s} {'px':>3s} | {'before cov/holes/hairs/smear':30s} | "
          f"{'after cov/holes/hairs/smear':30s} | {'ref holes/parts':14s} | verdict")
    intact = broken = 0
    shown = 0
    for name, before, after, ref, px in rows:
        size = int(round(len(after) ** 0.5))
        db, da, dr = describe(before, size), describe(after, size), describe(ref, size)
        err = profile_rmse(after, ref, size)
        ok = (da["holes"] == dr["holes"] and da["parts"] == dr["parts"]
              and da["debris"] <= dr["debris"] and err <= PROFILE_TOL)
        intact += ok
        broken += not ok
        if args.limit and shown >= args.limit:
            continue
        shown += 1
        print(f"{name:22s} {px:3d} | {db['cov']*100:4.1f}% {db['holes']:2d} {db['hairs']:3d} "
              f"{db['smear']*100:4.0f}%          | {da['cov']*100:4.1f}% {da['holes']:2d} "
              f"{da['hairs']:3d} {da['smear']*100:4.0f}%          | {dr['holes']:2d} / {dr['parts']:2d}"
              f"         | {'INTACT' if ok else 'CHECK'} (row/col {err:4.1f}%)")
    print(f"\n{intact} renders keep the reference's strokes, {broken} need a look")

    if args.ascii:
        for name, before, after, ref, px in rows:
            if name != args.ascii:
                continue
            size = int(round(len(after) ** 0.5))
            art_b, art_a, art_r = (ascii_art(before, size), ascii_art(after, size),
                                   ascii_art(ref, size))
            print(f"\n{name} at {px}px  |  before (GL_LINEAR on the old art)  |  "
                  f"after (shipped density)  |  reference")
            for i in range(size):
                print(f"  {art_b[i]}   {art_a[i]}   {art_r[i]}")


if __name__ == "__main__":
    main()
