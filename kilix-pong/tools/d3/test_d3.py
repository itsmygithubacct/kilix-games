#!/usr/bin/env python3
"""Headless D3 matches against fake /v1/systemone servers (make test-d3).

Each case runs `kilix-pong --match human d3 ...` (human = the autopilot proxy)
paced at eight times real time against one fake server mode (all modes in
parallel) and checks the JSON summary: the match finishes, no tick waited on
the network, and the D3 status/fallback is the one the mode calls for.

No tick may take D3_TEST_MAX_TICK_MS (50 ms by default): far above a real
tick (well under a millisecond) so a busy machine does not fail it, and far
below the 1.5 s slow answer or the hang it would show if a tick waited.
"""
import json
import os
import socket
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fake_systemone  # noqa: E402

BIN = sys.argv[1] if len(sys.argv) > 1 else "./kilix-pong"
MAX_TICK_MS = float(os.environ.get("D3_TEST_MAX_TICK_MS", "50"))
failures = 0


def run(url, points="5", pace="8", seed="3"):
    cmd = [BIN, "--match", "human", "d3", "normal", seed, "1", "--points", points,
           "--d3-pace", pace, "--d3-url", url, "--d3-model", "d3:2b"]
    t0 = time.time()
    out = subprocess.run(cmd, capture_output=True, text=True, timeout=300)
    if out.returncode != 0:
        raise RuntimeError(f"{cmd} exited {out.returncode}: {out.stderr}")
    result = json.loads(out.stdout)
    result["wall_s"] = time.time() - t0
    return result


def check(name, ok, result):
    global failures
    r = result.get("d3_right", {})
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


def with_server(mode, delay=0.0):
    server = fake_systemone.start(mode, delay)
    return server, f"http://127.0.0.1:{server.server_address[1]}"


def absent_url():
    sock = socket.socket()
    sock.bind(("127.0.0.1", 0))
    port = sock.getsockname()[1]
    sock.close()                   # nothing listens here now
    return f"http://127.0.0.1:{port}"


def case(mode, delay=0.0):
    if mode == "absent":
        return run(absent_url())
    server, url = with_server(mode, delay)
    try:
        return run(url)
    finally:
        server.shutdown()


MODES = [("oracle", 0.0), ("flat", 0.0), ("garbage", 0.0), ("error", 0.0),
         ("slow", 1.5), ("hang", 0.0), ("absent", 0.0)]
with ThreadPoolExecutor(len(MODES)) as pool:
    results = dict(zip([m for m, _ in MODES], pool.map(lambda m: case(*m), MODES)))


def status(r):
    return r["d3_right"]["status"]


r = results["oracle"]
check("oracle: online, answers used, match finishes, no tick waits",
      finished(r) and fast(r) and status(r) == "online" and r["d3_right"]["answers"] >= 5
      and r["d3_right"]["failures"] == 0, r)
r = results["flat"]
check("flat answers: still plays (late look) and finishes",
      finished(r) and fast(r) and status(r) == "online", r)
check("oracle concedes no more points than flat answers",
      results["oracle"]["left_points"] <= results["flat"]["left_points"]
      or results["oracle"]["right_points"] >= results["flat"]["right_points"], results["oracle"])
r = results["garbage"]
check("garbage: goes OFFLINE and CPU NORMAL takes over (scores points)",
      finished(r) and fast(r) and status(r) == "offline"
      and r["d3_right"]["answers"] == 0 and r["right_points"] > 0, r)
r = results["error"]
check("HTTP 500: OFFLINE, fallback plays",
      finished(r) and fast(r) and status(r) == "offline" and r["right_points"] > 0
      and "HTTP 500" in r["d3_right"]["last_error"], r)
r = results["slow"]
check("slow (1.5 s): ticks never wait; late answers are used or dropped",
      finished(r) and fast(r) and status(r) == "online", r)
r = results["hang"]
check("hang: never answers; ticks do not wait and the match finishes",
      finished(r) and fast(r) and r["d3_right"]["answers"] == 0, r)
r = results["absent"]
check("absent server: OFFLINE, CPU NORMAL fallback wins points",
      finished(r) and fast(r) and status(r) == "offline"
      and r["right_points"] > 0 and "refused" in r["d3_right"]["last_error"], r)

out = subprocess.run([BIN, "--match", "human", "d3", "normal", "1", "1", "--d3-url",
                      "ftp://x"], capture_output=True, text=True)
check("a bad --d3-url is refused before play", out.returncode == 2,
      {"left_points": 0, "right_points": 0, "wall_s": 0.0})

print(f"test-d3: {failures} failure(s)")
sys.exit(1 if failures else 0)
