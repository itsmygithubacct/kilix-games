# kilix-games

Terminal games for Linux, with fifteen playable editions in thirteen directories.
The graphical games draw in terminals that support the Kitty graphics protocol.
Solitaire TUI uses Python curses and the text edition of Tic-Tac-Toe uses ANSI.

In every graphical edition, press **Esc** during play for the menu. If a
panel or selection is open, Esc backs out first. **Ctrl+C** leaves the
game running. Choose **Quit** to leave the game.

| Game and instructions | Catalog id | Executable in game directory | Description | Screenshot |
|---|---|---|---|---|
| [Bashed Earth](bashed-earth/README.md) | `bashed-earth` | `bashed-earth` | Trade artillery fire across six worlds where shells carve craters, rain fills lakes and lava hardens into glass. | [View](bashed-earth/docs/screenshots/battle.png) |
| [Chess Bash](chess-bash/README.md) | `chess-bash` | `chess-bash` | Command an isometric chess army in animated duels, challenge six campaign generals or solve mating puzzles. | [View](chess-bash/docs/media/chess-bash-gameplay.png) |
| [Joustix](joustix/README.md) | `joustix` | `joustix` | Ride a sailwing moth through twelve stops on the Basalt Circuit in solo, co-op or versus aerial jousts. | [View](joustix/docs/screenshots/joustix-gameplay.png) |
| [Kilix Brokeout](kilix-brokeout/README.md) | `kitty-brokeout` | `kitty-brokeout` | Break bricks and catch power-ups across 24 campaign levels, endless waves or a timed rush. | [View](kilix-brokeout/docs/screenshot.png) |
| [Kilix Fishtank](kilix-fishtank/README.md) | `kilix-fishtank` | `kilix-fishtank` | Feed eight reef species on timed dives, then decorate your home aquarium and fish from a boat. | [View](kilix-fishtank/images/survey.png) |
| [Kilix JPAK: Deep Salvage](kilix-jpak/README.md) | `kilix-jpak` | `kilix-jpak` | Jetpack through four derelict station worlds, recover relics to open secret vaults and face each world's guardian. | [View](kilix-jpak/docs/screenshot-conveyor-canyon.png) |
| [Kilix Lander](kilix-lander/README.md) | `terminal-lander` | `terminal-lander` | Budget fuel and thrust across six landing sites to deliver freight and lift rescue crews back to orbit. | [View](kilix-lander/docs/screenshot.png) |
| [Kilix Lights](kilix-lights/README.md) | `kilix-lights` | `bin/kilix-lights` | Switch off every light in 50 campaign puzzles across five differently wired rooms, or try daily and timed challenges. | [View](kilix-lights/docs/screenshots/greenhouse.png) |
| [Kilix Minesweeper](kilix-minesweeper/README.md) | `kilix-minesweeper` | `kilix-minesweeper` | Chart safe waters at Tideglass Station with numbered clues, optional no-guess boards and a daily survey. | [View](kilix-minesweeper/docs/inlet.png) |
| [Kilix Pong](kilix-pong/README.md) | `kilix-pong` | `kilix-pong` | Put spin on a rising-speed rally against a friend, a CPU, a trained neural paddle or a local decision model. | [View](kilix-pong/docs/gameplay.png) |
| [Kilix Rancher](kilix-rancher/README.md) | `kilix-rancher` | `kilix-rancher` | Raise a fire-kitten, train it in skill drills and battle through six festival leagues before its kit inherits the ranch. | [View](kilix-rancher/docs/media/kilix-rancher-battle.png) |
| [Solitaire TUI](solitaire-tui/README.md) | `solitaire` | `bin/solitaire-tui` | Play draw-one or draw-three Klondike in a curses terminal with mouse play, hints, undo and a neural player. | — |
| [Kilix Solitaire](solitaire-tui/README.md) | `kilix-solitaire` | `kilix-solitaire` | Drag painted cards through Klondike, Spider, FreeCell, Pyramid and TriPeaks with animated deals, hints and undo. | [View](solitaire-tui/docs/screenshots/drag.jpg) |
| [Tic-Tac-Toe](tictactoe-tui/README.md) | `tictactoe-tui` | `tictactoe-tui` | Play classic tic-tac-toe on an ANSI board with mouse controls and a trained neural opponent. | — |
| [Tic-Tac-Toe (graphical)](tictactoe-tui/README.md) | `tictactoe-gfx` | `tictactoe-gfx` | Light 25 garden lanterns by beating five opponents at classic, ultimate, squares, gravity and five in a row. | [View](tictactoe-tui/docs/screenshots/ultimate.png) |

## Build and test

On Debian or Ubuntu, install the build and test dependencies, then clone with
recursive submodules. For an existing checkout, run
`git submodule update --init --recursive`.

