# Changelog

## Unreleased

### Added

- In FreeCell the first hint follows a complete winning line when the
  search finds one. Press H again for other moves. The same deals that
  gave the auto-player one win in 40 now give it 40 in 40 with
  `--selftest 1337 40`.
- Use `make install` to stage the graphical game and its assets. The
  install test loads the deck outside the source tree, and the terminal
  tests reload a saved deal through a linked data directory.

### Changed

- The table, title and card images take 1.78 MiB less space. All 23
  images retain their original dimensions and pixel values.

### Fixed

- Inline terminals now show each card draw, hint and clock update.
  A large edit could end up in a hidden frame until the next full redraw.
- A move or undo resets hint cycling. Moving a run between matching
  columns can expose a needed card, so it no longer causes a false
  “No moves left” message.
- The graphical edition repaints on focus, resume and recentering. The
  shared host paces drawing at 30 frames per second, and the shared
  rasterizer draws card edges, faded art and rounded corners.
- saves work when ~/.local/share is a symlink.
- New Game and Continue no longer freeze the picture. In a window whose
  width is not a multiple of 32 pixels (most real terminal tabs), a change
  that reached the right edge was never sent, and the next frames compared
  against a picture the terminal never got: after the first full-screen
  change nothing reached the screen again. Every changed pixel is now sent
  at any size, and `--ui-test` checks it at five awkward sizes.
- The game sends far less to the terminal. A frame used to go out as up to
  190 separate image edits, each of which makes the terminal copy and store
  the whole image again; it is now at most two patches, or one whole frame
  when most of the screen changed, at most 30 frames a second.
- Screens left alone stay still: the title, picker and menus fade in and
  then send nothing, and the table redraws for the clock once a second. The
  self-playing title demo, which replayed card sounds while the game sat
  idle, is gone.
- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

### solitaire-tui, the curses edition

- The neural player wins more than twice as often: 46.6% of held-out deals
  in deal one, up from 22.1% (greedy over the same candidates: 29.9%). The
  network keeps its weights; it now chooses only among the moves of the
  highest priority tier (`policy.priority`: greedy's order, with all
  turn-ups as one tier, unsafe home moves after turn-ups and waste plays,
  and home-freeing or column-emptying tableau moves before a deal). Most of
  the gain is the move order; the README and the policy manifest say so.
- Hint and Play use the neural player in deal three too (12.2% of held-out
  deals, greedy 2.5%); Play used to refuse deal three and Hint fell back to
  greedy there.
- `make test-python` runs the test modules side by side
  (`tools/run_tests.py`): about 10 s instead of 20 s on the same machine.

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
