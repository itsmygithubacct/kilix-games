#!/usr/bin/env python3
"""A stand-in for kilix_pong_models.py in tests: the same line protocol, no
model. The mode comes from KILIX_PONG_FAKE_<BACKEND> (e.g.
KILIX_PONG_FAKE_NEEDLE3), else KILIX_PONG_FAKE_MODE, else "good":

  good     answers at once with the stated arrival point and the aim away
           from the opponent (a perfect reader)
  garbage  answers with malformed lines (rotating through several kinds)
  bad      answers "BAD <seq> ..." (the model said something unusable)
  slow     like good, after KILIX_PONG_FAKE_DELAY seconds (default 1.5)
  hang     says READY, then never answers
  noready  never says READY
  fail     says "FAIL ..." and exits (model files missing)
  crash    says READY, then exits at the first question

KILIX_PONG_FAKE_PIDFILE, if set, names a file prefix: this process id is
written to <prefix>.<backend>.
"""
import os
import re
import sys
import time


def main() -> int:
    backend = sys.argv[2] if len(sys.argv) > 2 and sys.argv[1] == "--backend" else "?"
    mode = os.environ.get(f"KILIX_PONG_FAKE_{backend.upper()}") or \
        os.environ.get("KILIX_PONG_FAKE_MODE") or "good"
    delay = float(os.environ.get("KILIX_PONG_FAKE_DELAY", "1.5"))
    pidfile = os.environ.get("KILIX_PONG_FAKE_PIDFILE")
    if pidfile:
        with open(f"{pidfile}.{backend}", "w", encoding="ascii") as handle:
            handle.write(f"{os.getpid()}\n")
    out = sys.stdout

    def say(text: str) -> None:
        out.write(text + "\n")
        out.flush()

    if mode == "fail":
        say("FAIL fake model not installed")
        return 1
    if mode == "noready":
        for _ in sys.stdin:
            pass
        return 0
    say(f"READY {backend}")
    garbage = ["ANS {seq} 150 up", "ANS {seq} 40 sideways", "ANS {seq} -5 down",
               "hello", "ANS {seq} 40", "ANS {seq} 40 up extra", "ANS {seq} 4O up"]
    count = 0
    for line in sys.stdin:
        match = re.match(r"ASK (\d+) (.*)", line.rstrip("\n"))
        if not match:
            continue
        seq, text = match.group(1), match.group(2)
        if mode == "crash":
            return 3
        if mode == "hang":
            continue
        if mode == "garbage":
            say(garbage[count % len(garbage)].format(seq=seq))
            count += 1
            continue
        if mode == "bad":
            say(f"BAD {seq} no tool call")
            continue
        if mode == "slow":
            time.sleep(delay)
        arrive = re.search(r"arrive at your edge (\d+)% down", text)
        opponent = re.search(r"opponent paddle is (near the top|in the middle|near the bottom)",
                             text)
        if not arrive:
            say(f"BAD {seq} no arrival in the question")
            continue
        aim = "up" if opponent and opponent.group(1) == "near the bottom" else "down"
        say(f"ANS {seq} {min(100, int(arrive.group(1)))} {aim}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
