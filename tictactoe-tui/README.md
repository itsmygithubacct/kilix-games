# tictactoe-tui

Tic-tac-toe for the terminal, part of [kilix-games](../), in two editions
built from this directory:

- **tictactoe-gfx**, the graphical edition: a lantern-lit night garden drawn
  with the Kitty graphics protocol, five games on one board (classic,
  ultimate, squares, gravity and five in a row), five computer opponents
  from novice to master, hot-seat and watch modes, and a trail of 25
  lanterns to light by beating each opponent at each game.
- **tictactoe-tui**, the text edition: classic tic-tac-toe in any ANSI
  terminal, with colour, mouse support and a trained neural player.

Both put the terminal back exactly as they found it when you quit.

![The title screen](docs/screenshots/title.png)

## Build and run

```sh
git clone --recursive <this repository>
cd kilix-games/tictactoe-tui
make                      # builds tictactoe-tui and tictactoe-gfx
./tictactoe-gfx           # the graphical edition
./tictactoe-tui           # the text edition
make test
```

Requirements: a C11 compiler, `make`, zlib headers (`zlib1g-dev` on
Debian/Ubuntu) and Python 3 for the tests. The graphical edition needs a
terminal that speaks the Kitty graphics protocol (Kilix or Kitty); it reports
plainly and exits if the terminal cannot show graphics. Sound plays through
pcm-mixer when an audio sink is available and is silent otherwise.

`kilix games play tictactoe-tui` starts the text edition;
`./tictactoe-tui --graphical` hands over to the graphical one, with any
further arguments passed through.

## The graphical edition

| | |
|---|---|
| ![Ultimate](docs/screenshots/ultimate.png) | ![Gravity](docs/screenshots/gravity.png) |
| ![New game](docs/screenshots/setup.png) | ![The lantern trail](docs/screenshots/lantern-trail.png) |

### The games

| Game | Board | How to win |
|---|---|---|
| CLASSIC | 3x3 | three in a row |
| ULTIMATE | nine 3x3 boards | win small boards; three small boards in a row wins. The cell you play sends your rival to the matching small board; a won or full board sets them free |
| SQUARES | 4x4 | four in a row, or any 2x2 square |
| GRAVITY | 7 columns x 6 rows | marks drop to the lowest free cell; four in a row |
| FIVE | 9x9 | five in a row |

X always moves first; choose X, O or ALTERNATE to swap who starts each round.

### Opponents

| Opponent | Rank | Plays like |
|---|---|---|
| SPROUT | novice | mostly random, takes an obvious win now and then |
| WREN | easy | careful but short-sighted |
| FENNEL | normal | looks a few moves ahead, sets simple traps |
| BASALT | hard | deep search, rarely slips |
| VESPER | master | never loses classic (proven by `--ai-test`); the strongest search everywhere else |

Classic uses the exact solver and the trained network shared with the text
edition; squares, gravity and five use an alpha-beta search over a window
evaluation, and ultimate uses Monte Carlo tree search. Each opponent has its
own search budget and its own chance of a slip. The computer thinks on a
worker thread, so the garden keeps moving while it does.

Modes: **VS COMPUTER**, **HOT-SEAT** (two people, one keyboard or mouse) and
**WATCH** (two opponents play each other). The title screen plays a quiet
demo match behind the menu.

### The lantern trail

Beat an opponent once at a game to light its lantern: five opponents times
five games is 25 lanterns. The trail, your record against every opponent in
every game and your best win streak are on **LANTERN TRAIL** in the main
menu.

### Controls

| Key | Action |
|---|---|
| arrows, WASD | move the cursor or the menu selection |
| Enter, Space | place a mark; choose |
| 1-9 | place by number (numpad layout); in gravity, the column; in ultimate, the cell of the board you must play, and when you may play anywhere the first digit picks the board (Esc undoes the pick); in squares and five, two digits: the column, then the row counted from the top, as numbered on the board's edges (Esc undoes the column) |
| mouse | hover to aim, click to place or choose; right-click goes back; wheel changes a setting |
| U, Backspace | take back your last move (and the computer's reply) |
| H, ? | ask VESPER for a hint |
| V, Tab | hide the result to look at the board |
| Esc, P | pause: resume, take back, restart round, settings, main menu, quit |
| Quit | choose this menu item to save the match in progress and leave |
| gamepad | stick or d-pad moves, A chooses, B goes back, X takes back, Y hints, Start pauses |

### Settings and saved data

SETTINGS holds the volume, effects and music levels, animation speed
(relaxed/normal/brisk), particles (off/low/full), screen shake and hints. Settings,
the lantern trail and an unfinished match (offered as CONTINUE MATCH on the
title) are saved under `$XDG_DATA_HOME/tictactoe-gfx/` (by default
`~/.local/share/tictactoe-gfx/`).

### Command line

```
tictactoe-gfx [--game G] [--mode M] [--opponent O] [--opponent2 O] [--you Y]
  --game      classic | ultimate | squares | gravity | five
  --mode      cpu | hotseat | watch
  --opponent  sprout | wren | fennel | basalt | vesper  (watch: the left side)
  --opponent2 the right side in watch mode
  --you       x | o | alternate
```

Any of these starts that match straight away. Art and sound are found next
to the binary (`assets/`), in `../share/tictactoe-gfx/assets` after
`make install`, or wherever `TICTACTOE_GFX_ASSETS` points.

## The text edition

The main menu has **PLAY**, then **X PLAYER** and **O PLAYER** (HUMAN / NEURAL
/ RANDOM), **NEURAL LEVEL** (EASY / NORMAL / PERFECT), **FIRST MOVE** (X ALWAYS
or ALTERNATE between games) and **QUIT**. The score across a session's games is
shown above the board.

| Key | Action |
|---|---|
| arrows, WASD, hjkl | move the cursor; in a menu, move the selection |
| Enter / Space | place a mark; choose a menu item; step a setting |
| Left / Right | change a setting on the main menu |
| 1-9 | place on that square, numpad layout (7 8 9 is the top row) |
| ? | ask the network for its move (shown in green) |
| Esc / P | pause menu: RESUME, RESTART GAME, MAIN MENU, QUIT |
| Q | quit, from the main menu, the pause menu or the game-over menu (ignored during play) |
| mouse | click a square, a setting or a menu item |

When a game ends, a menu offers PLAY AGAIN, MAIN MENU and QUIT. Q leaves from
any of the menus, and Ctrl+C exits cleanly from anywhere. The last
setup is remembered in `$XDG_DATA_HOME/tictactoe-tui/settings.state`.

The terminal needs to be at least 44x24.

## The neural player

A 18-128-128-9 ReLU network (20,105 parameters) compiled into the binary,
run by kilix-game-kit's `kilix_game_policy`. Its input is the board from the
mover's side (its own marks, then the opponent's), so one network plays X
and O whoever moves first; its output is a value for every square.

