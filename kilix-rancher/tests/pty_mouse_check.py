#!/usr/bin/env python3
"""Live mouse check (run by `make test`).

The selftest drives game_pointer() directly. This script goes through the
whole input path instead: it starts ./kilix-rancher on a pseudo-terminal
with a pixel size, sends real SGR pixel mouse reports (the bytes a Kitty
terminal writes for hover, left click and right click) and checks what the
game did with them:

  1. hover, then click NEW RANCH on the title  -> the naming screen;
  2. type a name, Enter                         -> the ranch;
  3. click the DRILLS row on the ranch          -> the drills screen;
  4. right-click                                -> back on the ranch;
  5. click the CATNAP row                       -> a week passes (an event);
  6. q quits                                    -> exit 0, terminal restored,
                                                   ranch.save written.

Where to click comes from the game itself: KILIX_RANCHER_TRACE makes it log
each screen with its hotspots in terminal pixels, and every mouse press with
the hotspot it hit. KILIX_RANCHER_SKIP_PROBE=1 skips the graphics probe a
bare pty cannot answer; the script removes shared-memory frames as Kitty
would. Saves go to a temporary directory.
"""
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
BIN = os.path.join(HERE, "..", "kilix-rancher")
ROWS, COLS, WIDTH, HEIGHT = 36, 120, 1200, 720    # 10 x 20 pixel cells
LEAVE = b"\x1b[?1049l"
GRAPHICS = re.compile(rb"\x1b_G([^;\x1b]*)(?:;([^\x1b]*))?\x1b\\")

HOT_MENU = 0x10000
TITLE_NEW = 1
RANCH_DRILLS, RANCH_CATNAP = 0, 4


