# Lantern Garden graphics provenance

These original illustrations were generated for this project and are licensed with the game under the MIT License. The built-in image generation tool did not report a model name. The exact prompts are in [gfx/prompts.json](gfx/prompts.json).

| File | Size and mode | How made | Date | Post-processing |
| --- | --- | --- | --- | --- |
| `bg_title.png` | 1600 × 900 RGB | Built-in `image_gen.imagegen` | 2026-12-02 | Center crop to 16:9 and Lanczos resize with Pillow |
| `bg_play.png` | 1600 × 900 RGB | Built-in `image_gen.imagegen` | 2026-12-02 | Center crop to 16:9 and Lanczos resize with Pillow |
| `board_stone.png` | 512 × 512 RGB | Built-in `image_gen.imagegen` | 2026-12-02 | Lanczos resize and cosine crossfade with offset texture along both sets of edges for seamless tiling |
| `lantern.png` | 128 × 192 RGBA | Built-in `image_gen.imagegen` | 2026-12-02 | Shortened the cord, cleared isolated near-zero alpha, cropped and resized the sprite, and centered it on transparent padding |
| `portrait_sprout.png` | 256 × 256 RGB | Built-in `image_gen.imagegen` | 2026-12-02 | Lanczos resize and feathered the generated circular edge into dark indigo |
| `portrait_wren.png` | 256 × 256 RGB | Built-in `image_gen.imagegen` | 2026-12-02 | Lanczos resize and feathered the generated circular edge into dark indigo |
| `portrait_fennel.png` | 256 × 256 RGB | Built-in `image_gen.imagegen` | 2026-12-02 | Lanczos resize and feathered the generated circular edge into dark indigo |
| `portrait_basalt.png` | 256 × 256 RGB | Built-in `image_gen.imagegen` | 2026-12-02 | Lanczos resize and feathered the generated circular edge into dark indigo |
| `portrait_vesper.png` | 256 × 256 RGB | Built-in `image_gen.imagegen` | 2026-12-02 | Lanczos resize and feathered the generated circular edge into dark indigo |

The vector lettering, the marks, the board grid, particles and every other
shape drawn at run time are code in `gfx/draw.c` and `gfx/text.c`, not image
files.

# Sound provenance

Every file in [sfx/](sfx/) is synthesised by [tools/gen_sfx.py](../tools/gen_sfx.py)
from sine waves and filtered noise, using only the Python standard library.
No samples, recordings or third-party sound libraries are involved, and the
melodies (the win arpeggio, the falling notes, the garden tune) were written
for this game; the garden tune's pluck line is chosen by a fixed-seed
generator from a pentatonic scale.

The generator uses integer arithmetic throughout, so `make sfx` reproduces
the same bytes on any machine, and `make check-sfx` (part of `make test`)
verifies that the committed files match a fresh render.

| Files | What it is |
| --- | --- |
| `place_x.wav`, `place_x_v2.wav`, `place_x_v3.wav` | Wooden tap with a short bell, three pitches |
| `place_o.wav`, `place_o_v2.wav`, `place_o_v3.wav` | Rising glass tone, three pitches |
| `drop.wav`, `drop_v2.wav` | Falling disc settling into a slot |
| `hover.wav`, `select.wav`, `back.wav` | Menu tick and two-note chimes |
| `undo.wav`, `deny.wav` | Downward sweep; low double buzz |
| `capture.wav` | Upward sweep into a bright chord (a small board captured) |
| `win.wav`, `lose.wav`, `draw.wav` | Round stingers |
| `lantern.wav` | Shimmer of small bells (a lantern lit) |
| `garden_loop.wav` | 13.3-second seamless music loop: pad, pulse and pluck tune |

All sounds are licensed with the game under the MIT License.
