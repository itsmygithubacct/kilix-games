# Changelog

## Unreleased

### Fixed

- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

## 0.2.0 (tictactoe-tui) / 1.0.0 (tictactoe-gfx)

### Added: tictactoe-gfx, the graphical edition

- A second binary drawn with the Kitty graphics protocol through
  kilix-game-sdk; the text edition is unchanged and keeps every flag.
- Five games: CLASSIC, ULTIMATE (nine boards), SQUARES (4x4, lines or 2x2
  squares), GRAVITY (7x6, marks drop) and FIVE (9x9, five in a row).
- Five computer opponents, SPROUT (novice) to VESPER (master), each with a
  portrait, a voice and their own search budget: the exact solver and the
  trained network for classic, alpha-beta search for squares, gravity and
  five, Monte Carlo tree search for ultimate. The computer thinks on a
  worker thread.
- VS COMPUTER, HOT-SEAT and WATCH modes; an attract-mode demo match on the
  title screen.
- The lantern trail: 25 lanterns, one per opponent per game, with a record of
  every match-up and the best win streak.
- Take-back, hints, a pause menu, a view-the-board toggle after each round,
  and a saved match that can be continued next time.
- Glowing animated marks, a sweeping win line, particles, screen shake,
  fireflies and drifting lanterns; every effect can be turned down.
- Keyboard, mouse (hover, click, right-click, wheel) and gamepad.
- Settings for volume, effects, music, animation speed, particles, shake and
  hints, saved under `$XDG_DATA_HOME/tictactoe-gfx/`.
- Layouts for wide and narrow windows from 640x400 to 1600x1000.
- Original painted art and a synthesised sound bank with a reproducible
  generator (`tools/gen_sfx.py`, `make sfx`, `make check-sfx`); see
  `assets/PROVENANCE.md`.
- Checks in `make test`: rules (677), AI strength and determinism, a
  deterministic self-play digest, 23 rendered screens and a
  pseudo-terminal lifecycle check.

### Text edition

- `--graphical [ARGS]` starts the graphical edition installed beside it.
- `make install` also installs `tictactoe-gfx` and its assets.

## 0.1.0

- Terminal tic-tac-toe with menus, mouse support, a remembered setup and a
  trained neural player proven never to lose at PERFECT.
