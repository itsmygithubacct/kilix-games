"""Pack the source painting for the game's existing zlib decoder."""
import pathlib
import sys
import zlib

from PIL import Image

source, target = map(pathlib.Path, sys.argv[1:])
with Image.open(source) as image:
    payload = zlib.compress(image.convert("RGBA").tobytes(), level=9)
target.write_bytes(payload)
