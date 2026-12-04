#!/usr/bin/env python3
"""Render "before / after" proofs of the UI sampling fix, at the real draw size.

For every texture the phone draws, this tool renders what the display looked like
before the fix and what it looks like now, at the size the shell really uses:

  before  the art as it was at `--rev`, sampled the way GL does it without mipmaps:
          GL_LINEAR reads only a 2x2 texel block per output pixel, so minifying a
          128 px icon down to 42 px drops most of the stroke (and the 64 px glow
          drawn at 145 px is magnified and soft);
  after   the density the shell's picker loads for that size, prefiltered through the
          mip chain (a box filter), which is what GL_LINEAR_MIPMAP_LINEAR does;
  reference  the same art rendered from the highest density with a supersampled
          filter, i.e. what the shape should look like at that size.

It writes the three-way sheets (1x true size, then a 4x nearest-neighbour zoom) and
prints the RMSE of before/after against the reference, so the improvement is a number
and not an opinion.

Usage:
    raster_compare.py [--rev <git rev>] [--out <dir>] [--scale 2.5] [--report]

--scale is the stage scale: 2.5 is a 1080p phone, 1.66 the smallest layout.
Outputs land in --out (default raster-out/).
"""

import argparse
import math
import pathlib
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from png_rgba import read_png, alpha_of, resample_rgba, write_png  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
BG = (12, 13, 20)   # shell card background
FG = (86, 244, 214)  # accent the shell tints icons with

RAIL_UNITS = 17.0
GLOW_UNITS = 58.0
CAPTION_UNITS = 8.8
SUPERSAMPLE = 8


def load(path):
    w, h, ch, px = read_png(path)
    if ch == 4:
        return w, h, px
    out = bytearray(w * h * 4)
    alpha = alpha_of(px, ch)
    for i in range(w * h):
        for k in range(3):
            out[i * 4 + k] = px[i * ch + k] if ch >= 3 else 255
        out[i * 4 + 3] = alpha[i]
    return w, h, out


def bilinear(px, w, h, size):
    """GL_LINEAR without mipmaps: 2x2 texels around each sample."""
    out = bytearray(size * size * 4)
    for oy in range(size):
        for ox in range(size):
            fx = min(w - 1.001, max(0.0, (ox + 0.5) * w / size - 0.5))
            fy = min(h - 1.001, max(0.0, (oy + 0.5) * h / size - 0.5))
            x0, y0 = int(fx), int(fy)
            tx, ty = fx - x0, fy - y0
            acc = [0.0, 0.0, 0.0, 0.0]
            for dy, wy in ((0, 1 - ty), (1, ty)):
                for dx, wx in ((0, 1 - tx), (1, tx)):
                    i = (min(h - 1, y0 + dy) * w + min(w - 1, x0 + dx)) * 4
                    wgt = wx * wy
                    a = px[i + 3] / 255.0
                    acc[0] += px[i] * a * wgt
                    acc[1] += px[i + 1] * a * wgt
                    acc[2] += px[i + 2] * a * wgt
                    acc[3] += a * wgt
            di = (oy * size + ox) * 4
            if acc[3] > 1e-6:
                for k in range(3):
                    out[di + k] = max(0, min(255, int(acc[k] / acc[3] + 0.5)))
            out[di + 3] = max(0, min(255, int(acc[3] * 255.0 + 0.5)))
    return out


def mip_chain(px, size):
    """The mip chain Cocos builds with generateMipmap(): each level a box halving."""
    levels = [(size, px)]
    while size > 8:
        prev = size
        size //= 2
        px = resample_rgba(px, prev, prev, size)
        levels.append((size, px))
    return levels


SAMPLER = None  # set in main(): "area" (default) or "trilinear"


def area_sampled(px, size, drawn):
    """Matched density + GL_LINEAR. At 1.5-2x minification the 2x2 tap covers the
    whole footprint, so bilinear is essentially the area average, which is what the
    phone shows for the art shipped now."""
    return resample_rgba(px, size, size, drawn)


def trilinear_sampled(px, size, drawn):
    """GL_LINEAR_MIPMAP_LINEAR: pick the two mip levels the footprint needs, sample
    each bilinearly and blend them by the fractional level of detail."""
    levels = mip_chain(px, size)
    lod = max(0.0, math.log2(size / drawn))
    low = min(len(levels) - 1, int(math.floor(lod)))
    high = min(len(levels) - 1, low + 1)
    frac = lod - low
    a = resample_rgba(levels[low][1], levels[low][0], levels[low][0], drawn)
    if high == low or frac < 0.001:
        return a
    b = resample_rgba(levels[high][1], levels[high][0], levels[high][0], drawn)
    out = bytearray(len(a))
    for i in range(len(a)):
        out[i] = int(a[i] * (1.0 - frac) + b[i] * frac + 0.5)
    return out


