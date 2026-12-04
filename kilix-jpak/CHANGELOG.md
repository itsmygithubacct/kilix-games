# Changelog

## Unreleased

### Changed

- Music: every track is now a 32-bar arrangement (52 to 80 seconds) in four
  sections that loops seamlessly: the groove, a second chord progression and
  motif over pads, the theme answered higher with fills, and a breakdown that
  builds back in. The old tracks were 8-bar loops of 13 to 20 seconds.
  Loudness stays in the same band (RMS -24 to -20 dBFS, peaks unchanged).
  Tracks are synthesized on a worker thread the first time they are needed,
  so starting a stage never waits for the music. `--sound-test` checks track
  length, the loudness band and that the worker thread bakes the same bytes
  as the synchronous path. Provenance: `docs/audio.md`.

### Fixed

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
