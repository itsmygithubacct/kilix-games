# The D3 player

A D3 paddle is played by a d3 decision model (d3:2b, d3:4b, d3:9b or d3:27b)
running in the local Ollama. This note covers what the model decides, what it
is shown, how its answers reach the paddle without the game ever waiting, how
the model sizes differ, and what happens when the model is not there.

The Needle 2, Needle 3 and LFM2 players share this executor and worker;
see [`model-players.md`](model-players.md).

```sh
kilix-pong --left human --right d3 --d3-model d3:2b
kilix-pong --match cpu d3 normal 1 4 --points 5 --d3-model d3:4b   # headless, real time
```

## The model's answers are slow, so it does not steer

A d3 model does not write text. `POST /v1/systemone` takes a state text and
one or more multiple-choice questions and returns a probability for every
choice of every question, all from one request:

```json
{"model":"d3:2b","state":"...","questions":{"arrive":{"type":"choice",
 "instructions":"...","criteria":{"top":"0-20% down", ...}}, "aim":{...}}}
→ {"answers":{"arrive":{"choice":"lower","probabilities":{"top":0.07, ...},
   "confidence":0.04}, "aim":{...}}, "usage":{"input_tokens":352,"output_tokens":0}}
```

Measured on this machine (Quadro RTX 3000, 6 GB, shared with other work):

| Model | Size (Q8_0) | Back-to-back requests (probe) | In play: mean / max per answer | Cold load |
|---|---:|---|---|---:|
| d3:2b | 3.2 GB | 0.15 s median, 0.15 s p90 | 0.56-0.69 s / 7.8-8.8 s | ~8-12 s |
| d3:4b | 5.8 GB | 0.79 s median, 0.83 s p90 | 11.7-12.1 s / 12.4-12.8 s | ~12 s |
| d3:9b | 10.4 GB | 14.0 s median, 20.5 s p90 | 13.7-18.0 s / 14.1-24.0 s | — |
| d3:27b | 29.5 GB | 27-46 s per request (2 requests) | not played | — |

"Probe" is `tools/d3/probe_models.py` (30 requests sent back to back after a
warm-up); "in play" is the four tournament matches below, where requests
come one per ball event with gaps of a second or more. d3:2b stays loaded
between requests, so only the first answer of a match pays for a load. d3:4b
answers in 0.8 s back to back but took about 12 s for every request in play:
with gaps between requests it was evidently being reloaded each time on this
6 GB GPU, which other work was also using. d3:9b and d3:27b do not fit in the
GPU and run largely on the CPU.

The game ticks 60 times a second, and the ball crosses the table in about
2.7 s at serve speed and under 1 s near the speed cap. Even a warm 2b answer
is 9 ticks late, and a busy or cold one is many seconds late. Steering frame
by frame is out of the question. The model has to make a decision that is
still worth having when it arrives, and something local has to move the
paddle in between.

## The decision: where the ball will arrive, and where to send it back

At each **ball event** of a shot coming toward the D3 paddle, the model is
asked two questions in one request:

* **arrive**: which fifth of its edge (top, upper, middle, lower, bottom) the
  ball will reach, wall bounces included. This is the read that wins or loses
  the point: the executor moves there long before it can see the answer
  itself.