It was trained by [`tools/neural/train.py`](tools/neural/train.py) on exact
minimax values of all 4,520 positions that can occur with a move to make,
with a cross-entropy term that makes its top choice exact. `make test`
proves in C, against the game's own solver, that at PERFECT it picks an
optimal move in every one of those positions, takes a fastest win whenever
it has one, and never loses to any line of play from either side.

The levels sample from the network's values instead of taking the best:

| Level | Temperature | vs RANDOM, 2000 games (W-D-L) |
|---|---|---|
| EASY | 0.55 | 1516-246-238 |
| NORMAL | 0.18 | 1756-228-16 |
| PERFECT | argmax | 1853-147-0 |

EASY against PERFECT: 0-675-1325, so EASY is beatable and PERFECT is not.

Provenance (data, seed, training curve, blob sha256) is in
[`docs/neural-policy-provenance.json`](docs/neural-policy-provenance.json);
`make check-policy` checks the blob, header and manifest agree. Retrain with
`make train` (needs numpy).

## Tests

```sh
make test        # everything below, then an install into a temporary root
make sanitize    # the headless checks again under ASan/UBSan
```

`make test` runs, for the text edition, the rules and menu checks, the
network proof, the layout checks and a pseudo-terminal check that the
terminal is restored on every way out; and for the graphical edition:

- `--rules-test`: the rules of all five games, take-back round trips, saving
  and loading, and the menus and match flow driven through the input layer
  (693 checks);
- `--ai-test`: VESPER never loses classic from either side, every opponent
  takes wins and blocks threats, the ladder is ordered, search is
  deterministic and can be cancelled;
- `--selftest 1337` twice, comparing the output: whole headless matches in
  every game, so any nondeterminism fails the build;
- `--render-test`: all 23 screens and overlays at several window sizes,
  written as PPM images and checked for content;
- `tests/pty_check_gfx.py`: on a pseudo-terminal that plays the terminal's
  side of shared-memory frame transfer, the game keeps drawing, redraws on
  each key, stays open on Ctrl+C, restores the terminal after QUIT and
  SIGINT/SIGQUIT/SIGTERM/SIGHUP, and saves its settings;
- `make check-sfx`: the committed sound bank matches a fresh render of
  `tools/gen_sfx.py`.

Not part of `make test`: `make capture-frames` (`tests/capture_frames.py`)
runs the graphical edition on a pseudo-terminal, presses keys from a short
script (title, new game, a squares match entered by digits, the pause menu)
and saves the frames the running game sends as PNGs; `--script` takes your
own steps. It needs `/dev/shm` and Pillow and skips without them.

## Files

| Path | Contents |
|---|---|
| `src/engine.c` | rules, exact solver, neural and random players (shared) |
| `src/game.c` | text edition: menus, turns, computer move delay, scores |
| `src/render.c` | text edition: pure screen layout and click hit-testing |
| `src/term.c` | text edition: raw terminal input, SGR mouse, ANSI drawing |
| `src/main.c` | text edition: interactive loop, remembered settings, headless tests |
| `src/neural_policy_blob.h` | generated from `assets/policy/tictactoe-neural.kxpol`; do not edit |
| `gfx/rules.c` | graphical edition: the five games, win lines, take-back |
| `gfx/ai.c` | the five opponents: solver/network, alpha-beta, Monte Carlo tree search |
| `gfx/app.c` | screens, menus, match flow, animation and effects state (no drawing) |
| `gfx/layout.c` | layout for any window size, hit-testing |
| `gfx/draw.c`, `gfx/text.c` | all drawing, the stroked vector lettering and glyph cache |
| `gfx/audio.c`, `gfx/save.c` | sound cues and music; settings, stats and match saves |
| `gfx/main.c` | the host loop, input mapping, AI worker thread, command line |
| `gfx/tests.c` | the graphical edition's headless checks |
| `assets/gfx/`, `assets/sfx/` | art and sound; see [assets/PROVENANCE.md](assets/PROVENANCE.md) |
| `tools/gen_sfx.py` | deterministic sound bank generator (`make sfx`) |
| `tools/neural/` | trainer and policy check |

## License

MIT; see [LICENSE](LICENSE). The art and sound are original to this
project and covered by the same license ([provenance](assets/PROVENANCE.md)).
See [CHANGELOG.md](CHANGELOG.md) for changes.
