# Kilix Solitaire art provenance

All images listed here were generated for this project with the built-in image generation tool and post-processed with Pillow. No third-party art was used.

The title, tables, courts and card backs were losslessly recompressed with
ZopfliPNG. The decoded RGB pixels of all 23 images match the originals.

| File | Size | How made | Date |
| --- | --- | --- | --- |
| `courts/jc.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `courts/jd.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `courts/jh.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `courts/js.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `courts/kc.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `courts/kd.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `courts/kh.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `courts/ks.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `courts/qc.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `courts/qd.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `courts/qh.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `courts/qs.png` | 256 × 416 | Built-in image generation, then Pillow crop, resize, and ivory edge blending | 2026-12-02 |
| `backs/clockwork.png` | 300 × 420 | Built-in image generation, then Pillow crop, resize, and solid rim blending | 2026-12-02 |
| `backs/lattice.png` | 300 × 420 | Built-in image generation, then Pillow crop, resize, and solid rim blending | 2026-12-02 |
| `backs/moth.png` | 300 × 420 | Built-in image generation, then Pillow crop, resize, and solid rim blending | 2026-12-02 |
| `backs/rose.png` | 300 × 420 | Built-in image generation, then Pillow crop, resize, and solid rim blending | 2026-12-02 |
| `backs/tide.png` | 300 × 420 | Built-in image generation, then Pillow crop, resize, and solid rim blending | 2026-12-02 |
| `tables/burgundy.png` | 1920 × 1200 | Built-in image generation, then Pillow crop and resize | 2026-12-02 |
| `tables/emerald.png` | 1920 × 1200 | Built-in image generation, then Pillow crop and resize | 2026-12-02 |
| `tables/midnight.png` | 1920 × 1200 | Built-in image generation, then Pillow crop and resize | 2026-12-02 |
| `tables/slate.png` | 1920 × 1200 | Built-in image generation, then Pillow crop and resize | 2026-12-02 |
| `tables/walnut.png` | 1920 × 1200 | Built-in image generation, then Pillow crop and resize | 2026-12-02 |
| `title/title.png` | 1920 × 1200 | Built-in image generation, then Pillow crop and resize | 2026-12-02 |

The image prompts and post-processing steps for every file above are recorded in `prompts.json`. The prompts describe original characters and designs: four invented houses (Moon, Rose, Lantern, Oak) for the court cards, and original patterns for the backs and tables. No existing deck, game or franchise was referenced.

## Fonts

| File | Source | License |
| --- | --- | --- |
| `fonts/ui.png`, `fonts/ui.txt` | Rendered by `tools/make_font.py` from Quicksand Bold (The Quicksand Project Authors) | SIL Open Font License 1.1, see `fonts/LICENSE-Quicksand.txt` |
| `fonts/serif.png`, `fonts/serif.txt` | Rendered by `tools/make_font.py` from DejaVu Serif Bold (Bitstream Vera derivative) | Bitstream Vera license, see `fonts/LICENSE-DejaVu.txt` |

The atlases hold printable ASCII only. Regenerate them with `python3 tools/make_font.py` (needs Pillow and the two fonts installed).

## Sound effects

Every file in `sfx/` is synthesised from scratch by `tools/make_sfx.py` (Python standard library only, fixed seed, so the output is reproducible): filtered noise for card slides and shuffles, sine and bell partials for chimes. No recordings or sample libraries were used. They are covered by the project licence (MIT, see `LICENSE`).

## Drawn in code

Card faces (indices, pips, ace rings, frames), the fallback card back and table, suit symbols (Bézier outlines in `src/gfx.c`), particles, panels and buttons are drawn at run time by the game itself.