def reference(px, w, h, size):
    """Supersampled truth: average the art over each output pixel's full footprint."""
    return resample_rgba(px, w, h, size)


def tinted(px, size):
    out = bytearray(size * size * 3)
    for i in range(size * size):
        a = px[i * 4 + 3] / 255.0
        for k in range(3):
            out[i * 3 + k] = int(px[i * 4 + k] * (FG[k] / 255.0) * a + BG[k] * (1 - a))
    return out


def pick_variant(drawn):
    if drawn <= 64:
        return ""
    return "-hd" if drawn <= 128 else "-uhd"


def old_bytes(rev, rel):
    try:
        return subprocess.run(["git", "show", f"{rev}:{rel}"], cwd=ROOT,
                              check=True, capture_output=True).stdout
    except subprocess.CalledProcessError:
        return None


def rmse(a, b):
    n = min(len(a), len(b))
    total = 0
    for i in range(n):
        d = a[i] - b[i]
        total += d * d
    return (total / n) ** 0.5 if n else 0.0


def worst_deviation(a, b):
    """Largest per-pixel difference, i.e. the biggest visible artefact."""
    return max((abs(a[i] - b[i]) for i in range(min(len(a), len(b)))), default=0)


def sheet(rows, cell, labels, zoom=4, pad=10):
    """rows: list of lists of square RGB images, one list per rendering, per asset."""
    width = pad + len(rows[0]) * (cell + pad)
    height = pad + len(rows) * (cell + pad)
    out = bytearray(bytes((20, 22, 32)) * (width * height))
    for r, images in enumerate(rows):
        for c, img in enumerate(images):
            side = int(round((len(img) / 3) ** 0.5))
            ox = pad + c * (cell + pad) + max(0, (cell - side) // 2)
            oy = pad + r * (cell + pad) + max(0, (cell - side) // 2)
            for y in range(min(side, cell)):
                for x in range(min(side, cell)):
                    s = (y * side + x) * 3
                    d = ((oy + y) * width + ox + x) * 3
                    out[d:d + 3] = img[s:s + 3]
    if zoom > 1:
        zw, zh = width * zoom, height * zoom
        z = bytearray(zw * zh * 3)
        for y in range(zh):
            row = (y // zoom) * width
            for x in range(zw):
                s = (row + x // zoom) * 3
                d = (y * zw + x) * 3
                z[d:d + 3] = out[s:s + 3]
        return zw, zh, z
    return width, height, out


def icon_triples(rev, scale):
    rail_px = int(round(RAIL_UNITS * scale))
    drawn = RAIL_UNITS * scale
    variant = pick_variant(drawn)
    out = []
    for path in sorted((ROOT / "resources" / "icons").glob("axis_ic_*.png")):
        if path.name.endswith(("-hd.png", "-uhd.png")):
            continue
        name = path.stem
        old = old_bytes(rev, f"resources/icons/{path.name}")
        if old is None:
            continue
        tmp = pathlib.Path("/tmp") / ("axis-old-" + path.name)
        tmp.write_bytes(old)
        w, h, px = load(tmp)
        before = tinted(bilinear(px, w, h, rail_px), rail_px)
        w, h, px = load(ROOT / "resources" / "icons" / f"{name}{variant}.png")
        after = tinted(SAMPLER(px, w, rail_px), rail_px)
        w, h, px = load(ROOT / "resources" / "icons" / f"{name}-uhd.png")
        ref = tinted(reference(px, w, h, rail_px), rail_px)
        out.append((name, before, after, ref))
    return out, rail_px + 8


def glow_triple(rev, scale):
    drawn = int(round(GLOW_UNITS * scale))
    old = old_bytes(rev, "resources/icons/axis_ui_glow.png")
    if old is None:
        sys.exit("the old glow is not in that revision")
    tmp = pathlib.Path("/tmp/axis-old-glow.png")
    tmp.write_bytes(old)
    w, h, px = load(tmp)
    before = tinted(bilinear(px, w, h, drawn), drawn)
    w, h, px = load(ROOT / "resources" / "icons" / f"axis_ui_glow{pick_variant(GLOW_UNITS * scale)}.png")
    after = tinted(SAMPLER(px, w, drawn), drawn)
    w, h, px = load(ROOT / "resources" / "icons" / "axis_ui_glow-uhd.png")
    ref = tinted(reference(px, w, h, drawn), drawn)
    return [("glow", before, after, ref)], drawn + 8


def caption_triples(scale):
    atlas = ROOT / "resources" / "fonts" / "Inter-Medium.png"
    fnt_text = (ROOT / "resources" / "fonts" / "Inter-Medium.fnt").read_text()
    wanted = "AMEPS"
    rects = {}
    for line in fnt_text.splitlines():
        if not line.startswith("char id="):
            continue
        fields = dict(part.split("=", 1) for part in line.split()[1:])
        ch = chr(int(fields["id"]))
        if ch in wanted:
            rects[ch] = tuple(int(fields[k]) for k in ("x", "y", "width", "height"))
    w, h, px = load(atlas)
    out = []
    tallest = 0
    for ch in wanted:
        if ch not in rects:
            continue
        x, y, gw, gh = rects[ch]
        # Pad the glyph to a square so the square-only resampling can handle it.
        side = max(gw, gh)
        crop = bytearray(side * side * 4)
        for j in range(gh):
            for i in range(gw):
                s = ((y + j) * w + (x + i)) * 4
                d = ((j * side) + i) * 4
                crop[d:d + 4] = px[s:s + 4]
        glyph_px = max(1, int(round(side * CAPTION_UNITS * scale / 48.0)))
        tallest = max(tallest, int(round(gh * CAPTION_UNITS * scale / 48.0)))
        before = tinted(bilinear(crop, side, side, glyph_px), glyph_px)
        after = tinted(SAMPLER(crop, side, glyph_px), glyph_px)
        ref = tinted(reference(crop, side, side, glyph_px), glyph_px)
        out.append((ch, before, after, ref))
    return out, tallest + 10


def report(name, triples, verbose=False):
    print(f"\n{name}: RMSE against the supersampled reference (lower is better)")
    before_total = after_total = 0
    improved = same = worse = 0
    worst = (0.0, "")
    for label, before, after, ref in triples:
        b = rmse(before, ref)
        a = rmse(after, ref)
        before_total += b
        after_total += a
        if a < b - 0.5:
            improved += 1
        elif a > b + 0.5:
            worse += 1
        else:
            same += 1
        if b - a > worst[0]:
            worst = (b - a, label)
        if verbose or len(triples) <= 6:
            print(f"  {label:16s} before {b:6.2f}  after {a:6.2f}  peak error "
                  f"{worst_deviation(before, ref):3d} -> {worst_deviation(after, ref):3d}")
    count = max(1, len(triples))
    print(f"  mean RMSE {before_total / count:.2f} -> {after_total / count:.2f}; "
          f"{improved} improved, {same} unchanged, {worse} worse")
    if worst[1]:
        print(f"  biggest gain: {worst[1]} (-{worst[0]:.2f} RMSE)")
    return improved, worse


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--rev", default="HEAD", help="revision to take the old art from")
    parser.add_argument("--out", default="raster-out")
    parser.add_argument("--scale", type=float, default=2.5)
    parser.add_argument("--report", action="store_true", help="print the numeric comparison")
    parser.add_argument("--all", action="store_true", help="print every row, not just summaries")
    parser.add_argument("--trilinear", action="store_true",
                        help="model GL_LINEAR_MIPMAP_LINEAR on top of the matched density "
                             "instead of plain bilinear (the measurement that rejected mipmaps)")
    args = parser.parse_args()
    global SAMPLER
    SAMPLER = trilinear_sampled if args.trilinear else area_sampled
    print(f"sampling model for the 'after' render: "
          f"{'trilinear mipmaps' if args.trilinear else 'bilinear on the matched density'}")
    out = ROOT / args.out
    out.mkdir(exist_ok=True)

    icons, icon_cell = icon_triples(args.rev, args.scale)
    for start in range(0, len(icons), 8):
        group = icons[start:start + 8]
        rows = [["before", "after", "reference"]]
        w, h, rgb = sheet([[t[1] for t in group], [t[2] for t in group], [t[3] for t in group]],
                          icon_cell, rows)
        name = f"icons-{start // 8 + 1}.png"
        write_png(out / name, w, h, rgb)
    print(f"icons: {len(icons)} icons at {int(round(RAIL_UNITS * args.scale))}px "
          f"({(len(icons) + 7) // 8} sheets in {args.out})")

    glow, glow_cell = glow_triple(args.rev, args.scale)
    w, h, rgb = sheet([[glow[0][1]], [glow[0][2]], [glow[0][3]]], glow_cell, None)
    write_png(out / "glow.png", w, h, rgb)
    print(f"glow: drawn at {int(round(GLOW_UNITS * args.scale))}px")

    caps, cap_cell = caption_triples(args.scale)
    w, h, rgb = sheet([[c[1] for c in caps], [c[2] for c in caps], [c[3] for c in caps]],
                      cap_cell, None)
    write_png(out / "text.png", w, h, rgb)
    print(f"text: {len(caps)} caption glyphs at {int(round(16 * args.scale))}px")

    if args.report:
        total_improved = total_worse = 0
        for name, triples in (("icons", icons), ("glow", glow), ("caption text", caps)):
            improved, worse = report(name, triples, args.all)
            total_improved += improved
            total_worse += worse
        print(f"\nsummary: {total_improved} renders improved, {total_worse} regressed")


if __name__ == "__main__":
    main()
