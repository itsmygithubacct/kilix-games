# Changes

## Unreleased

### Fixed

- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

## 0.3.0 · Surface Dispatch

- Added six handcrafted sites, local gravity, fragile freight, crew pickup and powered extraction. Procedural free flight remains selectable.
- Added reserve awards, persistent survey seals, unlocked departures and a flight score record. Touchdown bonuses now use the actual impact speed.
- Illustrated the dispatch board and planetary skies, added a rotating capsule sprite, physical pad beacons and a compact telemetry strip.
- Added mouse and joystick input, resize-preserving presentation, selectable graphics detail, volume settings and a watchable demonstration.
- Rebuilt hull-break and touchdown cues from original synthesis. Added deterministic end-to-end route checks and expanded the render fixtures.
