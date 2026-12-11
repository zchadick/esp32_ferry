# The optional logo at the top left of the screen: converts the PNG named by CONFIG_LOGO_FILE in
# include/config.local.h into an LVGL image, src/ui/logo_image.local.c (ignored by git, like the
# settings, so a business's logo stays out of the repo). Without CONFIG_LOGO_FILE it writes a file
# with no logo.
#
# PlatformIO runs this before each build of the board and the simulator (extra_scripts in
# platformio.ini). It can also run by hand:  python3 tools/logo/logo.py
#
# Plain Python, nothing to install: it reads non-interlaced PNGs (any color type, 1-16 bits), trims
# fully transparent borders, scales the logo down to fit LOGO_MAX_W x LOGO_MAX_H (never up), and
# writes RGB565 pixels with an alpha byte each (LV_IMG_CF_TRUE_COLOR_ALPHA, LV_COLOR_16_SWAP 0).

import os
import re
import struct
import sys
import zlib

LOGO_MAX_W = 316  # the map column (340 px) less its 12 px margins
LOGO_MAX_H = 70   # the space above the map column (83 px) less margins
VERSION = 1       # bump when the output changes, so existing files are rebuilt


class LogoError(Exception):
    pass


def read_setting(project_dir):
    """The CONFIG_LOGO_FILE path from config.local.h (else config.example.h), or None."""
    for name in ("config.local.h", "config.example.h"):
        path = os.path.join(project_dir, "include", name)
        if os.path.exists(path):
            with open(path, encoding="utf-8") as f:
                for line in f:
                    m = re.match(r'\s*#\s*define\s+CONFIG_LOGO_FILE\s+"([^"]*)"', line)
                    if m:
                        return m.group(1) or None
            return None
    return None


def decode_png(data):
    """Returns (width, height, rows of RGBA tuples)."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise LogoError("not a PNG file")
    pos, idat, palette, trns = 8, [], None, None
    width = height = depth = color = interlace = None
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        chunk = data[pos + 8:pos + 8 + length]
        if kind == b"IHDR":
            width, height, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", chunk)
        elif kind == b"PLTE":
            palette = [tuple(chunk[i:i + 3]) for i in range(0, len(chunk), 3)]
        elif kind == b"tRNS":
            trns = chunk
        elif kind == b"IDAT":
            idat.append(chunk)
        pos += 12 + length
    if width is None:
        raise LogoError("no IHDR chunk")
    if interlace:
        raise LogoError("interlaced PNGs aren't supported: save it without interlacing")
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}.get(color)
    if channels is None:
        raise LogoError(f"unknown PNG color type {color}")
    raw = zlib.decompress(b"".join(idat))
    bits = channels * depth
    stride = (width * bits + 7) // 8
    bpp = max(1, bits // 8)
    rows, prev, pos = [], bytearray(stride), 0
    for _ in range(height):
        kind, line = raw[pos], bytearray(raw[pos + 1:pos + 1 + stride])
        pos += 1 + stride
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            if kind == 1:
                line[i] = (line[i] + a) & 255
            elif kind == 2:
                line[i] = (line[i] + b) & 255
            elif kind == 3:
                line[i] = (line[i] + ((a + b) >> 1)) & 255
            elif kind == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        # Samples, scaled to 8 bits (palette indexes kept as they are)
        if depth == 16:
            samples = [line[i] for i in range(0, stride, 2)]
        elif depth == 8:
            samples = list(line)
        else:
            per = 8 // depth
            mask = (1 << depth) - 1
            samples = [(line[i // per] >> (8 - depth * (i % per + 1))) & mask for i in range(width * channels)]
            if color != 3:
                samples = [s * 255 // mask for s in samples]
        row = []
        for x in range(width):
            s = samples[x * channels:(x + 1) * channels]
            if color == 0:
                gray_key = trns is not None and len(trns) >= 2 and s[0] == (trns[1] if depth == 8 else None)
                row.append((s[0], s[0], s[0], 0 if gray_key else 255))
            elif color == 2:
                row.append((s[0], s[1], s[2], 255))
            elif color == 3:
                if palette is None or s[0] >= len(palette):
                    raise LogoError("palette index out of range")
                r, g, b = palette[s[0]]
                row.append((r, g, b, trns[s[0]] if trns is not None and s[0] < len(trns) else 255))
            elif color == 4:
                row.append((s[0], s[0], s[0], s[1]))
            else:
                row.append((s[0], s[1], s[2], s[3]))
        rows.append(row)
    return width, height, rows


def trim(width, height, rows):
    """Crops fully transparent borders, so the logo lines up by what's visible."""
    ys = [y for y in range(height) if any(p[3] for p in rows[y])]
    if not ys:
        raise LogoError("the image is fully transparent")
    xs = [x for x in range(width) if any(rows[y][x][3] for y in ys)]
    x0, x1, y0, y1 = xs[0], xs[-1] + 1, ys[0], ys[-1] + 1
    return x1 - x0, y1 - y0, [row[x0:x1] for row in rows[y0:y1]]


