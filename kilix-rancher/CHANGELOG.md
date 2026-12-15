# Changelog

All notable user-facing changes are recorded here.

## Unreleased

### Added

- The twelve challengers now have individual idle, step, rest, guard, pounce
  and recoil drawings. Asset validation checks all 108 rival frames.

- Four events have their own sound: a parry rings, a stagger or broken
  wind-up wobbles, sweeping a seasonal cup plays a festival fanfare, and a
  retiree joining the Hall of Embers gets a warm chime. The six new WAVs are
  synthesized from scratch (`tools/generate_cues.py`, `make audio-cues`) and
  mastered to the level of the existing cues.
- `KILIX_RANCHER_TRACE=/path` logs screens, their pointer hotspots and mouse
  presses; `make test` now includes a live mouse check that clicks through
  the title and ranch over a pseudo-terminal (`tests/pty_mouse_check.py`).
- `--render-test` reports the minimum and maximum frame CPU time beside the
  mean.
- `--validate-assets` now checks every sound file's format and loads the whole
  sound bank, and the selftest proves each new cue fires (182 checks).

### Fixed

- A close-range rival lunge now moves once. Both fighters stay visible
  when they attack together.
- Saves work when ~/.local/share is a symlink.
- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

## 1.0.0

### Added

- Six leagues (Kindling, Ember, Flame, Blaze, Wildfire, Crown) of three rivals
  each. Twelve of the 18 rivals are new, with new painted art.
  - Each rival has a fighting style: Brawler, Kiter, Wall or Trickster.
  - In each league two challengers come first, then a warden.
  - Beaten rivals stay open for half-purse rematches.
- Battles have more depth:
  - Rivals telegraph every strike with a wind-up and a red ring.
  - You can dodge by leaving the move's band, parry with an early guard, or
    break the wind-up with a heavy hit.
  - There are critical "blazes", power-ups, Will drains, pushes and staggers.
  - Move cards show range at a glance, and a range ruler marks both fighters'
    bands.
- Up to six moves (from four). Moves are learned at the Dojo and from
  inspired drill sessions.
- Seasonal cups in the last week of every season: three bouts in a row with no
  healing in between, a trophy for each season and a trophy shelf.
- Drill mastery: five levels per drill. Gains scale with mastery and with how
  well you play. A brilliant session can teach a move.
- Life and legacy:
  - Your Kilix passes through four life stages, and care lengthens its life.
  - At retirement it enters the Hall of Embers, a top-ten list.
  - Its heir inherits part of its growth and one learned move.
- Fourteen weekly happenings, some of which ask you to choose.
- Three difficulties: Cozy, Standard and Fierce.
- New screens: a painted title, a pause menu, settings (volume, sound, shake,
  flashes, hints, difficulty), a controls screen, credits and the Hall of
  Embers. The field guide has nine pages.
- An attract-mode exhibition match starts after the title screen has been
  idle for a while.
- Mouse support: hover picks a row, click confirms, footer keycaps are
  clickable, the wheel scrolls and right-click goes back. Gamepad support
  covers the D-pad and stick, A/B/X/Y, Start and Back.
- Saves, the hall and settings live in `$XDG_DATA_HOME/kilix-rancher/`.
  `KILIX_RANCHER_DATA` overrides the location. The game warns when a save
  fails.
- Seasonal colour grading and weather on every outdoor scene: petals,
  fireflies, leaves and snow.
- Hitstop, slow motion on a knockout, screen shake, impact flashes, sparks and
  embers, floating damage numbers, and screen transitions. Shake and flashes
  can be turned off.

### Changed

- The game is laid out on a 960×540 canvas and scaled smoothly to any
  terminal from 640×360 to 1440×900, with letterboxing. A frame costs about a
  third of what it did before the overhaul.
- The rules are split into separate modules that never read renderer state.
- `make test` now runs 176 selftest checks in 14 sections and renders 47
  snapshots at three sizes.

### Fixed

- Mash drills no longer count held-key auto-repeat as taps.
- Effects from one screen or battle no longer carry over into the next.
- Earlier saves, including the old `~/.kilix-rancher.save`, migrate forward
  instead of being lost.
