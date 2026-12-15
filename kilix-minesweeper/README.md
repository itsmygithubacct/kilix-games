# Kilix Minesweeper

Sound the shallows from Tideglass Station. Each number tells you how many of its eight neighbors hide a mine. Open every safe tile to finish the chart. The first sounding always clears a patch of water.

![Tideglass Station title screen](docs/title.png)

## Play

From the repository root, with the recursive SDK checkout present:

```sh
make -C kilix-minesweeper
./kilix-minesweeper/kilix-minesweeper
```

Requires a POSIX system, a Kitty-graphics terminal, a C11 compiler, GNU make, pkg-config, Cairo with PNG support, Python 3 at build time, zlib, libm and pthreads. On Debian or Ubuntu, install `build-essential pkg-config libcairo2-dev zlib1g-dev python3`. The artwork is embedded in the executable and the four sound cues are synthesized at start-up (`src/cues.c`), so the binary is the whole install: `make -C kilix-minesweeper install PREFIX="$HOME/.local"` (honours `DESTDIR`). Audio uses the SDK's available PCM sink. Set `KILIX_MINESWEEPER_SILENT=1` to skip audio initialization.

The first title-menu item starts a survey or resumes your unfinished one. Choose **Survey settings** for difficulty, no-guess generation, volume and Kitty transport. Auto lets the SDK pick the transport. Inline takes effect on the next launch. Starting a new chart replaces the previous unfinished survey.

| Survey | Dimensions | Mines |
|---|---|---|
| Sheltered inlet | 9 × 9 | 10 |
| Outer sound | 16 × 12 | 32 |
| Open strait | 30 × 16 | 99 |
| Custom waters | 6–30 columns, 6–20 rows | 1 to one quarter of the board |
| Daily passage | 16 × 12 | 32 |

**No guess** certifies each layout from your chosen opening. The solver counts nearby flags and unknown tiles, compares overlapping clues and uses the global mine count. **Daily passage** uses one UTC date seed, a fixed central opening and the same verified rules for everyone.

![An inlet in play, with flags, a question mark and numbered shallows](docs/inlet.png)

## Controls

| Action | Keyboard | Mouse |
|---|---|---|
| Move or browse | Arrows or HJKL | Point |
| Select or sound a tile | Space or Enter | Left click |
| Chord an open number | C, Space or Enter | Left or middle click |
| Cycle flag → question mark → water | F | Right click |
| Adjust a setting | Left / right | Click its chevrons |
| Pause or resume | P or Escape | Click Pause survey or Resume survey |
| Open the field guide | ? during play | Field guide in the pause or title menu |
| Save and quit | Q | Quit in the title menu |

Chord only when the neighboring flag count matches the number. A misplaced flag can expose a mine. The timer runs during active play and pauses in the field guide, pause menu or on terminal focus loss.

Linux controllers use the left stick or directional pad for movement, the bottom face button for select/sound, the left face button to mark, the right face button to go back and Start to pause. These correspond to joystick axes 0/1 or 6/7 and buttons 0, 2, 1 and 7. Mapping depends on the device.

## Survey journal

Progress, settings and up to 32 best-time entries are saved in `$XDG_DATA_HOME/kilix-minesweeper/journal-v1` (default `~/.local/share/kilix-minesweeper/journal-v1`). Times are grouped by dimensions, mine count and generation mode. Daily records also include the date. The SDK writes a checksummed file using atomic replacement.

## Verification

```sh
make -C kilix-minesweeper test
make -C kilix-minesweeper sanitize
cd kilix-minesweeper
./kilix-minesweeper --render-test build/screens
./kilix-minesweeper --seed 811
```

The optional `sanitize` target needs the Fontconfig development files
(`libfontconfig-dev` on Debian and Ubuntu) and a compiler with AddressSanitizer
and UndefinedBehaviorSanitizer. It builds the game and SDK separately, runs
the self-test and terminal checks, and releases Cairo and Fontconfig caches
at exit so leak detection can stay enabled. The installed binary is unchanged.

`--selftest` runs the headless rules, solver, interaction and sound-cue checks. `--render-test DIR` writes five PNGs without opening a terminal. `--sound-render DIR` writes the cues as WAV files; `make test` measures them against the loudness plan in `docs/audio-levels.json` (a found mine and a finished chart at -16 LUFS, a sounding at -23, a marker at -25, at the default 50% volume) and checks that bad arguments exit with status 2. `--seed N` sets the sequence of ordinary surveys for reproducible play. The daily passage always uses its UTC seed.

[Small-terminal expert chart](docs/strait.png) · [Completed survey](docs/complete.png) · [Mine strike](docs/strike.png) · [Asset provenance](assets/PROVENANCE.md) · [License](LICENSE)
