# solitaire-tui

Solitaire for the terminal, part of [kilix-games](../), in two editions:

- **kilix-solitaire**, the graphical edition. It plays Klondike (draw one and draw three), Spider (one, two
  and four suits), FreeCell, Pyramid and TriPeaks. Painted cards are drawn at your terminal's own resolution
  through the Kitty graphics protocol, with drag and drop, animated deals, hints, undo, statistics and themes.
- **solitaire-tui**, the curses edition. It plays Klondike in any terminal, with a neural player and an
  interface built for machine learning. This is what `kilix games play solitaire` starts, and it is unchanged.

![The title screen](docs/screenshots/title.jpg)

| | |
|---|---|
| ![Klondike with a hint showing](docs/screenshots/klondike.jpg) | ![Dragging a card in Klondike](docs/screenshots/drag.jpg) |
| ![Spider, one suit](docs/screenshots/spider.jpg) | ![FreeCell](docs/screenshots/freecell.jpg) |
| ![Pyramid with a card selected](docs/screenshots/pyramid.jpg) | ![TriPeaks](docs/screenshots/tripeaks.jpg) |
| ![The cards fountain off the table after a win](docs/screenshots/win.jpg) | ![Settings, with a live preview of the back and table](docs/screenshots/settings.jpg) |

The screenshots are the game's own headless renders (`make render`).

## kilix-solitaire, the graphical edition

### Requirements

- A terminal with the Kitty graphics protocol, such as Kilix, Kitty, WezTerm or Ghostty. Over SSH, the
  terminal on your end must support it.
- To build: a C11 compiler, `make`, zlib headers and pthreads. On Debian or Ubuntu, run
  `sudo apt install build-essential zlib1g-dev`.
- Sound plays when an audio output is available, and the game is silent otherwise.

### Build and play

```sh
git clone --recursive https://github.com/itsmygithubacct/kilix-games.git
cd kilix-games/solitaire-tui
make graphical
./kilix-solitaire                     # the title screen
./kilix-solitaire --game spider2      # straight into a game
./kilix-solitaire --game freecell --seed 1234   # a particular deal
```

Use `--recursive` to fetch the shared SDK. In an existing checkout without it, run
`git submodule update --init --recursive`. The game names are klondike1, klondike3, spider1, spider2,
spider4, freecell, pyramid and tripeaks. The same seed always deals the same cards.

To install the graphical edition, run `make install PREFIX="$HOME/.local"`.
Packagers can stage a copy with `make install DESTDIR="$stage" PREFIX=/usr`.
The `make test-install` check loads the staged assets from outside the checkout.
The curses edition keeps its existing Python launcher.

The binary finds `assets/` next to itself, or at `../share/kilix-solitaire/assets` for an installed copy.
To use another directory, set `KILIX_SOLITAIRE_ASSETS`.

### The games

| Game | Goal |
|---|---|
| Klondike, draw one or three | Build the four foundations up from ace to king. Columns go down in alternating colours, and only a king fills an empty column. You may turn the stock over as often as you like: each turn costs 100 points in draw one, and 20 from the fourth in draw three. |
| Spider, one, two or four suits | Two decks and ten columns. Build down regardless of suit, but only a run of one suit moves together. A complete king-to-ace run goes home. Each deal from the stock puts a card on every column, and needs no column empty. |
| FreeCell | Every card is face up. Four cells hold one card each. A run can move if the free cells and empty columns could carry it a card at a time. |
| Pyramid | Remove pairs of uncovered cards that add up to 13 (jack 11, queen 12); kings go alone. The top of the waste pairs with the pyramid too, and you may go through the stock three times. |
| TriPeaks | Clear the three peaks by playing cards one higher or lower than the waste card; king and ace wrap. Longer chains score more. |

Every game deals from a seed and keeps its own statistics: games played and won, streaks, and best time,
moves and score. When no move is left, the game says so, and you can undo or deal again.

### Controls

**Mouse.** Drag cards to move them. Click a card, or right-click it, to send it to the best place: home to
a foundation if it can go, otherwise onto a column. Click the stock to deal. In Pyramid, click one card and
then its partner. The buttons in the top bar are Undo, Hint, New, Menu, and Finish once the game can play
itself out.

