#!/usr/bin/env python3
"""A stand-in for Ollama's POST /v1/systemone, for testing the D3 player.

Modes:
  oracle   reads the state text and answers the true arrival bin (0.8) and
           the side away from the opponent; a perfect-reading model
  flat     uniform probabilities: a model that knows nothing
  garbage  200 OK with a body that is not an answer
  error    HTTP 500
  slow     oracle answers after --delay seconds
  hang     accepts the request and never answers

Run alone:  fake_systemone.py MODE [--port N] [--delay S]
"""
import argparse
import json
import re
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

BINS = ["top", "upper", "middle", "lower", "bottom"]


def fold_percent(unfolded):
    """Reflects an unbounded height (percent) into 0..100."""
    t = unfolded % 200.0
    return 200.0 - t if t > 100.0 else t


def oracle_answer(state):
    arrive = {k: 0.05 for k in BINS}
    aim = {"up": 0.2, "straight": 0.2, "down": 0.2}
    m = re.search(r"reach your edge at (-?\d+)% down", state)
    if m:
        y = fold_percent(float(m.group(1)))
        arrive[BINS[min(4, int(y // 20))]] = 0.8
    o = re.search(r"Opponent paddle centre is (\d+)% down", state)
    if o:
        aim["up" if float(o.group(1)) > 50 else "down"] = 0.6
    return arrive, aim


def answers(arrive, aim):
    def q(p):
        return {"type": "choice", "choice": max(p, key=p.get), "probabilities": p,
                "confidence": 0.5}
    return {"model": "fake", "answers": {"arrive": q(arrive), "aim": q(aim)},
            "usage": {"input_tokens": 1, "output_tokens": 0}}


class Handler(BaseHTTPRequestHandler):
    mode = "oracle"
    delay = 0.0
    requests = 0
    lock = threading.Lock()

    def log_message(self, *args):
        pass

    def do_POST(self):
        with Handler.lock:
            Handler.requests += 1
        length = int(self.headers.get("Content-Length", "0"))
        try:
            body = json.loads(self.rfile.read(length))
            state = body["state"]
            assert set(body["questions"]) == {"arrive", "aim"}
        except Exception:
            self.send_error(400)
            return
        mode = self.mode
        if mode == "hang":
            time.sleep(3600)
            return
        if mode == "error":
            self.send_error(500)
            return
        if mode == "slow":
            time.sleep(self.delay)
        if mode == "garbage":
            payload = b'{"answers":{"arrive":"somewhere"}}'
        elif mode == "flat":
            payload = json.dumps(answers({k: 0.2 for k in BINS},
                                         {"up": 1 / 3, "straight": 1 / 3, "down": 1 / 3})).encode()
        else:
            payload = json.dumps(answers(*oracle_answer(state))).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)


class QuietServer(ThreadingHTTPServer):
    daemon_threads = True

    def handle_error(self, request, client_address):
        pass   # the game hanging up on a slow answer is expected


def start(mode, delay=0.0, port=0):
    """Starts a server in `mode` on a background thread; returns it."""
    handler = type("Handler_" + mode, (Handler,), {"mode": mode, "delay": delay})
    server = QuietServer(("127.0.0.1", port), handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("mode", choices=["oracle", "flat", "garbage", "error", "slow", "hang"])
    ap.add_argument("--port", type=int, default=11435)
    ap.add_argument("--delay", type=float, default=2.0)
    a = ap.parse_args()
    s = start(a.mode, a.delay, a.port)
    print(f"fake systemone ({a.mode}) on http://127.0.0.1:{s.server_address[1]}", flush=True)
    try:
        while True:
            time.sleep(3600)
    except KeyboardInterrupt:
        pass
