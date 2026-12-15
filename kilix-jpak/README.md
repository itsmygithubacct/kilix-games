# Kilix JPAK: Deep Salvage

A side-scrolling jetpack platformer for Kitty-protocol terminals.

Kilix, an orange cat salvager with a fuel-limited jetpack, crosses four
worlds of a derelict station:
- three handcrafted stages per world, then a guardian fight
- a secret vault in each world for players who find every relic

![Title screen](docs/screenshot-title.png)

| | |
|---|---|
| ![Conveyor Canyon, Rust Docks](docs/screenshot-conveyor-canyon.png) | ![Greenhouse Gate, Hydro Gardens](docs/screenshot-hydro-gardens.png) |
| ![The Hoarder, the Star Core guardian](docs/screenshot-guardian.png) | ![World map](docs/screenshot-world-map.png) |

## Features

- **Twenty stages in four worlds**:
  - the Rust Docks, the Glow Mines, the Hydro Gardens and the Star Core
  - each world has its own art, tiles, palette, music and hazards
- **Jetpack platforming that feels tight**:
  - coyote time, a jump buffer and variable jump height
  - holding jump past the top of a jump hands the climb to the jetpack
  - the tank refills when you land
- **Machines and terrain**:
  - conveyor belts, springs, fans and water
  - crumbling grates, cracked blocks you shoot open, and false walls
  - timed laser gates, spikes, brambles, molten pools, and sideways and
    vertical lifts
- **Eight enemy kinds**, each with its own behaviour and counter: crawlers,
  hoppers, turrets, glow bats, spore pods, shell beetles, sentinels and drip
  crystals.
- **Four guardians**:
  - Crusher Crane, Prism Warden, Thornback and The Hoarder
  - they flash red before they strike
  - each gets faster at half health
- **Secrets and collecting**:
  - three relics and at least one hidden area per stage
  - bolts, with an extra life every hundred
  - heart crystals, and beacons that checkpoint and heal
  - nine relics in a world open its vault
- **Complete game**:
  - title screen, world map, records and a three-page help
  - settings: volume, music, sound effects, difficulty, shake, particles
    and mouse aim
  - pause, stage cards, results, game over and an ending
- **Attract demo**: an idle title screen hands the controls to a bot. It
  plays with the same planner that proves every stage can be finished, and
  times each move against the lifts and laser gates before it jumps.
- **Juice**:
  - particles, screen shake, hit-stop, squash and stretch, jet flames and an
    iris transition
  - 26 synthesized sound effects and seven procedural music tracks, each a
    32-bar arrangement in four sections (about a minute) that loops
- **Saved progress**: unlocks, best times, relics, secrets and records.
- **Keyboard, mouse and gamepad.** The view scales to the terminal and
  follows live resizes.

## Requirements

- Linux with a C11 compiler, `make`, zlib and pthreads.
- `python3` for the pseudo-terminal smoke test in `make test`.
- A terminal that speaks the Kitty graphics and keyboard protocols, such as
  Kitty, Ghostty or WezTerm.
- Sound plays through `pw-play`, `aplay` or SoX `play` when one is available.
  Without one the game is silent.

## Build and run

The game lives in the kilix-games repository and builds against its shared
SDK, which is a Git submodule:

```sh
git clone --recursive https://github.com/itsmygithubacct/kilix-games.git
cd kilix-games/kilix-jpak
make
./kilix-jpak
```

In an existing checkout, run `git submodule update --init --recursive`
first. From the Kilix launcher, `kilix games play kilix-jpak` runs the same
binary.

Practise any stage without touching saved progress:

```sh
./kilix-jpak --level 7        # stage 7 is 2-2, Deep Shaft
```

`make install` puts the binary, the art and the manual page (`man 6
kilix-jpak`) under `PREFIX` (default `/usr/local`).

## Controls

| Key | Action |
|---|---|
| ← → / A D | run |
| Space / Z / K | jump; hold it, or press it again in the air, to jetpack |
| X / J | blaster (hold to autofire) |
| ↑ / ↓ with fire | aim up / down |
| ↓ / S | drop through a ledge |
| P / Esc | pause |
| R | back to the last beacon (costs a heart) |
| H | help |
| M | sound on / off |
| Q | quit from the title or pause menu |

Menus take the arrows and Enter, or the mouse. With **mouse aim** on in
the settings, a click during play fires toward the pointer.

On a gamepad:
- the stick or D-pad moves
- A jumps
- X, B or Y fire
- Start pauses

The game uses press and release events when the terminal reports them.
Otherwise each press is latched briefly, so movement still works.

## How to play

- **Bolts.** A hundred bolts give an extra life. Collecting every bolt in a
  stage scores a bonus.
- **Relics.** Every stage hides three. Some sit in plain sight, some behind
  false walls or cracked blocks. Find all nine in a world to open its vault
  on the world map.
- **Beacons.** Touching one sets your checkpoint and restores a heart.
- **Hearts and lives.** Spikes, brambles, lasers, enemies and shots cost a
  heart. Molten pools and falls cost a heart and send you back to the beacon.
  Losing your last heart costs a life.
- **Difficulty.** Easy gives five hearts and five lives, Normal three and
  three, Hard two and two. Guardians get tougher on Hard and gentler on Easy.
