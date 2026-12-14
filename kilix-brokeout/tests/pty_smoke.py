#!/usr/bin/env python3
"""End-to-end smoke test of the interactive game (run by `make test`).

Runs the real binary on a pseudo-terminal with the graphics probe skipped and
the inline kitty transport, decodes the frames it draws, and drives it with
keys, SGR pixel mouse reports and a window resize. KITTY_BROKEOUT_TRACE gives
a line of game state per frame to check against. Storage is a scratch XDG
directory: the test checks that settings persist across two launches.

usage: pty_smoke.py BINARY [FRAME_DIR]   (FRAME_DIR: save frames as PPM)
"""
import base64
import fcntl
import os
import re
import select
import signal
import struct
import sys
import tempfile
import termios
import time
import zlib

APC = re.compile(rb"\x1b_G([^;\x1b]*)(?:;([^\x1b]*))?\x1b\\")


def terminal_restored(out):
    """True when the output never starts an escape inside an unterminated
    graphics APC, pops every keyboard-flags push and leaves no mouse, focus
    or paste mode on."""
    modes, pushes, pops, i = {}, 0, 0, 0
    while True:
        k = out.find(b"\x1b", i)
        if k < 0:
            break
        if out[k + 1:k + 2] == b"_":
            end = out.find(b"\x1b\\", k)
            if end < 0:
                return False                    # a graphics command left open
            i = end + 2
            continue
        m = re.match(rb"\x1b\[([?<>=]?)([0-9;:]*)[ -/]*([@-~])", out[k:k + 48])
        if m:
            pre, params, fin = m.groups()
            if pre == b"?" and fin in b"hl":
                for p in params.split(b";"):
                    if p in (b"1000", b"1002", b"1003", b"1006", b"1016", b"1004", b"2004"):
                        modes[p] = fin == b"h"
            elif fin == b"u" and pre == b">":
                pushes += 1
            elif fin == b"u" and pre == b"<":
                pops += int(params or b"1")
            i = k + m.end()
            continue
        i = k + 1
    return pushes > 0 and pops >= pushes and not any(modes.values())


