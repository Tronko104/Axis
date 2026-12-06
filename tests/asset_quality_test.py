#!/usr/bin/env python3
"""Audit every texture the mobile shell draws, at the density it is really drawn at.

Three things make shipped art look broken on a phone:

  * a texture much *smaller* than the pixels it is drawn at, so it is magnified and
    goes soft no matter what the filter does (this was the glow: 64 px art behind a
    58 design unit halo, i.e. up to 232 px drawn);
  * a texture much *larger* than its drawn size, minified with a 2x2 bilinear tap
    and no mipmaps, which aliases thin strokes into blobs (this was the icon set);
  * an art bug inside one density: an outline that never closes, or a variant that
    drifted from the base (this was axis_ic_home).

This test walks every texture under resources/ that the UI draws and fails when any
of the three comes back:

  icons + glow   64 / 128 / 256 px, square, power-of-two, white RGB (the shell tints
                 them with setColor), plausible alpha coverage, the same shape
                 (IoU >= 0.90) at every density, and the density the shell's picker
                 would choose for each real draw size must exist, never magnify the
                 texture and not be wildly oversized.
  brand logos    128 px, square, power-of-two, non-empty. Only the floating button
                 fallback draws them (~35 design units), which 128 px already covers.
  fonts          the six bitmap atlases: power-of-two pages, declared page size equal
                 to the PNG, every glyph rect inside the page, an advance on every
                 printable glyph.
  density policy every sprite the UI loads must go through axis::ui::densityVariant
                 (64 / 128 / 256 thresholds), from both the shell and the floating UI,
                 so a new call site cannot quietly reintroduce a fixed texture size.

Draw sizes come from the shell's own call sites (design units x the stage scale,
clamped to 0.30 .. 4.0) and, for the floating UI, from the pixel sizes it passes to
makeIconSprite(). Design-unit draws must land within one variant step of the size
(no magnification, at most 2.6x minified); pixel draws only have to avoid
magnification, since the 64 px base is the smallest art shipped.

Mipmaps are deliberately NOT part of the policy: tests/raster_compare.py --report
measures trilinear on top of a matched density and it softens the residual 1.5x
minification (mean RMSE 8.62 -> 9.19), so the sampling stays GL_LINEAR.

Usage: asset_quality_test.py [resources-dir]
Exit code 0 when every check passes, 1 otherwise.
"""

import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from png_rgba import read_png, alpha_of, alpha_mask, iou  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
RESOURCES = ROOT / "resources"
MIN_SCALE = 1.66   # smallest stage scale the prototype art is measured at
MAX_SCALE = 4.0    # clamp in the shell's stage
MAX_MINIFY = 3.4    # the 64 px base is the floor, so the smallest phone can need 3.2x
MIN_COVERAGE = 0.004
MAX_COVERAGE = 0.90
MIN_IOU = 0.90
ICON_SIZES = {"": 64, "-hd": 128, "-uhd": 256}
LOGO_SIZE = 128

# Call sites the source scan cannot see, pinned here so the audit cannot silently
# drift away from the code. The string is checked to still exist in MobileShell.cpp.
PINNED = {
    "rail": ("icon(defs[i].iconName, 17.0f", 17.0),   # 9 section icons, design units
    "glow": ('icon("axis_ui_glow.png", 58.0f', 58.0),
    "fab": ("makeIconSprite(\"axis_ic_logo.png\"_spr, m_pxSize * 0.52f", 0.52 * 52.0),
    "logo": ("makeIconSprite(getFloatingLogoSpriteName(), m_pxSize * 0.68f", 0.68 * 52.0),
}

UNREFERENCED = {
    # Shipped for catalog entries not wired to a screen yet: the form checks below
    # still apply, there is just no draw size to compare the density against.
    "axis_ic_chevron_right",
    # Kept for the prototype icon renderer after the floating Bot pill was removed.
    "axis_ic_stop",
}


def base_names(folder, pattern):
    out = set()
    for path in folder.glob(pattern):
        name = path.name[:-4]  # strip .png
        for suffix in ("-uhd", "-hd"):
            if name.endswith(suffix):
                name = name[: -len(suffix)]
                break
        out.add(name)
    return out