- **Guardians.** They telegraph every attack: they flash red, or a target
  marker appears. Shots fired while a guardian is stunned or dizzy do
  double damage.

## Saved data

Settings and progress are saved in
`${XDG_DATA_HOME:-$HOME/.local/share}/kilix-jpak/profile`. Set
`KILIX_JPAK_DATA_HOME` to an absolute directory to keep them elsewhere, or
`KILIX_JPAK_NO_PROFILE=1` to neither read nor write them. The demo, practice
runs and the test modes never write the profile.

Other environment variables:

| Variable | Effect |
|---|---|
| `KILIX_JPAK_ASSETS` | directory that holds `art/`, if not next to the binary |
| `KILIX_JPAK_FPS` | frame rate, 15–120 (the simulation always runs at 60 Hz) |
| `KILIX_JPAK_SKIP_PROBE` | skip the terminal graphics probe |
| `KILIX_JPAK_RENDER_DIR` | output directory of `--render-test` |
| `KILIX_JPAK_TRACE` | file that receives a line of game state per frame |
| `KILIX_JPAK_BOT_TRACE` | print the bot's state and every decision to stderr (`--selftest`, `--bot-report`) |
| `KILIX_JPAK_BOT_STAGE` | `--bot-report` plays only stage N (1–20) |
| `KILIX_JPAK_BOT_NO_ENEMIES` | `--bot-report` removes the enemies first |
| `KILIX_JPAK_SOUND_STATS` | `--sound-test` prints each track's length and loudness |
| `KILIX_JPAK_SOUND_DUMP` | `--sound-test` writes each music track as a WAV into this directory |

## Development

```sh
make test          # everything below, plus CLI and asset-provenance checks
make test-fast     # rules, input and a short selftest
make sanitize      # the same under AddressSanitizer and UBSan
```

| Mode | Checks |
|---|---|
| `--rules-test` | the items listed below |
| `--input-test` | menus, held and press-only keys, pause, gamepad and mouse hotspots |
| `--selftest [seed] [ticks]` | the bot plays the campaign twice and both runs must match; invariants are checked every tick |
| `--render-test [seed]` | 32 screenshots of every screen at three terminal sizes; drawing must not change the simulation |
| `--sound-test` | every effect and music track is synthesized, not silent, at least 45 s long and inside the loudness band; the worker thread bakes the same bytes |
| `--bot-report [seed]` | the demo bot plays each stage alone: clear time, tumbles, hurts, laser burns, tightest timing window |
| `--dump-campaign` | a table of the stages and what the planner can reach |
| `--dump-level N` | the map of stage N |
| `tests/pty_smoke.py` | the real binary on a pseudo-terminal: keys, mouse, resize, saved settings and the demo |

`--rules-test` covers:
- physics: jump heights, coyote time, the jump buffer, ledges, springs, water,
  fans, belts, grates, cracked blocks, spikes and pools
- every enemy rule and all four guardians
- scoring, unlocks and the profile format
- a reachability proof for every exit, relic and beacon in all 20 stages
- timing: every stage with lifts or laser gates is played with real timing
  (no enemies) and must be cleared without a laser burn or a fall, with no
  move on the route needing a start window under six ticks (0.1 s)
- the bot clears 1-1, 3-1, the spring stages 2-2 and 2-S, and beats the
  Crusher Crane and Thornback

### Level design

The stages are drawn in `tools/paint_levels.py`. Edit it, then regenerate
the maps and check them:

```sh
python3 tools/paint_levels.py > src/levels_maps.h
make && ./kilix-jpak --dump-campaign && ./kilix-jpak --rules-test
```

The planner treats lifts as ledges and laser gates as off. `--rules-test`
then replays the stages that have them with real timing, and
`KILIX_JPAK_BOT_STAGE=N KILIX_JPAK_BOT_NO_ENEMIES=1 ./kilix-jpak --bot-report`
shows the tightest window on one stage.

The legend of map characters is at the top of `src/levels.c`.

### Source layout

| File | Responsibility |
|---|---|
| `src/physics.c` | pure tile queries and Kilix's movement, shared by the game and the planner |
| `src/levels.c`, `src/levels_maps.h` | stage names, hints, the map parser and the maps |
| `src/game.c` | game flow, menus, camera, scoring, checkpoints, input merging |
| `src/entities.c` | pickups, lifts, enemy AI and the blaster |
| `src/boss.c` | the four guardians |
| `src/bot.c` | the reachability planner and the timing-aware demo bot |
| `src/profile.c` | saved settings and progress |
| `src/render.c`, `src/ui.c`, `src/art.c` | world drawing, screens and HUD, PNG art |
| `src/sound.c` | synthesized effects and procedural music |
| `src/term.c`, `src/main.c` | terminal session, input, the main loop and the CLI |
| `src/tests.c` | the headless test modes |

## License

The code is MIT licensed (see [LICENSE](LICENSE)). The art in `assets/art/`
is original and dedicated to the public domain under CC0 1.0. Its
provenance and generation prompts are in
[`assets/art/PROVENANCE.md`](assets/art/PROVENANCE.md) and
`assets/art/prompts.json`. Sound and music are synthesized at runtime from
code; see [`docs/audio.md`](docs/audio.md). Names, characters and levels are original to this game. The shared
libraries keep their own licenses.
