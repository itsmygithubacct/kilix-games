# Asset provenance

All game-specific art and audio in Kilix Lights was created for this project. No external game
artwork, photographs or recorded sound were used. The first release's workshop, switch and click
(2026-07-21) are described below. The 2.0 title and chapter-room art (2026-12-01) is listed here
too, with its full prompts and references in [assets/PROVENANCE.md](../assets/PROVENANCE.md) and
`assets/source/prompts.json`.

## Index

| Runtime file | Source | Made by |
|---|---|---|
| `assets/art/title.ppm` | `assets/source/title-town.png` | image generation (2.0) |
| `assets/art/room.ppm` | `assets/source/electrical-workshop.png` | image generation (1.0) |
| `assets/art/greenhouse.ppm` | `assets/source/greenhouse.png` | image generation (2.0) |
| `assets/art/observatory.ppm` | `assets/source/observatory.png` | image generation (2.0) |
| `assets/art/theatre.ppm` | `assets/source/theatre.png` | image generation (2.0) |
| `assets/art/power-station.ppm` | `assets/source/power-station.png` | image generation (2.0) |
| `assets/art/switch.ppm`, `switch-mask.ppm` | `assets/source/vintage-switch-*.png` | image generation (1.0) |
| `assets/sfx/light-switch.wav` | `tools/generate_lightswitch.py` | synthesis (1.0) |
| `assets/sfx/*.wav` (nine cues) | `tools/generate_audio.py` | synthesis (2.0) |
| `assets/music/workshop-loop.wav` | `tools/generate_audio.py` | synthesis (2.0) |
| `assets/music/{greenhouse,observatory,theatre,power-station}-loop.wav` | `tools/generate_audio.py` | synthesis (unreleased, after 2.0.0) |

All 640×400 backdrops are cropped and resized from their sources by `tools/prepare_assets.py`
(`make prepare-assets`). The image generator was told to leave out text, logos, people and existing
game assets. The game draws all text itself.

## Title and chapter rooms (2.0)

- `title-town.png`: a hillside town at night with lamp-lit windows and power lines, with space left
  for the code-drawn sign and menu. The workshop art was the style reference.
- `greenhouse.png`, `observatory.png`, `theatre.png`, `power-station.png`: one room per campaign
  chapter. The middle of each is left as a plain, low-contrast wall for the board and sidebar, with
  the set dressing kept to the edges. Each was made from its first draft and the workshop art as
  references, then revised once for denser edges and a subtle wall texture.

## Electrical workshop

- Source: `assets/source/electrical-workshop.png`
- Runtime derivative: `assets/art/room.ppm`, resized/cropped to 640×400 by `tools/prepare_assets.py`
- Generation mode: built-in `image_gen`, text-to-image, with no reference images
- Prompt:

> Use case: stylized-concept art for a standalone desktop game. Create an original full-color environment background for a polished “Lights Out” puzzle game. A cozy retro electrical workshop and control room viewed straight on, landscape 16:10 composition. Warm walnut wood, aged brass trim, dark teal painted metal, cream ceramic insulators, subtle cables and shelves around the perimeter, a few unlit practical lamps, and a believable workbench-room atmosphere. Reserve a large, clean, empty, nearly rectangular dark enamel wall/control panel across the left-center roughly 58% of the image width for a code-rendered 5x5 puzzle board. Reserve a quieter narrow area on the right for code-rendered status and buttons. Keep both reserved areas visually uncluttered. The central panel must be front-facing with minimal perspective distortion and no physical switches, lamps, labels, writing, icons, or game tiles already on it. Moody but readable warm amber workshop practical light from above and cool blue-green ambient fill, rich materials, gentle vignette, strong visual hierarchy, legible when reduced to 640x400. Polished hand-painted game environment with tactile slightly 3D materials, charming and grounded rather than cartoon-flat, crisp enough for a small terminal-window game. No people, no text, no numbers, no logos, no watermark, no interface, no border, no existing game assets.

## Vintage switch

- Chroma-key source: `assets/source/vintage-switch-green.png`
- Transparent source: `assets/source/vintage-switch-alpha.png`
- Runtime derivatives: `assets/art/switch.ppm` and `assets/art/switch-mask.ppm`, 96×96
- Generation mode: built-in `image_gen`, text-to-image, with no reference images
- Chroma removal: the image-generation skill's `remove_chroma_key.py`, using border auto-key, soft matte, thresholds 12/220, and despill
- Prompt:

> Create one original isolated graphical asset for a polished retro electrical puzzle game. A tactile vintage wall light switch assembly viewed perfectly straight-on. A compact nearly-square aged brass and dark teal enamel mounting plate, four small corner screws, cream ceramic center, and a chunky dark Bakelite toggle lever in a neutral/up position. Symmetrical, iconic silhouette, crisp material details, readable when reduced to about 64 pixels, charming hand-painted slightly 3D game-art style. Warm highlights and subtle wear, but no cast shadow outside the object. The single complete switch centered with generous even padding, entirely visible, no cropped edges, orthographic/front view. Background must be a perfectly flat, uniform pure chroma green #00FF00 from edge to edge, with no gradient, texture, shadow, green reflections, or extra objects. No text, no numbers, no logos, no watermark, no border, no hands, no wall, no room, no duplicate sprites.

