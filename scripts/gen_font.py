#!/usr/bin/env python3
# SeekerPS5 - bitmap font generator.
# Rasterizes a monospace TTF into a fixed 8x16 cell, 1 bit per pixel,
# for printable ASCII 32..126, and emits src/font8x16.h.
# Run on the build host; the generated header is committed so the PS5
# build needs no Pillow. SPDX-License-Identifier: GPL-3.0-or-later
import sys
from PIL import Image, ImageFont, ImageDraw

CELL_W, CELL_H = 8, 16
FIRST, LAST = 32, 126

def find_font():
    for p in (
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
    ):
        try:
            return ImageFont.truetype(p, 15)
        except OSError:
            continue
    raise SystemExit("no monospace font found")

def glyph_rows(font, ch):
    img = Image.new("L", (CELL_W, CELL_H), 0)
    d = ImageDraw.Draw(img)
    # Nudge so the glyph sits in the cell (baseline near bottom).
    d.text((0, 0), ch, fill=255, font=font)
    rows = []
    px = img.load()
    for y in range(CELL_H):
        bits = 0
        for x in range(CELL_W):
            if px[x, y] >= 128:
                bits |= (1 << (CELL_W - 1 - x))
        rows.append(bits)
    return rows

def main():
    font = find_font()
    out = []
    out.append("/* SeekerPS5 - generated 8x16 bitmap font (ASCII 32..126).")
    out.append(" * Produced by scripts/gen_font.py. Do not edit by hand.")
    out.append(" * SPDX-License-Identifier: GPL-3.0-or-later */")
    out.append("#pragma once")
    out.append("#include <cstdint>")
    out.append("")
    out.append("namespace seeker {")
    out.append(f"inline constexpr int kFontFirst = {FIRST};")
    out.append(f"inline constexpr int kFontLast = {LAST};")
    out.append(f"inline constexpr int kFontW = {CELL_W};")
    out.append(f"inline constexpr int kFontH = {CELL_H};")
    out.append("inline constexpr std::uint8_t kFont8x16[][16] = {")
    for code in range(FIRST, LAST + 1):
        rows = glyph_rows(font, chr(code))
        vals = ",".join(f"0x{r:02x}" for r in rows)
        out.append(f"  {{{vals}}}, // {code} '{chr(code) if code != 92 else chr(92)}'")
    out.append("};")
    out.append("} // namespace seeker")
    out.append("")
    text = "\n".join(out)
    with open("src/font8x16.h", "w", encoding="utf-8") as f:
        f.write(text)
    print(f"wrote src/font8x16.h ({LAST-FIRST+1} glyphs)")

if __name__ == "__main__":
    main()