```sh
sudo apt install build-essential binutils zlib1g-dev pkg-config libcairo2-dev imagemagick python3 python3-pil
git clone --recurse-submodules https://github.com/itsmygithubacct/kilix-games.git
cd kilix-games
make all
make test
```

To build, test and launch Minesweeper, run these commands from the repository root.

```sh
make -C kilix-minesweeper all
make -C kilix-minesweeper test
./kilix-minesweeper/kilix-minesweeper
```

For graphical Solitaire, run `make -C solitaire-tui graphical` and
`./solitaire-tui/kilix-solitaire`. The curses edition launches directly with
`./solitaire-tui/bin/solitaire-tui`. Running `make -C tictactoe-tui all`
builds both `tictactoe-tui/tictactoe-tui` and `tictactoe-tui/tictactoe-gfx`.

## Play in Kilix

Use `kilix games list` to see catalog entries and `kilix games play <id>` to
install and launch one. For example, `kilix games play kitty-brokeout` starts
Kilix Brokeout and `kilix games play terminal-lander` starts Kilix Lander.
Add `--setup-only` to install a game without launching it.

## Shared SDK

The C games use the pinned SDK in `third_party/kilix-game-sdk`. Each game
builds its own copy of the kit so its compiler flags apply to its objects.

## Adding a game

Give it a directory named after the game, a `Makefile` with `all` and `test`,
a README, and nothing outside its directory except the shared SDK. Add it to
`GAMES` in the top-level `Makefile` and to the CI matrix.

## Superseded repositories

These standalone repositories are archived on GitHub. Their history continues
in the directory named here; they stay readable for installs pinned to older
commits.

| Archived repository | Now |
|---|---|
| [bashed-earth](https://github.com/itsmygithubacct/bashed-earth) | [bashed-earth/](bashed-earth/) |
| [chess-bash](https://github.com/itsmygithubacct/chess-bash) | [chess-bash/](chess-bash/) |
| [joustix](https://github.com/itsmygithubacct/joustix) | [joustix/](joustix/) |
| [kilix-brokeout](https://github.com/itsmygithubacct/kilix-brokeout) | [kilix-brokeout/](kilix-brokeout/) |
| [kilix-fishtank](https://github.com/itsmygithubacct/kilix-fishtank) | [kilix-fishtank/](kilix-fishtank/) |
| [kilix-jpak](https://github.com/itsmygithubacct/kilix-jpak) | [kilix-jpak/](kilix-jpak/) |
| [kilix-lander](https://github.com/itsmygithubacct/kilix-lander) | [kilix-lander/](kilix-lander/) |
| [kilix-lights](https://github.com/itsmygithubacct/kilix-lights) | [kilix-lights/](kilix-lights/) |
| [kilix-pong](https://github.com/itsmygithubacct/kilix-pong) | [kilix-pong/](kilix-pong/) |
| [kilix-rancher](https://github.com/itsmygithubacct/kilix-rancher) | [kilix-rancher/](kilix-rancher/) |

## Related repositories

- [kilix-game-sdk](https://github.com/itsmygithubacct/kilix-game-sdk#readme),
  pinned at `third_party/kilix-game-sdk`, and through its game kit
  [kitty-terminal-session](https://github.com/itsmygithubacct/kitty-terminal-session#readme),
  [kitty-framebuffer](https://github.com/itsmygithubacct/kitty-framebuffer#readme),
  [kitty-input](https://github.com/itsmygithubacct/kitty-input#readme),
  [soft-raster](https://github.com/itsmygithubacct/soft-raster#readme),
  [pcm-mixer](https://github.com/itsmygithubacct/pcm-mixer#readme) and
  [kilix-state](https://github.com/itsmygithubacct/kilix-state#readme).
- [kilix-content](https://github.com/itsmygithubacct/kilix-content#readme): the
  catalog that pins this repository for each game.
- Games kept in their own repositories:
  [pleb-tower](https://github.com/itsmygithubacct/pleb-tower#readme),
  [super-kilix](https://github.com/itsmygithubacct/super-kilix#readme),
  [kilix-land](https://github.com/itsmygithubacct/kilix-land#readme) and
  [pleb-plant-grower](https://github.com/itsmygithubacct/pleb-plant-grower#readme).

## Part of Plebian-OS

kilix-games is one of the repositories behind
[Plebian-OS](https://github.com/itsmygithubacct/plebian-os#readme), a Debian
install whose desktop is [Kilix](https://github.com/itsmygithubacct/kilix#readme)
running the [Kilix 95](https://github.com/itsmygithubacct/kilix-95#readme)
desktop through [Pleb](https://github.com/itsmygithubacct/pleb#readme).
Its games reach a user through entries in the Kilix content catalog, each
fetched and built on first launch. The map of every repository and how it ships
is on the
[components page](https://github.com/itsmygithubacct/plebian-os/blob/main/docs/components.md).

## License

MIT. Games carry their own LICENSE files where they have third-party notices.
