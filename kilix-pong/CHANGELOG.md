# Changelog

All notable user-facing changes are recorded here.

## Unreleased


### Fixed

- saves work when ~/.local/share is a symlink.

## 0.3.0 - 2026-12-03

The Kilix 0.2.4 games release.

### Fixed

- Quitting no longer leaves the terminal in the Kitty keyboard mode when
  frames go inline (WSL, tmux, remote): the frame presenter is joined and
  any half-sent frame closed before the keyboard flags are popped, so the
  pop is not swallowed by a graphics payload. `tools/pty_quit_test.py`
  checks five pause-menu quits on a pseudo-terminal in `make test`
  (`make test-quit` runs ten).
- Starting in a terminal that is still opening its tab no longer fails:
  the graphics probe waits three seconds and runs once more when the
  reply comes late, so `kilix games play` reaches the title screen.

### Added

- QWEN plays Qwen 3.5 0.8B through llama.cpp's llama-server (CPU), with the
  same tool interface as LFM2; `KILIX_PONG_QWEN_GGUF` names the GGUF.
- Needle 2, Needle 3 and LFM2 players (`--left`/`--right needle2|needle3|lfm2`,
  and on the main menu after D3): the small command models kilix-needle
  installs, run in a helper process per side
  (`share/kilix-pong/models/kilix_pong_models.py`, `--model-helper` to
  override). They answer one tool call `move_paddle(percent, aim)` for a
  stated arrival point, and the D3 executor plays it. The game never waits
  on them, and the helper is stopped on exit. A missing model, a failed
  helper or unusable answers show `NEEDLE2 OFFLINE` (and so on) and play as
  CPU NORMAL. The menu notes a model that is not installed. See
  `docs/model-players.md`.
- `--match` accepts the model players (stats under `model_left` /
  `model_right`); `--model-test`, `make test-models`, a fake helper and
  `tools/models/probe_models.py`
- `--result-file PATH` writes an interactive match's result (scores, winner,
  controllers and d3 model) as JSON when the match ends, or on quit.
- D3 player: a d3 decision model (d3:2b, d3:4b, d3:9b, d3:27b) served by a
  local Ollama can play either paddle (`--left d3` / `--right d3`). At each
  ball event it is asked where the ball will arrive and which way to return
  it; a local executor drives the paddle every frame from its latest answer.
  The model is never waited on: requests run on a worker thread and late
  answers are dropped. See `docs/d3-player.md`.
- `--d3-model` and `--d3-url` (default `http://127.0.0.1:11434`; only an
  explicitly given URL may leave the machine)
- A D3 MODEL row on the main menu, remembered with the other settings
- `D3 OFFLINE` on the scoreboard when the model is unreachable or answers
  unusably; that paddle then plays as CPU NORMAL until the model answers again
- `--match` accepts `d3` sides and the flags `--d3-model`, `--d3-url`,
  `--d3-pace` and `--points`; a match with a D3 side runs against the clock
  and reports the model's answers and latency
- `--d3-test`, `make test-d3` and a fake `/v1/systemone` server in `tools/d3/`
  so the D3 player is tested without Ollama

### Changed

- Kilix Pong now lives in the kilix-games monorepo (`kilix-pong/`) and builds
  against the shared game SDK; `kilix games play kilix-pong` installs it from
  there. `--version` reports 0.3.0 (0.2.0 was the last standalone version).
- The README lists the QWEN player with the other model players.
