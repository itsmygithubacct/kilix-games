# Kilix Lights

Kilix Lights is a full-colour switch puzzle for terminals that speak the Kitty graphics
protocol. Every switch flips itself and the switches wired to it, and you have to turn every
light off. It has a 50-level campaign across five illustrated rooms, plus quick play, a daily
puzzle and a timed rush mode.

![The title screen: a hillside town at night under a bulb-lettered sign](docs/screenshots/title.png)

| | |
|---|---|
| ![A 5x5 workshop board with the reach preview bracketing the switches one press will flip](docs/screenshots/classic-hover.png) | ![The greenhouse room: a flower-shaped board with gaps in the wiring](docs/screenshots/greenhouse.png) |
| ![The result card: three stars for a solve at par](docs/screenshots/victory.png) | ![Level select for the greenhouse, with stars and locked levels](docs/screenshots/levels.png) |
| ![The theatre room's dimmer switches, each showing two brightness pips](docs/screenshots/theatre.png) | ![Rush mode: the clock, score and boards solved](docs/screenshots/rush.png) |

## How to play

Pressing a switch flips it and every switch wired to it. Lit switches go off and dark ones
come on. You win when every light is off. Press order never matters, and pressing a switch
twice cancels it out.

Every puzzle has a **par**: the fewest presses that solve it, worked out exactly by the game's
solver. Solve at par without hints for three stars. Hover over a switch, or move the keyboard
focus to it, and brackets mark every switch it will flip.

### Rooms and wirings

| Room | Twist |
|---|---|
| The Workshop | Plus wiring: a switch flips itself and its four neighbours. |
| The Greenhouse | Shaped boards: gaps in a bed break the wiring. |
| The Observatory | Cross wiring (diagonals) and block wiring (all eight around). |
| The Theatre | Dimmers: each press steps a light from off to dim to bright and back to off. |
| The Power Station | Wrap-around wiring: edge switches reach the far side. |

Solve six levels in a room to open the next.

### Modes

- **Campaign:** 50 hand-built levels with stars and a best score for each.
- **Quick Play:** pick any size from 3×3 to 7×7, any wiring and a difficulty. Every board is new.
- **Daily Puzzle:** one puzzle per day, the same for everyone: the day follows UTC, so a new
  puzzle arrives at 00:00 UTC in every time zone. Solve it on consecutive days to build a streak.
- **Rush:** three minutes on the clock. Each solve scores points (more for solving near par)
  and adds eight seconds. A hint costs five seconds. The top five scores are kept.
- **Demo:** leave the title screen alone for 25 seconds and the solver plays a few rooms.

## Controls

| Key | Action |
|---|---|
| Arrow keys, `WASD` | Move focus |
| `Enter`, `Space`, click | Flip the switch, or activate a button |
| Right click, `U`, `Backspace` | Undo |
| `T` | Hint |
| `R` | Reset the puzzle |
| `N` | New puzzle, or next level |
| `Esc`, `P` | Open the pause menu or go back. Esc keeps the title open. |
| `3` to `7` | Start quick play at that size |
| `Tab`, `[`, `]`, `PgUp`, `PgDn` | Change room in level select |
| `1` to `0` | Pick a level in level select |
| `M` | Mute |
| `?`, `H` | Help |
| `Q` | Quit |

The mouse works everywhere: buttons, tabs, level tiles and arrows can all be clicked, and the
mouse wheel changes values in Settings and Quick Play. Terminals don't pass gamepad input
through, so there is no gamepad support.

## Settings and saves

Each room has its own music loop (the title and menus share the Workshop's), and rooms
crossfade as you move between them. Settings has master, effects and music volume, mute,
reduced motion (no ripples, fades or shake), screen shake, the play timer and the title demo. Settings and progress are kept in two
small files written atomically, with checksums:

- `$XDG_DATA_HOME/kilix-lights/` (normally `~/.local/share/kilix-lights/`)
- or `kilix-lights/` inside the absolute directory named by `KILIX_LIGHTS_DATA_DIR`

Progress covers stars and best moves per level, the daily streak, Rush high scores and
lifetime totals (shown under Stats). You can reset it from Settings.

## Build and run

Requirements:

- a terminal with Kitty graphics: Kilix, kitty, Ghostty or WezTerm
- GNU Make, a C11 compiler, zlib development headers, libm and POSIX threads
- Python 3 with Pillow, for the verification and asset tools only

The game builds against the shared Kilix game SDK through `third_party/kilix-game-kit`.

```sh
make
./bin/kilix-lights
```

From the Kilix games launcher, run `kilix games play kilix-lights`.

The board and side panel scale together to fit the terminal. Mouse targets
follow the board when you resize the window. With at least 1280×800 usable
pixels the game uses whole-number scaling for crisp switches and text.

Sound is played through `pw-play`, `pacat`, `aplay` or `play`, whichever is found first. If
there is none, the game runs silently.

| Environment variable | Effect |
|---|---|
| `KILIX_LIGHTS_AUDIO=off` or `KILIX_LIGHTS_NO_AUDIO=1` | Disable audio output |
| `KILIX_LIGHTS_ASSETS=/path/to/assets` | Use another assets directory |
| `KILIX_LIGHTS_DATA_DIR=/abs/path` | Keep settings and progress in `/abs/path/kilix-lights/` |
| `KILIX_LIGHTS_SKIP_PROBE=1` | Skip the terminal graphics probe |

## Verification and distribution

```sh
make test           # rules, levels, saves, input, interactions, audio, assets, renders, PTY sizes
make sanitize       # the same tests under AddressSanitizer and UBSan
make release-check  # clean builds, tests, sanitizers, package
make dist           # stripped binary, runtime assets and all licence notices
```

Headless commands:

- `--rules-test` checks the wirings, the par solver, generation and the play session.
- `--levels-test` checks that every campaign level has its exact par.
- `--save-test` round-trips settings and progress.
- `--input-test`, `--interaction-test`, `--sound-test` and `--asset-test` check input, menu flow, audio and assets.
- `--render-test DIR` writes a 640×400 frame of every screen.
- `--selftest [SEED] [STEPS]` prints a deterministic play digest.

`make dist` writes a reproducible archive under `dist/`, with the binary next to its `assets/`
directory.

## More

- [CHANGELOG.md](CHANGELOG.md): release history.
- [docs/ASSETS.md](docs/ASSETS.md): how each picture and sound was made (full image prompts in
  [assets/PROVENANCE.md](assets/PROVENANCE.md)).
- [THIRD_PARTY.md](THIRD_PARTY.md): dependencies and their licences.
- [LICENSE](LICENSE): the game's licence.
