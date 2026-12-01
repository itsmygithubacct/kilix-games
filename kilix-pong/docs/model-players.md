# Model players: Needle 2, Needle 3 and LFM2

Besides D3 ([`d3-player.md`](d3-player.md)), three small local models can
play either paddle. They are the command models kilix-needle installs for
Kilix:

| Controller | Model | Runtime | Where it runs |
|---|---|---|---|
| `needle2` | Needle 2 (Cactus Compute, 45M parameters, base weights) | `libneedle.so` from the `cactus_needle` wheel, through ctypes | CPU, ~35 MB |
| `needle3` | Needle 3, kilix-commands tune | `libneedle3-cached.so` + `weights.cact`, through ctypes | CPU (x86-64-v3) |
| `lfm2` | LFM2, kilix-commands tune (`model.gguf`, 1.2 GB) | its bundled `llama-server`, on loopback | CPU only |

```sh
kilix-pong --left human --right needle3
kilix-pong --match cpu needle2 normal 1 4 --points 5   # headless, real time
```

They appear in the paddle cycle on the main menu after D3 (HUMAN, CPU,
NEURAL, D3, NEEDLE2, NEEDLE3, LFM2) and are remembered with the other
settings. The models are used where kilix-needle installed them,
`$KILIX_PONG_MODEL_ASSETS` (default
`~/.local/gpu_terminal/kilix/data/desktop-apps/assets`). They are never
copied, and the game ships none of their files. Their licences are the ones
accepted when kilix-needle installed them.

## One decision interface

All model players, D3 included, go through the same path in the game: one
worker thread per side with a one-slot mailbox (latest question wins), an
answer tagged with the shot it belongs to, and the same executor
(`update_d3()` in `src/game.c`). The executor moves to the answered
arrival point, offset by the aim, and tracks the ball itself in the last
0.2 s. Only the transport and the question differ:

| | D3 | Needle 2 / Needle 3 / LFM2 |
|---|---|---|
| transport | HTTP to Ollama `/v1/systemone` | a helper process over a socketpair |
| what the model gives | a probability per fifth of the edge, and per aim | one tool call `move_paddle(percent, aim)` |
| what the executor gets | a sharpened expected height from the five bins | the height itself (`percent` of the edge) |
| when it is asked | at each ball event | at each ball event, and again every 0.4 s while the shot comes |

The brief suggested fifth + aim. For these models a percentage is better,
and the measurements show it. A tool-calling model copies a number it is
given far more reliably than it picks a matching word from an enum: Needle 2
named the right fifth with an enum `zone` argument 7 times in 30, and with
an integer `percent` 26 times. A percentage is also finer than a fifth. The
answer still records its fifth, so the fifth accuracy can be compared with
D3's.

### Why the arrival point is stated

The D3 player is told the ball's position, direction, free-flight crossing
and number of wall bounces, and has to fold the path at the walls itself.
`tools/models/probe_models.py` asked all three models both ways on the same
30 random shots:

| Model | "geometry" (fold it yourself): usable / right fifth | "stated" (arrival given): usable / right fifth |
|---|---|---|
| Needle 2 | 0% / 0% (2-5 calls or truncated) | 100% / 93% |
| Needle 3 | 0% / 0% (no call: "no available action") | 100% / 93% |
| LFM2 | 100% / 23% (chance is 20%) | 100% / 93% |

None of them can do the reflection, so the game does it. What the model
does is read the arrival point, turn it into a tool call, and choose the
aim, all within the time the shot allows. That is honestly what these
models can do here. A paddle that misreads, answers late or not at all is
visibly weaker (see the tournament).

### The state text

Written by `game_model_state_text()`:

> Pong. The ball will arrive at your edge 72% down. The opponent paddle is
> near the bottom. Move the paddle.

The opponent's place is given in words (near the top / in the middle / near
the bottom). With two percentages in the text both Needles often answered
with the opponent's number. With words they took the right one: Needle 2's
right-fifth rate went from 13-67% (depending on the tool description) to 93%.

### The tool

```json
{"name": "move_paddle", "description": "Move the pong paddle to where the ball arrives.",
 "parameters": {"type": "object", "properties": {
   "percent": {"type": "integer", "description": "How far down the edge the ball arrives, 0 to 100."},
   "aim": {"type": "string", "description": "Return direction.", "enum": ["up", "straight", "down"]}},
  "required": ["percent", "aim"]}}
```

A longer aim description ("up when the opponent is near the bottom, ...")
did not raise the aim rate and cost Needle 2 its arrival reads. The aim is
left as the models choose it, which is close to chance.

## Strict parsing

The helper accepts exactly one call to `move_paddle` with exactly the
arguments `percent` (a JSON/Python integer 0-100, not a string or float) and
`aim` (one of the three words), and nothing after it:

* Needle 2: the library's JSON reply must have `success: true`.
* Needle 3: one `<tool_call>[...]</tool_call>` block, a normal stop (not out
  of tokens), nothing after the block.
