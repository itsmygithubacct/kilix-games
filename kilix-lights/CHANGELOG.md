# Changelog

All notable changes to Kilix Lights. Versions follow semantic versioning.

## Unreleased

### Added

- **Music for every room:** the Greenhouse, Observatory, Theatre and Power Station each have
  their own original loop (a kalimba-and-flute tune, slow glassy bells, a waltz, and a pulsing
  station groove). The workshop loop stays for the Workshop, the title and the menus. Rooms
  crossfade as you move between them and every loop is levelled to the same loudness.

### Changed

- **Daily Puzzle follows UTC:** the day now comes from the UTC calendar, so every player gets
  the same puzzle at the same moment (it changes at 00:00 UTC). A solve dated before the last
  recorded one, as can happen once when your local date was ahead of UTC, leaves the streak
  alone instead of resetting it.

### Fixed

- Keep the entire board and side panel inside smaller terminal windows.
  Mouse clicks follow the same scale as the board after a resize.
- saves work when ~/.local/share is a symlink.
- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

## 2.0.0 - 2026-12-01

A full overhaul: Kilix Lights grows from a single board into a complete puzzle game.

### Added

- **Campaign:** five rooms of ten hand-built levels (50 in all): The Workshop, The Greenhouse,
  The Observatory, The Theatre and The Power Station. Each room adds a twist: shaped boards
  with gaps, cross wiring, block wiring, three-state dimmer switches, and wiring that wraps
  round the edges. Solving six levels in a room opens the next.
- **Stars and par:** every puzzle has an exact par, the fewest presses that solve it, computed
  by a GF(2)/GF(3) solver. Three stars for solving at par without hints, two within half
  again, one for any solve. Best moves are kept per level.
- **Quick Play:** boards from 3×3 to 7×7 with any wiring (plus, cross, block, wrap or dimmer)
  and three difficulties, with a live preview.
- **Daily Puzzle:** one shared puzzle per calendar day, with a streak counter.
- **Rush:** three minutes against the clock. Each solve banks points for efficiency and adds
  eight seconds; hints cost five. Keeps a five-entry high-score table.
- **Hints:** a hint marks a switch from a minimum solution, nearest to your focus.
- **Reach preview:** hovering or focusing a switch brackets every switch it will flip.
- **Title screen** with a bulb-lettered marquee that powers up, over new illustrated art.
- **Attract mode:** after 25 idle seconds on the title, the solver plays sample rooms.
- **Pause menu, settings, stats and a four-page illustrated help** with animated examples.
- **Settings:** master/effects/music volume, mute, reduced motion, screen shake, timer and
  title demo, all saved.
- **Persistence:** settings, stars, best moves, streaks, totals and Rush scores are saved
  atomically under `$XDG_DATA_HOME/kilix-lights` (or under `KILIX_LIGHTS_DATA_DIR`).
- **Juice:** lights switch off in a ripple outward from the pressed switch, levers travel,
  switches bounce, sparks fly, the room darkens as lights go out, a cascade and star
  pop-in reward each solve, and the screen shakes gently on a win (all optional).
- **Audio:** UI, hint, star, spark, unlock and solve cues plus a looping workshop music bed,
  routed through effect, UI and music buses.
- **Mouse everywhere:** every button, tab, tile and arrow is clickable; the wheel changes
  values; right click undoes.
- New test commands `--levels-test` and `--save-test`; `--render-test` now writes 25 frames
  covering every screen.

### Changed

- Boards are now general w×h grids (3 to 7) with optional shapes, replacing the fixed
  3/5/7 square boards.
- The play screen has a header, a sidebar with wiring, moves, par, stars and timer, and a tip
  bar.
- Asset lookup also honours `KILIX_LIGHTS_ASSETS` pointing at the assets directory itself.

### Kept

- All earlier command-line flags and environment variables, and `kilix games play` launch.
