#!/usr/bin/env python3
"""Live-frame capture for the graphical edition (optional; not run by `make test`).

Starts ./tictactoe-gfx on a pseudo-terminal that reports a pixel size, plays
the terminal's side of shared-memory frame transfer (as tests/pty_check_gfx.py
does), feeds it a script of key presses and waits, and saves the frame on
screen at each `shot` step as a PNG. Where --render-test draws screens from
prepared state, this sees exactly what the running game sends, after real
input, timing and resizes.

    tests/capture_frames.py [--out DIR] [--cells 100x30] [--pixels 1000x720]
                            [--script STEPS]

STEPS is a comma-separated list:
    wait:SECONDS   keep serving frames for that long
    shot:NAME      save the newest frame as DIR/NN_NAME.png (first waiting, up
                   to 10 s, for frames drawn after the last key)
    key:NAME       press a key: enter, esc, up, down, left, right, space,
                   tab, backspace, or a single character (key:5, key:q)
The script starts once the first frame arrives; the game is ended with
SIGTERM afterwards.

The default script captures the title, the new-game screen, a squares match
after the two-digit entry of a cell, and the pause menu.

It needs /dev/shm (shared-memory frames) and Pillow for writing PNGs; without
either it prints SKIP and exits 0. Saved data goes to a temporary
XDG_DATA_HOME, and KITTYFB_SKIP_PROBE=1 stands in for the graphics probe.
"""
import argparse
import base64
import fcntl
import os
import pty
import re
import select
import signal
import struct
import sys
import tempfile
import termios
import time

HERE = os.path.dirname(os.path.abspath(__file__))
BIN = os.path.join(HERE, "..", "tictactoe-gfx")
COMMAND = re.compile(rb"\x1b_G([^;\x1b]*)(?:;([^\x1b]*))?\x1b\\")
KEYS = {
    "enter": b"\r", "esc": b"\x1b", "space": b" ", "tab": b"\t", "backspace": b"\x7f",
    "up": b"\x1b[A", "down": b"\x1b[B", "right": b"\x1b[C", "left": b"\x1b[D",
}
# Title: NEW GAME. Setup: Right twice steps the game to SQUARES, Down and
# Right make it HOT-SEAT, Up three times wraps round to START. In play, 2 is
# column 2 (the shot shows the picked column) and 3 then row 3.
DEFAULT_SCRIPT = ("wait:4,shot:title,key:enter,wait:1.5,shot:setup,"
                  "key:right,key:right,key:down,key:right,wait:0.8,shot:setup_squares,"
                  "key:up,key:up,key:up,key:enter,wait:2,key:2,wait:0.8,shot:squares_column,"
                  "key:3,wait:1,shot:squares_placed,key:esc,wait:0.8,shot:pause")


class Screen:
    """Reads the shared-memory frames and keeps the newest one."""

    def __init__(self):
        self.pending = b""
        self.frames = 0
        self.latest = None   # (width, height, rgba bytes)

    def feed(self, data):
        self.pending += data
        while True:
            m = COMMAND.search(self.pending)
            if not m:
                break
            self.pending = self.pending[m.end():]
            keys = dict(kv.split(b"=", 1) for kv in m.group(1).split(b",") if b"=" in kv)
            if keys.get(b"t") != b"s" or not m.group(2):
                continue
            try:
                name = base64.b64decode(m.group(2)).decode().lstrip("/")
            except ValueError:
                continue
            path = os.path.join("/dev/shm", name)
            try:
                with open(path, "rb") as f:
                    raw = f.read()
                os.unlink(path)
            except OSError:
                continue
            w, h = int(keys.get(b"s", b"0")), int(keys.get(b"v", b"0"))
            depth = 4 if keys.get(b"f", b"32") == b"32" else 3
            if w > 0 and h > 0 and len(raw) >= w * h * depth:
                self.latest = (w, h, depth, raw[:w * h * depth])
                self.frames += 1
        self.pending = self.pending[-8192:]


