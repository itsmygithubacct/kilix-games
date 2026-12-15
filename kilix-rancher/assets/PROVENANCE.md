# Kilix Rancher asset provenance

All project-specific runtime art is original to Kilix Rancher and is distributed
under the repository's MIT License to the extent applicable. The generated
sound effects have the separate bundled-game exception described below (the
six procedural event cues do not; they are MIT like the code). No
assets, names, characters or layouts from any commercial game are included.

Every generated image is recorded below or, for the 1.0 additions, in
[`prompts.json`](prompts.json) (exact prompt, tool and post-processing for each
file).

## Runtime visual assets

| Runtime file | Source | Processing |
|---|---|---|
| `assets/kilix.ppm` | Original Kilix identity plate generated with OpenAI's built-in image-generation tool | Flat green source was chroma-keyed with the installed OpenAI image skill helper, visually inspected, trimmed, resized to a fixed 384×384 ground-anchor canvas, and flattened over runtime magenta chroma |
| `assets/backgrounds/ranch.ppm` | Original ranch environment generated with OpenAI's built-in image-generation tool | Center-cropped and normalized to binary 640×360 PPM |
| `assets/backgrounds/arena.ppm` | Original arena environment generated with OpenAI's built-in image-generation tool | Center-cropped and normalized to binary 640×360 PPM |
| `assets/rivals/*.png` | Twelve original rivals added in 1.0 (Tuftle, Bramblit, Splosh, Cobblin, Zephie, Prickle, Lanternhorn, Reefclaw, Stormtail, Rimeowl, Glasswyrm, Dawnram), generated with OpenAI's built-in image-generation tool | See "Rival plates (1.0)" below and `prompts.json` |
| `assets/title.png`, `assets/backgrounds/hall.png`, `assets/trophies/*.png` | Title key art, Hall of Embers backdrop and four seasonal cup trophies added in 1.0, generated with OpenAI's built-in image-generation tool | See "Title, hall and trophies (1.0)" below and `prompts.json` |
| `assets/opponents/*.ppm` | Six original rival monsters (Mossnub, Dewdrop, Mistwing, Stonecalf, Moonmoth, Duskcub) generated with the local Gemini image tool (`gemini-3-pro-image`) | Each rendered on a flat chroma-key background, keyed to alpha, trimmed, ground-anchored and scaled into a 320×320 canvas, then flattened over runtime magenta into binary P6 PPM |
| `assets/kilix_atlas.ppm`, `assets/opponents/*_atlas.ppm` | Six-frame animation strips (idle, walk, nap, crouch, pounce, hurt) for the Kilix and the six original rivals | Each pose generated with the creature's base sprite as an `--input` reference (so the character stays consistent), then keyed, trimmed, packed at one shared scale and ground-anchored by `build_atlas.py` into a magenta P6 strip the renderer slices per frame |
| `assets/care/*.ppm` | The four care-basket items (stew, brush, tonic, treat) | Chroma-keyed, trimmed, center-anchored 256×256 magenta P6 item sprites |
| `assets/icons/*.ppm` | Six drill emblem icons (chosen per drill by primary stat) | Chroma-keyed, center-anchored 192×192 magenta P6 emblems; `draw_drill_icon` falls back to procedural art when absent |
| `assets/journal.ppm` | The field-guide book/parchment backdrop | Opaque 640×360 P6 background (no keying); the journal draws its browsable text over it |
| `assets/minigame/*.ppm` | Mini-game props: a signal board, three round countdown numerals, and the flame, bell, and shelter icons the drills act on | Chroma-keyed, trimmed, center-anchored magenta P6 sprites; each drill falls back to procedural shapes when its sprite is absent |
| `assets/font.ppm` | Hand-lettered display font — a 76-glyph monospace atlas (`A-Z a-z 0-9 . , ! ? : ' - / % + & ; ( )`) | Three generated glyph sheets (uppercase, lowercase, digits+punctuation) on flat magenta, sliced into cells by connected components with `font_atlas.py` and packed as GRAYSCALE-on-magenta; the renderer keys the magenta and multiplies each glyph's luminance by the requested text colour, so one atlas serves every UI colour. Since 1.0 the renderer uses only the uppercase, digit and `! ? : / % + & ( )` cells, for headings and banners (lowercase maps to uppercase; `. , ; ' -` are drawn procedurally); body text uses the SDK's built-in 8×16 and 7×14 bitmap fonts |
| `assets/rent.ppm` | The monthly rent collector, an original cozy landlord character generated with the local Gemini image tool (`gemini-3-pro-image`) | Rendered on flat green `#00ff00`, chroma-keyed to alpha, trimmed, centre-anchored into a 320×320 canvas and flattened over runtime magenta into binary P6; shown on the rent/eviction event, with a procedural coin-purse fallback when absent |