def fit(width, height):
    """The output size: scaled down (never up) to fit the logo's box, keeping the proportions."""
    scale = min(1.0, LOGO_MAX_W / width, LOGO_MAX_H / height)
    return max(1, round(width * scale)), max(1, round(height * scale))


def resample(width, height, rows, out_w, out_h):
    """Area-average resampling with premultiplied alpha (no dark fringes at the edges)."""
    if (out_w, out_h) == (width, height):
        return rows
    sx, sy = width / out_w, height / out_h

    def spans(n_out, step, n_in):
        result = []
        for o in range(n_out):
            a, b = o * step, (o + 1) * step
            parts, i = [], int(a)
            while i < b and i < n_in:
                cover = min(b, i + 1) - max(a, i)
                if cover > 0:
                    parts.append((i, cover))
                i += 1
            result.append(parts)
        return result

    xspans, yspans = spans(out_w, sx, width), spans(out_h, sy, height)
    out = []
    for parts_y in yspans:
        row = []
        for parts_x in xspans:
            r = g = b = a = area = 0.0
            for y, wy in parts_y:
                src = rows[y]
                for x, wx in parts_x:
                    w = wx * wy
                    pr, pg, pb, pa = src[x]
                    al = pa * w
                    r += pr * al
                    g += pg * al
                    b += pb * al
                    a += al
                    area += w
            if a > 0:
                row.append((round(r / a), round(g / a), round(b / a), round(a / area)))
            else:
                row.append((0, 0, 0, 0))
        out.append(row)
    return out


def c_file(source_name, width, height, rows):
    data = bytearray()
    for row in rows:
        for r, g, b, a in row:
            rgb565 = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
            data += bytes((rgb565 & 255, rgb565 >> 8, a))
    lines = ["  " + ",".join(f"0x{v:02x}" for v in data[i:i + 24]) for i in range(0, len(data), 24)]
    body = ",\n".join(lines)
    return f"""// Generated by tools/logo/logo.py (version {VERSION}) from {source_name} (CONFIG_LOGO_FILE).
// Do not edit; git ignores it. {width}x{height} px.
#include <lvgl.h>

#include "logo.h"

static const LV_ATTRIBUTE_LARGE_CONST uint8_t logo_pixels[] = {{
{body}
}};

static const lv_img_dsc_t logo = {{
  .header.always_zero = 0,
  .header.w = {width},
  .header.h = {height},
  .header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA,
  .data_size = sizeof(logo_pixels),
  .data = logo_pixels,
}};

const lv_img_dsc_t* uiLogo(void) {{ return &logo; }}
"""


NO_LOGO = f"""// Generated by tools/logo/logo.py (version {VERSION}): no CONFIG_LOGO_FILE set, so no logo.
// Do not edit; git ignores it.
#include <lvgl.h>

#include "logo.h"

const lv_img_dsc_t* uiLogo(void) {{ return NULL; }}
"""


def generate(project_dir):
    """Writes src/ui/logo_image.local.c if it changed. Returns a line for the build log."""
    out_path = os.path.join(project_dir, "src", "ui", "logo_image.local.c")
    setting = read_setting(project_dir)
    if setting is None:
        text, note = NO_LOGO, "logo: none (CONFIG_LOGO_FILE not set)"
    else:
        path = setting if os.path.isabs(setting) else os.path.join(project_dir, setting)
        if not os.path.exists(path):
            raise LogoError(f'CONFIG_LOGO_FILE "{setting}" not found (paths are relative to the project folder)')
        with open(path, "rb") as f:
            source = f.read()
        stamp = f"// source size {len(source)}, crc {zlib.crc32(source):08x}\n"
        # Skip the slow conversion when the same file was already converted
        if os.path.exists(out_path):
            with open(out_path, encoding="utf-8") as f:
                old = f.read()
            if old.endswith(stamp) and f"(version {VERSION})" in old:
                return f"logo: {os.path.basename(path)} (unchanged)"
        width, height, rows = decode_png(source)
        width, height, rows = trim(width, height, rows)
        out_w, out_h = fit(width, height)
        rows = resample(width, height, rows, out_w, out_h)
        text = c_file(os.path.basename(path), out_w, out_h, rows) + stamp
        note = f"logo: {os.path.basename(path)} -> {out_w}x{out_h} px"
    old = None
    if os.path.exists(out_path):
        with open(out_path, encoding="utf-8") as f:
            old = f.read()
    if old != text:
        with open(out_path, "w", encoding="utf-8") as f:
            f.write(text)
    return note


def run(project_dir):
    try:
        print(generate(project_dir))
    except LogoError as e:
        sys.stderr.write(f"tools/logo/logo.py: {e}\n")
        sys.exit(1)


try:
    Import  # noqa: F821  (defined when PlatformIO / SCons runs this file)
    IN_PLATFORMIO = True
except NameError:
    IN_PLATFORMIO = False

if IN_PLATFORMIO:
    Import("env")  # noqa: F821
    run(env["PROJECT_DIR"])  # noqa: F821
elif __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    run(os.path.abspath(sys.argv[1]) if len(sys.argv) > 1 else os.path.dirname(os.path.dirname(here)))
