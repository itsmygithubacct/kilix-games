#!/usr/bin/env python3
"""Latency and reading accuracy of the d3 models on the game's own question.

Sends N random inbound-shot states, worded exactly as game_d3_state_text()
words them and asked with the questions d3.c asks, to a live server, and
reports: arrive-bin accuracy (argmax == true bin), the mean distance between
the executor's sharpened target and the true arrival (logical units; the
paddle is 30 tall), aim accuracy (away from the opponent), and latency.

  probe_models.py d3:2b d3:4b [--n 30] [--url http://127.0.0.1:11434]
"""
import argparse
import json
import random
import time
import urllib.request

W, H, R = 320.0, 180.0, 2.0
FACE = W - 10 - 4 - R
BINS = ["top", "upper", "middle", "lower", "bottom"]
QUESTIONS = {
    "arrive": {"type": "choice", "instructions": "Where along your edge will the ball arrive? "
               "Take the wall bounces into account.",
               "criteria": {"top": "0-20% down", "upper": "20-40% down", "middle": "40-60% down",
                            "lower": "60-80% down", "bottom": "80-100% down"}},
    "aim": {"type": "choice", "instructions": "Which way should you send the return so the "
            "opponent paddle has furthest to travel?",
            "criteria": {"up": "send it toward the top wall", "straight": "send it straight back",
                         "down": "send it toward the bottom wall"}},
}


def fold(y):
    lo, span = R, H - 2 * R
    period = 2 * span
    t = (y - lo) % period
    bounces = int(abs((y - lo) // span))
    return lo + (period - t if t > span else t), bounces


def state_text(x, y, vx, vy, own, opp):
    t = (FACE - x) / vx
    unfolded = y + vy * t
    cross, b = fold(unfolded)
    s = ("Table tennis video game seen from above. You control the RIGHT paddle; the "
         "opponent is the LEFT paddle. The ball is coming toward you. "
         f"Ball: {100 * x / W:.0f}% of the way across the table toward you, {100 * y / H:.0f}% "
         f"down from the top wall, travelling {'downward' if vy > 0 else 'upward'}; for every 10% "
         f"it travels across it moves {abs(vy / vx) * 10 * W / H:.0f}% vertically. Walls reflect "
         f"it. If there were no walls it would reach your edge at {100 * unfolded / H:.0f}% down; "
         f"it will bounce off a wall {b} time{'' if b == 1 else 's'} first. "
         f"Your paddle centre is {100 * own / H:.0f}% down. Opponent paddle centre is "
         f"{100 * opp / H:.0f}% down.")
    return s, cross


def ask(url, model, state):
    body = json.dumps({"model": model, "state": state, "questions": QUESTIONS}).encode()
    request = urllib.request.Request(url + "/v1/systemone", body,
                                     {"Content-Type": "application/json"})
    t0 = time.time()
    with urllib.request.urlopen(request, timeout=600) as response:
        answer = json.load(response)
    return answer["answers"], time.time() - t0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("models", nargs="+")
    ap.add_argument("--n", type=int, default=30)
    ap.add_argument("--url", default="http://127.0.0.1:11434")
    a = ap.parse_args()
    for model in a.models:
        ask(a.url, model, "warm up")           # load the model; not timed
        rng = random.Random(7)
        hits = aims = 0
        err = 0.0
        lat = []
        for _ in range(a.n):
            x = rng.uniform(100, 200)
            y = rng.uniform(10, 170)
            speed = rng.uniform(110, 300)
            vy = rng.uniform(-0.7, 0.7)
            vx = (1 - vy * vy) ** 0.5
            opp = rng.uniform(20, 160)
            state, cross = state_text(x, y, vx * speed, vy * speed, 90.0, opp)
            ans, dt = ask(a.url, model, state)
            lat.append(dt)
            p = ans["arrive"]["probabilities"]
            w = {k: p[k] ** 4 for k in BINS}
            target = sum(w[k] * (BINS.index(k) + 0.5) / 5 for k in BINS) / sum(w.values()) * H
            err += abs(target - cross)
            hits += BINS.index(max(p, key=p.get)) == min(4, int(cross / H * 5))
            aims += max(ans["aim"]["probabilities"], key=ans["aim"]["probabilities"].get) == \
                ("up" if opp > H / 2 else "down")
        lat.sort()
        print(json.dumps({"model": model, "n": a.n, "bin_accuracy": round(hits / a.n, 2),
                          "mean_target_error": round(err / a.n, 1),
                          "aim_accuracy": round(aims / a.n, 2),
                          "latency_s": {"min": round(lat[0], 2), "median": round(lat[len(lat) // 2], 2),
                                        "p90": round(lat[int(len(lat) * 0.9)], 2),
                                        "max": round(lat[-1], 2)}}), flush=True)


if __name__ == "__main__":
    main()
