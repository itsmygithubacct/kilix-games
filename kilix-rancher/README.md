# Kilix Rancher

An original creature-raising game for terminals that speak the Kitty graphics
protocol. Raise a **Kilix**, a small fire-kitten with a very large spark, one
week at a time. Train it, feed it and keep it happy, then take it into
real-time festival battles and climb six leagues to the Crown. When your Kilix
grows old, it retires to the Hall of Embers and its kit carries the legacy on.

It is a native C11 program with its own software renderer. There is no GUI
toolkit and no game engine: the game draws full-colour, animated frames straight
into Kilix, Kitty, WezTerm, Konsole or any other compatible terminal.

![Title screen](docs/media/kilix-rancher-title.png)

| | |
|---|---|
| ![The ranch](docs/media/kilix-rancher-ranch.png) | ![A rival winds up a strike](docs/media/kilix-rancher-battle.png) |
| ![Festival Arena](docs/media/kilix-rancher-arena.png) | ![Firefly Dash drill](docs/media/kilix-rancher-drill.png) |
| ![Seasonal cup](docs/media/kilix-rancher-cup.png) | ![Hall of Embers](docs/media/kilix-rancher-hall.png) |

## What you do

- **Raise.** Each ranch action takes one week. The six gifts are Heart, Claw,
  Flame, Guard, Agility and Focus. You also watch fatigue, stress, hunger, bond
  and form, and your Kilix shows how it feels in its pose and speech.
- **Drill.** Six drills, each a short skill game: a timing bar, a reaction
  cue, a memory sequence, a mash meter, a hold-and-release and a rhythm track.
  Better play means bigger gains. Each drill has five mastery levels, and a
  brilliant session can inspire a new move.
- **Fight.** Battles run in real time over 60 seconds:
  - Will refills as you fight, and every move has a cost and a range band.
  - Step in and out to control the gap.
  - Rivals wind up before they strike, shown by a red ring. Step out of its
    band to dodge it, guard just before it lands to parry it, or hit hard
    during the wind-up to break it.
  - A Kilix with a low bond may sulk and ignore an order.
- **Climb.** There are 18 original rivals in six leagues: Kindling, Ember,
  Flame, Blaze, Wildfire and Crown. Each rival has a style: Brawler, Kiter,
  Wall or Trickster.
  - Beat a league's two challengers to unlock its warden, then beat the warden
    to earn promotion.
  - Beaten rivals stay open for half-purse rematches.
- **Compete in cups.** The last week of each season hosts that season's cup:
  three bouts in a row with no healing in between. Win to put the season's
  trophy on your shelf.
- **Live.** Your Kilix passes through four life stages: Kit, Prime, Seasoned
  and Elder.
  - Good care lengthens its life; overwork and hunger shorten it.
  - At retirement it enters the Hall of Embers, a top-ten list of legends. Its
    heir inherits part of its growth and one learned move.
- **Manage the ranch.** Rent is due every four weeks. The Academy and Dojo
  teach skills, the care basket holds four treats, catnaps restore your Kilix,
  and you can keep rent money safe in the vault. About one week in five
  brings a happening, some of which ask you to choose.
- **Choose a difficulty.** Cozy, Standard or Fierce set the rent, hunger and
  rival strength.

There is also a nine-page field guide, a pause menu, settings (volume, sound,
screen shake, impact flashes, hints and difficulty), a controls screen,
credits, and an attract-mode exhibition match that starts if the title screen
sits idle.

## Requirements

- Linux or another POSIX system with a C11 compiler, `make`, pthreads and the
  zlib development headers.
- A terminal that supports the Kitty graphics protocol, such as Kilix, Kitty,
  WezTerm or Konsole.
- Optional audio: the mixer uses `pacat`, `pw-play`, `aplay` or SoX `play`,
  whichever it finds first. The game is fully playable without sound.
- Optional gamepad: any Linux joystick device under `/dev/input/js*`.

## Build and play