class Session:
    def __init__(self, data):
        self.trace_path = os.path.join(data, "trace.log")
        self.master, slave = pty.openpty()
        fcntl.ioctl(slave, termios.TIOCSWINSZ,
                    struct.pack("HHHH", ROWS, COLS, WIDTH, HEIGHT))
        self.slave = slave
        self.before = termios.tcgetattr(slave)
        self.output = b""
        self.pending = b""
        self.frames = 0
        self.flags = 0
        self.pid = os.fork()
        if self.pid == 0:
            os.setsid()
            os.close(self.master)
            fcntl.ioctl(slave, termios.TIOCSCTTY, 0)
            for fd in (0, 1, 2):
                os.dup2(slave, fd)
            if slave > 2:
                os.close(slave)
            env = {"PATH": "/usr/bin:/bin", "TERM": "xterm-kitty", "HOME": data,
                   "XDG_DATA_HOME": data, "KILIX_RANCHER_DATA": data,
                   "KILIX_RANCHER_SKIP_PROBE": "1",
                   "KILIX_RANCHER_TRACE": self.trace_path}
            os.execve(BIN, [BIN], env)

    # -- the terminal's side ---------------------------------------------
    def pump(self, seconds):
        end = time.time() + seconds
        while time.time() < end:
            ready, _, _ = select.select([self.master], [], [], 0.05)
            if not ready:
                continue
            try:
                chunk = os.read(self.master, 1 << 20)
            except OSError:
                return
            if not chunk:
                return
            self.answer(chunk)
            self.output += chunk
            self.output = self.output[-65536:]
            self.pending += chunk
            while True:
                m = GRAPHICS.search(self.pending)
                if not m:
                    break
                self.pending = self.pending[m.end():]
                keys = dict(kv.split(b"=", 1) for kv in m.group(1).split(b",") if b"=" in kv)
                if keys.get(b"t") == b"s" and m.group(2):
                    self.frames += 1
                    try:
                        name = base64.b64decode(m.group(2)).decode().lstrip("/")
                        os.unlink("/dev/shm/" + name)
                    except (ValueError, OSError):
                        pass
            self.pending = self.pending[-(1 << 22):]

    def answer(self, chunk):
        """Reply to the queries the game makes at start-up, as Kitty would."""
        for query, reply in ((b"\x1b[?u", b"\x1b[?0u"),
                             (b"\x1b[c", b"\x1b[?62;22c"),
                             (b"\x1b[14t", b"\x1b[4;%d;%dt" % (HEIGHT, WIDTH)),
                             (b"\x1b[16t", b"\x1b[6;%d;%dt" % (HEIGHT // ROWS, WIDTH // COLS)),
                             (b"\x1b[18t", b"\x1b[8;%d;%dt" % (ROWS, COLS)),
                             (b"\x1b[6n", b"\x1b[1;1R")):
            for _ in range(chunk.count(query)):
                os.write(self.master, reply)
        # Keyboard flags pushed with CSI > flags u: keys are then sent as
        # CSI codepoint u, the way Kitty reports them.
        for m in re.finditer(rb"\x1b\[>(\d+)u", chunk):
            self.flags = int(m.group(1))
        if b"\x1b[<u" in chunk:
            self.flags = 0

    def key(self, text):
        if not self.flags:
            return text.encode()
        out = b""
        for ch in text:
            out += b"\x1b[%du" % ord(ch)
        return out

    def send(self, data):
        os.write(self.master, data)
        self.pump(0.15)

    def mouse(self, button, x, y, release=True):
        """SGR pixel report: button 0 left, 2 right, 35 motion (no button)."""
        self.send(b"\x1b[<%d;%d;%dM" % (button, x, y))
        if release and button < 32:
            self.send(b"\x1b[<%d;%d;%dm" % (button, x, y))

    # -- the game's trace ------------------------------------------------
    def trace(self):
        try:
            with open(self.trace_path, encoding="utf-8") as f:
                return f.read().splitlines()
        except OSError:
            return []

    def screens(self):
        """[(name, {hot_id: (x, y, w, h)})] in order."""
        result, current = [], None
        for line in self.trace():
            parts = line.split()
            if parts[:1] == ["screen"]:
                current = (parts[1], {})
                result.append(current)
            elif parts[:1] == ["hot"] and current:
                current[1][int(parts[1], 16)] = tuple(int(v) for v in parts[2:6])
        return result

    def wait_screen(self, name, seconds=30.0, after=0):
        end = time.time() + seconds
        while time.time() < end:
            self.pump(0.1)
            for screen in self.screens()[after:]:
                if screen[0] == name:
                    return screen
        return None

    def click_hot(self, screen, hot_id, button=0):
        box = screen[1].get(hot_id)
        if not box:
            return False
        x, y, w, h = box
        self.mouse(button, x + w // 2, y + h // 2)
        return True

    def finish(self, seconds=10.0):
        end = time.time() + seconds
        while time.time() < end:
            self.pump(0.1)
            done, status = os.waitpid(self.pid, os.WNOHANG)
            if done:
                self.pump(0.2)
                return status
        os.kill(self.pid, signal.SIGKILL)
        os.waitpid(self.pid, 0)
        return None


def main():
    if not os.access(BIN, os.X_OK):
        print("pty-mouse-check: build ./kilix-rancher first", file=sys.stderr)
        return 1
    problems = []
    with tempfile.TemporaryDirectory() as data:
        s = Session(data)
        status = None
        try:
            title = s.wait_screen("title", seconds=60.0)
            if not title:
                problems.append("the title screen never drew")
                raise StopIteration
            new = HOT_MENU | TITLE_NEW
            if new not in title[1]:
                problems.append("no NEW RANCH hotspot on the title")
                raise StopIteration
            x, y, w, h = title[1][new]
            s.mouse(35, x + w // 2, y + h // 2)          # hover first
            s.click_hot(title, new)
            seen = len(s.screens())
            naming = s.wait_screen("naming", after=seen - 1)
            if not naming:
                problems.append("clicking NEW RANCH did not open naming")
                raise StopIteration
            s.send(s.key("mo"))
            s.send(s.key("\r"))
            ranch = s.wait_screen("ranch")
            if not ranch:
                problems.append("naming did not reach the ranch")
                raise StopIteration
            seen = len(s.screens())
            if not s.click_hot(ranch, HOT_MENU | RANCH_DRILLS):
                problems.append("no DRILLS row hotspot on the ranch")
                raise StopIteration
            if not s.wait_screen("training", after=seen):
                problems.append("clicking the DRILLS row did not open drills")
                raise StopIteration
            seen = len(s.screens())
            s.mouse(2, WIDTH // 2, HEIGHT // 2)              # right-click: back
            ranch = s.wait_screen("ranch", after=seen)
            if not ranch:
                problems.append("a right-click did not go back to the ranch")
                raise StopIteration
            seen = len(s.screens())
            if not s.click_hot(ranch, HOT_MENU | RANCH_CATNAP):
                problems.append("no CATNAP row hotspot on the ranch")
                raise StopIteration
            if not s.wait_screen("event", after=seen):
                problems.append("clicking the CATNAP row did not pass a week")
                raise StopIteration
            s.pump(0.4)
            seen = len(s.screens())
            s.send(s.key("\r"))                              # dismiss the event
            if not s.wait_screen("ranch", after=seen):
                problems.append("Enter did not dismiss the catnap event")
                raise StopIteration
            s.send(s.key("q"))
        except StopIteration:
            pass
        finally:
            if s.pid:
                if problems:
                    os.kill(s.pid, signal.SIGTERM)
                status = s.finish()
        presses = [line for line in s.trace() if line.startswith("press ")]
        after = termios.tcgetattr(s.slave)
        os.close(s.master)
        os.close(s.slave)
        if not problems:
            if not (status is not None and os.WIFEXITED(status) and os.WEXITSTATUS(status) == 0):
                problems.append(f"q did not quit with status 0 (status {status})")
            if len(presses) < 4 or any("hot=0x00000" in p for p in presses[:2]):
                problems.append("mouse presses missing from the trace: %r" % presses)
            if not os.path.exists(os.path.join(data, "kilix-rancher", "ranch.save")) and \
                    not os.path.exists(os.path.join(data, "ranch.save")):
                problems.append("no ranch.save after quitting")
            if after != s.before:
                problems.append("terminal settings not restored")
            if LEAVE not in s.output:
                problems.append("alternate screen not left")
            if s.frames < 5:
                problems.append(f"only {s.frames} frames drawn")
    if problems:
        for p in problems:
            print("FAIL: mouse: " + p)
        trace = "\n".join(line for line in Session.trace.__get__(s)() if not line.startswith("hot "))
        print("trace:\n" + trace[-2000:], file=sys.stderr)
        return 1
    print(f"PASS: mouse: hover, click and right-click drove title -> naming -> ranch -> "
          f"drills -> ranch -> catnap; {len(presses)} presses, {s.frames} frames, clean quit")
    return 0


if __name__ == "__main__":
    sys.exit(main())