| Key | Action |
|---|---|
| arrows | move the cursor between cards and piles |
| space / enter | pick up the card under the cursor, and again to put it down; on the stock, deal |
| 1-9, 0 | jump to a column (0 is the tenth), or drop what you hold there |
| u / backspace / ctrl+z | undo, as far back as the deal |
| h | hint; press again for the next one |
| d | deal from the stock |
| a | play every card that can go home |
| f | send the card under the cursor to the best place |
| n / r | new deal / restart this deal |
| m | sound on or off |
| esc / p | pause menu |
| ? / F1 | how to play, with the rules of every game |
| q | back to the title screen (q on the title quits). Ctrl+C leaves the game open |

On the title, picker and menu screens, use the arrows and Enter, or the mouse.

In FreeCell, press **H** for the next step in a winning line when one
is available. The solver tries up to two searches of 12,288 positions each
and checks each move through to the win. If it reaches that limit without
finding a win, it ranks legal moves. A missed search leaves the deal open.
Press **H** again to see alternatives. After an undo or a different move,
the next hint starts from the board you see. This works with automatic
foundation moves on or off.

### Settings and saves

The settings are volume, card back (five painted designs), table (five cloths and woods), animation speed
(relaxed, normal, brisk or instant), auto-play to foundations, four-colour suits and the timer. The
statistics screen shows the record for every game.

Settings, statistics and the game in progress are saved as you play, in
`$XDG_DATA_HOME/kilix-solitaire/` (usually `~/.local/share/kilix-solitaire/`). Continue on the title
screen resumes that game. To keep the save somewhere else, set `KILIX_SOLITAIRE_DATA` to an absolute
directory. A damaged save file is ignored.

The game draws only when something on screen changes, at most 30 frames a second, so a title or table
left alone costs next to nothing and plays no sound.

### Development

```sh
make test                              # both editions
make graphical                         # build kilix-solitaire, warning-free with -Wall -Wextra -Wpedantic
./kilix-solitaire --rules-test         # the rules of every game, fixed positions and long random play
./kilix-solitaire --ui-test            # drives mouse, keyboard, menus, resizing, winning and saving headless
./kilix-solitaire --selftest 1337 40   # the auto-player plays 40 deals of every game; deterministic
./kilix-solitaire --frame-test         # a frame must fit its CPU budget
./kilix-solitaire --render-test DIR    # 23 screenshots of every screen, game and size (PPM)
./kilix-solitaire --asset-test         # every image, font and sound loads
make render                            # refresh docs/screenshots
```

`make test` also checks that the selftest gives the same result twice, and runs `tools/validate_renders.py`
on the render test to check that every frame exists at its size and is not blank. Last,
`tests/test_graphical_pty.py` plays the built game in a pseudo-terminal that answers like Kitty: the
idle title must stay still and silent, and New Game and Continue must keep drawing as moves are made.

The source is in `src/`:

| File | What it does |
|---|---|
| `rules.c` | every game on one pile engine: deals, legal moves, scoring, automatic moves, hints and an auto-player |
| `layout.c` | where piles and cards go at any window size |
| `cards.c` | card faces, backs and shadows, built as sprites for the current card size |
| `app.c` | game flow, animation, input, menus, effects and statistics |
| `draw.c` | every screen |
| `gfx.c` | images, font atlases, suit shapes and shadow caching |
| `save.c`, `sound.c` | saves through kilix-state, and sound through the SDK mixer |
| `main.c` | the command line, the terminal host and the test modes |

Frames are drawn only when something changes. Only the 32-pixel tiles that differ from the last frame are
sent to the terminal. The table and the cards at rest are cached while the cards you move are drawn on top.

The art was generated for this game and the sounds are synthesised by `tools/make_sfx.py`. The font atlases
come from `tools/make_font.py`. `assets/PROVENANCE.md` lists every asset, and `assets/prompts.json` holds
every image prompt.

## solitaire-tui, the curses edition

Klondike solitaire in any terminal. It replaces kilix 95's Solitaire (kilix `desktop/apps/sol.py`), with the
same rules and the same deal for the same seed. It needs only the Python 3 standard library: curses for the
screen and no other dependencies.

```sh
./bin/solitaire-tui                 # random deal, deal one
./bin/solitaire-tui --seed 7        # a specific deal
./bin/solitaire-tui --draw3         # deal three
make test
```

