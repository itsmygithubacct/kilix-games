# Kilix Pong

Kilix Pong is a fast, original paddle-ball arcade game for
[Kilix](https://github.com/itsmygithubacct/kilix), Kitty, and other Linux
terminals that implement the Kitty graphics protocol. It renders a software
RGBA framebuffer, compresses it with zlib, and streams real pixel frames to the
terminal—no SDL, X11, ncurses, or desktop window.

Either paddle can be a human, a CPU opponent at EASY, NORMAL or HARD, a
trained neural player, or a d3 decision model running in Ollama. Two humans get true local two-player controls through
the Kitty keyboard protocol's press/repeat/release events. Every paddle hit
speeds the ball up to a hard-capped top speed (an on-screen readout shows how
fast it is going), paddle contact adds directional english, and the first
side to the chosen score wins.

## Features

- Luminous 320×180 logical arena scaled cleanly to the terminal's pixel grid
- Fixed 60 Hz deterministic simulation with a 30 fps asynchronous presenter
- Bounded-substep ball collision, contact separation, and anti-tunneling tests
- Human, CPU (three beatable levels), neural and D3 controllers on either side
- A D3 player: a local d3 decision model reads each shot off the game thread
  (see [`docs/d3-player.md`](docs/d3-player.md))
- A 5,123-parameter neural player trained from the game's own simulation
  (see [`tools/neural/`](tools/neural/README.md)), compiled in and verified
- A main menu for controllers, CPU level, speed-up per hit, serve speed,
  points to win, paddle size and sound; pause and game-over menus; the
  game is left through a menu rather than a quit key
- Main-menu setup remembered between sessions through `kilix-state`
- Real held-key input on Kitty/Kilix, with a safe legacy key-repeat fallback
- Ball trails, impact particles, score flash, screen shake, and responsive UI
- Twenty-one original WAV effects generated deterministically by Python
- Resize handling, installed asset discovery, and careful terminal restoration
- Headless rules, replay-digest, render, audio, and install-layout checks

## Build

Kilix Pong needs a C11 compiler, zlib, libm, POSIX threads, Python 3 for asset
verification, and a Kitty-graphics terminal for interactive play.

```sh
make
./kilix-pong
```

On Debian or Ubuntu, the native build dependencies are:

```sh
sudo apt install build-essential zlib1g-dev python3
```

Audio is optional at runtime. The game tries `pacat`, `pw-play`, `aplay`, then
SoX `play`; if no sink opens, play continues silently. The checked-in WAV bank
means normal builds and gameplay do not invoke Python.

## Controls

| Key | Action |
|---|---|
| W / S | move player 1 up / down; move the selection in a menu |
| Up / Down | move player 2 up / down in local 2P; move the selection in a menu |
| Left / Right (main menu) | change the selected setting |
| Enter / Space | choose the selected item; on a setting, step to the next value |
| P / Esc | open the pause menu, or resume from it |
| M | toggle sound |
| Ctrl+C | emergency exit |

The main menu has PLAY, both paddles (HUMAN / CPU / NEURAL / D3), CPU LEVEL,
D3 MODEL (2B / 4B / 9B / 27B), SPEED-UP (OFF / CLASSIC +8 / FAST +18 / WILD +32 per hit, capped at 420),
SERVE SPEED, POINTS TO WIN (5 / 7 / 11 / 15 / 21), PADDLE SIZE, SOUND and
QUIT GAME. The pause menu offers RESUME, RESTART MATCH, MAIN MENU and QUIT
GAME; the game-over menu REMATCH, MAIN MENU and QUIT GAME. Interactive play
defaults to FAST speed-up. CLASSIC values are the physics the CPU levels and
the neural player were tuned on, and every headless test uses them.

With exactly one human, W/S and Up/Down both move that paddle, whichever side
it is on. The setup can also be given on the command line, which overrides
the remembered one for that session:

```sh
kilix-pong --left human --right cpu --level hard
kilix-pong --left human --right neural --speedup wild --points 7
kilix-pong --left neural --right cpu --level hard   # watch the neural player
kilix-pong --left human --right d3 --d3-model d3:2b # play a d3 model
kilix-pong --right d3 --d3-url http://192.168.1.20:11434   # a server elsewhere
```

`--d3-url` defaults to `http://127.0.0.1:11434`; only an address you pass
there may be off this machine.

`--result-file PATH` writes the match result as one JSON object, atomically,
when a match ends, or on quit with `"winner":null` if none finished:
`{"left":3,"right":11,"winner":"right","left_controller":"human","right_controller":"d3","d3_model":"d3:2b"}`.
`d3_model` is `null` when neither side is d3. A launcher such as Zell reads it
after the game exits.

## Opponents

The CPU reacts late, commits to a prediction whose error grows with ball speed
and wall bounces, and sharpens it only a bounded number of times. NORMAL and
HARD also aim their returns away from you. Every level is beatable. Against a
scripted human proxy (0.20-0.27 s reactions), a 100-match frozen test gave:

| Level | Proxy match wins | Neural match wins |
|---|---:|---:|
| EASY | 100% | 100% (1100-1 on points) |
| NORMAL | 69% | 100% (1100-1) |
| HARD | 36% | 100% (1100-1) |

The neural player is a classifier: 11 mirrored table features pass through
two 64-unit ReLU layers to up, stay or down. It learned from an exact
lookahead planner that finds shots the CPU cannot reach, so it wins by
angling returns rather than by defence alone: HARD misses 1.1 times per
minute against it, against 0.66 for a flawless centre-strike defender. Two
neural players never miss, so NEURAL vs NEURAL is an endless rally. Its
weights, digest and training record are in
[`docs/neural-policy-provenance.json`](docs/neural-policy-provenance.json).

The D3 player is a d3 decision model (d3:2b, d3:4b, d3:9b or d3:27b) served
by a local Ollama. It does not steer: at the serve, at your return
and at each wall bounce it is asked where on its edge the ball will arrive
and which way to send the ball back, and a local executor moves the paddle
every frame from its newest answer, tracking the ball itself only in the last
0.2 s. Answers take tenths of a second to several seconds, so they run on a
worker thread and the game never waits; an answer that comes after the ball
has gone is dropped. If the model cannot be reached or answers nonsense, the
paddle plays as CPU NORMAL and the scoreboard says `D3 OFFLINE`; it comes back
on its own when the model does. Against CPU NORMAL, in matches to 5 at real
time on a 6 GB GPU shared with other work:

| Model | Mean answer time in play | Points vs CPU NORMAL (4 matches) |
|---|---:|---:|
| d3:2b | 0.6 s | 8-20 |
| d3:4b | 12 s (answers come too late) | 6-20 |
| d3:9b | 16 s (answers come too late) | 6-20 |
| d3:27b | 27-46 s | not playable on that GPU |

The bigger models read the ball better when asked at leisure, but on a 6 GB
GPU only d3:2b answers while the ball is still on its way. A paddle with no
answer yet follows the ball and then tracks it itself in the last 0.2 s.

Design, questions, timings and measurements:
[`docs/d3-player.md`](docs/d3-player.md).

Local 2P is best in Kilix or Kitty, where the extended keyboard protocol
reports independent key releases. A terminal that only sends legacy keypresses
still works, but held movement uses a short repeat-based timeout.

## Install

```sh
sudo make install
kilix-pong
```

`PREFIX` defaults to `/usr/local`, and `DESTDIR` is honored for packaging.
The install contains the binary, manual page, and production sound bank.

## Original Python sound bank

Every sound is synthesized from scratch by `tools/gen_sfx.py`; there are no
recordings, samples, model outputs, or third-party audio assets. The generator
uses fixed-point integer oscillators, polynomial envelopes, and fixed-seed
xorshift noise rather than platform math-library transcendentals, so it can
reproduce the exact checked-in bytes.

```sh
make sfx        # intentionally regenerate the canonical bank
make check-sfx  # non-writing byte, PCM-format, and SHA-256 verification
```

The artifact-level hashes and format metadata are recorded in
[`docs/audio-provenance.json`](docs/audio-provenance.json).

## Development and verification

```sh
make test
make sanitize
./kilix-pong --rules-test
./kilix-pong --ai-test
./kilix-pong --match neural cpu hard 1 10   # headless tournament, JSON
./kilix-pong --match cpu d3 normal 1 4 --points 5 --d3-model d3:2b   # real time
./kilix-pong --d3-test
make test-d3                                # D3 against fake servers only
./kilix-pong --selftest 1337 12000
./kilix-pong --render-test 7 /tmp/kilix-pong-renders
./kilix-pong --sound-test
```

`make test` compares two identical seeded runs byte-for-byte, exercises a
second seed, checks collision, scoring, menu, CPU and neural-feature rules,
runs the CPU-level and neural tournaments, checks the D3 answer parser, URL
rules and that no tick waits on a silent model, plays headless D3 matches
against a fake `/v1/systemone` server (good, flat, garbage, error, slow,
hanging and absent; `tools/d3/`) without needing Ollama, verifies the neural policy blob
against its header and manifest, validates all 21 regenerated WAVs, inspects
seven deterministic PPM scenes in a temporary directory, and tests the
installed asset layout. It leaves no test output in the repository.

## Architecture

| File | Responsibility |
|---|---|
| `src/game.c` | deterministic rules, CPU levels, neural controller, D3 executor, held input, collisions, particles |
| `src/d3.c` | D3 client: worker threads, HTTP over POSIX sockets, answer parsing |
| `src/render.c` | software rasterizer, arena, HUD, menus, render fixtures |
| `src/term.c` | Kitty keyboard parsing and resize around vendored `kitty-framebuffer` |
| `src/sound.c` | WAV banks routed through vendored `pcm-mixer` |
| `src/main.c` | interactive loop, asset discovery, CLI and headless checks |
| `tools/gen_sfx.py` | canonical deterministic Python audio source |
| `tools/neural/` | training lab, planner, trainer and policy gate for the neural player |
| `tools/d3/` | fake `/v1/systemone` server, D3 match tests, model latency/accuracy probe |
| `src/neural_policy_blob.h` | generated from `assets/policy/pong-neural.kxpol`; do not edit |

The shared runtime sources are kept under `third_party/`, so builds do not
depend on separately installed copies.

Research notes, rejected sound candidates, test renders, sanitizer logs, and
collaboration state are intentionally kept outside this release tree.

Kilix Pong is an independently authored paddle-ball game. It contains no code,
art, audio, tables, branding, or other assets from Atari's commercial Pong
releases.

## License

MIT. See [LICENSE](LICENSE).
