# Changelog

## Unreleased

### Changed

- The README builds from the kilix-games repository (`cd
  kilix-games/bashed-earth`) instead of the retired standalone repository.
- `--unit-test` no longer plays all 12 campaign battles to the end; that
  sweep is `--campaign-test` (`make test-slow`), so `make test` is quicker.
  Each battle now reports on its own line.
- Ctrl+C also quits on non-Latin keyboard layouts (matched through the
  key's base-layout spelling, as the other kilix-games do).
  `docs/sdk-proposal-interrupt.md` proposes the check as an SDK helper.
- The game's own `.github/workflows/ci.yml` is gone: GitHub never runs a
  workflow from a subdirectory, and the collection's root workflow already
  runs `make -C bashed-earth test`.

### Fixed

- Horizontal wheel events no longer trigger vertical scroll actions.
- Connecting a controller with off-center axes no longer selects the
  last menu item or moves the player before the first input.
- saves work when ~/.local/share is a symlink.
- At 640x400 the YOUR TURN banner no longer covers the turn chip: it sits
  between the chip and the wind panel, or below the standings when the
  name is too long for that gap. The power gauge keeps its POWER label
  (the value drops its "/100" instead).
- The screen no longer flashes dark between turns. Firing, the shot
  landing and the next tank taking over each started the half-strength
  screen-change fade to black; they are now one screen, and only real
  screen changes (menus, shop, pause, match over) fade. `--render-test`
  plays a shot through to the next turn and fails if a frame dips.
- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

## 2.0.0

A ground-up overhaul of everything around the falling-sand battlefield.

### Play

- **Eleven new weapons and items.** Tracer (free, marks its landing),
  Cluster, Seeker (homes on the nearest enemy), Lance (an instant beam),
  Tremor (an earthquake that cracks the ground and shakes everyone near it),
  Sky Strike (a flare that calls five bombs down), Frost (freezes water to
  ice and lava to obsidian), Warp (teleports you where it lands), Fuel
  (drive with A / D) and the Repair Kit.
- **Three new worlds**: Volcanic (ash over basalt, glowing lava pools that
  burn tanks, obsidian where lava meets water), the Moon (half gravity, no
  air, no wind, cratered regolith) and Canyon (banded sandstone mesas with
  hard rock shelves that shrug off the edge of a blast). Meadow, Desert and
  Tundra keep their classic rules.
- **Thunderstorms**: lightning strikes near a random tank every few turns.
- **CPU skill**: Easy, Normal (the classic aim), Hard (learns from its last
  miss) and Expert (a full trajectory search).
- **Upgrades** that last a whole series or campaign: Armor Plate, Gyro Sight
  (a longer aiming guide), Heavy Treads and Shock Springs.
- **A tabbed shop**: weapons, items and upgrades, each with a description.
- **A campaign** of twelve battles across the six worlds, each briefed by an
  enemy commander. Cash, ammunition and upgrades carry between battles; a
  battle earns up to three stars; a lost battle can be retried as it was.
- **Hot-seat**: any of the four seats can be Human; each human shops and
  aims in turn.
- **Series**: a skirmish runs 1, 3, 5, 7 or 10 matches, or endlessly.
- Kills pay $1000 and damage $20 a point, so aggression is rewarded.
- Weapons, items, worlds, taunts and the CPU roster have new, original names.

### Presentation

- Title screen, skirmish setup, settings, five help pages, records, a
  campaign map and briefings; transitions between screens.
- An attract mode: leave the title alone for half a minute and the CPUs play
  a demo; any key brings the title back.
- Painted title art, a sky for each world, commander portraits and weapon
  icons (see [assets/art/PROVENANCE.md](assets/art/PROVENANCE.md)). The
  Backdrop setting chooses painted or plain backdrops; Auto uses plain ones
  when frames travel inline, where every byte counts.
- Fireballs that swell and cool, material-coloured debris, dust waves,
  embers, scorch marks, steam, beams and lightning, screen shake with a
  direction, hit-stop on big hits and slow motion on kills.
- Tilted, shaded tanks with turning wheels and barrel recoil.
- A new HUD: the current tank's portrait, a wind gauge, a kill feed, turn
  banners, angle / power / armour gauges, a FIRE button and a weapon grid.
- Menus and the HUD lay out for frames from 640x400 to 1600x1000. When the
  window changes size mid-match the battlefield is letterboxed; menus take
  the new size at once.

### Sound

- Fourteen new synthesized cues (thunder, beam, warp, quake, freeze, repair,
  turn chime, defeat sting and more), stereo panning by position, and two
  music loops composed at start-up: one for the menus, one for battle.
- Master and music volume settings.

### Controls

- **Mouse**: drag on the field to aim, click FIRE or right-click to fire,
  the wheel cycles weapons, and every menu is clickable.
- **Gamepad** (Linux joystick devices): the stick aims, A fires, LB / RB
  cycle weapons, Y opens the weapon grid, X uses a Repair Kit, Start pauses.
- **Keyboard**: held arrows sweep smoothly where the terminal reports key
  releases; Shift+arrows take steps of five; Q / E and Tab cycle weapons;
  W opens the weapon grid; A / D drive; H repairs; F1 opens help.
  Drill and Roller moved from D / R to the grid, Tab and the hotkeys.

### Saving

- Settings, the skirmish setup, lifetime records and campaign progress are
  kept in one checksummed file under `$XDG_DATA_HOME/bashed-earth/`
  (normally `~/.local/share/bashed-earth/`), written crash-safely. The 1.x
  `~/.config/bashed-earth.conf` is read once if no profile exists yet.

### Engineering

- New `--unit-test` (tables, economy, every weapon, every world, CPU skill,
  the campaign, the profile and determinism) and `--help`; `--render-test`
  takes an optional output folder and writes every screen; the menu test
  covers the new front end, mouse and gamepad.
- The neural gunner, its lab and its policy are unchanged: the first fifteen
  weapons keep their indices and stats, Normal CPUs aim as before, and the
  gunner still wins 10 of 10 fixed duels.
- Cosmetic randomness has its own generator, so effects never change a
  match: the same seed plays the same game.
- A pty smoke test runs the real game on a pseudo-terminal (frames, keys,
  mouse wheel, a mid-match resize, pause, quit, saved settings);
  `BASHED_EARTH_TRACE=file` writes the per-frame state it checks.
- GitHub Actions CI.

### Fixes

- A shell or bomb that the wind pressed against a bouncing wall slid down
  it for ever and the match never moved on; it now lands as it should.
- A lone survivor left by a lightning strike or lava no longer waits for a
  turn that never comes.
- Thin slivers of hard stone left by a blast crumble instead of floating in
  the air (where falling ash piled up on them), and obsidian slumps when
  the ground under it is blasted away.
- Ctrl+C quits cleanly on terminals without the kitty keyboard protocol,
  and a signal that arrives while the terminal is being set up still
  restores it.
- A Fuel can drives over rough ground; climbing is judged by the whole
  tank, not by single pixels.

## 1.0.0

The first release: falling-sand terrain, fifteen weapons, a shop, five CPU
personalities, a trained neural gunner, wind and weather.
