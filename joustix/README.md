# Joustix

Fly a sailwing moth through the Basalt Circuit. Gain height before crossing another rider’s path, catch the egg that falls, and turn back before the lava. Twelve named stops lead from Sun Gate to Crown Roost. The circuit repeats with extra riders on later laps.

![Gold sailwing courier on the Joustix flight desk](docs/screenshots/joustix-title.png)

## Choose a flight

| Flight | Objective |
|---|---|
| Solo | Take one courier as far as you can with three lives. Select a neural or scripted pilot to watch a run. |
| Co-op | Gold and blue launch from opposite pads. Both can joust and collect eggs for the crew score. Each gets three lives, and a surviving partner can finish the run. |
| Versus | Joust the other courier in a shared arena. The last courier with a life wins. Level collisions send both riders apart. |

![Two couriers flying at High Roost during a vent eruption](docs/screenshots/joustix-gameplay.png)

Watch the flight paths. Rust riders climb slowly, steel riders pursue, and violet riders react quickly. Scarlet barbwings dive when you pass below them. Armored bellguards patrol the middle before breaking formation to chase. Eggs hatch into the class that dropped them.

From the third stop, vents mark a narrow column with rising chevrons. You have a second and a half to leave before the column flashes amber and erupts. A lava creature can also reach riders skimming the surface. Both hazards are active in versus.

Clear the field for a 1,000-point sweep bonus plus 100 points per wave number. At 48 seconds the last bell sends the remaining flock skyward. You can still joust a departing rider. If any escape, you earn the passage points alone.

## Controls

| Input | Action |
|---|---|
| A / D, W or Space | Gold steers and flaps. Hold flap for repeated strokes. |
| Left / Right, Up | Blue steers and flaps. In solo these also control gold. |
| Mouse | Click a menu row. Hold the left button in flight to flap and steer gold toward the pointer. |
| Linux gamepad | Horizontal stick steers, first button flaps or confirms. In menus use the stick to navigate. Second or Start button goes back or pauses. The second device flies blue. |
| P / Esc | Pause or resume. The pause menu also offers restart, flight desk and quit. |
| M | Mute or restore audio. |
| N | Take over a selected solo computer pilot or hand the courier back. |
| Menus | Up/down select, left/right adjust, Enter confirms. In-flight menus use Enter so a flap cannot confirm a restart. |

The idle desk opens a silent neural demonstration after 24 seconds. Press a key or click to return. Demonstrations keep their own scores.

**Settings** controls volume, wind difficulty and the illustrated or flat arena renderer. Use **Departure** to launch from a previously reached stop in your current solo or co-op circuit. **Records** shows best scores, furthest stops and duel wins by seat. Joustix saves changes to `$XDG_DATA_HOME/joustix/flight-log`, falling back to `~/.local/share/joustix/flight-log`.

## Build and play

From a recursive checkout of the kilix-games repository, run the following commands.

```sh
make -C joustix
./joustix/joustix
```

Linux, a C11 compiler, make, zlib headers and a Kitty graphics terminal are required. Enhanced keyboard reporting supports simultaneous held keys. Older keyboard modes send no key releases, so steering uses a 0.26 s direction latch refreshed by the terminal's key repeat (checked by `--rules-test`): a held direction steers smoothly once repeats arrive, but a repeat delay longer than a quarter second leaves a short coast at the start of a hold, and pressing flap while steering ends the direction key's repeat, so steering stops a quarter second later; tap the direction again, or use a terminal with enhanced keyboard reporting such as Kitty or Kilix. Audio uses the first available supported sink among PulseAudio, PipeWire, ALSA and SoX. The game also runs silently.

The Kilix catalog entry is `kilix games play joustix`. For a local install, run `make -C joustix install PREFIX="$HOME/.local"`. See [Kilix integration](docs/kilix-integration.md).

## Development

Run these from the game directory. Tests also require Python 3.

```sh
make test
make sanitize
make lab
./joustix --selftest 1337 12000
JOUSTIX_RENDER_DIR=build/scenes ./joustix --render-test 7
./joustix --sound-test
```

The render test writes sixteen PPM scenes, including both results screens, a letterboxed settings screen and six motion fixtures (four steps of a wing beat with the lava hand grabbing and a vent erupting, a barbwing attack dive over a vent warning, and a barbwing mid-turn). `python3 tools/audio-levels.py measure` prints every cue's loudness against the plan in `docs/audio-levels.json`. The neural pilot regression flies 600 waves with each pilot. The original network’s training set and historical evaluation are documented in the [neural lab](tools/neural/README.md).

`JOUSTIX_ASSETS` overrides asset discovery. `JOUSTIX_SKIP_PROBE=1` bypasses the graphics query for terminals already known to support it.

## License and credits

Code and project artwork use the MIT license to the extent applicable. The 40 bundled sound cues are CC0-derived. See the [license](LICENSE), [asset inventory and prompts](assets/PROVENANCE.md) and [changelog](CHANGELOG.md).
