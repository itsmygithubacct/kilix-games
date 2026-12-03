# Changelog

## Unreleased

### Fixed

- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

## kilix-solitaire 1.0.0 (2026-12-02)

The curses edition keeps its own version (solitaire-tui 0.2.0).

### Added: kilix-solitaire, the graphical edition

- Eight games on one rules engine: Klondike (draw one, draw three),
  Spider (one, two and four suits), FreeCell, Pyramid and TriPeaks.
- Drawn at the terminal's own pixel resolution through the Kitty graphics
  protocol. The layout is rebuilt for any window size from 480x300 up.
- Painted court cards for four invented houses, five card backs, five
  tables and a title scene; the card faces and suit shapes are drawn in code.
- Drag and drop with drop-target highlighting, click or right-click to
  send a card to the best place, and full keyboard play with a cursor.
- Animated deals, moves, flips and auto-finish. Sparks and suit confetti on
  foundation plays, a shake for invalid moves, and a fountain of cards with
  a results panel on a win.
- Hints that cycle through every useful move, undo back to the deal,
  restart, a "no moves left" warning, and a Finish button once a game can
  play itself out.
- Title screen with a self-playing demo, game picker with previews, pause
  menu, settings with a live preview, statistics, and rules and controls
  for every game.
- Saves settings, statistics and the game in progress in the user's data
  directory, and resumes with Continue.
- Synthesised sound effects, with a volume setting and a mute key.
- Headless test modes, all run by `make test`: `--rules-test`, `--ui-test`,
  `--selftest` (checked for determinism), `--frame-test`, `--render-test`
  and `--asset-test`.

### Unchanged

- The curses edition (`bin/solitaire-tui`), its command line and its
  behaviour. `make all` still checks only the curses edition, so the
  `solitaire` catalog entry installs exactly as before. `make graphical`
  builds the new edition, and `make test` tests both.
