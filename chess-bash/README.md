# Chess Bash

[![CI](https://github.com/itsmygithubacct/kilix-games/actions/workflows/ci.yml/badge.svg)](https://github.com/itsmygithubacct/kilix-games/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

Animated isometric chess for Linux terminals that implement the Kitty graphics
protocol. Chess Bash is written in C and renders a software framebuffer directly
in the terminal—no desktop window or GUI toolkit required.

![Chess Bash gameplay](docs/media/chess-bash-gameplay.png)

Pieces march across the battlefield and every capture becomes a short animated
duel. Play a friend or the computer at six strengths, fight through a
campaign of six generals, solve mating puzzles, and watch your records grow.

| | |
|---|---|
| ![Main menu](docs/media/chess-bash-title.png) | ![Campaign](docs/media/chess-bash-campaign.png) |
| ![A capture](docs/media/chess-bash-battle.png) | ![Puzzle with a hint](docs/media/chess-bash-puzzle.png) |

## Features

- **Quick Battle**: Human vs Human, Human vs Computer or a computer duel, on
  six battlefields, untimed or with bullet, blitz or rapid clocks
- **Six computer strengths**, from a careless Recruit to a Grandmaster, played
  by a built-in engine on its own thread (Stockfish is used when installed)
- **Campaign**: six generals, each with a portrait, a battlefield and a
  stronger game; beat one to unlock the next
- **Puzzles**: forced mates proven by a built-in solver to have exactly one
  key move; a wrong move is shown and then taken back
- **Records**: wins, draws and losses per strength, streaks, fastest mate and
  progress, saved between runs along with your settings
- Hints, take-back, pause, a help screen, and settings for volume, battle
  speed, markers, coordinates, camera shake and particles
- Keyboard, mouse (click or drag pieces) and gamepad
- The full rules: castling, en passant, underpromotion, checkmate, stalemate,
  the fifty-move rule, threefold repetition, insufficient material and time
- Directional armies, duels with impact shake and particles, weather on every
  battlefield, a move list in algebraic notation, a material bar, music and
  sound effects, and a demonstration game when the title screen is left idle
- Terminal resizing with compact layouts down to 80x24, and a Blue-side view

## Requirements

- Linux
- A C11 compiler, `make`, and zlib development headers
- A terminal implementing the Kitty graphics protocol

Kilix is the primary tested terminal. Kitty should work directly; WezTerm,
recent Konsole releases, and Ghostty also implement the protocol, but terminal
versions and multiplexer passthrough can affect compatibility.

On Debian or Ubuntu:

```sh
sudo apt install build-essential zlib1g-dev kitty
```

Audio is optional. Chess Bash uses the first available command from `pacat`,
`pw-play`, `aplay`, or SoX `play`; without one it runs silently. For example:

```sh
sudo apt install alsa-utils
```

Stockfish is also optional. The built-in engine is used when it is unavailable.
Published releases are source-only; building on the target system avoids libc
and architecture compatibility surprises.

## Build and run

```sh
make
./chess-bash
```

To install under your account:

```sh
make install PREFIX="$HOME/.local"
```

System-wide installation defaults to `/usr/local`:

```sh
sudo make install
```

If Stockfish is installed somewhere outside `PATH`, provide its executable:

```sh
STOCKFISH=/usr/games/stockfish ./chess-bash
```

## Controls

| Key | Action |
|-----|--------|
| Arrows / WASD | Move the cursor or choose a menu entry; Left/Right change a setting |
| Enter / Space | Select, confirm, or skip the active battle |
| Esc | Clear the selection, close a menu, or pause |
| P | Pause (the clock stops) |
| H | Hint: an arrow shows a good move |
| U / Backspace | Take back a move (and the computer's reply) |
| R | Resign (press twice); play again after the game |
| C | After a won campaign battle or a solved puzzle, go on to the next |
| V | After the game, hide or show the result to see the board |
| F1 / ? | Help |
| M | Toggle music |
| F | Toggle fast battles |
| S | Skip the active battle |
| N | Return to the menu (press twice during a live game) |
| Q | Quit |

**Mouse:** click a piece and then a highlighted square, or drag it there.
Click menu rows and the Hint, Undo and Menu buttons; click during a battle to
skip it; the wheel moves through lists.

**Gamepad** (Linux joysticks, detected automatically): D-pad or left stick
moves, A selects, B cancels, X takes back, Y asks for a hint, Back opens help
and Start pauses.

## Saved data

Settings and records are kept in `$XDG_DATA_HOME/chess-bash/profile.v1`
(normally `~/.local/share/chess-bash/profile.v1`). The file is written
atomically with a checksum; a damaged file is ignored rather than stopping the
game. The Records page shows its exact location.

| Variable | Effect |
|----------|--------|
| `CHESS_BASH_DATA_HOME=/dir` | Keep the profile in `/dir` instead |
| `CHESS_BASH_NO_PROFILE=1` | Neither load nor save settings and records |
| `STOCKFISH=/path` | UCI engine for Quick Battles |
| `CHESS_BASH_NO_STOCKFISH=1` | Always use the built-in engine |
| `CHESS_BASH_NO_MOUSE=1` | Do not enable mouse reporting |
| `CHESS_BASH_NO_GAMEPAD=1` | Do not look for joysticks |
| `CHESS_BASH_ASSETS=/dir` | Override the asset directory |
| `CHESS_BASH_SKIP_PROBE=1` | Skip the graphics capability probe |

## Troubleshooting

- **Graphics probe fails:** run directly in an up-to-date Kitty-protocol
  terminal. `CHESS_BASH_SKIP_PROBE=1` bypasses the check only when you already
  know the terminal is compatible.
- **Running through SSH or tmux:** Kitty graphics escape sequences must pass
  through unchanged. Try a direct local terminal session first when diagnosing.
- **No sound:** install one of `pacat`, `pw-play`, `aplay`, or `play`, then run
  `./chess-bash --sound-test`.
- **Assets are not found:** installed builds locate their shared asset directory
  automatically. Developers can override it with `CHESS_BASH_ASSETS=/path`.
- **Stockfish is not detected:** set `STOCKFISH=/full/path/to/stockfish`; every
  mode works with the built-in engine, which the campaign and puzzles always use.
- **The mouse does nothing:** the terminal must report mouse events; set
  `CHESS_BASH_NO_MOUSE=1` if mouse reporting interferes with your terminal.

## Development

```sh
make test
./chess-bash --rules-test
./chess-bash --perft-test
./chess-bash --fallback-test
./chess-bash --ai-suite
./chess-bash --puzzle-test
./chess-bash --ui-test
./chess-bash --frame-test
./chess-bash --selftest 1337 160
./chess-bash --render-test 42
./chess-bash --sound-test
./chess-bash --sound-check
```

The test suite covers deterministic rule fixtures, standard perft positions,
random legal games, engine lifecycle behavior, the built-in engine (perft
agreement, tactics at each strength, the mate solver, time limits,
cancellation, and that stronger levels win), every bundled puzzle, the saved
profile and its corruption handling, mouse picking and play, gamepad mapping,
notation, clocks, menus, the campaign, the new sound cues and the loudness of
every cue and music track, required asset loading, 35 rendered
screens including compact layouts, the CPU cost of a frame, and staged
installation in CI.

`--ai-bench` prints each strength's search depth and speed, and
`--puzzle-gen seed games` harvests new puzzle candidates from engine
self-play; `--puzzle-test` keeps only those the solver proves.

`--render-test` writes visual snapshots beneath `CHESS_BASH_RENDER_DIR` when it
is set, or to the current directory otherwise. `--sound-test` plays every sound
bank in sequence, including the check warning and the puzzle, unlock and clock
cues. `--sound-check` measures every cue bank and music track against the
loudness targets (BS.1770; cues -20 LUFS, music -18 LUFS) and
`--sound-export DIR` writes them all as WAV files; `tools/audio_loudness.py`
normalises the WAV banks. `tools/puzzle_themes.py` (needs python-chess) prints
each puzzle's main line and the themes it shows, and fails if a puzzle's name
claims a theme its line does not.

Terminal presentation, input, audio mixing, rasterising and the saved
profile come from the shared kilix game SDK under `third_party/`. The chess
engine, isometric sprite renderer and interface are game-specific:
`src/ai.c` (engine and solver), `src/game.c` (rules and flow), `src/render.c`
(board and battles), `src/ui.c` (menus and HUD), `src/content.c` (generals and
puzzles) and `src/profile.c` (saved data).

## Assets and license

Chess Bash code, project-specific art, and deterministic music are released
under the [MIT License](LICENSE) to the extent applicable. The portraits,
icons and crest added in 0.3.0 are original and recorded in
[assets/PROVENANCE.md](assets/PROVENANCE.md). The bundled gameplay
SFX in `assets/sfx/` are locally generated and CC0-derived, with no
standalone-use restriction. The embedded terminal font retains its permissive
upstream notice. See the public [asset provenance and licensing
manifest](docs/asset-sources.md) for details.

See [CHANGELOG.md](CHANGELOG.md) for release notes.
