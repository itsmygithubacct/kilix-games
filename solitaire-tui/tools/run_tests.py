#!/usr/bin/env python3
"""Run the curses edition's unittest modules side by side.

`make test-python` used to run `python -m unittest discover` in one process,
so the slow modules (the strength gate, the greedy baselines, the random-play
invariants) ran one after another. This runs every tests/test_*.py module in
its own `python -m unittest` process, a few at a time, and prints each
module's output (slowest modules first). The tests and their assertions are the same;
only the wall time changes. Exit status is 0 only when every module passes.

  tools/run_tests.py [-j N] [module ...]     (modules default to all of tests/)

Run from the solitaire-tui directory. N defaults to SOLITAIRE_TEST_JOBS, else
min(4, CPUs).
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def modules() -> list:
    return sorted(f"tests.{p.stem}" for p in (ROOT / "tests").glob("test_*.py"))


def run(module: str) -> tuple:
    started = time.monotonic()
    env = dict(os.environ, PYTHONDONTWRITEBYTECODE="1")
    proc = subprocess.run([sys.executable, "-m", "unittest", module], cwd=ROOT, env=env,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return module, proc.returncode, proc.stdout, time.monotonic() - started


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    default = int(os.environ.get("SOLITAIRE_TEST_JOBS", "0")) or min(4, os.cpu_count() or 1)
    ap.add_argument("-j", "--jobs", type=int, default=default)
    ap.add_argument("modules", nargs="*")
    args = ap.parse_args()
    names = args.modules or modules()
    started = time.monotonic()
    failed = []
    with ThreadPoolExecutor(max(1, args.jobs)) as pool:
        # Longest first, so the slow modules do not start last.
        order = sorted(names, key=lambda m: m not in ("tests.test_policy",
                                                     "tests.test_learning_interface",
                                                     "tests.test_engine"))
        for module, code, output, seconds in pool.map(run, order):
            print(f"== {module} ({seconds:.1f}s): {'ok' if code == 0 else 'FAILED'}")
            if code != 0:
                failed.append(module)
            print(output.rstrip(), flush=True)
    print(f"== {len(names)} modules in {time.monotonic() - started:.1f}s, "
          f"{len(failed)} failed{': ' + ', '.join(failed) if failed else ''}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