Two atlases were adjusted by one byte each on moving into the kilix-games
monorepo (2026-09-23). Raw pixel data happened to spell a credential-token
prefix (in `opponents/mossnub_atlas.ppm`) and a reserved host name (in
`kilix_atlas.ppm`), which the publication scanner rejects. In each file, one
colour channel of one pixel moved by one level (byte offsets 950888 and
2482072). Nothing visible changed.

This repository ships **only runtime assets**. Lossless generation sources,
intermediates, and preprocessing scripts are not part of the distribution.
The tables and prompts in this document are the published provenance record
for the model, chroma-key choice, and renderer contract.

### Rival monster generation

The six rivals share a structured prompt (species, epithet, palette, "cozy
monster-raising" style, three-quarter pose facing slightly left, flat
chroma-key background, no shadow/text/props). Non-green creatures are generated
on green `#00ff00`; the green creature (Mossnub) is generated on magenta
`#ff00ff` instead, because a subject sharing the key colour keys out with the
background. `process_sprite.py` auto-detects the border key colour, so the same
command processes either. The renderer (`draw_rival` in `src/render.c`) keys
magenta at draw time and ground-anchors each plate like the Kilix. The
validated transparent intermediate is not distributed. Runtime PPM dimensions
are enforced by `make validate-assets`.

### Kilix identity prompt

```text
Use case: stylized-concept
Asset type: game character sprite plate
Primary request: an original fire-kitten monster named Kilix for a cozy monster-raising game; cute but battle-capable, clearly feline, compact athletic body, oversized expressive amber eyes, ember-orange fur, cream muzzle and chest, dark charcoal ear tips and paws, flame-shaped tuft at the end of the tail, tiny glowing ember markings on cheeks and shoulders
Scene/backdrop: perfectly flat solid #00ff00 chroma-key background for background removal
Subject: one single full-body Kilix, fully visible from ear tips to paws and tail, standing in a confident friendly three-quarter hero pose facing slightly right
Style/medium: polished hand-painted 2D game sprite with chunky PS1-era pre-rendered charm, crisp cel-shaded silhouette, simplified fur clumps rather than fine individual hairs, original design
Composition/framing: centered, generous even padding on all sides, character fills about 72 percent of the canvas, no crop
Lighting/mood: warm internal fire glow, cheerful and adventurous, strong readable silhouette
Color palette: ember orange, cream, charcoal, golden yellow, small hot-coral highlights; do not use green anywhere in the subject
Constraints: background must be one perfectly uniform #00ff00 color with no shadows, gradients, texture, reflections, floor plane, or lighting variation; crisp hard outer edges suitable for chroma-key removal; no cast shadow; no contact shadow; no reflection; exactly one character; no props; no text; no logo; no watermark; no border
Avoid: realistic delicate fur strands, photorealism, existing game characters, copyrighted creature designs, extra limbs, duplicate tails, accessories, scenery
```

### Ranch environment prompt