* LFM2: the completion must be one Python-style call list
  `[move_paddle(percent=72, aim='down')]`, parsed with `ast` and literals
  only. The server leaves the `<|tool_call_start|>` markers out of the text,
  and they are stripped if present.

Anything else is a `BAD` line, and the game counts it as an unusable answer.
The game checks the `ANS` line again: the sequence number of the question
it sent, plain digits 0-100 with no sign or leading zero, a lower-case aim,
no extra fields. The model's text never reaches the game.

## The helper process

`tools/models/kilix_pong_models.py` (installed as
`share/kilix-pong/models/kilix_pong_models.py`; `--model-helper` or
`KILIX_PONG_MODEL_HELPER` to override) is started by the side's worker
thread on its first question, with `python3 -I -B` (`KILIX_PONG_PYTHON` to
override), in its own process group, with stderr to /dev/null:

```
helper -> game   READY <backend>        once the model is loaded
                 FAIL <reason>          cannot load; it exits
game -> helper   ASK <seq> <state text>
helper -> game   ANS <seq> <percent> <up|straight|down>
                 BAD <seq> <reason>
```

* It stays up for the whole session, across matches. A different model on
  the same side replaces it.
* Needle 2's `libneedle.so` is read from the wheel into a memfd and loaded
  from there. Nothing is unpacked to disk.
* LFM2's helper starts the bundled `llama-server` on 127.0.0.1 with a free
  port and a random API key, CPU only (`--device none --gpu-layers 0`,
  2048-token context). The server gets `PR_SET_PDEATHSIG` so it cannot
  outlive the helper.
* The helper itself has `PR_SET_PDEATHSIG` and exits when its socket closes.
  On exit the game closes the socket, sends SIGTERM, and sends SIGKILL after
  150 ms. `--model-test` and `test_models.py` check that no helper process
  outlives its game.
* The game thread never touches the process. The worker waits in 100 ms
  `poll()` slices: up to 90 s for READY (a model load on a busy machine) and
  30 s for an answer.

## Offline

The side shows `NEEDLE2 OFFLINE` (`NEEDLE3`, `LFM2` likewise) and plays as
CPU NORMAL when:

* the helper is not found, Python cannot start it, or it says `FAIL` (model
  files missing, Needle 3 on a CPU without x86-64-v3, the LFM2 server will
  not start). The reason is in `--match`'s `last_error`;
* the helper exits, or does not answer within 30 s (it is then killed);
* two answers in a row are unusable.

While offline the worker keeps the newest question and tries again: after
10 s if the helper failed, after 3 s if the answers were unusable. The
first good answer brings the model back. On the main menu, a model side
whose helper or model files are missing replaces the key hint with e.g.
`LFM2: MODEL NOT INSTALLED - PLAYS AS CPU NORMAL`. That check only looks
for files; the game never loads a model just to draw the menu.

## Measurements

Machine: 12 CPU cores shared with other work (load average 8-13 during
these runs), all three models on the CPU. `probe_models.py`, 30 random
inbound shots, the "stated" text, one question at a time:

| Model | Load | Usable answers | Right fifth | Aim away from opponent | Latency median / 90th pct / max |
|---|---:|---:|---:|---:|---|
| Needle 2 | 0.3 s | 100% | 93% | 53% | 0.29 / 0.62 / 0.74 s |
| Needle 3 | 0.9 s | 100% | 93% | 53% | 1.65 / 1.71 / 1.79 s |
| LFM2 | 0.5 s (server up) | 100% | 93% | 47% | 2.89 / 3.22 / 3.30 s |

Earlier runs of the same probe on less loaded moments gave Needle 2 about
0.2-0.35 s and LFM2 about 3.2 s, so the spread is mostly the machine. Aim is near chance for all
three (an "always down" player scores about 50% on this measure).

## Tournament

`kilix-pong --match LEFT MODEL normal SEED 1 --points 5`, seeds 1-4, the
model on the right, real time, classic physics. To save wall time some
groups ran at the same moment on the same CPU (the two Needles together,
then LFM2 alongside them). The latencies below were measured in play and
include that contention.

Against CPU NORMAL (left):

| Model | Matches won | Points (model-CPU) | Per match | Answers / questions | Mean latency in play |
|---|---:|---:|---|---:|---:|
| Needle 2 | 4/4 | 20-11 | 5-4, 5-3, 5-3, 5-1 | 1235/1236 | 0.45-0.87 s |
| Needle 3 | 0/4 | 8-20 | 2-5, 1-5, 4-5, 1-5 | 372/376 | 2.0 s (5.7 s in one match) |
| LFM2 | 0/4 | 6-20 | 3-5, 1-5, 1-5, 1-5 | 202/206 | 3.4-4.4 s |

Against d3:2b (left, Ollama on the GPU):

