#!/usr/bin/env python3
"""Measure the helper models on random inbound shots, as the game asks them.

    python3 tools/models/probe_models.py [--shots 40] [--seed 5] needle2 needle3 lfm2

For each model it starts tools/models/kilix_pong_models.py --probe once,
sends the same random shots in two wordings, and prints one JSON line per
model and wording:

  stated    what the game sends: the arrival point is given
            ("The ball will arrive at your edge 72% down. ...")
  geometry  what the d3 player reads instead: position, direction, the
            free-flight crossing and the number of wall bounces; the model
            has to fold the path at the walls itself

Reported: usable answers (one well-formed move_paddle call), right fifth of
the edge, aim away from the opponent (up when the opponent is below the
middle, down when above), and latency (median, p90, max) per question, plus
the load time. Chance is 20% for the fifth and about 33% for the aim.
"""
from __future__ import annotations

import argparse
import json
import os
import random
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
H = 180.0        # LOGICAL_H
W = 320.0        # LOGICAL_W


def shot(rng: random.Random) -> dict:
    across = rng.uniform(0.1, 0.9)
    y = rng.uniform(5, H - 5)
    slope = rng.uniform(-1.4, 1.4)                 # vy / vx
    unfolded = y + slope * (1 - across) * (W - 20)
    arrive, bounces = unfolded, 0
    while not 0 <= arrive <= H:
        arrive = -arrive if arrive < 0 else 2 * H - arrive
        bounces += 1
    opponent = rng.uniform(15, H - 15)
    return {"across": across, "y": y, "slope": slope, "unfolded": unfolded,
            "arrive": arrive, "bounces": bounces, "opponent": opponent,
            "fifth": min(4, int(arrive / H * 5)),
            "aim": "up" if opponent > H / 2 else "down"}


def opponent_words(opponent: float) -> str:
    """The opponent's place in words, as game_model_state_text() says it."""
    if opponent < H / 3:
        return "near the top"
    return "in the middle" if opponent < 2 * H / 3 else "near the bottom"


def stated(s: dict) -> str:
    return (f"Pong. The ball will arrive at your edge {100 * s['arrive'] / H:.0f}% down. "
            f"The opponent paddle is {opponent_words(s['opponent'])}. Move the paddle.")


def geometry(s: dict) -> str:
    return (f"Pong. The ball is {100 * s['y'] / H:.0f}% down, travelling "
            f"{'downward' if s['slope'] > 0 else 'upward'}. If there were no walls it would "
            f"reach your edge at {100 * s['unfolded'] / H:.0f}% down; it will bounce off a "
            f"wall {s['bounces']} times first, and each bounce reflects it. The opponent paddle "
            f"is {opponent_words(s['opponent'])}. Move the paddle to where the ball "
            f"really arrives.")


def percentile(values: list[float], q: float) -> float:
    ordered = sorted(values)
    return ordered[min(len(ordered) - 1, int(q * len(ordered)))] if ordered else 0.0


def probe(backend: str, shots: list[dict], helper: str) -> list[dict]:
    process = subprocess.Popen([sys.executable, "-I", "-B", helper, "--backend", backend,
                                "--probe"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               text=True)
    ready = process.stdout.readline().split()
    if not ready or ready[0] != "READY":
        process.kill()
        return [{"model": backend, "error": " ".join(ready) or "no answer"}]
    results = []
    for name, wording in (("stated", stated), ("geometry", geometry)):
        usable = fifth = aim = 0
        latencies = []
        reasons: dict[str, int] = {}
        for index, s in enumerate(shots):
            process.stdin.write(f"ASK {index} {wording(s)}\n")
            process.stdin.flush()
            parts = process.stdout.readline().split()
            if not parts:
                results.append({"model": backend, "error": "helper exited"})
                return results
            latencies.append(float(parts[-1]))
            if parts[0] == "ANS":
                usable += 1
                fifth += min(4, int(parts[2]) * 5 // 100) == s["fifth"]
                aim += parts[3] == s["aim"]
            else:
                reason = " ".join(parts[2:-1])
                reasons[reason] = reasons.get(reason, 0) + 1
        n = len(shots)
        results.append({"model": backend, "wording": name, "shots": n,
                        "load_s": float(ready[2]), "usable": usable / n,
                        "right_fifth": fifth / n, "aim_away": aim / n,
                        "p50_s": round(percentile(latencies, 0.5), 3),
                        "p90_s": round(percentile(latencies, 0.9), 3),
                        "max_s": round(max(latencies), 3), "unusable": reasons})
    process.stdin.close()
    process.wait(timeout=10)
    return results


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("models", nargs="+", choices=["needle2", "needle3", "lfm2", "qwen"])
    parser.add_argument("--shots", type=int, default=40)
    parser.add_argument("--seed", type=int, default=5)
    parser.add_argument("--helper", default=os.path.join(HERE, "kilix_pong_models.py"))
    args = parser.parse_args()
    rng = random.Random(args.seed)
    shots = [shot(rng) for _ in range(args.shots)]
    for backend in args.models:
        for line in probe(backend, shots, args.helper):
            print(json.dumps(line), flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
