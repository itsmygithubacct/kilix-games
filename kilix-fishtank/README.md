# Kilix Fishtank

![Kilix Fishtank title with a copperband butterflyfish](images/title.png)

Feed a school of eight real reef species, learn their silhouettes, and bring home a rose fan, honey sponges and a pearl cradle. Choose **Reef Rush** for a timed tour or **Home aquarium** for an open-ended tank with sharks, boats and fishing. Leave the title open to watch the school swim.

## Reef Rush

| Dive | Goal |
| --- | --- |
| Breakfast shoal | Drop feed close to hungry fish. A fish needs a moment to digest each bite. |
| Survey channel | Feed different species. Gold rings mark the species still needed. |
| Beacon reef | Feed the named species, then follow the next beacon. |

![Survey channel with the feeding objective and marked fish](images/survey.png)

Each drop costs one of five slowly refilling rations. Aim directly at a fish to see its name and appetite. Closely spaced bites build a chain and eventually a feeding frenzy. During a **pearl tide**, bites inside the moving light earn 60 extra points and half a ration. Finish each dive before its clock runs out to bank a specimen and a time bonus. Drift, Current and Surge have separate records, time limits, goals and refill speeds.

## Home aquarium

Feed a species once to enter it in the logbook. Uneaten food clouds the tank, and fish digest more slowly in cloudy water. Run the five-second filter to clear it. Use **D** to select an earned specimen, aim along the sand and click to place it. Its position carries over to your next tank.

![Species logbook with the eight painted fish and earned specimens](images/logbook.png)

The tank starts with fish alone. Add a shark to watch the school scatter, or launch boats and watch them duel until one remains. With a single boat, toggle fishing, move the hook near a fish and strike on the bite. Reel in short bursts to manage line tension.

## Controls

| Input | Action |
| --- | --- |
| Mouse or arrow keys | Aim the feed cursor, placement preview or hook |
| Click, Space or Enter | Feed, place the selected specimen or strike/reel |
| Up/down, Enter or click | Select a menu entry. Left/right adjusts a setting. |
| J | Open the species logbook |
| D | Begin placement in the home tank. Press again to cycle specimens. |
| W | Run the aquarium filter |
| F / S / B | Add fish, shark or boat in the home tank |
| M / C / R | Toggle fishing with one boat, clear sharks, regenerate home tank |
| O | Open settings from the home aquarium |
| Esc / P | Open the pause menu or resume. Esc also closes a panel or cancels placement. |
| H or ? / I / A | Show controls, toggle HUD, toggle audio |
| T | Leave the current tour or aquarium for the title |
| Q | Quit |

The pause menu lets you resume, check the controls, change settings, return to
the title or quit. Use the arrow keys and Enter, or click a row. The dive
clock stays stopped while you read the controls or adjust settings. Reef Rush
keeps the difficulty you chose at the start of the tour. Ctrl+C leaves the
game open.

Linux joystick devices use the first stick or D-pad for aim and menus. Buttons 0–3 select/feed, cancel, open the logbook and arrange specimens. Buttons 4–7 open the title, help, settings and pause. Device numbering depends on the controller.

## Run and build

From Kilix, run `kilix games play kilix-fishtank`. For a source build, initialize the recursive SDK checkout at the repository root.

```sh
git submodule update --init --recursive
make -C kilix-fishtank
./kilix-fishtank/kilix-fishtank
```

Requires Linux, a Kitty graphics protocol terminal, make, a C11 compiler and assembler, zlib, libm and pthreads; on Debian or Ubuntu, `build-essential` and `zlib1g-dev`. The executable embeds the painted plates as PNG files and decodes them at start-up, so no image tools are needed to build. Keep the audio directory beside the binary under `assets/audio/`, or run `make install PREFIX="$HOME/.local"` (honours `DESTDIR`), which installs the binary and the sounds under `PREFIX/share/kilix-fishtank/assets/audio`. The shared SDK supplies Kitty presentation, input and gamepad handling, software rasterization, PCM mixing and the state store.

The renderer fits the active dive into the window on resize. **Still water** reduces moving effects. Settings, species discoveries, specimen positions and finished-tour records are stored in `$XDG_DATA_HOME/kilix-fishtank/reef-v1`, falling back to `~/.local/share/kilix-fishtank/reef-v1`.

| Environment setting | Effect |
| --- | --- |
| `KILIX_FISHTANK_NO_AUDIO=1` | Disable playback |
| `KILIX_FISHTANK_AUDIO_VOLUME=0..100` | Override the saved mixer volume (default 70) |
| `KILIX_FISHTANK_AUDIO=/path/to/loop.wav` | Use a mono 44.1 kHz PCM16 ambience loop |
| `KILIX_FISHTANK_ASSETS=/path/to/assets` | Locate the audio directory under another assets root |
| `KITTYFB_TRANSPORT=auto\|inline\|shm` | Choose the SDK framebuffer transport |

## Development

```sh
cd kilix-fishtank
make test
./kilix-fishtank --render-test 42
./kilix-fishtank --selftest 1337 7200
./kilix-fishtank --sound-test
python3 tools/audio-levels.py measure
```

Headless modes leave the player's profile untouched. The render test writes PPM frames in the working directory, including the original tank and shark fixtures, the title, a played tour and its logbook. The rule tests exercise feeding, timed dives, care, awards, menu input, save/load and damaged saves.

[Changelog](CHANGELOG.md) · [Asset provenance](assets/PROVENANCE.md) · [MIT license](LICENSE)