class Game:
    def __init__(self, binary, home, cols=120, rows=41, cell=(10, 20)):
        self.cols, self.rows, self.cell = cols, rows, cell
        self.trace = os.path.join(home, "trace.txt")
        env = {
            "PATH": "/nonexistent",          # no audio sink: silent
            "HOME": home,
            "XDG_DATA_HOME": home,
            "XDG_STATE_HOME": home,
            "TERM": "xterm-kitty",
            "KITTYFB_SKIP_PROBE": "1",
            "KITTYFB_TRANSPORT": "inline",
            "KITTY_BROKEOUT_TRACE": self.trace,
        }
        pid, fd = os.forkpty()
        if pid == 0:
            os.execve(binary, [binary], env)
        self.pid, self.fd = pid, fd
        self.resize(cols, rows)
        self.buf = b""
        self.pending = None
        self.frame = None
        self.frames = 0
        self.output = b""

    def resize(self, cols, rows):
        self.cols, self.rows = cols, rows
        ws = struct.pack("HHHH", rows, cols, cols * self.cell[0], rows * self.cell[1])
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, ws)
        try:
            os.kill(self.pid, signal.SIGWINCH)
        except ProcessLookupError:
            pass

    def pump(self, seconds):
        end = time.time() + seconds
        while time.time() < end:
            r, _, _ = select.select([self.fd], [], [], 0.02)
            if not r:
                continue
            try:
                data = os.read(self.fd, 1 << 20)
            except OSError:
                return False
            if not data:
                return False
            self.output += data[-4096:] if len(self.output) > 1 << 16 else data
            self.buf += data
            self._parse()
        return True

    def _parse(self):
        while True:
            m = APC.search(self.buf)
            if not m:
                # keep the tail that may hold a partial sequence
                start = self.buf.rfind(b"\x1b_G")
                self.buf = self.buf[start:] if start >= 0 else b""
                return
            self.buf = self.buf[m.end():]
            keys = dict(kv.split(b"=", 1) for kv in m.group(1).split(b",") if b"=" in kv)
            payload = m.group(2) or b""
            # a transmission starts with its keys; continuation chunks carry
            # only m=, and belong to the transmission in progress
            if keys.get(b"a") in (b"T", b"t") and b"s" in keys:
                self.pending = {"keys": keys, "data": payload}
            elif self.pending and set(keys) <= {b"m", b"q"}:
                self.pending["data"] += payload
            else:
                continue
            if keys.get(b"m", b"0") == b"0":
                self._finish(self.pending)
                self.pending = None

    def _finish(self, item):
        keys = item["keys"]
        try:
            raw = base64.b64decode(item["data"])
            if keys.get(b"o") == b"z":
                raw = zlib.decompress(raw)
        except Exception:
            return
        w, h = int(keys[b"s"]), int(keys[b"v"])
        bpp = 3 if keys.get(b"f") == b"24" else 4
        if len(raw) == w * h * bpp:
            self.frame = (w, h, bpp, raw)
            self.frames += 1

    def send(self, data, pause=0.15):
        os.write(self.fd, data)
        self.pump(pause)

    def key(self, name, pause=0.15):
        seq = {"up": b"\x1b[A", "down": b"\x1b[B", "right": b"\x1b[C", "left": b"\x1b[D",
               "enter": b"\r", "esc": b"\x1b", "space": b" "}.get(name, name.encode())
        self.send(seq, pause)
        if name == "esc":
            self.pump(0.12)

    def menu_steps(self, key, field, values):
        # Keep individual taps separate even on a slow renderer. A second
        # press before the last one is consumed can look like a held key.
        final = {"down": b"B", "up": b"A", "left": b"D"}[key]
        for value in values:
            self.send(b"\x1b[" + final + b"\x1b[1;1:3" + final, 0.05)
            state = self.wait_for(lambda s: s.get(field) == str(value))
            if state.get(field) != str(value):
                print(f"After {key}, expected {field}={value}, got {state}")
                return False
        return True

    def mouse(self, x, y, button=None, release=False):
        # SGR pixel report, relative to the terminal; 35 = motion, no button
        code = 35 if button is None else button
        self.send(b"\x1b[<%d;%d;%d%s" % (code, x + 1, y + 1, b"m" if release else b"M"), 0.05)

    def state(self):
        try:
            with open(self.trace) as f:
                lines = f.read().splitlines()
        except OSError:
            return {}
        for line in reversed(lines):
            if line.startswith("frame=") and line.endswith(tuple("0123456789")):
                return dict(kv.split("=", 1) for kv in line.split())
        return {}

    def wait_for(self, pred, seconds=5.0):
        end = time.time() + seconds
        while time.time() < end:
            self.pump(0.1)
            st = self.state()
            if st and pred(st):
                return st
        return self.state()

    def wait_frame(self, pred=lambda f: True, seconds=8.0):
        end = time.time() + seconds
        while time.time() < end:
            if self.frame and pred(self.frame):
                return True
            self.pump(0.1)
        return bool(self.frame and pred(self.frame))

    def exit_code(self, seconds=5.0):
        end = time.time() + seconds
        while time.time() < end:
            self.pump(0.05)
            pid, status = os.waitpid(self.pid, os.WNOHANG)
            if pid:
                return os.waitstatus_to_exitcode(status)
        os.kill(self.pid, signal.SIGKILL)
        os.waitpid(self.pid, 0)
        return None

    def save(self, path):
        if not self.frame:
            return
        w, h, bpp, raw = self.frame
        with open(path, "wb") as f:
            f.write(b"P6\n%d %d\n255\n" % (w, h))
            if bpp == 3:
                f.write(raw)
            else:
                f.write(b"".join(raw[i:i + 3] for i in range(0, len(raw), 4)))


