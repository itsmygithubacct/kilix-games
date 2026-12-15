# Changelog

## Unreleased

### Changed

- The graphical game now draws rounded highlights, borders and additive
  glows with the shared rasterizer. The board keeps its textured bevel.

### Fixed

- Inline terminals keep large board updates on the visible frame.
- saves work when ~/.local/share is a symlink.

## 0.2.1 (tictactoe-tui) / 1.1.0 (tictactoe-gfx) - 2026-12-03

### Added

- tictactoe-gfx: SQUARES and FIVE cells can be entered as two digits, the
  column and then the row counted from the top; both boards carry column
  and row numbers on their edges, the picked column is lit, and Esc takes
  the column back. Help page 1 explains it.
- tictactoe-tui: Q quits from the main menu, the pause menu and the
  game-over menu (it does nothing during play); the menu footers name it.
- `make capture-frames` (`tests/capture_frames.py`): an optional harness
  that drives the running graphical edition on a pseudo-terminal and saves
  the frames it sends as PNGs. It skips without `/dev/shm` or Pillow.

### Changed

- The text edition's `--rules-test`, `--neural-test`, `--render-test` and
  `tests/pty_check.py` end with a check count (33, 9, 8 and 7 checks);
  the pty check also quits with q. The graphical `--rules-test` now runs
  693 checks.
- Built against the game SDK whose terminal session waits for an inline
  frame to finish before restoring the keyboard and mouse on quit.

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
- Checks in `make test`: rules (682), AI strength and determinism, a
  deterministic self-play digest, 23 rendered screens and a
  pseudo-terminal lifecycle check.

### Text edition

- `--graphical [ARGS]` starts the graphical edition installed beside it.
- `make install` also installs `tictactoe-gfx` and its assets.

## 0.1.0

- Terminal tic-tac-toe with menus, mouse support, a remembered setup and a
  trained neural player proven never to lose at PERFECT.