def serve(fd, screen, seconds):
    end = time.time() + seconds
    while time.time() < end:
        ready, _, _ = select.select([fd], [], [], 0.05)
        if ready:
            try:
                chunk = os.read(fd, 1 << 20)
            except OSError:
                return False
            if not chunk:
                return False
            screen.feed(chunk)
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", default=None, help="where to write PNGs (default: a new temp dir)")
    ap.add_argument("--cells", default="100x30")
    ap.add_argument("--pixels", default="1000x720")
    ap.add_argument("--script", default=DEFAULT_SCRIPT)
    args = ap.parse_args()

    if not os.path.isdir("/dev/shm"):
        print("capture-frames: SKIP (no /dev/shm for shared-memory frames)")
        return 0
    try:
        from PIL import Image
    except ImportError:
        print("capture-frames: SKIP (Pillow is not installed)")
        return 0
    if not os.access(BIN, os.X_OK):
        print("capture-frames: build ./tictactoe-gfx first", file=sys.stderr)
        return 2
    cols, rows = (int(v) for v in args.cells.split("x"))
    px_w, px_h = (int(v) for v in args.pixels.split("x"))
    out = args.out or tempfile.mkdtemp(prefix="tictactoe-frames-")
    os.makedirs(out, exist_ok=True)

    with tempfile.TemporaryDirectory() as data_home:
        master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, px_w, px_h))
        pid = os.fork()
        if pid == 0:
            os.setsid()
            os.close(master)
            fcntl.ioctl(slave, termios.TIOCSCTTY, 0)
            for fd in (0, 1, 2):
                os.dup2(slave, fd)
            if slave > 2:
                os.close(slave)
            env = {"PATH": "/usr/bin:/bin", "TERM": "xterm-kitty", "XDG_DATA_HOME": data_home,
                   "HOME": data_home, "KITTYFB_SKIP_PROBE": "1"}
            os.execve(BIN, [BIN], env)
        os.close(slave)
        screen = Screen()
        shots, problems = 0, []
        # The script starts at the first frame (a loaded machine can take a
        # while to get there).
        deadline = time.time() + 60
        alive = True
        while alive and screen.frames == 0 and time.time() < deadline:
            alive = serve(master, screen, 0.1)
        if screen.frames == 0:
            problems.append("no frame within 60 s")
        key_mark = 0
        for step in (s.strip() for s in args.script.split(",") if s.strip()):
            kind, _, value = step.partition(":")
            if not alive:
                problems.append(f"the game ended before {step}")
                break
            if kind == "wait":
                alive = serve(master, screen, float(value))
            elif kind == "key":
                key_mark = screen.frames
                os.write(master, KEYS.get(value, value.encode()))
                alive = serve(master, screen, 0.15)
            elif kind == "shot":
                # a frame drawn after the last key, however slow the machine
                deadline = time.time() + 10
                while alive and screen.frames <= key_mark and time.time() < deadline:
                    alive = serve(master, screen, 0.1)
                # then a moment more, so key presses queued behind it land too
                mark = screen.frames
                settle = time.time() + 0.5
                while alive and (time.time() < settle or screen.frames == mark) and \
                        time.time() < deadline:
                    alive = serve(master, screen, 0.1)
                key_mark = screen.frames
                if screen.latest is None:
                    problems.append(f"no frame yet for {value}")
                    continue
                w, h, depth, raw = screen.latest
                shots += 1
                path = os.path.join(out, f"{shots:02d}_{value}.png")
                Image.frombytes("RGBA" if depth == 4 else "RGB", (w, h), raw).convert("RGB").save(path)
                print(f"capture-frames: {path} ({w}x{h}, frame {screen.frames})")
            else:
                problems.append(f"unknown step {step!r}")
        try:
            os.kill(pid, signal.SIGTERM)
        except OSError:
            pass
        deadline = time.time() + 10
        while time.time() < deadline:
            serve(master, screen, 0.1)
            done, _ = os.waitpid(pid, os.WNOHANG)
            if done:
                break
        else:
            os.kill(pid, signal.SIGKILL)
            os.waitpid(pid, 0)
            problems.append("did not exit after SIGTERM")
        os.close(master)
    for p in problems:
        print(f"capture-frames: {p}", file=sys.stderr)
    print(f"capture-frames: {shots} PNG(s) from {screen.frames} frames in {out}")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