### Playing

**Mouse:** click a card to pick it up and click where it goes, or drag it.
Double-click or right-click a card to **auto-place** it: to its foundation
if it fits, otherwise to the best column (one that uncovers a face-down card
if possible). Click the stock to deal. The buttons along the bottom are
Deal, Auto, All home, Undo, Hint, Play, New, Help and Quit.

| Key | Action |
|---|---|
| arrows | move between piles; Up/Down on a column widens/narrows the run |
| space / enter | pick up, drop, or deal when on the stock; esc lets go |
| a | auto-place the selected card |
| A | send every playable card home |
| 1-7 | jump to a column, or drop what you hold on it |
| f | send the card under the cursor home |
| d / u / h | deal / undo / hint (the neural player's move) |
| p | let the neural player play this deal; any key or click stops it |
| r / n / 3 | restart this deal / new deal / deal one or three |
| ? / q or Ctrl+C | help / quit |

Cards are drawn as boxes on the terminal's own background. Face-up cards in
a column overlap by two rows, or by one on short terminals. The game reads
SGR mouse reports itself; set `SOLITAIRE_TUI_TRACE=/path/log` to log every
input event when diagnosing a terminal.

### Built for learned players

The game is layered, so a neural network can play it without touching the UI:

| Module | Contract |
|---|---|
| `engine` | pure rules: immutable `State`, `Move`, `deal`, `legal_moves`, `apply` |
| `actions` | a fixed 681-way action space (`encode`/`decode`) and a legality mask |
| `observe` | a fixed 690-float observation of what a player can see (hidden cards never leak), versioned |
| `agents` | `choose(state, legal) -> Move`: random, greedy, and `PolicyAgent(policy(obs, mask) -> index)` |
| `sim` | headless games, tournaments and recorded (observation, action) trajectories |
| `tui` | the curses game; `render()` is pure and tested without a terminal |

Baselines, draw one, seeds 1..200: random 0%, greedy 13%.

```sh
./bin/solitaire-tui --simulate greedy --games 200
./bin/solitaire-tui --simulate neural --seed 900000 --games 1000
```

### The neural player

Hint and Play use a small network (32-64-64-1, 6,337 parameters, pure
Python at play time) in deal one and deal three. It looks at the sensible,
non-revisiting candidate moves, keeps those of the highest priority tier
(`policy.priority`), and plays the one the network scores best. The tiers
are greedy's order (home, turn up a face-down card, play the waste, deal)
with three changes: every turn-up is one tier and the network picks which;
a card whose trip home is not yet safe waits behind turn-ups and waste
plays; and a tableau move that frees a card for home, or empties a column
for a waiting king, comes before dealing. The network scores each move from
what a player can see plus the game's own history. It was trained on 6,000
games of the game's own rollout planner (`planner.py`; `--simulate planner`)
with `tools/neural/solnet.py` and packed by `tools/neural/export_policy.py`;
provenance, the tier experiments and every result below are in
`solitaire_tui/data/solitaire-policy.json`.

Held-out deals 900000-900999, evaluated once:

| Player | Deal one | Wilson 95% | Deal three | Wilson 95% |
|---|---|---|---|---|
| greedy | 11.6% | 9.8-13.7 | 2.5% | 1.7-3.7 |
| greedy non-revisiting candidate | 29.9% | 27.1-32.8 | 7.2% | 5.8-9.0 |
| planner (the teacher, far slower) | 32.2% | 29.4-35.2 | | |
| the same tiers, no network | 46.6% | 43.5-49.7 | 11.6% | 9.8-13.7 |
| **neural** | **46.6%** | 43.5-49.7 | **12.2%** | 10.3-14.4 |
| neural, 0.2.0 (no tiers) | 22.1% | 19.6-24.8 | | |

Most of the gain comes from the move order, not the network: the network
alone ranked the candidates worse than greedy did, and in deal one the same
tiers without it win as often (it matches greedy's "most face-down cards
first" rule where it chooses). A search that rolled whole games out over
re-dealt hidden cards to choose within the top tier gained half a point on
development deals, so there is little left for a better tie-breaker. The
network was trained on deal-one games only; deal three uses it unchanged.

## License

MIT; see [LICENSE](LICENSE). The font licences are in `assets/fonts/`.
