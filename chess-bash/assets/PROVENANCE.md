# Chess Bash art provenance

All art in these atlases is original and was made for Chess Bash. The built-in image generation tool used the existing `pieces.ppm` and `effects.ppm` sprites as style references.

- `portraits.png` — Generated six individual 1254 × 1254 busts with built-in image generation on 2026-12-01. ImageMagick point-sampled each bust to 160 × 160 and assembled the six opaque cells into a single horizontal atlas.
- `icons.png` — Generated a 4 × 2 source sheet with built-in image generation on 2026-12-01. ImageMagick cropped the eight icons, removed the source green and suppressed green spill at the edges, then point-sampled and centered each icon on an opaque 64 × 64 tile of exact `#00FF00`. The eight tiles were assembled into a single horizontal atlas.
- `prompts.json` — Records the six portrait prompts and the shared prompt for the eight icon cells from 2026-12-01.
- `PROVENANCE.md` — Records the image sources and processing.
- `ART1-DONE` — Empty completion marker.

## Title crest and second icon row

Both assets are original and were made for Chess Bash with built-in image generation on 2026-12-01. The first portrait and icon atlases served as style references.

- `crest.png` — ImageMagick removed the source green and suppressed edge spill, point-sampled the crest to 230 pixels high, and centered it on an opaque 256 × 256 canvas of exact `#00FF00`.
- `icons2.png` — ImageMagick cropped eight icons from a 4 × 2 source sheet, removed the source green and suppressed edge spill, then point-sampled and centered each icon on a 64 × 64 tile of exact `#00FF00`. The tiles were assembled into one horizontal atlas.
