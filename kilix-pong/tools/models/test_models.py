#!/usr/bin/env python3
"""Headless helper-model matches against tools/models/fake_helper.py
(make test-models).

Each case runs `kilix-pong --match human <model> ...` (human = the autopilot
proxy) paced at eight times real time with --model-helper pointing at the
fake helper in one mode (all cases in parallel), and checks the JSON
summary: the match finishes, no tick waited on the helper, and the status
and fallback are the ones the mode calls for. Then it checks that no fake
helper process outlives its game.

No tick may take MODEL_TEST_MAX_TICK_MS (50 ms by default): far above a
real tick (well under a millisecond), far below the 1.5 s slow answer or
the hang a waiting tick would show.
"""
import json
import os
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
FAKE = os.path.join(HERE, "fake_helper.py")
BIN = sys.argv[1] if len(sys.argv) > 1 else "./kilix-pong"
MAX_TICK_MS = float(os.environ.get("MODEL_TEST_MAX_TICK_MS", "50"))
PIDS = tempfile.mkdtemp(prefix="kilix-pong-models-")
failures = 0


def run(name, model, mode, helper=FAKE, seed="3", extra_env=None):
    env = dict(os.environ, KILIX_PONG_FAKE_MODE=mode,
               KILIX_PONG_FAKE_PIDFILE=os.path.join(PIDS, name))
    env.update(extra_env or {})
    cmd = [BIN, "--match", "human", model, "normal", seed, "1", "--points", "5",
           "--d3-pace", "8", "--model-helper", helper]
    t0 = time.time()
    out = subprocess.run(cmd, capture_output=True, text=True, timeout=300, env=env)
    if out.returncode != 0:
        raise RuntimeError(f"{cmd} exited {out.returncode}: {out.stderr}")
    result = json.loads(out.stdout)
    result["wall_s"] = time.time() - t0
    return result


def check(name, ok, result):
    global failures
    r = result.get("model_right", {})
    print(f"{'PASS' if ok else 'FAIL'}: {name}  [{result['left_points']}-{result['right_points']}"
          f" status={r.get('status')} answers={r.get('answers')}/{r.get('requests')}"
          f" max_tick={result.get('max_tick_ms')}ms wall={result['wall_s']:.1f}s"
          f" err={r.get('last_error')!r}]")
    if not ok:
        failures += 1


def finished(r):
    return r["unfinished"] == 0 and r["left_wins"] + r["right_wins"] == 1


def fast(r):
    return r["max_tick_ms"] < MAX_TICK_MS


def status(r):
    return r["model_right"]["status"]


CASES = [
    ("good", "needle2", "good", FAKE),
    ("good3", "needle3", "good", FAKE),
    ("goodlfm", "lfm2", "good", FAKE),
    ("goodqwen", "qwen", "good", FAKE),
    ("garbageqwen", "qwen", "garbage", FAKE),
    ("garbage", "needle2", "garbage", FAKE),
    ("bad", "needle3", "bad", FAKE),
    ("slow", "lfm2", "slow", FAKE),
    ("hang", "needle2", "hang", FAKE),
    ("fail", "needle3", "fail", FAKE),
    ("crash", "lfm2", "crash", FAKE),
    ("absent", "needle2", "good", os.path.join(PIDS, "no-such-helper.py")),
]
with ThreadPoolExecutor(len(CASES)) as pool:
    results = dict(zip([c[0] for c in CASES],
                       pool.map(lambda c: run(c[0], c[1], c[2], c[3]), CASES)))

for name in ("good", "good3", "goodlfm", "goodqwen"):
    r = results[name]
    check(f"{r['right']} with a perfect helper: online, answers used, no tick waits",
          finished(r) and fast(r) and status(r) == "online"
          and r["model_right"]["answers"] >= 10 and r["model_right"]["failures"] == 0
          and r["right"] in ("needle2", "needle3", "lfm2", "qwen"), r)
r = results["good"]
check("a fast helper is asked more than once per ball event",
      r["model_right"]["requests"] > 40, r)
check("a perfect helper beats the autopilot proxy",
      r["right_wins"] == 1, r)
for r in (results["garbage"], results["garbageqwen"]):
  check("garbage lines: OFFLINE, CPU NORMAL takes over (scores points)",
      finished(r) and fast(r) and status(r) == "offline"
      and r["model_right"]["answers"] == 0 and r["right_points"] > 0
      and "unusable" in r["model_right"]["last_error"], r)
r = results["bad"]
check("BAD answers: OFFLINE with the model's reason, fallback plays",
      finished(r) and fast(r) and status(r) == "offline" and r["right_points"] > 0
      and "no tool call" in r["model_right"]["last_error"], r)
r = results["slow"]
check("slow (1.5 s): ticks never wait; answers still arrive",
      finished(r) and fast(r) and status(r) == "online" and r["model_right"]["answers"] >= 3, r)
r = results["hang"]
check("hang: never answers; ticks do not wait and the match finishes",
      finished(r) and fast(r) and r["model_right"]["answers"] == 0, r)
r = results["fail"]
check("helper cannot load: OFFLINE with its reason, fallback wins points",
      finished(r) and fast(r) and status(r) == "offline" and r["right_points"] > 0
      and "not installed" in r["model_right"]["last_error"], r)
r = results["crash"]
check("helper dies: OFFLINE, fallback plays",
      finished(r) and fast(r) and status(r) == "offline" and r["right_points"] > 0
      and "exited" in r["model_right"]["last_error"], r)
r = results["absent"]
check("helper missing: OFFLINE before any process, fallback plays",
      finished(r) and fast(r) and status(r) == "offline" and r["right_points"] > 0
      and "not found" in r["model_right"]["last_error"], r)

# No fake helper may outlive its game.
time.sleep(0.3)
alive = []
for name in os.listdir(PIDS):
    try:
        with open(os.path.join(PIDS, name), encoding="ascii") as handle:
            pid = int(handle.read())
        os.kill(pid, 0)
        alive.append(name)
    except (ValueError, ProcessLookupError):
        pass
    finally:
        os.unlink(os.path.join(PIDS, name))
os.rmdir(PIDS)
check("every helper process is gone after its match", not alive,
      {"left_points": 0, "right_points": 0, "wall_s": 0.0, "alive": alive})

out = subprocess.run([BIN, "--match", "human", "needle4", "normal", "1", "1"],
                     capture_output=True, text=True)
check("an unknown model controller is refused before play", out.returncode == 2,
      {"left_points": 0, "right_points": 0, "wall_s": 0.0})

print(f"test-models: {failures} failure(s)")
sys.exit(1 if failures else 0)