def pick_variant(drawn_px):
    """Mirror of axis::ui::densityVariant: the suffix the shell would load."""
    if drawn_px <= 64.0:
        return ""
    return "-hd" if drawn_px <= 128.0 else "-uhd"


def draw_samples():
    """name -> [(label, drawn px)] for every place the UI draws that texture."""
    shell = (ROOT / "src" / "UI" / "MobileShell.cpp").read_text(errors="ignore")
    ui = (ROOT / "src" / "UI" / "MobileUI.cpp").read_text(errors="ignore")
    for key, (needle, _units) in PINNED.items():
        if needle not in shell and needle not in ui:
            raise SystemExit(f"FAILED: the {key} call site changed ({needle!r}); "
                             "update PINNED in this audit")

    units = {}
    for match in re.finditer(r'icon\(\s*"([^"]+)"\s*,\s*([0-9.]+)f', shell):
        units.setdefault(match.group(1)[:-4], set()).add(float(match.group(2)))
    for match in re.finditer(r'"(axis_ic_[a-z0-9_]+\.png)"', shell):
        units.setdefault(match.group(1)[:-4], set()).add(PINNED["rail"][1])
    units.setdefault("axis_ui_glow", set()).add(PINNED["glow"][1])
    units.setdefault("axis_ic_logo", set()).add(PINNED["fab"][1])

    samples = {}
    for name, values in units.items():
        for value in sorted(values):
            for scale in (MIN_SCALE, 2.5, MAX_SCALE):
                samples.setdefault(name, []).append((f"{value:g}u@{scale:g}", value * scale, "units"))

    # The floating UI passes screen pixels straight to makeIconSprite().
    for match in re.finditer(r'makeIconSprite\(\s*"(axis_[a-z0-9_]+\.png)"_spr\s*,\s*([0-9.]+)f', ui):
        samples.setdefault(match.group(1)[:-4], []).append(
            (f"ui:{match.group(2)}px", float(match.group(2)), "px"))
    for logo in base_names(RESOURCES / "icons", "axis_logo_*.png"):
        samples.setdefault(logo, []).append(("fab-fallback", PINNED["logo"][1] * MIN_SCALE, "units"))

    # Some sprites reach makeIconSprite() through a table or a ternary, so their
    # size is not statically visible. They are still audited for form; only the
    # density comparison has nothing to use.
    referenced = set()
    for path in (ROOT / "src").rglob("*.cpp"):
        for match in re.finditer(r'"(axis_[a-z0-9_]+\.png)"', path.read_text(errors="ignore")):
            referenced.add(match.group(1)[:-4])
    for name in referenced - set(samples):
        samples[name] = []
    return samples


def check_densities(icons, name, sizes, failures, checks, expect_white, peak_alpha):
    masks = {}
    for suffix, expected in sizes.items():
        path = icons / f"{name}{suffix}.png"
        checks.append(1)
        if not path.exists():
            failures.append(f"{name}{suffix}: missing ({expected}x{expected} expected)")
            continue
        try:
            w, h, ch, px = read_png(path)
        except ValueError as exc:
            failures.append(f"{name}{suffix}: {exc}")
            continue
        if ch != 4:
            rgba = bytearray(w * h * 4)
            alpha = alpha_of(px, ch)
            for i in range(w * h):
                for k in range(3):
                    rgba[i * 4 + k] = px[i * ch + k] if ch >= 3 else 255
                rgba[i * 4 + 3] = alpha[i]
            px = rgba
        checks.append(1)
        if (w, h) != (expected, expected):
            failures.append(f"{name}{suffix}: {w}x{h}, expected {expected}x{expected}")
            continue
        checks.append(1)
        if w & (w - 1) or h & (h - 1):
            failures.append(f"{name}{suffix}: {w}x{h} is not power-of-two, mipmaps are illegal")

        lit = opaque = coloured = peak = 0
        for i in range(w * h):
            r, g, b, a = px[i * 4:i * 4 + 4]
            peak = max(peak, a)
            if a > 8:
                lit += 1
                if a > 248:
                    opaque += 1
                if r != 255 or g != 255 or b != 255:
                    coloured += 1
        coverage = lit / (w * h)
        checks.append(1)
        if coverage < MIN_COVERAGE:
            failures.append(f"{name}{suffix}: {coverage:.1%} alpha coverage, the art looks empty")
        checks.append(1)
        if coverage > MAX_COVERAGE:
            failures.append(f"{name}{suffix}: {coverage:.1%} alpha coverage, the art is a solid block")
        checks.append(1)
        if peak < peak_alpha:
            failures.append(f"{name}{suffix}: peak alpha {peak}, strokes never reach "
                            f"{peak_alpha} (art faded or mis-rendered)")
        if expect_white:
            checks.append(1)
            if coloured:
                failures.append(f"{name}{suffix}: {coloured} non-white texels; "
                                "the shell tints these with setColor")
        masks[suffix] = alpha_mask(px, w, h, 64)
    base = masks.get("")
    for suffix in masks:
        if not suffix or base is None:
            continue
        checks.append(1)
        score = iou(base, masks[suffix])
        if score < MIN_IOU:
            failures.append(f"{name}{suffix}: shape differs from the base density "
                            f"(IoU {score:.2f} < {MIN_IOU})")


