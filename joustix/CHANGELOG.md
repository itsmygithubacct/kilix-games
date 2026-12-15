# Changelog

## Unreleased

### Changed

- Scarlet barbwings and bellguards are animated: their wings beat about
  the root (with a motion-blur ghost and the shaded underside on the
  downstroke), they bob in flight, pitch nose-down into an attack dive and
  squash through a turn.
- The lava sea is procedural and alive: a flowing molten surface with
  crusted plates and glowing veins, swelling and bursting bubbles, drifting
  embers, heat shimmer over the arena, a rolling surge that flares as it
  passes, and a surface that swells wherever something breaks through.
- The lava creature is a procedural molten hand that heaves up from the
  sea, opens and curls its fingers on the grab, drips and splashes, and
  sinks back; vents boil and spurt during the warning, then erupt as a
  flowing lava column with a spray crown and flare.
- Sound levels follow a loudness plan (`docs/audio-levels.json`): jousts,
  unseatings and wave cues at -16 LUFS, eggs, hatches and lava at -19, menu
  at -21, flaps and landings at -22, footsteps at -27, with every variant
  of a cue matched. `make validate-audio` checks it.
- The render test writes sixteen scenes, adding six motion fixtures.

### Fixed

- Scrolling up now moves up in menus. Sideways scrolling leaves the
  selection alone, and wheel input stays out of live matches.
- An off-center controller at launch no longer steers during play.
  Input begins with the first change after connection.
- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

## 0.2.0 — The Basalt Circuit

- Twelve named stops with changing basalt ledges, diving barbwings, patrolling bellguards, telegraphed vents and a last-bell departure.
- Local two-player co-op with independent lives and shared scoring, plus last-rider-standing duels.
- Illustrated flight desk, gold and blue moth couriers, animated vent warnings and departure and results screens.
- Flight records, unlocked departures, persistent volume, difficulty, mute and renderer settings.
- Mouse and Linux gamepad input, flight school and an idle neural demonstration.
- Expanded simulation, menu, persistence and render coverage.

## 0.1.0

Single-rider flying jousts with egg hatching, lava hazards, computer pilots, Kitty graphics and varied sound cues.
