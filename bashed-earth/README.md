# Bashed Earth

Turn-based artillery across six worlds, drawn as real pixels in your
terminal. Every grain of the battlefield is simulated: craters slump, sand
pours, lakes fill in the rain, ice sheets break loose, and lava sets into
glass where it meets water. Pick a weapon, read the wind, and lob it over
the hill.

The game is a software-rasterized framebuffer streamed to the terminal with
the **kitty graphics protocol**. It needs no SDL, X11 or ncurses. It runs at
a steady 30 fps (60 Hz physics) in [kilix](https://github.com/itsmygithubacct/kilix)
and in other kitty-protocol terminals: kitty, ghostty, WezTerm.
**Linux only.**

![The title screen](docs/screenshots/title.png)

![Sky Strike bombs falling on the canyon mesas](docs/screenshots/battle.png)

| | |
|---|---|
| ![The armory](docs/screenshots/store.png) | ![A campaign briefing](docs/screenshots/briefing.png) |
| ![Frost on the tundra](docs/screenshots/tundra.png) | ![Lava fields under falling ash](docs/screenshots/volcano.png) |

## Features

- **Six worlds with their own physics.** Meadow, Desert and Tundra (the
  classic three), plus Volcanic (basalt, falling ash and lava pools that burn
  tanks), the Moon (half gravity and no air) and Canyon (banded mesas whose
  hard rock shelves shrug off the edge of a blast).
- **Twenty-five weapons and items**, from the free Pea Shell and Tracer to
  the Sunburst. Cluster, Seeker, Lance, Tremor, Sky Strike, Frost, Warp,
  Firegel, Auger, Splitter and more. Items include the Raft, Chute, Shield,
  Fuel (drive your tank) and the Repair Kit.
- **Weather**: wind, rain, snow, ash and thunderstorms whose lightning finds
  the high ground.
- **CPU opponents** with five personalities, each with its own shopping list
  and taunts, at four skill levels from Easy to Expert. A sixth, the
  **neural gunner**, aims with a small trained network
  ([below](#the-neural-gunner)).
- **The armory between matches**: weapons, items and four upgrades that last
  the whole series (Armor Plate, Gyro Sight, Heavy Treads, Shock Springs).
  Damage and kills pay, and leftover cash and ammo carry over.
- **A twelve-battle campaign** across all six worlds, each battle briefed by
  an enemy commander, with up to three stars a battle.
- **Skirmish and hot-seat** for up to four tanks, in any mix of humans and
  CPUs, over a series of 1 to 10 matches or an endless one.
- **Juice**: swelling fireballs, debris in the colour of the ground it came
  from, dust waves, embers, scorch marks, steam, beams and lightning,
  directional screen shake, hit-stop on big hits and slow motion on kills.
- **Sound**: a synthesized effects bank, stereo panning, and two music loops
  composed when the game starts.
- **A complete front end**: title screen, settings, five pages of help,
  lifetime records, transitions, and an attract demo when the title is left
  alone.
- **Keyboard, mouse and gamepad.**

## Requirements

- Linux.
- A terminal that speaks the kitty graphics protocol: kilix, kitty, ghostty
  or WezTerm. Frames are 640x400 to 1600x1000 pixels; a window of about
  100x30 cells or more is comfortable.
- To build: a C11 compiler (gcc or clang), make, zlib, libm and pthreads.
  On Debian or Ubuntu: `sudo apt install build-essential zlib1g-dev`.
- Optional: an audio sink on the `PATH` (`pacat`, `pw-play`, `aplay` or
  sox's `play`). Without one the game is silent.
- Optional: a Linux joystick device (`/dev/input/js*`) for a gamepad.

## Build and play

The game lives in the kilix-games repository and builds against its shared
SDK, which is a Git submodule:

```sh
git clone --recursive https://github.com/itsmygithubacct/kilix-games.git
cd kilix-games/bashed-earth
make
./bashed-earth
```

In an existing checkout, run `git submodule update --init --recursive`
first. `make` builds the game and the SDK libraries it links. From the Kilix
launcher, `kilix games play bashed-earth` runs the same binary.

The art is loaded from `assets/` next to the binary. Set
`BASHED_EARTH_ASSETS` to use another folder. Every image is optional: if one
is missing, the game says so at start-up and draws a plain stand-in.

## Controls

**Keyboard**

| Key | Action |
|-----|--------|
| Left / Right | turn the barrel (hold to sweep where the terminal reports key releases) |
| Up / Down | more or less power |
| Shift + arrows | steps of five |
| Space / Enter | fire |
| Tab / Shift+Tab, E / Q | next / previous weapon |
| 1 - 0 | quick weapons |
| W | the weapon grid |
| A / D | drive (needs Fuel) |
| H | use a Repair Kit |
| Esc / P | pause: resume, help, settings, main menu, quit |
| F1 | help |
| M | mute |

In the armory: Up / Down pick, Right or + buys, Left or - sells back, Tab or
1-3 switch tabs, Z undoes this visit, Enter is done.

**Mouse**: drag on the field to aim (the direction is the barrel, the
distance the power), click FIRE or right-click to fire, click the weapon
panel for the grid, and use the wheel to cycle weapons. Every menu is
clickable, and the wheel changes a setting.

**Gamepad**: the stick or d-pad aims, A fires, LB / RB cycle weapons, Y opens
the weapon grid, X uses a Repair Kit, Start pauses, and B goes back.

The game exits through Quit on the title, pause or match-over menus (Esc on
the title moves to Quit). Ctrl+C also exits and restores the terminal. In the
pause and match-over menus only Enter confirms, since Space fires.

## Settings and saved progress

Settings (volume, music, CPU skill, screen shake, particles, backdrop,
mouse, aim guide, CPU speed), the skirmish setup, lifetime records and
campaign progress are saved in one checksummed file,
`$XDG_DATA_HOME/bashed-earth/profile` (normally
`~/.local/share/bashed-earth/profile`), written crash-safely. A 1.x
`~/.config/bashed-earth.conf` is read once if no profile exists yet.

**Backdrop** chooses the painted skies or plain gradient ones. Auto uses
painted skies when frames travel through shared memory, and plain ones when
frames are sent inline (over SSH, for example), where every byte counts.

## The neural gunner

Set a seat to **CPU: Neural** in the skirmish setup, or set Player 1 to it to
watch it play. On its turn it picks the weakest tank as its target, as the
other CPUs do. It reads 44 numbers about the shot: the target's offset, the
wind, 20 terrain heights along the line of fire, both tanks' health and
cover, and its ammo. A 44-64-64-14 network then answers with a weapon, an
angle and a power in one step, with no trajectory search. It won 93.7% of
2,000 held-out duels against the five classic personalities. The network,
its training and the evaluation are in
[tools/neural/README.md](tools/neural/README.md).

## Development

```sh
make test                          # every check below, plus the neural lab and policy checks
./bashed-earth --unit-test         # rules, economy, every weapon and world, campaign, profile
make test-slow                     # every campaign battle played to the end (--campaign-test)
./bashed-earth --menu-test         # the front end, the shop, pause, game over, mouse, gamepad, demo
./bashed-earth --neural-test       # the gunner loads, plays and replays; fixed duels
./bashed-earth --selftest 42 3     # three headless CPU matches from seed 42
./bashed-earth --render-test 7 out # every screen as out/render_*.ppm; also fails if a turn change dims the field
BASHED_EARTH_RENDER_SIZE=640x400 ./bashed-earth --render-test 7 out   # at another size
make pty-smoke                     # the real game on a pseudo-terminal: keys, mouse, resize, quit
make sanitize                      # the checks under ASan and UBSan
```

The tests need no terminal, so they run in CI. The pty smoke test plays
the real binary on a pseudo-terminal: it decodes the frames, drives the
menus, a skirmish and a resize, and checks a per-frame state line that
`BASHED_EARTH_TRACE=file` writes. Each test mode runs with a
private `HOME` and data folder, and `make test` fails if any of them writes to
the ones it was given.

| File | Role |
|------|------|
| `src/game.c` | the simulation: tanks, shells, explosions, weather, turns, the shop's rules |
| `src/ai.c` | CPU buying, target choice and aim at each skill level |
| `src/neural.c` | the neural gunner and its embedded policy |
| `src/terrain.c` | the falling-sand automaton and its materials |
| `src/campaign.c` | the twelve battles and their scoring |
| `src/config.c` | weapons, upgrades, personalities, worlds and colours |
| `src/ui.c` | menus, the shop, input from keys, mouse and gamepad, the demo |
| `src/render.c` | the scene, effects, HUD and every screen |
| `src/art.c` | finding and loading the PNG art |
| `src/profile.c` | the saved settings, records and campaign |
| `src/sound.c` | the synthesized effects and music, mixed in stereo |
| `src/term.c` | the terminal session: frames, keys, mouse, resize, gamepads |
| `src/main.c`, `src/tests.c` | the loop and the test modes |
| `tools/neural/` | the gunner's training and evaluation lab |

The shared runtime libraries (kitty terminal session, software rasterizer,
PCM mixer, state files and PNG decoding) come from the kilix game SDK, pinned
under `third_party/`.

## License

The code is MIT; see [LICENSE](LICENSE). The art was generated for this
project ([assets/art/PROVENANCE.md](assets/art/PROVENANCE.md)). The 1.x sound
bank is CC0-derived ([docs/audio-provenance.json](docs/audio-provenance.json));
every other sound and both music loops are synthesized in `src/sound.c`. The
terminal font comes from Debian console-setup's public-domain console fonts.
