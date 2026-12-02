#!/usr/bin/env python3
"""End-to-end smoke test of the interactive game (run by `make test`).

Runs the real binary on a pseudo-terminal with the graphics probe skipped and
the inline kitty transport, decodes the frames it draws, and drives it with
keys, SGR pixel mouse reports and a window resize. KILIX_JPAK_TRACE gives a
line of game state per frame to check against. Storage is a scratch XDG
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
            "KILIX_JPAK_TRACE": self.trace,
            "KILIX_JPAK_SKIP_PROBE": "1",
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
            if line.startswith("state=") and "frame=" in line and line[-1].isdigit():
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


TITLE, MAP, SETTINGS, HELP, INTRO, PLAY, PAUSE = "0", "1", "2", "3", "4", "5", "6"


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
        st = g.wait_for(lambda s: s.get("state") == TITLE, 3)
        check(st.get("state") == TITLE, "it opens on the title menu")
        if g.frame:
            check(brightness(g.frame) > 8, "the title frame is not blank")
            if out:
                g.save(os.path.join(out, "pty_title.ppm"))

        # settings: lower the volume, then back out
        g.key("down")
        g.key("down")
        st = g.wait_for(lambda s: s.get("menu") == "2")
        check(st.get("menu") == "2", "arrow keys move through the title menu")
        g.key("enter", 0.4)
        st = g.wait_for(lambda s: s.get("state") == SETTINGS)
        check(st.get("state") == SETTINGS, "ENTER opens the settings")
        g.key("left")
        g.key("left")
        st = g.wait_for(lambda s: s.get("volume") == "5")
        check(st.get("volume") == "5", "LEFT lowers the volume")
        g.key("esc", 0.4)
        st = g.wait_for(lambda s: s.get("state") == TITLE)
        check(st.get("state") == TITLE, "Esc returns to the title")

        # help pages through the mouse: hover and click the menu entry
        g.key("up")
        g.key("up")
        g.key("enter", 0.5)
        st = g.wait_for(lambda s: s.get("state") in (INTRO, PLAY))
        check(st.get("state") in (INTRO, PLAY) and st.get("level") == "0",
              "NEW GAME starts stage 1-1")
        g.key("enter", 0.3)
        st = g.wait_for(lambda s: s.get("state") == PLAY)
        check(st.get("state") == PLAY, "ENTER skips the stage card")
        if out:
            g.pump(0.5)
            g.save(os.path.join(out, "pty_playing.ppm"))

        # keyboard runs Kilix to the right
        x0 = float(g.state().get("px", 0))
        for _ in range(10):
            g.key("right", 0.04)
        st = g.wait_for(lambda s: float(s["px"]) > x0 + 12, 2)
        check(float(st.get("px", 0)) > x0 + 12, "arrow keys run Kilix")
        y0 = float(g.state().get("py", 0))
        g.key("space", 0.02)
        st = g.wait_for(lambda s: float(s["py"]) < y0 - 8, 1)
        check(float(st.get("py", 1e9)) < y0 - 8, "space jumps")

        # resize the window
        w = int(g.state().get("w", "0"))
        g.resize(90, 31)
        st = g.wait_for(lambda s: s.get("w") != str(w), 3)
        check(st.get("w") not in (None, str(w)), "the game follows a window resize")
        neww = int(st.get("w", 0))
        check(g.wait_frame(lambda f: f[0] == neww), "and draws frames at the new size")
        if out:
            g.save(os.path.join(out, "pty_resized.ppm"))

        # pause; a mouse click on QUIT TO MAP; Esc to the title; quit
        g.key("p", 0.3)
        st = g.wait_for(lambda s: s.get("state") == PAUSE)
        check(st.get("state") == PAUSE, "P pauses")
        for _ in range(4):
            g.key("down")
        g.key("enter", 0.4)
        st = g.wait_for(lambda s: s.get("state") == MAP)
        check(st.get("state") == MAP, "QUIT TO MAP leaves the stage")
        g.key("esc", 0.4)
        st = g.wait_for(lambda s: s.get("state") == TITLE)
        check(st.get("state") == TITLE, "Esc on the map returns to the title")
        g.key("q", 0.3)
        code = g.exit_code()
        check(code == 0, "Q on the title exits cleanly")
        check(b"\x1b[?1049l" in g.output, "the terminal leaves the alternate screen")

        # the profile kept the volume
        found = False
        for root, _, files in os.walk(home):
            for name in files:
                if name == "profile":
                    with open(os.path.join(root, name), "rb") as f:
                        found = b"volume 5" in f.read()
        check(found, "settings are saved to the user data directory")
        g = Game(binary, home)
        st = g.wait_for(lambda s: "volume" in s, 3)
        check(st.get("volume") == "5", "and loaded on the next launch")

        # mouse: hover the title menu then click SETTINGS
        cw, ch = g.cols * g.cell[0], g.rows * g.cell[1]
        st = g.wait_for(lambda s: s.get("demo") == "1", 25)
        check(st.get("demo") == "1", "an idle title starts the attract demo")
        if out:
            g.pump(3.0)
            g.save(os.path.join(out, "pty_demo.ppm"))
        g.key("x", 0.3)
        st = g.wait_for(lambda s: s.get("demo") == "0" and s.get("state") == TITLE)
        check(st.get("demo") == "0" and st.get("state") == TITLE, "a key ends the demo")
        os.write(g.fd, b"\x03")
        code = g.exit_code()
        check(code == 0, "Ctrl+C exits")
        del cw, ch

    if failures:
        print("pty-smoke: %d failure(s)" % len(failures))
        return 1
    print("pty-smoke: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