| Model | Matches won | Points (model-d3:2b) | Per match | Mean latency, model / d3:2b |
|---|---:|---:|---|---|
| Needle 2 | 4/4 | 20-2 | 5-0, 5-1, 5-0, 5-1 | 1.1-1.3 s / 1.1-2.2 s |
| Needle 3 | 4/4 | 20-13 | 5-3, 5-3, 5-3, 5-4 | 3.2-5.8 s / 1.1-1.9 s |
| LFM2 | 2/4 | 18-13 | 4-5, 5-2, 5-1, 4-5 | 3.3-4.2 s / 1.2-2.1 s |

For reference (from [`d3-player.md`](d3-player.md)): CPU NORMAL against
itself was 16-13 on these seeds, and d3:2b lost 8-20 to CPU NORMAL.

What decides it is speed. Every model reads the stated arrival correctly
about 93% of the time, so the difference is whether the answer comes while
it can still help:

* Needle 2 answers in well under a second, is asked again every 0.4 s, and
  is nearly always in place before its own late look. It beats CPU NORMAL
  and d3:2b. It is the strongest of the three, and stronger than the CPU
  NORMAL fallback.
* Needle 3 takes about 2 s. That is in time for slow shots and too late for
  fast ones. It loses to CPU NORMAL but beats d3:2b, whose own reads are
  only 60% right.
* LFM2 takes 3-4 s on the CPU. It usually has only its serve answer, and
  plays the rest on the no-answer behaviour. It loses to CPU NORMAL and
  splits with d3:2b.
* In one LFM2 match one answer took over 30 s while three model processes
  shared the CPU. The helper was killed and restarted, and the side came
  back online by itself.

The tournament is small (4 matches to 5 per pairing, real time). It ranks
the players but does not give tight win rates. Needle 2's strength comes
from being given the arrival point. The model itself only transcribes it,
which is why its paddle is strong.

## Tests

* `kilix-pong --model-test` (in `make test` and `make sanitize`): the
  answer-line parser (good lines, the ends of the edge, and 14 kinds of bad
  line), the state text, names, that the remembered setup keeps model
  players (in a scratch data home), and, with the fake helper, that 150
  ticks against a helper that never answers stay fast, that a helper that
  cannot load is `NEEDLE2 OFFLINE` with its reason, and that shutdown
  returns promptly and the helper process is gone.
* `tools/models/test_models.py` (in `make test`, or `make test-models`):
  ten headless matches at 8x real time against `tools/models/fake_helper.py`
  in parallel: a perfect helper for each of the three controllers, garbage
  lines, BAD answers, a slow (1.5 s) helper, a hanging one, one that cannot
  load, one that crashes, and a missing helper. Each must finish with no
  tick over 50 ms and with the status and fallback its mode calls for. Then
  no helper process may be left. `--rules-test` checks the menu cycle and
  the CLI names.
* `tools/models/probe_models.py` produced the measurements above.

## Known limits

* The models read a stated arrival point. They do not read the shot the way
  d3 does, because none of them could (see above).
* The aim is near chance for all three.
* LFM2 takes about 3 s, longer than many shots. Its answer to the serve
  arrives in time, but returns near the speed cap are over before it
  answers, and the paddle plays its no-answer behaviour.
* The models run on the CPU next to the game. LFM2's server uses all cores
  while it thinks; the game's frame time is unaffected (the tick is well
  under 1 ms), but a busy machine slows the model.
* Play with a model side is wall-clock driven and not deterministic. It
  stays out of the digest and `--ai-test`, like D3.
* The Needle 3 runtime needs an x86-64-v3 CPU. Elsewhere it is offline with
  that reason.

## Qwen 3.5 0.8B through llama.cpp

`--right qwen` (menu: QWEN) plays the stock Qwen 3.5 0.8B GGUF on llama.cpp's
`llama-server`, CPU only, on loopback with an API key, thinking off. The
helper takes the GGUF from `KILIX_PONG_QWEN_GGUF`, else the file behind
Ollama's `qwen3.5:0.8b` (`ollama show --modelfile`), and runs it with LFM2's
bundled llama-server, else Ollama's, else one on PATH. The tool is given in
the chat template (`tool_choice: required`) and llama-server parses the call,
so the same `move_paddle(percent, aim)` check applies.

Measured with `probe_models.py qwen lfm2 --shots 30` (same machine, busy CPU):

| Model | Wording | Usable | Right fifth | Aim away | Latency median / 90th pct / max |
|---|---|---:|---:|---:|---|
| Qwen 0.8B | stated | 100% | 93% | 53% | 2.6 / 3.3 / 5.0 s |
| Qwen 0.8B | geometry | 87% | 67% | 47% | 2.7 / 3.6 / 4.0 s |
| LFM2 | stated | 100% | 93% | 47% | 3.2 / 3.7 / 3.8 s |
| LFM2 | geometry | 100% | 23% | 37% | 4.4 / 6.1 / 6.7 s |

Qwen is the only model here that folds the wall bounces at all from the
geometry wording (67% against LFM2's 23% and the Needles' 0%), but the game
still states the arrival point, where it matches the others. Against CPU
NORMAL (`--match cpu qwen normal SEED 1 --points 5`, seeds 1-4): 1/4 matches,
12-17 in points; like LFM2 it is too slow for fast returns.