```text
Use case: stylized-concept
Asset type: game environment background
Primary request: an original cozy monster-training ranch built for a fire-kitten creature-raising game
Scene/backdrop: a sunlit highland ranch inside a distant volcanic valley; small round-roof stone barn with an open doorway, low split-rail fences, a straw training circle, water trough, a few ember-red wildflowers, hazy mountains and a peaceful dormant volcano far away
Subject: inviting empty ranch yard with a broad open low-contrast grassy-dirt center where a game character will be composited later
Style/medium: hand-painted 2D game background with late-1990s pre-rendered console charm, chunky shapes, warm painterly pixels, original setting, polished but not photorealistic
Composition/framing: 16:9 wide establishing view, slightly elevated camera, foreground path leading into the broad center, environmental detail concentrated around the edges, no central character or prop blocking the play area
Lighting/mood: soft golden morning light, cheerful, safe, pastoral, faint ember motes near the barn chimney
Color palette: warm sage green, honey gold, terracotta, dusty blue mountains, ember orange accents
Constraints: environment only; broad clear center; no creature; no people; no UI; no text; no signs with writing; no logo; no watermark; no border; no recognizable copyrighted setting or design
Avoid: checkerboard, game board, isometric grid, dark horror mood, busy central detail, modern objects, photorealism
```

### Arena environment prompt

```text
Use case: stylized-concept
Asset type: game battle arena background
Primary request: an original small tournament arena for a fire-kitten monster-raising game
Scene/backdrop: a circular sunken stone arena built into a friendly volcanic highland town; worn sandstone fighting floor, low curved walls, colorful pennants without writing, distant cheering silhouettes, mountain peaks and a glowing caldera on the horizon
Subject: empty battle stage with a very broad low-contrast central floor for two creatures and combat effects to be composited later
Style/medium: hand-painted 2D game background with late-1990s pre-rendered console charm, chunky shapes, warm painterly pixels, original setting, polished but not photorealistic
Composition/framing: 16:9 wide side-on battle view, slightly elevated camera, arena floor spans most of the lower two-thirds, left and right combat positions clear, detail concentrated around edges and upper background
Lighting/mood: late-afternoon festival light, exciting and welcoming rather than brutal, warm rim light
Color palette: sandstone gold, burnt orange, deep teal shadows, faded crimson and cream pennants
Constraints: environment only; empty stage; no creature; no people on the arena floor; no UI; no text; no logos; no watermark; no border; no recognizable copyrighted setting or design
Avoid: colosseum realism, gore, weapons, dark horror mood, busy central detail, modern sports signage, checkerboard, grid, photorealism
```

## Runtime audio assets

The original 23 WAV files under `assets/sfx/` form six no-immediate-repeat banks: warm
wooden menu movement and confirmation, a rising training action, padded
creature battle hits, a cheerful victory flourish, and a gentle setback cue.
They were generated specifically for Kilix Rancher with ElevenLabs Text to
Sound Effects v2 (`eleven_text_to_sound_v2`) during the account owner's paid
Starter subscription.

The production field contained 35 candidates. A pinned LAION CLAP model
provided semantic triage, and candidate score arrays were identical across two
independent runs. Signal-shape checks covered onset, event count, tails,
stationary output, and clipping. Selected sources were decoded, onset-aligned,
downmixed with equal power, trimmed or padded to exact runtime length,
DC/high-pass cleaned, edge-faded, and reconstructed-peak gain-staged. No
procedural layer, library sample, third-party recording, or music was mixed
into the masters. Runtime files are mono 44.1 kHz signed 16-bit PCM WAV; all 23
passed automated format, duration, headroom, silence/DC, fade, and duplicate
checks.