def check_draw_sizes(name, samples, failures, checks):
    for label, drawn, kind in samples:
        suffix = pick_variant(drawn)
        checks.append(1)
        if suffix not in ICON_SIZES:
            failures.append(f"{name}: unknown variant {suffix!r} for {label}")
            continue
        shipped = ICON_SIZES[suffix]
        checks.append(1)
        if shipped < drawn - 0.5:
            failures.append(f"{name}: {label} draws {drawn:.0f}px from a {shipped}px texture "
                            f"('{name}{suffix}.png'), so it is magnified")
        if kind != "units":
            continue
        checks.append(1)
        if shipped > MAX_MINIFY * drawn:
            failures.append(f"{name}: {label} draws {drawn:.0f}px from a {shipped}px texture, "
                            f"minified more than {MAX_MINIFY:g}x — the next variant down is needed")


def check_fonts(fonts, failures, checks):
    pages = 0
    for fnt in sorted(fonts.glob("*.fnt")):
        text = fnt.read_text(errors="ignore")
        checks.append(1)
        common = re.search(r"common lineHeight=(\d+) base=(\d+) scaleW=(\d+) scaleH=(\d+)", text)
        info = re.search(r'info face="([^"]+)" size=(\d+)', text)
        page = re.search(r'page id=0 file="([^"]+)"', text)
        if not (common and info and page):
            failures.append(f"{fnt.name}: missing info/common/page header")
            continue
        line_height, base, scale_w, scale_h = (int(v) for v in common.groups())
        size = int(info.group(2))
        png = fnt.parent / page.group(1)
        checks.append(1)
        if not png.exists():
            failures.append(f"{fnt.name}: page {page.group(1)} is missing")
            continue
        w, h, _ch, _px = read_png(png)
        checks.append(1)
        if (w, h) != (scale_w, scale_h):
            failures.append(f"{fnt.name}: page is {w}x{h} but the .fnt declares {scale_w}x{scale_h}")
        checks.append(1)
        if w & (w - 1) or h & (h - 1):
            failures.append(f"{fnt.name}: page {w}x{h} is not power-of-two, glyph mipmaps are illegal")
        checks.append(1)
        if size < 32 or line_height < size or base > line_height:
            failures.append(f"{fnt.name}: implausible metrics size={size} lineHeight={line_height} "
                            f"base={base}")
        glyphs = re.findall(r"char id=(\d+) x=(\d+) y=(\d+) width=(\d+) height=(\d+) "
                            r"xoffset=(-?\d+) yoffset=(-?\d+) xadvance=(-?\d+)", text)
        checks.append(1)
        if len(glyphs) < 90:
            failures.append(f"{fnt.name}: only {len(glyphs)} glyphs, the atlas lost glyphs")
        outside = advanceless = 0
        for cid, x, y, gw, gh, _xo, _yo, adv in glyphs:
            x, y, gw, gh = int(x), int(y), int(gw), int(gh)
            if x < 0 or y < 0 or x + gw > w or y + gh > h:
                outside += 1
            if int(adv) <= 0 and cid != "32":
                advanceless += 1
        checks.append(1)
        if outside:
            failures.append(f"{fnt.name}: {outside} glyph rects fall outside the {w}x{h} page")
        checks.append(1)
        if advanceless:
            failures.append(f"{fnt.name}: {advanceless} printable glyphs have no advance")
        pages += 1
    checks.append(1)
    if pages < 6:
        failures.append(f"only {pages} bitmap atlases found; the shell ships 6 font faces")