Kilix Rancher lives in the kilix-games monorepo and builds against the bundled
SDK submodule, so clone recursively:

```sh
sudo apt install build-essential zlib1g-dev     # Debian / Ubuntu
git clone --recursive https://github.com/itsmygithubacct/kilix-games.git
cd kilix-games/kilix-rancher
make
./kilix-rancher
```

From the monorepo root, `kilix games play kilix-rancher` also works.
`make install PREFIX=~/.local` installs the binary and its assets.

The window adapts to the terminal. The game is laid out on a 960×540 canvas,
scaled smoothly to fit, and letterboxed when the shape differs. It stays
readable from 640×360 up to 1440×900 pixels and follows live resizes.

## Controls

| Input | Action |
|---|---|
| Arrows / WASD | Move the cursor; in battle Left/Right step out/in and Up/Down pick a move |
| Enter / Space | Confirm; use the picked battle move |
| 1–6 | Call a battle move directly |
| G / X / Tab | Guard in battle (guard early to parry) |
| V | Auto-battle in a match; save now on the ranch |
| Esc / P | Back, or the pause menu while a match or drill is running |
| F1 / ? | Controls screen |
| J / H | Field guide / Hall of Embers |
| M | Sound on/off |
| Q | Quit from the title or ranch |
| Mouse | Hover picks a row, click confirms, click any keycap in the footer, wheel scrolls, right-click goes back |
| Gamepad | D-pad or stick to move, A confirm, B back, X guard, Y auto-battle, Start pause, Back for controls |

On the ranch, letters are shortcuts: D Drills, T Academy, O Dojo, C Care,
R Catnap, B Bank, A Arena.

## Saves

Progress is saved automatically at the end of every week, and V saves on
demand. Files live in `$XDG_DATA_HOME/kilix-rancher/`, which defaults to
`~/.local/share/kilix-rancher/`:

- `ranch.save`: the current ranch.
- `hall.dat`: the Hall of Embers.
- `settings.dat`: your settings.

Saves from earlier versions are migrated forward, including the old
`~/.kilix-rancher.save`.

| Variable | Effect |
|---|---|
| `KILIX_RANCHER_DATA=/path` | Keep saves, hall and settings in this directory |
| `KILIX_RANCHER_SAVE=/path` | Override only the ranch save file |
| `KILIX_RANCHER_ASSETS=/path` | Load assets from another directory |
| `KILIX_RANCHER_SKIP_PROBE=1` | Skip the Kitty graphics probe |
| `KILIX_RANCHER_TRACE=/path` | Append a line log of screen changes, their pointer hotspots (terminal pixels) and mouse presses (used by the mouse test) |

## Tests

```sh
make test
```

`make test` runs these checks:

- It checks the art and sound assets, including the six distinct frames
  and ground alignment of all 18 rivals.
- It runs two long deterministic simulations (`--selftest 1337 480` and
  `--selftest 42 240`), which check the rules, rival AI, cups, life and
  legacy, happenings, drills, economy, save round-trips and migrations,
  menus, mouse input and the attract mode.
- It renders 50 headless snapshots of every screen at three framebuffer
  sizes (`--render-test`).
- It checks how the command line handles bad arguments.
- It drives the running game with real mouse reports on a pseudo-terminal
  (`tests/pty_mouse_check.py`): click a title row and ranch rows, right-click
  back, quit cleanly.

See [tests/README.md](tests/README.md).

## Originality and licence

Every creature, character, place, name, line of text, image and sound in Kilix
Rancher is original to this project. [assets/PROVENANCE.md](assets/PROVENANCE.md)
records how each asset was made, with exact prompts in
[assets/prompts.json](assets/prompts.json).

The code and visual assets are MIT licensed (see [LICENSE](LICENSE)). The
generated sound effects carry a separate bundled-game exception described in
the provenance record: they ship as part of the game, not as a standalone
sample library. The six procedural event cues (parry, stagger, cup win, Hall
entry) are synthesized by `tools/generate_cues.py` and are MIT like the code.
