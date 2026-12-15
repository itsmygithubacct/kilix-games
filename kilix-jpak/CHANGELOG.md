# Changelog

## Unreleased

### Changed

- All eight enemies have new 24 × 24 pixel drawings. The terrain renderer
  draws quadrants straight from the tile sheet with the shared rasterizer.
- Music: every track is now a 32-bar arrangement (52 to 80 seconds) in four
  sections that loops seamlessly: the groove, a second chord progression and
  motif over pads, the theme answered higher with fills, and a breakdown that
  builds back in. The old tracks were 8-bar loops of 13 to 20 seconds.
  Loudness stays in the same band (RMS -24 to -20 dBFS, peaks unchanged).
  Tracks are synthesized on a worker thread the first time they are needed,
  so starting a stage never waits for the music. `--sound-test` checks track
  length, the loudness band and that the worker thread bakes the same bytes
  as the synchronous path. Provenance: `docs/audio.md`.
- The demo bot plays with timing. Before each move it replays the move
  against the lifts and laser gates as they will move, from where Kilix
  really stands, and takes it only if it lands safely closer to the exit;
  otherwise it waits, shoots a cracked block the route needs, or shuffles a
  few pixels. It aims at enemies in any direction, holds fire in the air
  (recoil would bend the jump), drifts calm in water before the next
  stroke, hides in the pool from Thornback's roll and drops on it when it
  is stunned. Plan distances now count frames, not hops. It clears all 20
  stages on its own (13 before; the spring stages 2-2 and 2-S and the
  Thornback arena were among the failures). `--selftest 1337 60000` clears
  44 stages with no tumble (before: 10 stages, 270 tumbles), and
  `--selftest 42 60000` 47 with none (before: 7, 189).

### Added

- `--bot-report [seed]`: the demo bot plays each stage alone and reports
  clear time, tumbles, hurts, laser burns and, on stages with lifts or laser
  gates, the tightest start window its route needed.
- `--rules-test` plays every stage with lifts or laser gates (1-2, 4-1, 4-2,
  4-3, 4-S) with real lift and gate timing and no enemies: the bot must
  clear it without a laser burn or a fall, and every move on its route must
  have a start window of at least six ticks (0.1 s). No stage needs
  frame-perfect timing; the tightest moves have windows of 13 to 19 ticks.
- `--rules-test` also has the bot clear 2-2, the 2-S spring vault and
  Thornback.

### Fixed

- Ceiling crawlers and flashes follow the size and orientation of the
  enemy on screen, including enemies smaller than a sprite cell.
- Connecting a controller with off-center axes no longer selects the
  last menu item or moves the player before the first input.
- saves work when ~/.local/share is a symlink.
- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

## 1.0.0 — 2026-12-02

A full rebuild. The single-screen vault engine is replaced by a
side-scrolling platformer.

### Game
- Twenty handcrafted stages in four worlds (Rust Docks, Glow Mines, Hydro
  Gardens, Star Core). Each world has three stages, a guardian arena and a
  secret vault.
- Jetpack platforming at a fixed 60 Hz:
  - coyote time, a jump buffer and variable jump height
  - holding jump through the top of a jump hands the climb to the jetpack,
    and a second press in the air fires it too
  - fuel that refills on the ground and in water
- Terrain:
  - conveyor belts, springs, fans and water
  - crumbling grates that regrow, cracked blocks that break when shot
  - false walls that hide secret areas
  - timed laser gates, spikes, brambles and molten pools
  - sideways and vertical lifts
- Eight enemy kinds: crawler, hopper, turret, glow bat, spore pod, shell
  beetle (armoured in front), sentinel and drip crystal.
- Four guardians, each with telegraphed attacks and a faster second phase
  at half health: Crusher Crane, Prism Warden, Thornback and The Hoarder.
- Collecting and progress:
  - hearts, lives and beacon checkpoints
  - bolts, with an extra life every hundred
  - three relics per stage; nine relics in a world open its vault
  - time, relic and all-bolt bonuses
- Difficulty settings (Easy, Normal, Hard) change hearts, lives and
  guardian health.

### Presentation
- Original painted art, all CC0 (see `assets/art/PROVENANCE.md`):
  - title screen, four parallax backdrops and four guardians
  - Kilix sprite sheet, enemy sheet, pickup sheet and four tile sets
- Screens:
  - title, world map, settings, three-page help, records
  - stage cards, pause, results, game over and an ending
  - an attract demo, played by the same planner that proves the levels can
    be finished
- Juice and adaptive view:
  - particles, screen shake, hit-stop, squash and stretch, landing dust,
    jet flames, popups and an iris transition
  - the logical view adapts from 320×200 to 640×400 and integer-scales to
    the terminal; resizing is live
- Sound and music:
  - 26 synthesized sound effects
  - seven procedural music loops (title, four worlds, guardian, ending)
    with crossfades

### Input
- Keyboard with press/release tracking, and a latch fallback for terminals
  that report presses only.
- Mouse for menus and, optionally, aiming.
- Gamepads through the SDK's Linux input support.

### Saving
- Settings, unlocks, best times, relics, secrets and lifetime records in
  `$XDG_DATA_HOME/kilix-jpak/profile` (or `KILIX_JPAK_DATA_HOME`).
- Practice runs, the demo and headless modes never write it.

### Engineering
- Rules test:
  - physics, enemies, guardians, progress and the profile format
  - a physics-exact reachability proof for every exit, relic and beacon
- Deterministic bot selftest, input test, render corpus, sound test and a
  pseudo-terminal smoke test (`make test`).
- `tools/paint_levels.py` regenerates the stage maps.
- All command-line options and environment variables of 0.1.0 are kept.
  `--level` and `--dump-level` now take 1 to 20.

## 0.1.0

- The first release: a 100-vault single-screen action-puzzle game drawn
  entirely from code.
