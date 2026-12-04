# Kilix Lander

Fly a six-stop surface dispatch route in a Kitty-graphics terminal. At Ochre Reach, the low gravity gives you time to line up with the salt shelf. By Last Lantern, you have to set down next to a waiting crew and lift them back to orbit on the same tank.

![Dispatch board with the gold crescent above Ochre Reach](docs/dispatch.png)

## Launch

In Kilix, run `kilix games play terminal-lander`. To build from the monorepo, initialize its recursive submodules and run the following from this directory.

```sh
make
./terminal-lander
```

Linux, a C11 compiler, Make, zlib, libm, pthreads and a terminal with Kitty graphics support are required. The game uses the pinned Kilix game kit. Audio plays through a supported system CLI sink and degrades to silence when none is available.

## Flying the route

Aim for the illuminated pad. Both feet need to fit, and speed and tilt must stay within the limits shown along the bottom edge. Pulse the main engine to arrest a fall. Short lateral burns let you align early enough to shed sideways speed before contact.

| Stop | Dispatch | Gravity multiplier | Fuel goal |
|---|---|---:|---:|
| Ochre Reach | Survey the salt shelf | 0.78 | 80% |
| Rill Basin | Deliver the core drill | 0.92 | 73% |
| Veil Sound | Recover the survey crew | 0.70 | 65% |
| Flint Steps | Map the high terrace | 1.12 | 78% |
| Glass Fold | Deliver the ice lens | 1.04 | 74% |
| Last Lantern | Extract the night watch | 1.15 | 60% |

Freight gives you 88% of normal main thrust and 70% of the normal contact speed limit. During a rescue, confirm launch after the crew boards, then burn upward until the entire hull clears the sky. Recontact with the surface costs a hull and restarts the dispatch.

A successful flight earns pad points. Impact speeds within one quarter, one half or three quarters of the limit add 100, 50 or 25 points. Finish above or at the white fuel marker for another 100. Earn a site seal by collecting at least 150 bonus points on that dispatch.

![A rescue approach over the cliffs of Veil Sound](docs/screenshot.png)

The **Departure** row selects any unlocked site or endless procedural **Free flight**. **Watch flight** runs a neural demonstration. A regular launch also supports neural or scripted pilots, with mid-flight handover. Difficulty changes fuel, hulls, pad width, handling and contact limits. The logbook saves unlocked departures, seals, best score and settings in `$XDG_DATA_HOME/terminal-lander/flight-log.v1`, falling back to `~/.local/share`.

## Controls

| Input | Action |
|---|---|
| Up / W | Main engine |
| Left / A, Right / D | Rotate and fire side thruster |
| Enter / Space | Select, launch after pickup, advance after a dispatch |
| Esc / P | Pause or resume |
| N | Switch between manual and selected computer pilot |
| Arrows / WASD in menus | Select a row or adjust its setting |
| 1–4, C on title | Choose difficulty or open controls |
| Mouse | Click menu rows. In flight hold left to burn, drag to the left or right third to steer, right-click to pause |
| Linux joystick | First device, horizontal stick to steer, button 1 to burn or confirm, button 2 for back or pause. The stick also navigates menus |

The illustrated and schematic renderers share the same collision surface. Resizing the terminal preserves the current flight. The pause menu can replay a site from its starting conditions.

## Development

```sh
make test
make sanitize
make lab
./terminal-lander --route-test
./terminal-lander --selftest 42 3600
./terminal-lander --pilot-test
mkdir -p captures
./terminal-lander --render-test 42 captures
./terminal-lander --sound-test
python3 tools/audio-levels.py measure
make install PREFIX="$HOME/.local"
```

The render test writes ten PPM frames. `make install` copies the binary to `PREFIX/bin` and its plates and sound banks to `PREFIX/share/terminal-lander/assets`, where the installed game finds them (`DESTDIR` is honoured). Sound levels follow the loudness plan in `docs/audio-levels.json`; `make test` checks every cue against it. Headless commands leave the player logbook alone. Set `TERMINAL_LANDER_ASSETS` to override the runtime asset directory. The neural pilot and its procedural training environment are documented in the [pilot lab](tools/neural/README.md). See the [changelog](CHANGELOG.md), [asset provenance](PROVENANCE.md) and [license](LICENSE).
