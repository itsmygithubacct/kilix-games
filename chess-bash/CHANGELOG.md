# Changelog

All notable user-facing changes are recorded here.

## Unreleased

### Added

- Sound cues of their own for a solved puzzle (a run of bells, in place of the
  battle fanfare), a campaign win that unlocks the next general (a latch and a
  brass call after the fanfare), and a low clock (a warning at 20 seconds,
  then a wood-block tick each second under 10, sharper under 5) on a player's
  clock; synthesized at start-up, original, listed in `docs/asset-sources.md`
- `--sound-check` measures the loudness of every cue bank and music track and
  is part of `make test`; `--sound-export DIR` writes them as WAV files
- `tools/audio_loudness.py` (measure and normalise the WAV banks) and
  `tools/puzzle_themes.py` (classify puzzles by the themes their main line shows)

### Changed

- Sound levels are consistent: every cue bank now sits at -20 LUFS and every
  music track at -18 LUFS (they spanned 19 dB, with footsteps barely audible
  under loud trumpets), in line with the other kilix-games titles; the
  victory fanfare and win trumpet play a little softer
- Puzzles are named after the theme their solution shows (back-rank mate,
  smothered mate, queen sacrifice, quiet move and so on), checked by
  `tools/puzzle_themes.py`, instead of after the key move's piece
- Captured pieces stand larger in their trays at 1000x640 and up; the move
  list in wide windows starts below them
- The README CI badge points at the kilix-games workflow

### Fixed

- Clicks and drags land in the correct square when a terminal reports
  mouse positions in cells, including on a centered board.
- saves work when ~/.local/share is a symlink.
- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

## 0.3.0 - 2026-12-01

### Added

- A main menu with a crest, icons and two royal guards, replacing the single
  setup screen; Quick Battle setup shows the chosen battlefield and opponent
- Campaign: six generals with portraits and their own battlefields, from Sir
  Bramble (Recruit) to The Star Regent (Grandmaster); each victory unlocks the
  next, and C continues straight to the next general
- Puzzles: positions with a forced mate, proven by a built-in solver to have
  exactly one key move; a move that lets the king escape is shown, then taken
  back
- Records: wins, draws and losses per opponent strength, streaks, fastest
  mate, captures, and campaign and puzzle progress
- A new built-in engine on its own thread with six strengths (Recruit, Squire,
  Knight, Captain, Warlord, Grandmaster); Stockfish's skill follows the same
  six steps when it is installed
- Chess clocks: bullet 1+1, blitz 3+2 and 5+0, rapid 10+5, with loss on time
- Hints (H): the war council draws an arrow for a good move
- Pause menu (Esc or P), with the clock stopped; settings and help overlays
  available from any screen
- Settings for music and effect volume, battle speed, legal-move markers,
  board coordinates, camera shake, particles and hints
- Settings and records saved in the XDG data directory
  (`~/.local/share/chess-bash/profile.v1`); `CHESS_BASH_DATA_HOME` and
  `CHESS_BASH_NO_PROFILE` control it
- Mouse: click or drag pieces, click buttons and menu rows, wheel through
  lists, click to skip a battle
- Gamepads: D-pad or stick, A select, B cancel, X take back, Y hint, Start
  pause, Back help
- HUD: move list in algebraic notation in wide windows, material balance bar,
  clocks, Hint/Undo/Menu buttons and a check vignette
- Particles: capture dust and sparks, victory confetti, and weather for each
  battlefield (leaves, motes, sand, snow, embers, stars)
- An attract mode: an idle title screen plays a demonstration game
- New original art: six general portraits, sixteen icons and a title crest
- `--ai-suite`, `--ai-bench`, `--puzzle-test`, `--puzzle-gen` and `--ui-test`;
  the render test covers 34 screens

### Changed

- Difficulty has six levels instead of three; `--ai-test` accepts 0 to 5
- The computer no longer freezes the screen while it thinks
- The terminal layer uses the SDK terminal session for keyboard, mouse and
  gamepad input

### Earlier in this release

#### Added

- Take back a move with U or Backspace, including after checkmate or a draw;
  against the computer its reply goes back too
- After the game, V hides the result banner so the final position can be seen

#### Fixed

- A board frame cost about twice its 30 Hz budget at 1000x640, and game time
  advanced per frame, so play ran in slow motion; a frame now costs about an
  eighth as much and game time follows the clock
- Skipping a battle played every remaining sound cue at once
- Holding R or N no longer counts as the second press that resigns or leaves
- The title menu and battle caption no longer cover the title or the board in
  80x24 and smaller terminals
- Missing assets are reported before the terminal is taken over, instead of
  starting a game with an empty board
- `--perft` rejects a FEN whose en-passant square cannot be real

#### Changed

- Replaced every gameplay SFX cue with locally-generated CC0-derived audio,
  removing the ElevenLabs bank: procedural footsteps, sword contacts and falls
  (`combat_generators`), selection and check cues (`ui_game_state_generator`),
  and start/win trumpets composed as Strudel synth fanfares
  (`music_sound_generator`). The three music tracks were already local. The SFX
  now carry no standalone-use restriction; see `docs/asset-sources.md`.
- Reauthored every gameplay sound cue as a mastered 25-file ElevenLabs
  variation bank with recognizable footsteps, sword contacts, armored falls,
  trumpets, bell warnings, and selection taps
- Added shipped check-warning audio instead of relying only on the fallback synth
- Avoided immediate sound repeats and strengthened WAV format validation

#### Documentation

- Added artifact-level audio generation, selection, mastering, paid-plan terms,
  and license provenance

## 0.2.0 - 2026-07-12

First public release.

### Added

- Human, computer, and computer-vs-computer play with three difficulty levels
- Complete draw, castling, en-passant, and promotion handling
- Six boardless battlefield environments with a centered isometric board
- Directional movement, multi-stage capture battles, music, sound, and finale
- Blue-side board rotation, compact-terminal feedback, move markers, and check cues
- Deterministic rule, perft, engine, render, asset, and installation tests

### Changed

- Improved fallback AI responsiveness and Stockfish lifecycle handling
- Made abandon and resignation actions require confirmation
- Hardened terminal presentation, resize behavior, audio latency, and cleanup
- Prepared reproducible, permission-safe installation and public CI coverage