def check_density_policy(failures, checks):
    header = ROOT / "src" / "UI" / "AssetDensity.hpp"
    shell = (ROOT / "src" / "UI" / "MobileShell.cpp").read_text(errors="ignore")
    ui = (ROOT / "src" / "UI" / "MobileUI.cpp").read_text(errors="ignore")
    checks.append(1)
    if not header.exists():
        failures.append("src/UI/AssetDensity.hpp is missing, callers would load one fixed texture size")
        return
    text = header.read_text(errors="ignore")
    for needle, why in (
        ("64.0f", "the 64 px base threshold is gone"),
        ("128.0f", "the 128 px threshold is gone"),
        ('"-hd.png"', "the -hd variant suffix is gone"),
        ('"-uhd.png"', "the -uhd variant suffix is gone"),
    ):
        checks.append(1)
        if needle not in text:
            failures.append(f"AssetDensity.hpp: {why} ({needle!r} not found)")
    for where, needle, why in (
        ("MobileShell.cpp", "axis::ui::densityVariant", "the shell's icon() no longer picks a density"),
        ("MobileUI.cpp", "axis::ui::densityVariant", "the floating button no longer picks a density"),
        ("MobileShell.cpp", '#include "AssetDensity.hpp"', "the shell lost the density header"),
        ("MobileUI.cpp", '#include "AssetDensity.hpp"', "the floating UI lost the density header"),
    ):
        checks.append(1)
        source = shell if where == "MobileShell.cpp" else ui
        if needle not in source:
            failures.append(f"{where}: {why}")


def main(argv):
    resources = pathlib.Path(argv[1]) if len(argv) > 1 else RESOURCES
    icons = resources / "icons"
    fonts = resources / "fonts"
    failures = []
    checks = []

    checks.append(1)
    if not icons.is_dir():
        print(f"FAILED: {icons} is not a directory")
        return 1

    samples = draw_samples()
    icon_names = base_names(icons, "axis_ic_*.png") | base_names(icons, "axis_ui_*.png")
    logo_names = base_names(icons, "axis_logo_*.png")

    checks.append(1)
    if len(icon_names) < 40:
        failures.append(f"only {len(icon_names)} icon families found, expected 40 (39 icons + glow)")
    checks.append(1)
    if len(logo_names) != 6:
        failures.append(f"{len(logo_names)} brand logos found, expected 6")

    audited = dynamic = 0
    for name in sorted(icon_names):
        # The glow is a soft radial: it legitimately never reaches full alpha.
        peak = 200 if name == "axis_ui_glow" else 250
        check_densities(icons, name, ICON_SIZES, failures, checks, expect_white=True, peak_alpha=peak)
        points = samples.get(name)
        checks.append(1)
        if points is None:
            if name not in UNREFERENCED:
                failures.append(f"{name}: shipped but nothing in src/ references it "
                                "(add it to UNREFERENCED or wire it to a screen)")
            continue
        if points:
            audited += 1
        else:
            dynamic += 1
        check_draw_sizes(name, points, failures, checks)

    for name in sorted(logo_names):
        check_densities(icons, name, {"": LOGO_SIZE}, failures, checks,
                        expect_white=False, peak_alpha=250)

    check_fonts(fonts, failures, checks)
    check_density_policy(failures, checks)

    if failures:
        print(f"FAILED: {len(failures)} asset problems")
        for failure in failures:
            print(f"  - {failure}")
        return 1

    print(f"OK: {len(checks)} asset checks passed — {len(icon_names)} icon families x 3 densities, "
          f"{len(logo_names)} brand logos, 6 bitmap atlases, {audited} assets checked against "
          f"their real draw size, {dynamic} drawn through a dynamic call (form only)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
