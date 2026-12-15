# Changelog

## Unreleased

### Added

- `make sanitize` checks the game and SDK for memory leaks and undefined
  behavior. The test build leaves the normal executable untouched.
- `make install` (honours `PREFIX` and `DESTDIR`); the binary needs no
  other files.
- `--sound-render DIR` writes the sound cues as WAV files, and `make test`
  checks their loudness against `docs/audio-levels.json`.
- A `test-cli` target: malformed seeds, missing or extra arguments and
  unknown options must exit with status 2.

### Changed

- New synthesized cues: a sonar ping for a sounding, a wooden tock for a
  marker, an underwater blast with rising bubbles for a mine and a bell
  arpeggio for a finished chart. They are levelled so the mine and the
  finished chart lead and the per-click cues sit well below them; the old
  mine cue was a 95 Hz hum that small speakers could not play.
- The volume steps are linear gains of 0, 0.5, 1, 1.5 and 2 (the default
  50% plays the cues at their measured levels).

### Fixed

- saves work when ~/.local/share is a symlink.
- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.
- A terminal that stops taking frames or input now gets a message
  instead of a silent exit.

## 1.0

- Introduced Tideglass Station, an illustrated graphical Minesweeper for Kitty terminals.
- Added three presets, custom dimensions and density, solver-verified surveys and a shared daily UTC opening.
- Added chording, flags and question marks, flood-reveal animation, synthesized cues and an idle demonstration.
- Added mouse, keyboard and Linux controller input, resizing, pause, field guide, saved surveys and best times.
- Added deterministic rules and render checks plus terminal play-through and resume coverage.