def brightness(frame):
    w, h, bpp, raw = frame
    step = max(1, (w * h) // 4000) * bpp
    vals = raw[0::step]
    return sum(vals) / max(1, len(vals))


def main():
    binary = os.path.abspath(sys.argv[1])
    out = sys.argv[2] if len(sys.argv) > 2 else None
    failures = []

    def check(cond, label):
        print(("PASS: " if cond else "FAIL: ") + label)
        if not cond:
            failures.append(label)

    with tempfile.TemporaryDirectory() as home:
        g = Game(binary, home)
        check(g.wait_frame(), "the game draws kitty frames on a terminal")
        st = g.state()
        check(st.get("state") == "0", "it opens on the title menu")
        check(st.get("inline") == "1", "it knows its frames travel inline (plain AUTO backdrops)")
        if g.frame:
            check(brightness(g.frame) > 8, "the title frame is not blank")
            if out:
                g.save(os.path.join(out, "pty_title.ppm"))

        # settings: lower the volume, then back out
        # With the default mode, row 2 is disabled.
        check(g.menu_steps("down", "menu", (1, 3, 4)),
              "arrow keys move through the main menu")
        g.key("enter", 0.3)
        st = g.wait_for(lambda s: s.get("state") == "7")
        check(st.get("state") == "7", "ENTER opens the settings")
        check(g.menu_steps("left", "volume", (7, 6)), "LEFT lowers the volume")
        g.key("esc", 0.3)
        st = g.wait_for(lambda s: s.get("state") == "0")
        check(st.get("state") == "0", "Esc returns to the title")

        # play: campaign level 1
        check(g.menu_steps("up", "menu", (3, 1, 0)), "return to PLAY")
        g.key("enter", 0.5)
        st = g.wait_for(lambda s: s.get("state") == "2")
        check(st.get("state") == "2" and st.get("mode") == "0", "PLAY starts the campaign")
        if out:
            g.frame = None
            g.wait_frame()
            g.save(os.path.join(out, "pty_playing.ppm"))

        # the mouse drives the paddle: pointer far left, then far right
        w = int(st.get("w", "1000"))
        origin = (g.cols * g.cell[0] - w) // 2
        y = 300
        for x in range(500, 40, -60):
            g.mouse(origin + x, y)
        st = g.wait_for(lambda s: float(s["paddle"]) < float(s["playx"]) + 150, 3)
        check(float(st.get("paddle", 1e9)) < float(st.get("playx", 0)) + 150,
              "the paddle follows the mouse to the left")
        for x in range(100, w - 20, 80):
            g.mouse(origin + x, y)
        st = g.wait_for(lambda s: float(s["paddle"]) > float(s["playx"]) + float(s["playw"]) - 150, 3)
        check(float(st.get("paddle", 0)) > float(st.get("playx", 0)) + float(st.get("playw", 0)) - 150,
              "and to the right")
        check(st.get("attached") == "1", "the ball rests until launched")
        g.mouse(origin + w // 2, y, button=0)
        g.mouse(origin + w // 2, y, button=0, release=True)
        st = g.wait_for(lambda s: s.get("attached") == "0")
        check(st.get("attached") == "0", "a click launches the ball")

        # keyboard takes over
        before = float(g.state().get("paddle", 0))
        for _ in range(8):
            g.key("left", 0.05)
        st = g.wait_for(lambda s: float(s["paddle"]) < before - 20, 2)
        check(float(st.get("paddle", 1e9)) < before - 20, "arrow keys move the paddle")

        # resize the window
        g.resize(90, 31)
        st = g.wait_for(lambda s: s.get("w") != str(w), 3)
        check(st.get("w") not in (None, str(w)), "the game follows a window resize")
        neww = int(st.get("w", 0))
        check(g.wait_frame(lambda f: f[0] == neww), "and draws frames at the new size")
        if g.frame:
            if out:
                g.save(os.path.join(out, "pty_resized.ppm"))

        # pause and quit through the menu
        g.key("p", 0.3)
        st = g.wait_for(lambda s: s.get("state") == "3")
        check(st.get("state") == "3", "P pauses")
        for _ in range(5):
            g.key("down")
        g.key("enter", 0.3)
        code = g.exit_code()
        check(code == 0, "QUIT on the pause menu exits cleanly")
        check(b"\x1b[?1049l" in g.output, "the terminal leaves the alternate screen")
        check(terminal_restored(g.output), "quitting under inline frames restores the terminal "
              "(no escape inside an open graphics command, keyboard flags popped, "
              "mouse and focus reporting off)")

        # the profile kept the volume
        found = False
        for root, _, files in os.walk(home):
            for name in files:
                if name == "profile":
                    with open(os.path.join(root, name), "rb") as f:
                        found = b"volume 6" in f.read()
        check(found, "settings are saved to the user data directory")
        g = Game(binary, home)
        st = g.wait_for(lambda s: "volume" in s, 3)
        check(st.get("volume") == "6", "and loaded on the next launch")
        st = g.wait_for(lambda s: s.get("demo") == "1", 20)
        check(st.get("demo") == "1", "an idle title starts the attract demo")
        if out:
            g.pump(2.0)
            g.frame = None
            g.wait_frame()
            g.save(os.path.join(out, "pty_demo.ppm"))
        g.key("x", 0.3)
        st = g.wait_for(lambda s: s.get("demo") == "0" and s.get("state") == "0")
        check(st.get("demo") == "0", "a key ends the demo")
        os.write(g.fd, b"\x03")
        code = g.exit_code()
        check(code == 0, "Ctrl+C exits")

    if failures:
        print("pty-smoke: %d failure(s)" % len(failures))
        return 1
    print("pty-smoke: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
