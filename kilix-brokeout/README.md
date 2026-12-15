# Kilix Brokeout

A brick breaker drawn as real pixels in your terminal. No SDL, no X11, no
ncurses: the game renders a software RGBA framebuffer and streams it to the
terminal through the kitty graphics protocol.

![Kilix Brokeout: the first campaign level with lasers, a wide paddle and a fire ball](docs/screenshot.png)

The executable is `kitty-brokeout`, and its catalog id is `kitty-brokeout`;
both keep their names for existing Kilix installations and scripts.

## What's in it

- **Campaign**: 24 designed levels in three zones (Outer Belt, Glass Nebula,
  Core Foundry), each with its own backdrop and brick palette. Some rows drift
  from side to side. Clear all 24 to win. Each zone you reach can be picked as
  the starting point from the title menu.
- **Endless**: procedural levels that get faster, as long as your lives last.
  The neural player was trained on this mode.
- **Rush**: three minutes on the clock, waves of bricks. A cleared wave adds 20
  seconds, a lost ball costs 15, and an extra-life capsule gives 15.
- **Ten capsules**: WIDE, SLOW, MULTI (three balls), SHIELD (a floor for one
  save), LASER (paddle guns), CATCH (the paddle holds the ball), FIRE (the ball
  smashes through bricks, metal too) and LIFE, plus two bad ones: SHRINK and
  FAST. Gold bricks always drop one.
- **Bricks** that take one, two or three hits, unbreakable metal, explosive
  bricks that blast their neighbours, and overdrive bricks that speed the ball
  up.
- **Difficulty**: Easy (five lives, a slower ball, no bad capsules), Normal
  (three lives) and Hard (two lives, a faster ball, more bad capsules).
- **Juice**: bricks drop in at the start of a level, the paddle squashes as it
  hits, there's a short hit-stop and slow motion on the last brick, plus
  shards, rings, score popups, a combo meter and screen shake. A tally screen
  shows the bonuses for each cleared level.
- **Menus**: title, settings, a three-page help screen, records, pause, game
  over and victory. Everything works with the keyboard, mouse or a gamepad.
- **Records**: a top-ten table for each mode, plus lifetime stats (games,
  bricks, levels, capsules, best combo, time played, campaign progress,
  victories). Runs a computer played or helped with are not recorded.
- **Attract mode**: leave the title screen alone for a while and the neural
  player puts on a demo. Any key or click ends it.
- **Neural player**: a 2,601-parameter network trained in the game's own
  simulation (see below). Pick it as PLAYER to watch it; press N to take the
  paddle, and N again to hand it back.
- **Resizes with the window**: the playfield, bricks, balls and menus follow
  the terminal from 640x400 up to 1600x1000.

| | |
|---|---|
| ![The title screen](docs/screenshots/title.png) | ![Level 2-5, HEARTBEAT, in the Glass Nebula](docs/screenshots/zone2.png) |
| ![The final level, THE CORE, in the Core Foundry](docs/screenshots/zone3.png) | ![The victory screen](docs/screenshots/victory.png) |

![Settings, records, the capsule help page and the level-clear tally](docs/screenshots/menus.png)

## Build and run

Linux only. You need a C11 compiler, zlib, libm and pthreads, and a terminal
that speaks the kitty graphics protocol (kitty, WezTerm, Ghostty, Konsole and
others):

```sh
git submodule update --init --recursive   # the shared SDK, from the repo root
make
./kitty-brokeout
```

From the monorepo, `kilix games play kitty-brokeout` runs the same binary.

Sound plays through the first sink it finds among `pacat`, `pw-play`, `aplay`
and sox `play`. If there is none, the game runs silently.

## Controls

| Input | Action |
|-------|--------|
| Left / Right, A / D | move the paddle (hold). Before launch: aim |
| Mouse | the paddle follows the pointer; click to launch or fire; the wheel aims |
| Space / Enter / Up / W | launch the ball; with LASER, hold to fire |
| Down / S | centre the launch aim |
| P / Esc | pause menu |
| R | restart the run |
| N | with a computer player chosen: take the paddle, or hand it back |
| M | sound on or off |
| C / H | help (from the title) |
| Gamepad | stick or d-pad moves, A launches or fires, Start pauses |

In menus, arrows or W/S move, Left/Right change a value, and Enter or Space
chooses. The mouse hovers and clicks: click the left part of a value to step
it back. To leave, use QUIT on the title, pause or game-over menu.
Ctrl+C leaves the game running.

## Settings

Settings are saved the moment they change:

| Setting | Values |
|---------|--------|
| Volume | 0-10 |
| Sound | on / off |
| Difficulty | Easy / Normal / Hard (from the next run) |
| Screen shake | on / off |
| Particles | full / low |
| Mouse control | on / off |
| Backdrop | Auto / Art / Plain |

Settings, records and stats live in one checksummed file, `profile`, under
`$XDG_DATA_HOME/kitty-brokeout/` (normally `~/.local/share/kitty-brokeout/`).
A best score from an older version is carried over into the Endless table.