ElevenLabs states that qualifying paid-plan output may be used commercially
and indefinitely, while its service-specific policy prohibits standalone
commercial distribution or licensing of Sound Effects output. These WAVs are
therefore excluded from the repository's MIT grant and included only as
bundled Kilix Rancher content, not as a sample pack or sound library. Terms
were checked on 2026-07-14: [paid-plan commercial
use](https://help.elevenlabs.io/hc/en-us/articles/13313564601361-Can-I-publish-the-content-I-generate-on-the-platform),
[Terms of Service](https://elevenlabs.io/terms-of-use), [Sound Effects
Terms](https://elevenlabs.io/sound-effects-terms), and [Prohibited Use
Policy](https://elevenlabs.io/use-policy). Exact prompts, source/final hashes,
selection metrics, and mastering settings are in
[`docs/audio-provenance.json`](../docs/audio-provenance.json).

### Procedural event cues (added after 1.0.0)

Six more WAVs give four battle and life events their own sound: a parry
(`parry.wav`, `parry_v02.wav`), a stagger or broken wind-up (`stagger.wav`,
`stagger_v02.wav`), sweeping a seasonal cup (`cup_win.wav`) and a retiree
taking a place in the Hall of Embers (`hall_entry.wav`). Unlike the bank
above, these were synthesized from scratch by
[`tools/generate_cues.py`](../tools/generate_cues.py) (Python standard
library only: sine partials, envelopes, a seeded xorshift noise source and a
look-ahead peak limiter). No samples, recordings, generative-audio services or
third-party audio were used, so these six files are original project work
under the repository's MIT License, without the bundled-game exception.

They are mastered to sit with the existing cues: parry and stagger match the
hit bank (whole-file RMS about -18 dBFS, peaks -9.2 dBFS), the two fanfares
match the victory cue's loudness over their longer length (peaks -7.2 dBFS).
Mono 44.1 kHz signed 16-bit PCM. `make audio-cues` rewrites them; the same
Python on the same platform writes identical bytes.

| File | SHA-256 |
|---|---|
| `assets/sfx/parry.wav` | `101515121f40f8480341fd46aa87d1a5ce26c141c587b563244f66e80125a281` |
| `assets/sfx/parry_v02.wav` | `767db3eef847002bd0a54b3abcd951efa8e8b363e6ccc675dcd6eea6f727cd44` |
| `assets/sfx/stagger.wav` | `cd9acb874ac13c2ecf423197d2ebbffe5ff16d8d444ca2d872920abe3d02b962` |
| `assets/sfx/stagger_v02.wav` | `4e4554e0ac3d2dc1747998f38a1f8120153bee392298c15f9be9b38ae77dd8d8` |
| `assets/sfx/cup_win.wav` | `3c4d81423f824a0cb6f81688bc6990f06febe9f6fe45d34e300f38f5d13d8870` |
| `assets/sfx/hall_entry.wav` | `b2b9b405953c9956fcf0dc1bcc7e6c095ceaa57a3e7a1fc3fc094ef673035ad7` |

## Code provenance

The game rules, renderer, characters, generated assets, effects, UI and
writing are project-specific. Terminal transport, input, timing, audio mixing,
software rasterisation, PNG decoding and save storage come from the bundled
MIT-licensed Kilix game SDK under `third_party/`.

## Rival plates (1.0)

The twelve original creature designs were generated with the built-in image generation tool. The sprites were rendered on flat green or magenta backgrounds, then chroma-keyed with edge color decontamination and antialiased resizing. Each final image is a horizontally centered 320 × 320 RGBA PNG. The feet or base align to the y = 304 boundary, leaving 16 transparent rows below.

## Challenger pose strips (2026-12-14)

For each of the twelve single plates in `assets/rivals/`, the built-in
image generation tool drew six new full-body poses using that plate as its
reference. Each `*_atlas.png` entry in `prompts.json` records the reference,
exact brief, original sheet digest and scale. No pose is a warped version
of another drawing.

The 3 × 2 sheets read left to right, top row first. The frames show idle,
step, nap, brace, pounce and recoil. The packer separated them along empty
gutters, mapped the 15–85% alpha range to 0–100% and trimmed the padding.
ImageMagick applied one Lanczos scale per creature, using the size of the
standing plate and the widest and tallest gestures to fit all six.
Each 1920 × 320 RGBA strip uses six 320 × 320 cells. The standing base is at
y = 304. An airborne pounce ends 18 pixels higher. The earlier keyed PPM
strips retain their own y = 309 alignment.

## Title, hall and trophies (1.0)

The built-in image generation tool created the original title scene, Hall of Embers backdrop, and four Festival Cup designs. The title uses the existing Kilix sprite as the reference for the hero design. Both scenes were center-cropped and resized to opaque 960 × 540 RGB PNGs.

The Bloomtide, Highsun, Harvestglow, and Frostfall cups were generated with matching camera and lighting. Their flat green backgrounds were chroma-keyed with edge color decontamination and antialiased resizing. Each cup is horizontally centered on a transparent 256 × 256 RGBA canvas with its base aligned to the y = 236 boundary, leaving 20 transparent rows below.

The game draws all text itself; none of these images contains lettering.
