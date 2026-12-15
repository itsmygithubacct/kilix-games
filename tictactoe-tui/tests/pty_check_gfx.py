#!/usr/bin/env python3
"""Terminal lifecycle check for the graphical edition (run by `make test`).

Like tests/pty_check.py, but for ./tictactoe-gfx: for each way out (QUIT
confirmed on the title menu, Ctrl+C followed by Quit, and SIGINT, SIGQUIT, SIGTERM,
SIGHUP sent from outside) it starts the game on a fresh pseudo-terminal
that reports a pixel size, waits until it is drawing, ends it, and checks
that the terminal's settings equal the ones it started with, that the
alternate screen was left, and that the game wrote no error.

KITTYFB_SKIP_PROBE=1 tells the SDK to assume Kitty graphics, since a bare
pseudo-terminal cannot answer the graphics probe. Saved data goes to a
temporary XDG_DATA_HOME.

Frames sent as shared memory (t=s) wait for the terminal to read and remove
each segment, so this script plays that part: it reads each named
/dev/shm segment, checks its size and unlinks it. That lets it also check
that the game keeps drawing, and that a key press produces new frames.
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

BIN = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tictactoe-gfx")
LEAVE = b"\x1b[?1049l"
GRAPHICS = b"\x1b_G"


COMMAND = re.compile(rb"\x1b_G([^;\x1b]*);([^\x1b]*)\x1b\\")


class Frames:
    """Plays the terminal's side of shared-memory frame transfer."""

    def __init__(self):
        self.count = 0
        self.bad = 0
        self.pending = b""

    def feed(self, data):
        self.pending += data
        while True:
            m = COMMAND.search(self.pending)
            if not m:
                break
            self.pending = self.pending[m.end():]
            keys = dict(kv.split(b"=", 1) for kv in m.group(1).split(b",") if b"=" in kv)
            if keys.get(b"t") != b"s":
                continue
            try:
                name = base64.b64decode(m.group(2)).decode()
            except ValueError:
                self.bad += 1
                continue
            path = "/dev/shm/" + name.lstrip("/")
            try:
                size = os.path.getsize(path)
                os.unlink(path)
            except OSError:
                continue
            need = int(keys.get(b"s", b"0")) * int(keys.get(b"v", b"0")) * 4
            if size < need:
                self.bad += 1
            self.count += 1
        self.pending = self.pending[-8192:]


FRAMES = Frames()


def read_for(fd, seconds):
    out = b""
    end = time.time() + seconds
    while time.time() < end:
        ready, _, _ = select.select([fd], [], [], 0.05)
        if ready:
            try:
                chunk = os.read(fd, 1 << 20)
            except OSError:
                break
            if not chunk:
                break
            FRAMES.feed(chunk)
            out += chunk
    return out


def read_until(fd, needle, seconds):
    out = b""
    end = time.time() + seconds
    while time.time() < end and needle not in out:
        out += read_for(fd, 0.1)
    return out


def run(case, data_home):
    master, slave = pty.openpty()
    # 100 x 30 cells of 10 x 24 pixels: a 1000 x 720 window
    fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 100, 1000, 720))
    before = termios.tcgetattr(slave)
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
    out = read_until(master, GRAPHICS, 15.0)
    if GRAPHICS not in out:
        os.kill(pid, signal.SIGKILL)
        os.waitpid(pid, 0)
        os.close(master)
        os.close(slave)
        return f"{case}: never drew a frame"
    out += read_for(master, 0.5)
    problems = []
    if case in ("menu-quit", "ctrl-c"):
        if case == "ctrl-c":
            os.write(master, b"\x03")
            out += read_for(master, 0.6)
            if b"\x1b[?1049l" in out:
                problems.append("Ctrl+C closed the title")
        before_idle = FRAMES.count
        out += read_for(master, 2.0)
        if FRAMES.count - before_idle < 5:
            problems.append(f"only {FRAMES.count - before_idle} frames in 2 s on the title")
        # Esc jumps to QUIT, Enter asks to confirm, Left picks YES, Enter.
        for keys in (b"\x1b", b"\r", b"\x1b[D", b"\r"):
            before_key = FRAMES.count
            os.write(master, keys)
            out += read_for(master, 0.4)
            if keys != b"\r" and FRAMES.count == before_key:
                problems.append(f"no new frame after {keys!r}")
    else:
        os.kill(pid, getattr(signal, case))
    deadline = time.time() + 10
    status = None
    while time.time() < deadline:
        out += read_for(master, 0.1)
        done, status = os.waitpid(pid, os.WNOHANG)
        if done:
            break
    else:
        os.kill(pid, signal.SIGKILL)
        os.waitpid(pid, 0)
        os.close(master)
        os.close(slave)
        return f"{case}: did not exit"
    out += read_for(master, 0.2)
    after = termios.tcgetattr(slave)
    os.close(master)
    os.close(slave)
    if FRAMES.bad:
        problems.append(f"{FRAMES.bad} malformed frame(s)")
    if after != before:
        problems.append("terminal settings not restored")
    if LEAVE not in out:
        problems.append("alternate screen not left")
    if b"tictactoe-gfx:" in out:
        problems.append("printed an error")
    if case == "menu-quit" and not (os.WIFEXITED(status) and os.WEXITSTATUS(status) == 0):
        problems.append(f"exit status {status}")
    return f"{case}: " + ("; ".join(problems) if problems else "ok")


def main():
    failures = 0
    with tempfile.TemporaryDirectory() as data_home:
        for case in ("menu-quit", "ctrl-c", "SIGINT", "SIGQUIT", "SIGTERM", "SIGHUP"):
            line = run(case, data_home)
            ok = line.endswith(": ok")
            failures += not ok
            print(("PASS: " if ok else "FAIL: ") + "graphical: terminal restored after " + line)
        settings = os.path.join(data_home, "tictactoe-gfx", "settings.state")
        if os.path.exists(settings):
            print("PASS: graphical: settings saved to the data directory")
        else:
            failures += 1
            print("FAIL: graphical: no settings file after quitting")
    if failures:
        print(f"pty-check-gfx: {failures} failure(s)", file=sys.stderr)
        return 1
    print("pty-check-gfx: the terminal is restored every way the game can end")
    return 0


if __name__ == "__main__":
    sys.exit(main())