**Backdrop**: the art backdrops make each frame about ten times larger after
compression. That costs nothing when frames go through shared memory, which is
the usual way in a local kitty window. When frames travel inline (under tmux,
or over a remote session), Auto switches to plain gradient backdrops to keep
the terminal responsive. Art and Plain force one or the other.

![The first level with the plain backdrop](docs/screenshots/plain.png)

## Neural player

The PLAYER option chooses who plays: You, Neural (the trained network) or
Autopilot (the game's scripted player). Every tick the network reads 38
screen-independent features: the paddle, the two most urgent balls and where
they will cross the paddle, the remaining bricks by column, the nearest
capsule and the active effects. It picks one of nine strike points across the
paddle face, and the game moves the paddle to meet the ball there. It
launches a resting ball by itself, and fires lasers when it has them.

It was trained with evolution strategies, directly on clearing levels without
losing the ball, in this game's simulation, then fine-tuned with half its
training levels taken from the campaign. Nothing third-party went into it.
See [tools/neural/README.md](tools/neural/README.md) and
[docs/neural-policy-provenance.json](docs/neural-policy-provenance.json).

These are the held-out results: 4,000 Endless levels covering levels 1-20 and
ten terminal sizes from 800x500 to 3840x2160, three minutes per level:

| | Neural | Autopilot |
|---|---|---|
| Level cleared without losing a ball | **22.9%** | 0.4% |
| Ball lost | 5.3% | 7.0% |
| Share of brick hit points removed, on average | **86%** | 25% |

On `make test`'s fixed sample of 400 levels the network clears 101 and the
autopilot 7, and it clears 19 of the 24 campaign levels (the test requires
16).

## Development

```sh
make test          # every check below, plus the store sentinel and a pty run
make sanitize      # the headless checks under ASan and UBSan
./kitty-brokeout --rules-test           # levels, capsules, modes, records, resize
./kitty-brokeout --menu-test            # menus, settings, mouse, demo
./kitty-brokeout --input-test           # held keys, mouse, wheel, gamepad mapping
./kitty-brokeout --player-test          # neural vs autopilot
./kitty-brokeout --selftest 42 7200     # autopilot soak
./kitty-brokeout --render-test 7 DIR    # PPM screenshots of every screen
python3 tests/pty_smoke.py ./kitty-brokeout [DIR]
make lab           # the neural player lab (tools/neural)
```

`--render-test` writes 23 screenshots: every screen at 1000x640, a compact
800x500 and a large 1600x1000 terminal, a live resize, the plain backdrop,
and two transitions caught mid-way (the fade into a level, which must be
darker than the settled frame, and the pause panel easing in). `tests/pty_smoke.py` runs the real game on a pseudo-terminal. It
decodes the kitty frames the game draws and drives it with keys, pixel mouse
reports and a window resize, then checks that settings survive a relaunch and
that the attract demo starts.

Headless modes never touch your records: they point the XDG directories at a
scratch store, and `make sentinel` checks that nothing in it changed.

Environment variables:

| Variable | Effect |
|----------|--------|
| `KITTY_BROKEOUT_ASSETS` | the asset directory (default: `assets/` beside the binary) |
| `KITTY_BROKEOUT_SKIP_PROBE` | skip the terminal graphics probe |
| `KITTY_BROKEOUT_TRACE` | write a line of game state per frame to this file |
| `KITTYFB_TRANSPORT` | `inline` or `shm`, to force a frame transport |

## Architecture

| File | Role |
|------|------|
| `src/game.c` | rules, physics, the procedural generator, capsules, modes, records, effects, player features |
| `src/levels.c` | the 24 campaign layouts and the builder that fits them to the playfield |
| `src/ui.c` | menus, settings, help, records, pause; keyboard and mouse handling |
| `src/profile.c` | the saved settings, records and stats |
| `src/render.c` | the scene, HUD and every screen, over the `soft-raster` primitives |
| `src/art.c` | finds and decodes the PNG art |
| `src/player.c` | the compiled-in neural player and the hand-over |
| `src/sound.c` | the WAV bank and synthesized effects, through `pcm-mixer` |
| `src/term.c` | the kitty terminal session: frames, keys, mouse, resize, gamepads |
| `src/tests.c` | the headless rule, input, menu and player tests |
| `src/main.c` | the interactive loop and the command-line modes |

The terminal, rasterizer, audio and storage layers come from the shared
[kilix-game-sdk](../third_party/kilix-game-sdk) (kitty-terminal-session,
soft-raster, pcm-mixer, kilix-state, kilix-assets).

## License

The code is MIT. The art under `assets/art/` and the sounds under
`assets/sfx/` are dedicated to the public domain under CC0 1.0. See
[LICENSE](LICENSE), [the art provenance](assets/art/PROVENANCE.md) and
[the audio provenance](docs/audio-provenance.json).
