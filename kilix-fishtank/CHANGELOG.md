# Changelog

## Unreleased

### Added

- `make install` (honours `PREFIX` and `DESTDIR`): the binary plus the
  ambience loop and event cues under `share/kilix-fishtank/assets/audio`.

### Changed

- Building needs only a C toolchain and zlib: the plates are embedded as
  PNG files and decoded at start-up, so Python and Pillow are no longer
  required (checked in a clean Ubuntu 24.04 with only `build-essential`
  and `zlib1g-dev`). Rendered frames are unchanged.
- Sound levels follow a loudness plan (`docs/audio-levels.json`, checked
  by `make test`): shark arrivals and catches lead, fishing prompts sit
  below them, the per-click feeding sounds and the aquarium bed sit
  underneath. Splashes and bites were limited so their single transient
  no longer holds the whole cue down.
- The default volume is 70 instead of 18, which left every sound 15 dB
  below the other Kilix games. Logbooks still at the old untouched
  default move to the new one; any volume chosen in settings is kept.

### Fixed

- saves work when ~/.local/share is a symlink.
- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

## 0.2.0

- Added a three-dive Reef Rush tour with regenerating rations, separate difficulty records, moving pearl tides and time bonuses.
- Added species observations, appetite feedback, a water filter and three earned aquarium specimens with saved placement.
- Added an illustrated title and live attract view, an underwater channel painting, species logbook, settings, aim controls and a tour result card.
- Added joystick input, resize-aware presentation, reduced-effects rendering and live volume control.
- Expanded headless coverage for gameplay, profile storage and rendering. Retained the original fish sprites, turn animations, shark encounters, boat battles, fishing and audio cues.
