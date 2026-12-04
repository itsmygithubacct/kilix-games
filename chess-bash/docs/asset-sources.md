# Asset provenance and licensing

This file records the origin and redistribution terms of every non-code asset
shipped with Chess Bash. The runtime files in `assets/` are the canonical
release assets; private workstations, unpublished archives, and external source
trees are not required to build or run the game.

Except for the embedded font, the project-specific visual assets and
deterministic music are distributed under the repository's MIT License, and the
locally-generated CC0-derived sound effects described below carry no restriction
at all, to the extent copyright or
related rights exist. They were created specifically for Chess Bash and do not
incorporate source files from another chess game.

## Visual assets

| Runtime files | Origin | Release processing |
|---|---|---|
| `assets/title.ppm` | Original pixel-art concept generated with Google Gemini | Cropped and normalized to binary PPM |
| `assets/pieces.ppm` | Original chess-army sprite concept generated with Google Gemini | Chroma-keyed runtime atlas |
| `assets/pieces_direction.ppm` | Gemini-generated directional study derived from the project sprite concept | Normalized directional atlas |
| `assets/pieces_fight.ppm` | Gemini-generated battle poses using the project sprites as character references | Identity-checked and normalized fight atlas |
| `assets/effects.ppm` | Original effects study generated with Google Gemini | Chroma-keyed runtime atlas |
| `assets/boards/*.ppm` | Original Gemini environment concepts, edited with OpenAI image generation | Boards and checker grids removed; center-cleared and normalized to 640x360 PPM |
| `assets/portraits.ppm` | Six original campaign-general busts generated with OpenAI image generation in a Codex session, using the piece and effect sprites as style references | Point-sampled to 160x160 cells and assembled into a 960x160 atlas |
| `assets/icons.ppm`, `assets/icons2.ppm` | Sixteen original interface icons generated the same way | Cropped, chroma-keyed to exact `#00FF00`, centered on 64x64 cells, 512x64 atlases |
| `assets/crest.ppm` | Original title crest generated the same way | Chroma-keyed and centered on a 256x256 canvas |

The portraits, icons and crest have their exact prompts in
[`assets/prompts.json`](../assets/prompts.json) and their processing steps in
[`assets/PROVENANCE.md`](../assets/PROVENANCE.md); the matching `.png` files
beside them are the reviewed sources the PPMs were converted from. None
contains text: the game draws its own lettering.

The image-generation briefs required original retro pixel art and prohibited
copied game sprites, screenshots, logos, recognizable copyrighted characters,
and third-party artwork. The background edit brief additionally required a
boardless environment with an open, low-contrast center because the game draws
its own board there.

All generated images were visually reviewed and materially prepared for the
game through selection, layout decisions, cropping, atlas construction,
chroma-key cleanup, and runtime conversion. Google and OpenAI are tool
providers, not authors, sponsors, or endorsers of Chess Bash.

## Audio assets

The 25 WAV files under `assets/sfx/` form seven cue-specific variation banks
(four more cues are synthesized at start-up; see below):
selection taps, footsteps, sword contacts, body falls, start and win trumpets,
and a check-warning alert. As of 2026-07-16 every one is **generated locally**
by the `python_sound_assets` generators and is **CC0-derived**; the ElevenLabs
bank they replaced was removed (its blobs remain only in git history).

Each cue is rendered by a specific generator, listed with its exact command,
seed, per-file SHA-256, and source recordings in
[`audio-provenance.json`](audio-provenance.json):

- **move_step, capture_clank, fall_thud** — `combat_generators` `chess-bash`
  pack (`footstep`, `strike` sword-on-blade, `body_fall`): pure procedural DSP,
  CC0 by construction.
- **select, check** — `ui_game_state_generator`, acoustic style
  (`menu_accept`, `warning`): pure procedural DSP.
- **start_trumpet, win_trumpet** — `music_sound_generator`, short Strudel
  fanfares (`start_fanfare`, `win_fanfare`): synthesised waveforms only, no
  sample banks. These are real-time captures and so not byte-deterministic; the
  reproducible pin is the Strudel pattern text (`pattern_sha256`), and the
  captured takes were normalised to −0.5 dBFS.

Runtime files are mono 44.1 kHz signed 16-bit PCM WAV, rendered to the game's
exact filenames (base + `_vNN`), and the game avoids immediate repeats within a
bank. The procedural cues are deterministic: re-running each recorded command at
its seed reproduces the hashed bytes.

Because every runtime SFX is CC0-derived — pure DSP or synthesised Strudel
patterns, no sample banks — the WAVs carry **no standalone-use restriction** and
are free to use, modify, and redistribute. There is no longer any third-party
service term attached to them. (The three `assets/music/` tracks were already
locally generated by `music_sound_generator`; see the `music` block.) Per-file
hashes, commands, and pattern pins are recorded in
[`audio-provenance.json`](audio-provenance.json).

