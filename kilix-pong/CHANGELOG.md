# Changelog

All notable user-facing changes are recorded here.

## Unreleased

### Added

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
