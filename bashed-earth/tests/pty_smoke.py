#!/usr/bin/env python3
"""End-to-end smoke test of the interactive game (run by `make test`).

Runs the real binary on a pseudo-terminal with the graphics probe skipped and
the inline kitty transport, decodes the frames it draws, and drives it with
keys, SGR pixel mouse reports and a window resize: the title, settings, a
skirmish through the armory to a human turn, aiming, firing, a mid-match
resize (letterboxed), pause and quit. BASHED_EARTH_TRACE gives a line of game
state per frame to check against. Storage is a scratch XDG directory: the
test checks that settings persist across two launches.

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
        if os.path.exists(self.trace):
            os.remove(self.trace)            # a fresh launch: no stale state
        env = {
            "PATH": "/nonexistent",          # no audio sink: silent
            "HOME": home,
            "XDG_DATA_HOME": os.path.join(home, "data"),
            "XDG_CONFIG_HOME": os.path.join(home, "config"),
            "XDG_STATE_HOME": os.path.join(home, "state"),
            "TERM": "xterm-kitty",
            "BASHED_EARTH_SKIP_PROBE": "1",
            "KITTYFB_SKIP_PROBE": "1",
            "KITTYFB_TRANSPORT": "inline",
            "BASHED_EARTH_TRACE": self.trace,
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
               "enter": b"\r", "esc": b"\x1b", "space": b" ", "tab": b"\t"}.get(name, name.encode())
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
            if line.startswith("frame=") and line.endswith(tuple("0123456789")) and " x=" in line:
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


# trace values: state 0 = front end, 1 = armory, 2 = aiming, 3 = shot in
# flight, 6 = paused; screen 1 = title, 2 = skirmish setup, 3 = settings
TITLE_SETTINGS, TITLE_SKIRMISH = 5, 1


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
        st = g.wait_for(lambda s: s.get("screen") == "1")
        check(st.get("state") == "0" and st.get("screen") == "1", "it opens on the title")
        check(st.get("inline") == "1", "it knows its frames travel inline (plain Auto backdrops)")
        if g.frame:
            check(brightness(g.frame) > 8, "the title frame is not blank")
            if out:
                g.save(os.path.join(out, "pty_title.ppm"))

        # settings: lower the volume, then back out
        check(g.menu_steps("down", "cursor", range(1, TITLE_SETTINGS + 1)),
              "arrow keys move through the title menu")
        g.key("enter", 0.4)
        st = g.wait_for(lambda s: s.get("screen") == "3")
        check(st.get("screen") == "3", "ENTER opens the settings")
        check(g.menu_steps("left", "volume", (7, 6)), "LEFT lowers the volume")
        g.key("esc", 0.4)
        st = g.wait_for(lambda s: s.get("screen") == "1")
        check(st.get("screen") == "1", "Esc returns to the title")

        # a skirmish: setup, the armory, then a human turn
        check(g.menu_steps("up", "cursor", range(TITLE_SETTINGS - 1, TITLE_SKIRMISH - 1, -1)),
              "return to Skirmish")
        g.key("enter", 0.4)
        st = g.wait_for(lambda s: s.get("screen") == "2")
        check(st.get("screen") == "2", "Skirmish opens the setup")
        g.key("s", 0.5)
        st = g.wait_for(lambda s: s.get("state") in ("1", "2"), 8)
        check(st.get("state") in ("1", "2"), "S starts the match")
        if st.get("state") == "1":
            g.key("enter", 0.5)                  # done shopping
        st = g.wait_for(lambda s: s.get("state") == "2" and s.get("human") == "1", 60)
        check(st.get("state") == "2" and st.get("human") == "1", "the human gets a turn to aim")
        if out:
            g.frame = None
            g.wait_frame()
            g.save(os.path.join(out, "pty_playing.ppm"))

        angle = int(st.get("angle", 0))
        for _ in range(4):
            g.key("left", 0.08)
        st = g.wait_for(lambda s: int(s.get("angle", angle)) != angle, 3)
        check(int(st.get("angle", angle)) != angle, "arrow keys turn the barrel")
        power = int(st.get("power", 0))
        for _ in range(3):
            g.key("down", 0.08)
        st = g.wait_for(lambda s: int(s.get("power", power)) != power, 3)
        check(int(st.get("power", power)) != power, "and change the power")

        # the mouse wheel cycles weapons (SGR 64/65 = wheel up/down)
        weapon = st.get("weapon")
        w = int(st.get("outw", "1000"))
        origin = (g.cols * g.cell[0] - w) // 2
        g.mouse(origin + w // 2, 200, button=65)
        st = g.wait_for(lambda s: s.get("weapon") != weapon, 3)
        check(st.get("weapon") != weapon, "the mouse wheel changes the weapon")

        g.key("space", 0.3)
        st = g.wait_for(lambda s: s.get("state") != "2" or s.get("human") != "1", 5)
        check(st.get("state") in ("3", "4", "5") or st.get("human") != "1", "SPACE fires")

        # resize the window mid-match: the field keeps its size, letterboxed
        fieldw = st.get("w")
        g.resize(90, 31)
        st = g.wait_for(lambda s: s.get("outw") != str(w), 3)
        check(st.get("outw") not in (None, str(w)), "the game follows a window resize")
        check(st.get("w") == fieldw, "the battlefield keeps its size mid-match")
        neww = int(st.get("outw", 0))
        check(g.wait_frame(lambda f: f[0] == neww), "and draws letterboxed frames at the new size")
        if g.frame and out:
            g.save(os.path.join(out, "pty_resized.ppm"))

        # pause and quit through the menu (only ENTER confirms there)
        g.key("p", 0.4)
        st = g.wait_for(lambda s: s.get("state") == "6")
        check(st.get("state") == "6", "P pauses")
        for _ in range(4):
            g.key("down")
        g.key("enter", 0.3)
        code = g.exit_code()
        check(code == 0, "Quit on the pause menu exits cleanly")
        check(b"\x1b[?1049l" in g.output, "the terminal leaves the alternate screen")

        # the profile kept the volume
        found = False
        for root, _, files in os.walk(home):
            for name in files:
                if name == "profile":
                    with open(os.path.join(root, name), "rb") as f:
                        found = b"volume 6" in f.read()
        check(found, "settings are saved to the user data directory")
        g = Game(binary, home)
        st = g.wait_for(lambda s: "volume" in s, 5)
        check(st.get("volume") == "6", "and loaded on the next launch")
        g.wait_frame()
        os.write(g.fd, b"\x03")
        code = g.exit_code()
        check(code == 0, "Ctrl+C exits cleanly")
        check(b"\x1b[?1049l" in g.output, "and restores the terminal")

    if failures:
        print("pty-smoke: %d failure(s)" % len(failures))
        return 1
    print("pty-smoke: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