* **aim**: whether to send the return up, straight or down, so the opponent
  has furthest to go. This decides which part of the paddle strikes the ball
  (the game's english), which is where points are won.

The events are the serve (asked during the 0.7 s serve pause, before the ball
moves), the opponent's return, and every wall bounce on the way in. Each
bounce re-asks with a shorter, simpler path, so an early wrong read can be
corrected, and a slow model simply gets fewer corrections. Nothing is asked
while the ball is going away.

Why not something else:

* A **bin of the edge** rather than a number: d3 answers choices, and five
  bins of 36 units each, a little more than a paddle (30), are as fine as a
  paddle needs. The executor turns the probabilities into a height (below).
* **When to commit** and a **style/aggression** level were considered. They
  are decisions the model can make, but they change little: with the
  executor's late look the paddle is committed anyway, and aggression is
  what `aim` already expresses shot by shot.
* Asking for the arrival with the raw geometry only (position, direction,
  slope) was tried first. The 2b model then picked the right fifth 30% of the
  time, barely above chance (20%). Adding the free-flight crossing height and
  the number of bounces — the arithmetic a person would do in their head —
  raised that to 60-67%. What is left to the model is the reflection, which
  is the hard part of reading a Pong shot.

### The state text

Written by `game_d3_state_text()` in `src/game.c`, in percentages so the model
needs no knowledge of the table's units, and from the D3 side's point of view
(left or right):

> Table tennis video game seen from above. You control the RIGHT paddle; the
> opponent is the LEFT paddle. The ball is coming toward you. Ball: 43% of the
> way across the table toward you, 31% down from the top wall, travelling
> downward; for every 10% it travels across it moves 9% vertically. Walls
> reflect it. If there were no walls it would reach your edge at 81% down; it
> will bounce off a wall 0 times first. Your paddle centre is 50% down.
> Opponent paddle centre is 62% down.

### The questions

Built by `d3_build_body()` in `src/d3.c`:

| Question | Instructions | Criteria |
|---|---|---|
| `arrive` | Where along your edge will the ball arrive? Take the wall bounces into account. | `top` 0-20% down, `upper` 20-40%, `middle` 40-60%, `lower` 60-80%, `bottom` 80-100% |
| `aim` | Which way should you send the return so the opponent paddle has furthest to travel? | `up` send it toward the top wall, `straight` send it straight back, `down` send it toward the bottom wall |

## Timing: nothing waits

* Each D3 side has one worker thread (`src/d3.c`) and a one-slot mailbox.
  The game thread posts the newest question (latest wins: a question that was
  overtaken by a bounce is never sent) and picks up the newest answer; both
  are a mutex held for a copy. No game-thread call touches the network.
* The worker sends one request at a time over a plain POSIX socket (HTTP/1.0,
  `Connection: close`, no libcurl). Connect, send and receive are
  non-blocking and wait in `poll()` slices of 100 ms, so a stop request is
  seen within a slice: leaving the game with a request in flight takes under
  0.1 s (`--d3-test` measures it; a worker stuck anywhere else is detached
  after 0.3 s rather than waited for). One request may take 30 s, enough for a
  cold model load.
* Every question carries a sequence number made of the shot number and the
  event within it. An answer for an earlier shot is dropped; an answer for an
  earlier bounce of this shot is still used until a newer one arrives.
* Headless `--match` with a D3 side runs against the clock (60 ticks per
  real second, or `--d3-pace` times that), because a model's latency only
  means something in real time. Matches without a D3 side run flat out as
  before, and every deterministic test (`--selftest` digests, `--ai-test`,
  render fixtures) is unchanged.

## The executor

`update_d3()` in `src/game.c` drives the paddle every tick:

| Phase | What the paddle does |
|---|---|
| ball going away | drifts to the centre at 0.6 of its speed |
| shot coming, no answer yet | follows the ball's current height at half speed, as anyone would before reading the angle |
| answer for this shot | moves to the expected arrival height, offset by the aim |
| last 0.20 s before contact | tracks the true arrival point itself (its "eyes"), still offset by the aim |

* The arrival height is the expectation over the five bin centres with the
  probabilities raised to the 4th power. Raw d3 probabilities are soft (a
  2b's favourite bin is often only 0.25-0.4), and a plain expectation would
  pull every answer to the middle of the table; the 4th power keeps the
  favourite in charge while still splitting the difference between two close
  bins. A flat answer still lands mid-table.
* Aim: `(p(down) - p(up)) × 0.55` of the half-paddle, the same strike-offset
  convention the CPU uses (NORMAL plays 0.3, HARD 0.55).
* Paddle speed is 0.85 of the maximum, between CPU NORMAL (0.80) and HARD
  (0.92). In the last 0.2 s it can cover about 26 units, a paddle's
  length, so a read in the right fifth or a neighbouring one at slow speeds
  is saved, and a wrong read of a fast shot is not.

The late look is what keeps a mediocre read playable. It is also what makes
the read matter: with perfect reads (the fake server's oracle mode) the D3
paddle beat the autopilot proxy 5-0; with flat answers it lost 0-5.

## Model sizes

No constant in the executor depends on the model. The sizes differ in how
well they read the shot and in how long they take, which together decide how
often the paddle is in the right place before its own late look:

| Model | Right fifth (argmax) | Mean target error | Aim away from opponent | In time to be used |
|---|---:|---:|---:|---|
| d3:2b | 60% | 22.9 units | 60% | yes: most answers arrive while the ball is still crossing |
| d3:4b | 70% | 21.2 units | 57% | no, on this machine (about 12 s per answer in play) |
| d3:9b | 60% | 18.4 units | 90% | no (14-18 s) |
| d3:27b | — | — | — | no (27-46 s; may exceed the 30 s timeout and go OFFLINE) |

(Probe of 30 random inbound shots; the paddle is 30 units long, a fifth is
36. Chance is 20% for the fifth, 50% for aim.)

The larger models do read better — 9b's targets are closest and its aim is
right 9 times in 10 — but on this machine only d3:2b answers within the
1-3 s a shot takes. A 4b or 9b answer arrives after the ball has gone and is
dropped, so those paddles play on the no-answer behaviour alone (follow the
ball, then the late look), and their tournament results are identical
tick for tick: no answer ever reached the paddle. The intended progression —
2b weaker and quicker, larger models stronger and slower — needs a GPU on
which a larger model stays loaded and answers in about a second; nothing in
the executor would need to change. No per-model handicap was added to fake
the difference.

**Re-measured 2026-12-03 with the GPU otherwise idle** (same Quadro RTX 3000
6 GB, nothing else loaded; `probe_models.py d3:2b d3:4b d3:9b --n 20`, then
the tournament below). d3:4b now stays loaded and d3:9b runs partly
offloaded (about 4 GB in VRAM), so both answer within a shot:

| Model | Probe median / p90 | In play: mean / max (warm) | Right fifth | Aim away |
|---|---|---|---:|---:|
| d3:2b | 0.18 / 0.22 s | — (not re-run) | 60% | 55% |
| d3:4b | 1.29 / 1.62 s | 1.4-1.8 s / 1.9-2.4 s | 65% | 65% |
| d3:9b | 3.07 / 3.86 s | 2.7-3.4 s / 3.9-4.3 s | 45% | 85% |

The answers are used now (44/45 to 83/84 per match), but the size-strength
progression still does not appear: in play both larger models scored
*fewer* points against CPU NORMAL than when their answers came too late
(see Tournament). A 1.5-3 s answer to a shot that takes 1-3 s moves the
paddle to a 60%-right fifth late in the shot, where following the ball
would have done as well; and only one question per ball event is in flight,
so an answer for an earlier bounce can hold the paddle off the final line.
A faster GPU (all three models under about 0.5 s) or asking earlier with a
fresher state would be needed to see the larger models' better reads pay off.

## Fallback: D3 OFFLINE

* A connection error (refused, unreachable, timed out after 30 s), a non-200
  status (e.g. a model that is not installed) or two unusable answers in a
  row make the side **offline**: the scoreboard says `D3 OFFLINE` and the
  paddle plays as CPU NORMAL, whatever CPU LEVEL is set.
* An unusable answer is one where either question is missing, a key is
  missing or repeated, a value is not a number in [0, 1] (NaN, negative,
  quoted), the sum is not plausibly 1 (0.5-1.5; it is renormalized), the
  JSON is truncated, or the body is not JSON.
* Offline, the worker keeps trying (at most one attempt every 3 s, with the
  newest question). The first good answer brings the model back.
* Before the first answer of a match the side is "connecting", not offline:
  a cold model load of 10-20 s is normal, and the paddle meanwhile plays its
  no-answer-yet behaviour above.

## Server: Ollama, not llama-server

Ollama ships its llama.cpp runner (`/usr/local/lib/ollama/llama-server`), and
the d3 GGUFs are in its model store, so the game could start its own
runner. It does not:

* `/v1/systemone` is Ollama's. A bare llama-server has no choice-scoring
  endpoint; the game would have to reproduce d3's prompt template and score
  each criterion from token log-probabilities itself, and keep that in step
  with the model.
* A second runner would hold its own copy of the weights in the same 6 GB of
  GPU memory that Ollama already manages, and starting it is a 10-20 s load
  either way.
* What latency there is comes from the model and from sharing the GPU, not
  from Ollama's HTTP layer (a warm 2b answers in 0.13-0.15 s end to end).

So the default is Ollama at `http://127.0.0.1:11434`, which is simpler and
good enough. `--d3-url` points elsewhere; only an address given there may be
off this machine (the default and the remembered setup are loopback-only).

## Tests

* `kilix-pong --d3-test` (in `make test` and `make sanitize`): answer parsing
  (good, reordered, and 11 kinds of garbage), request-body escaping, URL
  rules, model tags, that 120 ticks against a listener that never answers
  each take well under a millisecond (they never wait), and that shutdown
  with a request in flight returns in under 0.5 s.
* `tools/d3/test_d3.py` (in `make test`, or `make test-d3`): headless
  `--match human d3` games at 8x real time against `tools/d3/fake_systemone.py`
  in seven modes at once — oracle, flat, garbage, HTTP 500, slow (1.5 s),
  hang, and no server. Each must finish with no tick over 50 ms; the oracle
  must be online with every answer used; garbage, 500 and no server must go
  offline with CPU NORMAL still winning points.
* `tools/d3/probe_models.py` measures the real models' latency and reading
  accuracy on the game's own questions.

## Tournament

`kilix-pong --match cpu d3 normal SEED 1 --points 5 --d3-model M`, seeds
1-4, CPU NORMAL on the left, real time, classic physics:

| Model | Matches won | Points (D3-CPU) | Per match | Answers used / asked | Mean latency |
|---|---:|---:|---|---:|---:|
| d3:2b | 0/4 | 8-20 | 2-5, 3-5, 1-5, 2-5 | 295/295 answered | 0.63 s |
| d3:4b | 0/4 | 6-20 | 3-5, 1-5, 1-5, 1-5 | 64/68 answered, ~none in time | 11.9 s |
| d3:9b | 0/4 | 6-20 | 3-5, 1-5, 1-5, 1-5 | 48/52 answered, ~none in time | 15.8 s |
| d3:27b | — | — | not run: 27-46 s per answer | — | — |

Re-run 2026-12-03 with the GPU otherwise idle (same seeds and settings):

| Model | Matches won | Points (D3-CPU) | Per match | Answers used / asked | Mean latency |
|---|---:|---:|---|---:|---:|
| d3:4b | 0/4 | 2-20 | 2-5, 0-5, 0-5, 0-5 | 240/244 answered, in time | 1.5 s |
| d3:9b | 0/4 | 4-20 | 1-5, 1-5, 1-5, 1-5 | 233/237 answered, in time | 2.8 s |

For reference, on the same seeds and settings:

| Right paddle | Left paddle | Points (right-left) | Per match |
|---|---|---:|---|
| CPU NORMAL | CPU NORMAL | 16-13 | 4-5, 5-3, 5-0, 2-5 |
| d3:2b | autopilot (human proxy) | 5-10 | 3-5, 2-5 (2 matches) |
| D3 OFFLINE (no server: CPU NORMAL fallback) | autopilot | 8-7 | 2 matches |

The D3 player is clearly beatable: it loses to CPU NORMAL, about as an
opponent between EASY and NORMAL. d3:2b's in-time reads are worth about a
third more points than no reads (8 against 6). The gap is small because the
2b model is right about the fifth only 60% of the time and its probabilities
are soft. With perfect reads the same executor beats the autopilot proxy 5-0
(the fake server's oracle mode), so there is room above the models measured
here.

## Known limits

* On this machine, shared with other work, only d3:2b answers in time; 4b
  and 9b answer after the ball has gone and play on the no-answer behaviour,
  and 27b takes longer than a shot (and can exceed the 30 s timeout). With
  the GPU idle, 4b (1.5 s) and 9b (2.8 s) answer in time but score fewer
  points than without answers. The size-strength progression is not visible
  here either way (see Model sizes).
* The fallback (CPU NORMAL) is stronger than the model players measured
  here, so an unreachable model makes the paddle harder to beat, not easier.
  That is the brief's choice and it is labelled on screen.
* A D3 paddle is not deterministic (answers arrive on wall-clock time), so it
  is excluded from the replay digest and from `--ai-test`; its tests check
  behaviour and bounds, not exact scores.
* Matches against real models are slow to measure (real time); the
  tournament above is four matches to 5 per model, enough to rank but not to
  give tight win rates.
* Ollama's `/v1/systemone` is a d3-specific endpoint; there is no llama.cpp
  fallback path (see Server).
* A second D3 side (D3 vs D3) works, with one worker each, but both share
  one Ollama and slow each other down.