The WAV files under `assets/music/` remain original deterministic local DSP
compositions made from oscillators, filtered noise, envelopes, resonators, and
simple sequencing. The game also contains a C-based procedural fallback for
sound effects when runtime assets cannot be loaded.

### Cues synthesized at start-up (added 2026-12-03)

Four cues have no WAV file: `src/sound.c` synthesizes them when the game
starts, from sine partials, filtered-noise clicks and the same brass voice as
the fallback trumpets. They are original to Chess Bash, use no recordings or
sample banks, and are covered by the MIT License like the code:

| Cue | Sound | When |
|---|---|---|
| `SND_PUZZLE_SOLVED` | a rising run of small bells (G5, B5, D6, then G6 over a fifth) | a puzzle is solved, in place of the battle fanfare |
| `SND_UNLOCK` | a latch click, then a low brass call rising D4, G4, A4 with D5 | a campaign win unlocks the next general (1.1 s after the fanfare) |
| `SND_CLOCK_WARN` | two quick high bell strikes | a player's clock falls to 20 seconds (once per side per game) |
| `SND_CLOCK_TICK` | a dry wood-block tick | each second under 10 seconds on a player's clock, sharper under 5 |

`./chess-bash --sound-test` plays them after the WAV banks;
`./chess-bash --sound-export DIR` writes every cue the game would play (WAV
banks and synthesized cues) as WAV files for inspection.

### Loudness

On 2026-12-03 every WAV bank was loudness-normalised so cues sit at one level
and Chess Bash matches the other kilix-games titles. Method
(`tools/audio_loudness.py`):

- Loudness is ITU-R BS.1770 K-weighted. A cue is measured by its maximum
  momentary loudness (400 ms window, zero padded); a music track by its gated
  integrated loudness.
- Reference: the WAV banks of the other kilix-games titles (kilix-lights,
  kilix-brokeout, kilix-pong, kilix-rancher, bashed-earth, joustix,
  kilix-lander, kilix-fishtank, solitaire-tui) have a median cue level of
  about -21.7 LUFS; the one other music bank (kilix-lights) is -19.6 LUFS.
  Before this pass Chess Bash's banks spanned -30 LUFS (footsteps) to -11 LUFS
  (trumpets), a 19 dB spread, with music at -16.5 and -12 LUFS.
- Targets: every cue bank -20 LUFS, every music track -18 LUFS, peaks at or
  below -1 dBFS. One gain per bank keeps the variants' small differences.
  Gains applied: select +2.4 dB, move_step +10.1, capture_clank +1.0,
  fall_thud +2.6, check -3.3, start_trumpet -7.7, win_trumpet -9.0,
  thinking_loop -1.5, battle_loop -1.5, victory_fanfare -6.0. Only sample
  values were rescaled (the files lost an encoder-name LIST chunk on rewrite).
- The synthesized cues are baked to the same -20 LUFS in `src/sound.c`
  (the clock tick is held about 4 dB lower by the peak ceiling; it is a short
  click).
- The mix between cues is then set by each call's volume in `src/game.c`
  (footsteps and menu taps softer than strikes, falls and fanfares), and music
  plays about 6 dB under the effects at default settings.

`./chess-bash --sound-check` (part of `make test`) measures every bank and
track the game loads and fails if one is more than 1 LU off its target;
`python3 tools/audio_loudness.py normalise --check` does the same for the WAV
files (needs numpy). `docs/audio-provenance.json` keeps each generator's
original hash as `generated_sha256` and the normalised file's as
`final_sha256`, with the gain in `loudness_gain_db`.

## Embedded font

`third_party/soft-raster/src/font8x16.h` contains glyphs extracted from Debian console-setup's
`Lat15-Fixed16` console font. Debian describes its console fonts as public
domain. The font's X11-lineage permissive notice, including the Sony Corp.,
BIZNET Poland, and Dmitry Yu. Bolkhovityanov notices, is preserved verbatim in
the header and summarized in the root `LICENSE` file.

## Runtime inventory

The release payload contains:

```text
assets/title.ppm
assets/pieces.ppm
assets/pieces_direction.ppm
assets/pieces_fight.ppm
assets/effects.ppm
assets/portraits.ppm
assets/icons.ppm
assets/icons2.ppm
assets/crest.ppm
assets/boards/*.ppm
assets/sfx/*.wav
assets/music/*.wav
```

Historical experiments, intermediate generations, raw API responses, unused
atlases, and alternate media encodings are intentionally excluded from the
public runtime repository.
