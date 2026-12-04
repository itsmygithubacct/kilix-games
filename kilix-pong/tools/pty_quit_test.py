#!/usr/bin/env python3
"""Quit-restore test of the interactive game (run by `make test`).

Runs the real binary on a pseudo-terminal with inline kitty frames, lets it
draw a few frames, quits through the pause menu (Esc, Enter on QUIT GAME)
and reads what the game wrote the way a terminal would: an APC string runs
to the next ESC \\, so a mode reset written while a frame is still being
sent is swallowed by the graphics payload.  Each run must exit 0, pop the
kitty keyboard flags it pushed outside any graphics payload, show the
cursor and leave the alternate screen.  Storage is a scratch XDG directory
and PATH is empty, so the game stays silent and touches no real profile.

usage: pty_quit_test.py BINARY [RUNS]
"""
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

APC = re.compile(rb"\x1b_.*?\x1b\\", re.S)
ESC_KEY = b"\x1b[27u"
ENTER_KEY = b"\x1b[13u"


def read_until(fd, out, done, timeout):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        ready, _, _ = select.select([fd], [], [], 0.05)
        if ready:
            try:
                chunk = os.read(fd, 1 << 20)
            except OSError:
                return False
            if not chunk:
                return False
            out += chunk
            if b"\x1b[?u" in chunk:          # keyboard flags query
                os.write(fd, b"\x1b[?0u")
        if done(out):
            return True
    return False


def run_once(binary, home):
    env = {
        "PATH": "/nonexistent",
        "HOME": home,
        "XDG_DATA_HOME": home,
        "XDG_STATE_HOME": home,
        "XDG_CONFIG_HOME": home,
        "TERM": "xterm-kitty",
        "KILIX_PONG_SKIP_PROBE": "1",
        "KITTYFB_SKIP_PROBE": "1",
        "KITTYFB_TRANSPORT": "inline",
    }
    pid, fd = pty.fork()
    if pid == 0:
        try:
            os.execve(binary, [binary], env)
        finally:
            os._exit(127)
    fcntl.ioctl(fd, termios.TIOCSWINSZ, struct.pack("HHHH", 40, 120, 1200, 800))
    out = bytearray()
    frames = lambda b: b.count(b"\x1b[?2026l")
    try:
        if not read_until(fd, out, lambda b: frames(b) >= 3, 20):
            return "no frames drawn"
        os.write(fd, ESC_KEY)
        if not read_until(fd, out, lambda b, n=frames(out): frames(b) >= n + 2, 5):
            return "no frames after Esc"
        # Stop reading, like a terminal busy decoding a frame: the pty
        # fills and the presenter blocks part-way through an inline frame
        # just as the game quits, which is when a restore can land inside
        # the graphics payload.
        time.sleep(0.5)
        os.write(fd, ENTER_KEY)
        time.sleep(1.0)
        end = time.monotonic() + 10
        status = None
        while time.monotonic() < end:
            read_until(fd, out, lambda b: False, 0.1)
            waited, st = os.waitpid(pid, os.WNOHANG)
            if waited == pid:
                status = st
                break
        read_until(fd, out, lambda b: False, 0.3)
        if status is None:
            os.kill(pid, signal.SIGKILL)
            os.waitpid(pid, 0)
            return "did not quit"
    finally:
        os.close(fd)
    if not os.WIFEXITED(status) or os.WEXITSTATUS(status) != 0:
        return f"exit status {status}"
    text = APC.sub(b"", bytes(out))
    if b"\x1b_" in text:
        return "output ends inside a graphics escape"
    pushes = len(re.findall(rb"\x1b\[>\d*u", text))
    pops = sum(int(m or 1) for m in re.findall(rb"\x1b\[<(\d*)u", text))
    if pushes == 0 or pops < pushes:
        return f"keyboard flags not restored (push {pushes}, pop {pops})"
    tail = text[text.rfind(b"\x1b[<"):]
    if b"\x1b[?25h" not in tail or b"\x1b[?1049l" not in tail:
        return "cursor or main screen not restored after the keyboard pop"
    return None


def main():
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    binary = os.path.abspath(sys.argv[1])
    runs = int(sys.argv[2]) if len(sys.argv) == 3 else 5
    failed = 0
    with tempfile.TemporaryDirectory() as home:
        for run in range(1, runs + 1):
            error = run_once(binary, home)
            if error:
                failed += 1
                print(f"FAIL quit run {run}: {error}")
    if failed:
        sys.exit(f"pty quit test: {failed} of {runs} runs failed")
    print(f"PASS pty quit test: {runs} of {runs} inline quits restored the terminal")


if __name__ == "__main__":
    main()
