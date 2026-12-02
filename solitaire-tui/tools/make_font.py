#!/usr/bin/env python3
"""Render the glyph atlases kilix-solitaire draws its text with.

Each face becomes assets/fonts/<name>.png (white glyphs, alpha = coverage,
16 columns of ASCII 32..126) and <name>.txt (metrics). The game downsamples
the atlas to every size it needs, so one large rendering serves them all.

Sources (permissively licensed, notices in assets/fonts/):
  ui    Quicksand Bold      SIL Open Font License 1.1
  serif DejaVu Serif Bold   Bitstream Vera license (DejaVu changes public domain)

    python3 tools/make_font.py [--fonts-dir /usr/share/fonts/truetype]
"""
import argparse
import os
import sys

from PIL import Image, ImageDraw, ImageFont

FACES = [
    ("ui", "quicksand/Quicksand-Bold.ttf", 72),
    ("serif", "dejavu/DejaVuSerif-Bold.ttf", 112),
]
FIRST, LAST, COLS, PAD = 32, 126, 16, 6


def build(name, path, size, out_dir):
    font = ImageFont.truetype(path, size)
    ascent, descent = font.getmetrics()
    chars = [chr(c) for c in range(FIRST, LAST + 1)]
    widest = 0
    for ch in chars:
        box = font.getbbox(ch, anchor="ls")
        widest = max(widest, box[2] - min(box[0], 0), int(font.getlength(ch) + 0.999))
    cell_w = widest + 2 * PAD
    cell_h = ascent + descent + 2 * PAD
    rows = (len(chars) + COLS - 1) // COLS
    img = Image.new("RGBA", (cell_w * COLS, cell_h * rows), (255, 255, 255, 0))
    mask = Image.new("L", img.size, 0)
    draw = ImageDraw.Draw(mask)
    lines = [f"kxfont 1 {name}",
             f"size {size} ascent {ascent} descent {descent} cell {cell_w} {cell_h} "
             f"cols {COLS} pad {PAD} first {FIRST} last {LAST}"]
    for i, ch in enumerate(chars):
        cx, cy = (i % COLS) * cell_w, (i // COLS) * cell_h
        box = font.getbbox(ch, anchor="ls")
        shift = -box[0] if box[0] < 0 else 0
        draw.text((cx + PAD + shift, cy + PAD + ascent), ch, font=font, fill=255, anchor="ls")
        lines.append(f"{ord(ch)} {font.getlength(ch):.3f} {shift}")
    img.putalpha(mask)
    img.save(os.path.join(out_dir, name + ".png"), optimize=True)
    with open(os.path.join(out_dir, name + ".txt"), "w", encoding="ascii") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{name}: {img.size[0]}x{img.size[1]} cell {cell_w}x{cell_h}")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--fonts-dir", default="/usr/share/fonts/truetype")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "..", "assets", "fonts"))
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    for name, rel, size in FACES:
        path = os.path.join(a.fonts_dir, rel)
        if not os.path.exists(path):
            sys.exit(f"make_font: missing {path}")
        build(name, path, size, a.out)


if __name__ == "__main__":
    main()
