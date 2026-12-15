# Art provenance

These images are original artwork made for *Kilix JPAK: Deep Salvage* and dedicated to the public domain under CC0 1.0 for this project.

| File | Tool | Generation date | Processing |
| --- | --- | --- | --- |
| `title.png` | Built-in image generation | 2026-12-02 | Edited the generated scene with the same tool to lower Kilix’s visor over the eyes. Center-cropped and resized to 960 × 540 with Pillow’s Lanczos resampling. Saved as opaque RGB. |
| `bg_w1.png` | Built-in image generation | 2026-12-02 | Center-cropped and resized to a 1024 × 540 working image with Pillow’s Lanczos resampling. Cross-faded a 64 px horizontal overlap, matched the outer columns, and scaled RGB values to 90% of the working image. Saved as opaque 960 × 540 RGB. |
| `bg_w2.png` | Built-in image generation | 2026-12-02 | Center-cropped and resized to a 1024 × 540 working image with Pillow’s Lanczos resampling. Cross-faded a 64 px horizontal overlap, matched the outer columns, and scaled RGB values to 86% of the working image. Saved as opaque 960 × 540 RGB. |
| `bg_w3.png` | Built-in image generation | 2026-12-02 | Center-cropped and resized to a 1024 × 540 working image with Pillow’s Lanczos resampling. Cross-faded a 64 px horizontal overlap, matched the outer columns, and scaled RGB values to 86% of the working image. Saved as opaque 960 × 540 RGB. |
| `bg_w4.png` | Built-in image generation | 2026-12-02 | Center-cropped and resized to a 1024 × 540 working image with Pillow’s Lanczos resampling. Cross-faded a 64 px horizontal overlap, matched the outer columns, and scaled RGB values to 85% of the working image. Saved as opaque 960 × 540 RGB. |
| `boss_1.png` | Built-in image generation | 2026-12-02 | Cropped to the generated alpha bounds and resized with Pillow’s Lanczos resampling. Cleared near-zero alpha and made near-opaque pixels fully opaque. Centered on a 256 × 256 transparent RGBA canvas. |
| `boss_2.png` | Built-in image generation | 2026-12-02 | Cropped to the generated alpha bounds and resized with Pillow’s Lanczos resampling. Cleared near-zero alpha and made near-opaque pixels fully opaque. Centered on a 256 × 256 transparent RGBA canvas. |
| `boss_3.png` | Built-in image generation | 2026-12-02 | Cropped to the generated alpha bounds and resized with Pillow’s Lanczos resampling. Cleared near-zero alpha and made near-opaque pixels fully opaque. Centered on a 256 × 256 transparent RGBA canvas. |
| `boss_4.png` | Built-in image generation | 2026-12-02 | Cropped to the generated alpha bounds and resized with Pillow’s Lanczos resampling. Cleared near-zero alpha and made near-opaque pixels fully opaque. Centered on a 256 × 256 transparent RGBA canvas. |
| `kilix_portrait.png` | Built-in image generation | 2026-12-02 | Cropped to the generated alpha bounds and resized with Pillow’s Lanczos resampling. Cleared near-zero alpha and made near-opaque pixels fully opaque. Centered on a 512 × 512 transparent RGBA canvas. |
| `kilix_sheet.png` | Built-in image generation | 2026-12-02 | Used the title and portrait as character references. Cropped the eight poses from the source plate, resized them at a shared scale with Pillow, and packed them in pose order on a 512 × 64 transparent RGBA strip with a 2 px bottom margin per frame. Cleaned the alpha edges. |
| `enemies.png` | Built-in image generation | 2026-12-14 | Redrew all eight at game scale. Packed the 4 × 2 plate as eight 24 × 24 RGBA cells. See the packing notes below. |
| `items.png` | Built-in image generation | 2026-12-02 | Used the Kilix portrait as a reference for the extra-life token. Cropped, resized, and centered the eight pickups with Pillow on a 256 × 32 transparent RGBA strip. Cleaned the alpha edges. |
| `tiles_w1.png` | Built-in image generation | 2026-12-02 | Cropped the four source sections and resized them with Pillow. Cross-faded repeat edges, darkened the rear wall, composited the ridge into the top 12 px of the terrain fill, and centered the horizontal plank over solid black. Packed four 64 × 64 cells into an opaque 256 × 64 RGB strip. |
| `tiles_w2.png` | Built-in image generation | 2026-12-02 | Cropped the four source sections and resized them with Pillow. Cross-faded repeat edges, darkened the rear wall, composited the ridge into the top 12 px of the terrain fill, and centered the horizontal plank over solid black. Packed four 64 × 64 cells into an opaque 256 × 64 RGB strip. |
| `tiles_w3.png` | Built-in image generation | 2026-12-02 | Cropped the four source sections and resized them with Pillow. Cross-faded repeat edges, darkened the rear wall, composited the ridge into the top 12 px of the terrain fill, and centered the horizontal plank over solid black. Packed four 64 × 64 cells into an opaque 256 × 64 RGB strip. |
| `tiles_w4.png` | Built-in image generation | 2026-12-02 | Cropped the four source sections and resized them with Pillow. Cross-faded repeat edges, darkened the rear wall, composited the ridge into the top 12 px of the terrain fill, and centered the horizontal plank over solid black. Packed four 64 × 64 cells into an opaque 256 × 64 RGB strip. |

