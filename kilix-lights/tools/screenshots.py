#!/usr/bin/env python3
"""Render the README screenshots from --render-test frames.

    python3 tools/screenshots.py            # writes docs/screenshots/*.png
"""

from __future__ import annotations

import argparse
from pathlib import Path
import subprocess
import tempfile

from PIL import Image

SHOTS = ("title", "classic-hover", "greenhouse", "victory", "levels", "theatre", "rush")


def main() -> int:
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", type=Path, default=root / "bin/kilix-lights")
    parser.add_argument("--out", type=Path, default=root / "docs/screenshots")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as scratch:
        subprocess.run([str(args.binary), "--render-test", scratch], check=True,
                       stdout=subprocess.DEVNULL)
        for name in SHOTS:
            with Image.open(Path(scratch) / f"{name}.ppm") as frame:
                frame.convert("RGB").save(args.out / f"{name}.png", optimize=True)
    print(f"screenshots: wrote {len(SHOTS)} PNGs to {args.out.relative_to(root)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