The runtime mask doubles as the semantic hit-test mask. Code applies state tint, light bloom, a distinct lever position, hover halo, and keyboard-focus halo while preserving the generated plate artwork.

## Light-switch cue

- Runtime file: `assets/sfx/light-switch.wav`
- Generator: `tools/generate_lightswitch.py`
- Format: 44,100 Hz, mono, signed 16-bit PCM, 6,836 frames (0.155 seconds)
- Construction: deterministic damped low-body snap, bright noise transient, secondary clack, and short settling resonance; normalized with headroom and explicit fades
- SHA-256: `b0c45aa71395c307c7f5b24d7d52412fe40074a0f1d11af88c903c16003c02bc`

## Interface cues and music (2.0)

`tools/generate_audio.py` builds every 2.0 sound from sine partials, filtered deterministic noise
and envelopes. Nothing is sampled. Each file is mono signed 16-bit PCM at 44,100 Hz, and running
the generator again reproduces the same bytes.

| File | Use | SHA-256 |
|---|---|---|
| `sfx/ui-move.wav` | menu focus tick | `34c87bb97ceb0642b6febff08637e20fc1d73963de3bc433fde13213a61ed21e` |
| `sfx/ui-select.wav` | confirm | `176b63c2f67662f43a6bb43c00731dba1c22ce085d56b80133b8bd02d20b85f9` |
| `sfx/ui-back.wav` | back / cancel | `f663d4d6d3325f1d739e7039c7fcc487cef7d891bec515f61bec8988e002c238` |
| `sfx/deny.wav` | locked or unavailable | `1a33338ac48d46a3cb773816c48df7fac65fe794c8f8196a5f847e3c26116462` |
| `sfx/hint.wav` | hint shimmer | `2abe288262ffe69e3018d34c30d9e4f15d64e98bf01f2fd92dff8de862a88cef` |
| `sfx/star.wav` | star earned | `31f6f0d1f7f88782b3dd4a54bc609c9fa07f7e12c806088b9338191a1652849a` |
| `sfx/spark.wav` | a light goes out | `2374eb134ca7956b062a4e971897dad569f4aef8ad8961137a57de1f349d18dd` |
| `sfx/unlock.wav` | a room opens | `6c7032b4fc7d77b010c8b54b2e7b3e9983dcbe540803bd079925e12c0400c322` |
| `sfx/solve.wav` | puzzle solved | `d2d3d94a123d91d4540d3fa3659d6351184be154248066eced326830117ade1a` |
| `music/workshop-loop.wav` | Workshop, title and menus: 21.3 s seamless 90 BPM loop: electric-piano chords, a bass line, a music-box melody and brushed rhythm | `e08960c39f60a520489b457c9e63f2ca32808edb6e8ee817d678176a9759c907` |
| `music/greenhouse-loop.wav` | Greenhouse: 18.5 s, 104 BPM in D major; kalimba arpeggios, soft pads, a breathy flute tune, a shaker and two faint bird calls | `95890fda67283e7dbf8827247cb49f49f263a77844ff34259e646dde481f8a81` |
| `music/observatory-loop.wav` | Observatory: 20.6 s, 70 BPM; long pads, glassy bell arpeggios and a sparse tune under a wide echo | `3badee09690a95cb1a72b62c11669c1d316a4312f595ef8ee62e6a2a6300d83d` |
| `music/theatre-loop.wav` | Theatre: 20.9 s, a 16-bar waltz at 138 BPM in A minor; pizzicato oom-pah-pah, a celesta tune and a reed counter-line | `8e76655a35f9c041f8d01d53c3d68998c5d64f716875dda11ef5bf0dbf3b0ac3` |
| `music/power-station-loop.wav` | Power Station: 17.1 s, 112 BPM in C minor; plucked bass ostinato, muted sixteenth arpeggio, soft kick and hats, a low mains hum and a reedy lead | `5fd493664eb4dc67f6b3630ee44b6c8bc9fcc75bc003984c32291fa627a38e76` |

The four room loops were composed for this game note by note in `tools/generate_audio.py` (no
samples, no existing melodies). They are levelled to the workshop loop's loudness (RMS 0.118 of full
scale, soft-limited to a 0.62 peak) so crossfading between rooms never jumps in volume;
`tools/validate_assets.py` fails if any loop drifts more than 1.5 dB below the loudest.

Run `python3 tools/validate_assets.py` to verify dimensions, mask semantics, waveform format, non-silence, and current hashes.