## Small enemy sprites

The reference was our original December 2 strip (SHA-256
`42f027bcf9d5393fd3ac1b2bee6d02d7faf0269fc07b24c9e21d0b5d1db8a1db`).
The new 1774 × 887 transparent plate (SHA-256
`d7dc49c33a40e9a88725fd28735dc371a8cf7597e6a1a1598a441c175d51aac9`)
uses the exact `enemies.png` brief in `prompts.json`. In reading order the
cells show the crawler, hopper, turret, bat, spore, beetle, sentinel and
dripper. ImageMagick split the plate at its four columns and two rows,
trimmed each silhouette at 50% alpha and fit it into 22 × 22 pixels.
Nearest-neighbour sampling preserves the crawler, hopper, turret and spore.
Lanczos2 preserves the smaller highlights in the other four. Alpha was
thresholded at 45% after sampling. The bat, spore and sentinel float in the
centre, the dripper hangs from the top and the ground units share a baseline.
Every cell has a clear one-pixel border. The 192 × 24 strip now matches the
sprite cache, so the game no longer reduces 64-pixel drawings to 24 pixels.

## Title source prompt

The title edit used the generated title scene as its reference. The exact edit prompt is in `prompts.json` alongside the other final prompts. The exact prompt for the first title generation follows.

```text
A wide 16:9 opaque title backdrop for Kilix JPAK: Deep Salvage. Kilix is a small chubby orange tabby cat with distinct dark-orange stripes, pale cream muzzle and cheeks, pink inner ears, and a cute rounded determined face. Kilix wears a compact space salvager suit with deep teal and muted cream panels, a dark teal goggle band with glowing cyan glass, cyan boots, and a stubby purple twin-nozzle jetpack with a vivid orange flame in flight. Show the whole hero flying diagonally upward wholly in the LEFT third, with orange rocket flame below. A huge derelict orbital salvage vault surrounds Kilix, with imposing steel girders, glowing amber work lamps, floating scrap, distant stars and a large planet beyond the structure. Put the planet in the background in the left or center-left area. Keep the RIGHT half distinctly darker and calmer for a menu overlay, and the top band fairly clear for an overlaid logo. Rich but restrained composition. Original hand-crafted 16-bit-era pixel art for an independent science fiction game, visibly crisp square pixels, deliberate pixel clusters, limited but rich palette, coherent upper-left lighting. No text, letters, numbers, logos, signatures or watermarks anywhere. No existing franchise designs.
```
