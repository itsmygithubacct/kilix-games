# Changelog

## Unreleased

### Changed

- The neural player is fine-tuned for the campaign (30 generations from the
  1.0.0 weights, half the training levels from the campaign). It clears 19
  of the 24 campaign levels in `--player-test` (was 16), and on the 4,000
  held-out Endless levels 22.9% cleanly (was 14.9%) with 5.3% balls lost
  (was 7.1%). `--player-test` now requires 16 campaign clears (was 12).
- The neural lab (`tools/neural/brokeout-lab`) plays campaign levels:
  `--campaign`, `--keep-balls`, `--campaign-mix` and `--init-blob`.
- `docs/sdk-suggestions.md` records the four SDK suggestions and their local
  workarounds.

### Tests

- `--input-test` drives the gamepad mapping with a synthetic Linux joystick
  (js_event records on a pipe, attached through kitty-input): A/B/X/Start
  buttons, stick and d-pad edges, the dead zone, a disconnect, and the
  presses reaching menus, launch and pause. The mapping now lives in
  `pad_map_event`/`pad_map_poll` (term.c) and `game_handle_pad` (ui.c).
- `--render-test` writes 23 fixtures (was 21): `render_fade.ppm` mid-way
  through the fade into a level, and `render_pause_ease.ppm` with the pause
  panel easing in. The test fails if the fade frame is not darker.
- `tests/pty_smoke.py` checks that quitting under inline frames restores the
  terminal: no escape inside an open graphics command, keyboard flags popped,
  mouse, focus and paste reporting off.

### Fixed

- Scrolling sideways no longer steps through menu choices.
- Connecting a controller with off-center axes no longer selects the
  last menu item or moves the player before the first input.
- saves work when ~/.local/share is a symlink.
- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

## 1.0.0 - 2026-12-01

A full overhaul: modes, content, art, menus and records.

### Added

- **Campaign**: 24 designed levels in three zones (Outer Belt, Glass Nebula,
  Core Foundry), with drifting rows, gold bricks, zone backdrops and brick
  palettes, a level intro, and a victory screen after level 24. You can start
  from any zone you have reached.
- **Rush**: a three-minute clock. A cleared wave adds time, a lost ball takes
  some away.
- **Difficulty**: Easy, Normal and Hard (lives, ball speed, bad capsules).
- **Capsules**: LASER, CATCH, FIRE and LIFE, plus the bad SHRINK and FAST.
  Gold bricks always drop a capsule.
- **Records**: a top-ten table per mode and lifetime stats, kept in a
  checksummed profile in the user data directory. The old best score carries
  over into the Endless table.
- **Settings**: volume, sound, difficulty, screen shake, particles, mouse
  control and backdrop, all saved as they change.
- A three-page help screen, a records screen, a pause menu with settings and
  help, a level-clear tally, and an attract demo after 14 seconds idle on the
  title.
- **Mouse**: the paddle follows the pointer, a click launches or fires, the
  wheel aims, and menus respond to hover and clicks.
- **Gamepad** support.
- The game follows a resized terminal window without restarting the run.
- **Art**: four backdrops, a title emblem and capsule icons, all original
  and dedicated to the public domain under CC0.
- **Juice**: bricks drop in, the paddle squashes, a hit-stop and slow motion
  on the last brick, shards and rings, score popups and a combo meter.
- Sounds for lasers, bad capsules, extra lives and the tally.
- `--rules-test` and a pty smoke test (`tests/pty_smoke.py`) that drives the
  real binary through keys, mouse and a resize. `--render-test` draws 21
  screens at three sizes.
- `--help`, and the `KITTY_BROKEOUT_ASSETS`, `KITTY_BROKEOUT_SKIP_PROBE` and
  `KITTY_BROKEOUT_TRACE` environment variables.

### Changed

- The terminal layer now runs on kitty-terminal-session from the shared SDK
  (keyboard, mouse, focus, resize).
- A new HUD shows the score and best, the level name or rush clock, life
  orbs, effect chips, the combo meter and a hint for the current situation.
- Bricks are rounded and glossy, with armour rims and pips for each hit left.
- Endless mode and the neural player's view of the game are unchanged. The
  new capsules are mapped into the range the network was trained on.

## 0.2.0 - 2026-09-25

- A trained neural player, and menus: main, pause and game over.
- The player lab under `tools/neural`.

## 0.1.0

- The original game: multi-hit, metal, explosive and speed bricks, four
  capsules, particles, a sound bank, and headless tests.
