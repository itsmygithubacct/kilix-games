#!/usr/bin/env python3
"""Check kilix-solitaire --render-test output, optionally converting it to PNG.

Every expected frame must exist at its expected size, and none may be flat
(a broken renderer tends to produce one colour). With --png DIR the frames
are also written there as PNG (Pillow), for review; with --docs DIR the
frames the README shows are written there as JPEG.

    python3 tools/validate_renders.py RENDER_DIR [--png OUT_DIR] [--docs DIR]
"""
import argparse
import os
import sys

EXPECTED = {
    "01_title": (1280, 800), "02_picker": (1280, 800), "03_klondike_dealing": (1280, 800),
    "04_klondike_hint": (1280, 800), "05_klondike_drag": (1280, 800),
    "06_klondike3_keyboard": (1280, 800), "07_spider1": (1280, 800), "08_spider4": (1280, 800),
    "09_freecell": (1280, 800), "10_pyramid_select": (1280, 800), "11_tripeaks": (1280, 800),
    "12_pause": (1280, 800), "13_win_fountain": (1280, 800), "14_win_panel": (1280, 800),
    "15_settings": (1280, 800), "16_stats": (1280, 800), "17_help_pyramid": (1280, 800),
    "18_help_controls": (1280, 800), "19_small_klondike": (800, 500), "20_small_title": (800, 500),
    "21_large_spider2_fourcolour": (1920, 1200), "22_tiny_freecell": (640, 400),
    "23_burgundy_pyramid": (1280, 800),
}


# frame -> README file name
DOCS = {
    "01_title": "title", "02_picker": "picker", "04_klondike_hint": "klondike",
    "05_klondike_drag": "drag", "07_spider1": "spider", "09_freecell": "freecell",
    "10_pyramid_select": "pyramid", "11_tripeaks": "tripeaks", "13_win_fountain": "win",
    "15_settings": "settings",
}


def read_ppm(path):
    with open(path, "rb") as f:
        data = f.read()
    parts, pos = [], 0
    while len(parts) < 4:
        while data[pos:pos + 1].isspace():
            pos += 1
        if data[pos:pos + 1] == b"#":
            pos = data.index(b"\n", pos) + 1
            continue
        end = pos
        while not data[end:end + 1].isspace():
            end += 1
        parts.append(data[pos:end])
        pos = end
    pos += 1
    if parts[0] != b"P6" or parts[3] != b"255":
        raise ValueError("not a P6/255 PPM")
    w, h = int(parts[1]), int(parts[2])
    pixels = data[pos:pos + w * h * 3]
    if len(pixels) != w * h * 3:
        raise ValueError("truncated")
    return w, h, pixels


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("dir")
    ap.add_argument("--png")
    ap.add_argument("--docs")
    a = ap.parse_args()
    bad = 0
    for name, size in EXPECTED.items():
        path = os.path.join(a.dir, name + ".ppm")
        try:
            w, h, px = read_ppm(path)
        except (OSError, ValueError) as e:
            print(f"FAIL {name}: {e}")
            bad += 1
            continue
        if (w, h) != size:
            print(f"FAIL {name}: {w}x{h}, expected {size[0]}x{size[1]}")
            bad += 1
        colours = len(set(px[i:i + 3] for i in range(0, len(px), 3 * 97)))
        if colours < 64:
            print(f"FAIL {name}: only {colours} colours sampled")
            bad += 1
        if a.png:
            from PIL import Image
            os.makedirs(a.png, exist_ok=True)
            Image.frombytes("RGB", (w, h), px).save(os.path.join(a.png, name + ".png"), compress_level=6)
        if a.docs and name in DOCS:
            from PIL import Image
            os.makedirs(a.docs, exist_ok=True)
            Image.frombytes("RGB", (w, h), px).save(os.path.join(a.docs, DOCS[name] + ".jpg"), quality=88,
                                                    optimize=True, progressive=True)
    if bad:
        sys.exit(f"validate_renders: {bad} problem(s)")
    print(f"validate_renders: {len(EXPECTED)} frames ok")


if __name__ == "__main__":
    main()
