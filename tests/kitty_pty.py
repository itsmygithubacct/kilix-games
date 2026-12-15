"""Small inline Kitty terminal for the menu, input and persistence tests."""
import base64
import fcntl
import os
import re
import select
import signal
import struct
import termios
import time
import zlib

APC = re.compile(rb"\x1b_G([^;\x1b]*)(?:;([^\x1b]*))?\x1b\\")


class InlineGame:
    """Subclasses provide the trace variable and optional probe override."""

    skip_probe = None

    def __init__(self, binary, home, cols=120, rows=41, cell=(10, 20)):
        self.cols, self.rows, self.cell = cols, rows, cell
        self.trace = os.path.join(home, "trace.txt")
        if os.path.exists(self.trace):
            os.remove(self.trace)  # a second launch must write its own state
        env = {
            "PATH": "/nonexistent",          # no audio sink: silent
            "HOME": home,
            "XDG_DATA_HOME": os.path.join(home, "data"),
            "XDG_CONFIG_HOME": os.path.join(home, "config"),
            "XDG_STATE_HOME": os.path.join(home, "state"),
            "TERM": "xterm-kitty",
            "KITTYFB_SKIP_PROBE": "1",
            "KITTYFB_TRANSPORT": "inline",
            self.trace_var: self.trace,
        }
        if self.skip_probe:
            env[self.skip_probe] = "1"
        pid, fd = os.forkpty()
        if pid == 0:
            # Size the slave before exec so startup cannot race SIGWINCH.
            self._winsize(0, cols, rows)
            os.execve(binary, [binary], env)
        self.pid, self.fd = pid, fd
        self.buf = b""
        self.pending = None
        self.frame = None
        self.frames = 0
        self.output = bytearray()
        self.flags = None

    def _winsize(self, fd, cols, rows):
        ws = struct.pack("HHHH", rows, cols, cols * self.cell[0], rows * self.cell[1])
        fcntl.ioctl(fd, termios.TIOCSWINSZ, ws)

    def resize(self, cols, rows):
        self.cols, self.rows = cols, rows
        self._winsize(self.fd, cols, rows)  # the kernel delivers SIGWINCH

    def pump(self, seconds):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            r, _, _ = select.select([self.fd], [], [], 0.02)
            if not r:
                continue
            try:
                data = os.read(self.fd, 1 << 20)
            except OSError:
                return False
            if not data:
                return False
            # Keep the control stream intact even when a read splits an APC.
            self.output.extend(data)
            if self.flags is None and b"\x1b[?u" in self.output:
                pushed = re.search(rb"\x1b\[>(\d+)u", self.output)
                self.flags = int(pushed[1]) if pushed else 0
                os.write(self.fd, b"\x1b[?%du\x1b[?62;c" % self.flags)
            self.buf += data
            self._parse()
        return True

    def _parse(self):
        while True:
            m = APC.search(self.buf)
            if not m:
                # keep the tail that may hold a partial sequence
                start = self.buf.rfind(b"\x1b_G")
                self.buf = self.buf[start:] if start >= 0 else self.buf[-2:]
                return
            self.buf = self.buf[m.end():]
            keys = dict(kv.split(b"=", 1) for kv in m.group(1).split(b",") if b"=" in kv)
            payload = m.group(2) or b""
            # a transmission starts with its keys; continuation chunks carry
            # only m=, and belong to the transmission in progress
            if keys.get(b"a") in (b"T", b"t") and b"s" in keys:
                self.pending = {"keys": keys, "data": bytearray(payload)}
            elif self.pending and set(keys) <= {b"m", b"q"}:
                self.pending["data"].extend(payload)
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

    def ready(self):
        # The first image can precede the first completed event-loop turn.
        state = self.wait_for(lambda s: int(s["frame"]) >= 8)
        return (self.flags is not None and self.flags & 10 == 10
                and int(state.get("frame", -1)) >= 8)

    def _events(self, name):
        final = {"up": b"A", "down": b"B", "right": b"C", "left": b"D"}.get(name)
        if final:
            return b"\x1b[" + final, b"\x1b[1;1:3" + final
        code = ord({"enter": "\r", "esc": "\x1b", "space": " ", "tab": "\t"}.get(name, name))
        return b"\x1b[%du" % code, b"\x1b[%d;1:3u" % code

    def key(self, name, pause=0.15):
        press, release = self._events(name)
        self.send(press, pause)
        self.send(release, 0.04)

    def menu_steps(self, key, field, values):
        # A real tap spans two input reads. Send each press exactly once,
        # observe the game handling it, then release before the next tap.
        press, release = self._events(key)
        for value in values:
            before = self.state()
            os.write(self.fd, press)
            state = self.wait_for(lambda s: s.get(field) == str(value))
            self.send(release, 0.06)
            if state.get(field) != str(value):
                print(f"After {key}, expected {field}={value}, flags={self.flags}, "
                      f"before={before}, after={state}")
                return False
        return True

    def mouse(self, x, y, button=None, release=False):
        # SGR pixel report, relative to the terminal; 35 = motion, no button
        code = 35 if button is None else button
        self.send(b"\x1b[<%d;%d;%d%s" % (code, x + 1, y + 1, b"m" if release else b"M"), 0.05)

    def state(self):
        try:
            with open(self.trace) as f:
                # Ignore incomplete lines while the child is writing a frame.
                lines = f.read().split("\n")[:-1]
        except OSError:
            return {}
        for line in reversed(lines):
            if line.startswith(("frame=", "state=")) and "frame=" in line:
                return dict(kv.split("=", 1) for kv in line.split())
        return {}

    def wait_for(self, pred, seconds=5.0):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.pump(0.1)
            st = self.state()
            if st and pred(st):
                return st
        return self.state()

    def wait_frame(self, pred=lambda f: True, seconds=8.0):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if self.frame and pred(self.frame):
                return True
            self.pump(0.1)
        return bool(self.frame and pred(self.frame))

    def exit_code(self, seconds=5.0):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            self.pump(0.05)
            pid, status = os.waitpid(self.pid, os.WNOHANG)
            if pid:
                # The child can restore the keyboard after pump returns and
                # before waitpid observes its exit. Drain the queued bytes.
                while select.select([self.fd], [], [], 0)[0] and self.pump(0.05):
                    pass
                os.close(self.fd)
                return os.waitstatus_to_exitcode(status)
        os.kill(self.pid, signal.SIGKILL)
        os.waitpid(self.pid, 0)
        os.close(self.fd)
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
