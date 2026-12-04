"""Dependency-free PNG helpers for the asset tests (8-bit RGB / RGBA sources).

Everything here is deliberately plain Python: the CI job must stay a bare `python3`
with no pip install, so the tests can read the shipped art and the raster
comparisons without Pillow or a browser.
"""

import struct
import zlib


def read_png(path):
    """Return (width, height, channels, pixels) for an 8-bit PNG.

    channels is 4 for RGBA/RGB+alpha sources (the icons) and 3 for RGB.
    """
    data = path.read_bytes() if hasattr(path, "read_bytes") else open(path, "rb").read()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path} is not a PNG")
    pos, idat = 8, b""
    w = h = depth = ctype = 0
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
    if depth != 8:
        raise ValueError(f"{path}: only 8-bit PNGs are supported (got {depth})")
    if ctype == 6:
        ch = 4
    elif ctype == 2:
        ch = 3
    elif ctype == 4:
        ch = 2
    elif ctype == 0:
        ch = 1
    else:
        raise ValueError(f"{path}: unsupported colour type {ctype}")
    raw = zlib.decompress(idat)
    stride = w * ch
    out = bytearray(h * stride)
    prev = bytearray(stride)
    p = 0
    for y in range(h):
        filt = raw[p]
        p += 1
        line = bytearray(raw[p:p + stride])
        p += stride
        if filt == 1:
            for i in range(ch, stride):
                line[i] = (line[i] + line[i - ch]) & 0xFF
        elif filt == 2:
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 0xFF
        elif filt == 3:
            for i in range(stride):
                a = line[i - ch] if i >= ch else 0
                line[i] = (line[i] + ((a + prev[i]) >> 1)) & 0xFF
        elif filt == 4:
            for i in range(stride):
                a = line[i - ch] if i >= ch else 0
                b = prev[i]
                c = prev[i - ch] if i >= ch else 0
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 0xFF
        out[y * stride:(y + 1) * stride] = line
        prev = line
    return w, h, ch, out


def alpha_of(px, ch):
    """Extract an alpha plane (0-255 bytes) from raw pixels."""
    if ch == 4:
        return bytearray(px[3::4])
    if ch == 2:
        return bytearray(px[1::2])
    return bytearray(b"\xff") * (len(px) // ch)


def write_png(path, w, h, rgb):
    raw = b"".join(b"\x00" + bytes(rgb[y * w * 3:(y + 1) * w * 3]) for y in range(h))

    def chunk(kind, body):
        return (struct.pack(">I", len(body)) + kind + body
                + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 6))
    png += chunk(b"IEND", b"")
    open(path, "wb").write(png)


def write_png_rgba(path, size, px):
    raw = b"".join(b"\x00" + bytes(px[y * size * 4:(y + 1) * size * 4]) for y in range(size))

    def chunk(kind, body):
        return (struct.pack(">I", len(body)) + kind + body
                + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF))

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 9))
    png += chunk(b"IEND", b"")
    open(path, "wb").write(png)


def resample_rgba(px, w, h, size, premultiply=True):
    """Resample RGBA pixels to size x size: box filter when shrinking, bilinear when growing."""
    out = bytearray(size * size * 4)
    if size == w == h:
        return bytearray(px)
    shrink = size < w
    for oy in range(size):
        for ox in range(size):
            acc = [0.0, 0.0, 0.0, 0.0]
            if shrink:
                x0, x1 = ox * w / size, (ox + 1) * w / size
                y0, y1 = oy * h / size, (oy + 1) * h / size
                for sy in range(int(y0), min(h, max(int(y0) + 1, int(y1 + 0.999)))):
                    wy = min(y1, sy + 1.0) - max(y0, float(sy))
                    if wy <= 0:
                        continue
                    for sx in range(int(x0), min(w, max(int(x0) + 1, int(x1 + 0.999)))):
                        wx = min(x1, sx + 1.0) - max(x0, float(sx))
                        if wx <= 0:
                            continue
                        wgt = wx * wy
                        i = (sy * w + sx) * 4
                        a = px[i + 3] / 255.0
                        acc[0] += px[i] * (a if premultiply else 1.0) * wgt
                        acc[1] += px[i + 1] * (a if premultiply else 1.0) * wgt
                        acc[2] += px[i + 2] * (a if premultiply else 1.0) * wgt
                        acc[3] += a * wgt
                total = (x1 - x0) * (y1 - y0)
                if premultiply and acc[3] > 1e-6:
                    for k in range(3):
                        acc[k] /= acc[3]
                else:
                    for k in range(3):
                        acc[k] /= max(1e-6, total)
                acc[3] /= max(1e-6, total)
            else:
                fx = min(w - 1.001, (ox + 0.5) * w / size - 0.5)
                fy = min(h - 1.001, (oy + 0.5) * h / size - 0.5)
                x0, y0 = int(fx), int(fy)
                tx, ty = fx - x0, fy - y0
                for dy, wy in ((0, 1 - ty), (1, ty)):
                    for dx, wx in ((0, 1 - tx), (1, tx)):
                        wgt = wx * wy
                        i = ((y0 + dy) * w + (x0 + dx)) * 4
                        a = px[i + 3] / 255.0
                        acc[0] += px[i] * (a if premultiply else 1.0) * wgt
                        acc[1] += px[i + 1] * (a if premultiply else 1.0) * wgt
                        acc[2] += px[i + 2] * (a if premultiply else 1.0) * wgt
                        acc[3] += a * wgt
                if premultiply and acc[3] > 1e-6:
                    for k in range(3):
                        acc[k] /= acc[3]
                acc[3] = min(1.0, max(0.0, acc[3]))
            di = (oy * size + ox) * 4
            for k in range(3):
                out[di + k] = max(0, min(255, int(acc[k] + 0.5)))
            out[di + 3] = max(0, min(255, int(acc[3] * 255.0 + 0.5)))
    return out


def alpha_mask(px, w, h, size, threshold=128):
    """Box-downsample the alpha plane to size x size and threshold it."""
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
