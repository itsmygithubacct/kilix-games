"""Play the graphical edition in a pseudo-terminal that answers like Kitty.

A play-tester found the graphical edition unplayable from the title screen:
New Game and Continue both froze the picture, and the idle title kept
replaying card sounds with a core busy. The cause was the frame stream:
every frame went out as up to ~190 separate Kitty frame edits, each of
which makes the terminal copy and store the whole image again, at 60
frames a second even on a still title. The terminal fell behind and stopped
drawing or reading keys.

These tests start the real binary the way a terminal would (a pty with a
pixel size, the Kitty graphics, keyboard and size queries answered), then:

* leave the title alone and check that nothing is drawn, no sound plays
  (a stand-in ``pacat`` records the PCM) and the process is nearly idle;
* resize, refocus and suspend the idle title, then check its new image;
* choose New Game, play some moves, and check that every key produces a
  new frame and that the frame stream stays cheap for the terminal;
* quit, start again, choose Continue, and do the same.

They need the built ``kilix-solitaire``; ``make test`` runs them after the
build with ``KILIX_SOLITAIRE_BIN`` set. Without it they are skipped.
"""
from __future__ import annotations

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
import unittest
from pathlib import Path

ROWS, COLS, CELL_W, CELL_H = 40, 120, 10, 20      # a 1200x800 pixel window
BIN = os.environ.get("KILIX_SOLITAIRE_BIN", "")

_CSI = re.compile(rb"\x1b\[([?>=<]?)([0-9;:$]*)([ -/]*)([@-~])")
_APC = re.compile(rb"\x1b_G([^;\x1b]*)")
_SYNC_END = b"\x1b[?2026l"

# Stands in for pacat: keeps every sample, and takes them no faster than a
# real player would, so the mixer runs at its real pace.
_PLAYER = """#!{python}
import sys, time
rate, channels = 48000, 2
for arg in sys.argv[1:]:
    if arg.startswith("--rate="):
        rate = int(arg[7:])
    elif arg.startswith("--channels="):
        channels = int(arg[11:])
per_second = rate * channels * 2
start, taken = time.monotonic(), 0
with open({out!r}, "ab", buffering=0) as out:
    while True:
        data = sys.stdin.buffer.read1(4096)
        if not data:
            break
        out.write(data)
        taken += len(data)
        ahead = start + taken / per_second - time.monotonic()
        if ahead > 0.05:
            time.sleep(ahead - 0.05)
"""


class FakeKitty:
    """The terminal end of the pty: answers the queries Kitty answers."""

    def __init__(self, master: int):
        self.master = master
        self.pending = b""
        self.out = bytearray()
        self.keyboard = [0]

    def _reply(self, data: bytes) -> None:
        try:
            os.write(self.master, data)
        except OSError:
            pass

    def feed(self, data: bytes) -> None:
        self.out += data
        buf = self.pending + data
        i = 0
        while True:
            start = buf.find(b"\x1b", i)
            if start < 0:
                self.pending = b""
                return
            end = self._sequence(buf, start)
            if end is None:
                self.pending = buf[start:]
                return
            i = end

    def _sequence(self, buf: bytes, start: int) -> int | None:
        kind = buf[start + 1:start + 2]
        if not kind:
            return None
        if kind == b"_":
            end = buf.find(b"\x1b\\", start)
            if end < 0:
                return None
            control, _, payload = buf[start + 3:end].partition(b";")
            params = dict(item.partition(b"=")[::2] for item in control.split(b","))
            # Kitty selects the destination on the final chunk. A missing
            # frame number can leave the edits in a hidden animation frame
            # while the stream still contains synchronized updates.
            if params.get(b"a") == b"f" and params.get(b"r") != b"1":
                raise AssertionError(f"edit lost the visible frame: {control!r}")
            if params.get(b"t") == b"s" and payload:
                # Kitty unlinks a shared-memory frame once it has read it;
                # the game reuses a slot only after that.
                try:
                    name = base64.b64decode(payload).decode().lstrip("/")
                    if name and "/" not in name:
                        os.unlink(os.path.join("/dev/shm", name))
                except (ValueError, UnicodeError, OSError):
                    pass
            if params.get(b"a") == b"q" and params.get(b"i"):
                answer = b"OK" if params.get(b"t", b"d") == b"d" else b"EINVAL:unsupported medium"
                self._reply(b"\x1b_Gi=" + params[b"i"] + b";" + answer + b"\x1b\\")
            return end + 2
        if kind in (b"]", b"P"):
            ends = [e for e in (buf.find(b"\x07", start), buf.find(b"\x1b\\", start + 1)) if e >= 0]
            if not ends:
                return None
            end = min(ends)
            chunk = buf[start:end]
            if kind == b"P" and chunk[2:4] == b"+q":
                self._reply(b"\x1bP0+r\x1b\\")
            elif kind == b"]" and chunk.endswith(b";?"):
                number = chunk[2:-2]
                if number in (b"10", b"11", b"12"):
                    self._reply(b"\x1b]" + number + b";rgb:0000/0000/0000\x1b\\")
            return end + (1 if buf[end:end + 1] == b"\x07" else 2)
        if kind == b"[":
            match = _CSI.match(buf, start)
            if not match:
                return None if len(buf) - start < 64 else start + 2
            self._csi(*match.groups())
            return match.end()
        return start + 2

    def _csi(self, private: bytes, params: bytes, inter: bytes, final: bytes) -> None:
        if final == b"c" and private in (b"", b"?") and params in (b"", b"0"):
            self._reply(b"\x1b[?62;c")
        elif final == b"c" and private == b">":
            self._reply(b"\x1b[>1;4000;29c")
        elif final == b"u" and private == b"?":
            self._reply(b"\x1b[?%du" % self.keyboard[-1])
        elif final == b"u" and private == b">":
            self.keyboard.append(int(params or b"0"))
        elif final == b"u" and private == b"<":
            for _ in range(int(params or b"1")):
                if len(self.keyboard) > 1:
                    self.keyboard.pop()
        elif final == b"u" and private == b"=":
            flags, _, mode = params.partition(b";")
            flags, mode, cur = int(flags or b"0"), int(mode or b"1"), self.keyboard[-1]
            self.keyboard[-1] = flags if mode == 1 else cur | flags if mode == 2 else cur & ~flags
        elif final == b"t" and not private:
            report = {b"14": b"\x1b[4;%d;%dt" % (ROWS * CELL_H, COLS * CELL_W),
                      b"16": b"\x1b[6;%d;%dt" % (CELL_H, CELL_W),
                      b"18": b"\x1b[8;%d;%dt" % (ROWS, COLS)}.get(params)
            if report:
                self._reply(report)
        elif final == b"n" and params == b"6":
            self._reply(b"\x1b[1;1R")
        elif final == b"n" and params == b"5":
            self._reply(b"\x1b[0n")
        elif final == b"n" and private == b"?" and params == b"996":
            self._reply(b"\x1b[?997;1n")
        elif final == b"p" and (inter == b"$" or params.endswith(b"$")):
            mode = params.rstrip(b"$")
            self._reply(b"\x1b[%s%s;%d$y" % (private, mode, 2 if mode in (b"2026", b"2027") else 0))
        elif final == b"q" and private == b">":
            self._reply(b"\x1bP>|kitty(0.40.0)\x1b\\")

    def key(self, name: str) -> bytes:
        """A key press and release, encoded for the pushed keyboard flags."""
        flags = self.keyboard[-1]
        arrows = {"up": b"A", "down": b"B", "right": b"C", "left": b"D"}
        if name in arrows:
            seq = b"\x1b[" + arrows[name]
            return seq + (b"\x1b[1;1:3" + arrows[name] if flags & 2 else b"")
        special = {"enter": (13, 1, b"\r"), "tab": (9, 1, b"\t"), "esc": (27, 1, b"\x1b"),
                   "ctrl-c": (99, 5, b"\x03")}
        code, mods, legacy = special[name] if name in special else (ord(name), 1, name.encode())
        escaped = flags & 8 or (flags & 1 and name in ("esc", "ctrl-c"))
        if not escaped:
            return legacy
        press = b"\x1b[%du" % code if mods == 1 else b"\x1b[%d;%du" % (code, mods)
        return press + (b"\x1b[%d;%d:3u" % (code, mods) if flags & 2 else b"")


class Game:
    """kilix-solitaire running in a pty, with its sound captured."""

    def __init__(self, data_dir: str, audio_dir: Path, transport: str):
        env = {"HOME": data_dir, "TERM": "xterm-kitty", "XDG_DATA_HOME": str(Path(data_dir) / "share"),
               "PATH": str(audio_dir), "LANG": "C.UTF-8", "KITTYFB_TRANSPORT": transport}
        self.pid, self.master = pty.fork()
        if self.pid == 0:
            try:
                fcntl.ioctl(0, termios.TIOCSWINSZ,
                            struct.pack("HHHH", ROWS, COLS, COLS * CELL_W, ROWS * CELL_H))
                os.chdir(os.path.dirname(BIN))
                os.execve(BIN, [BIN], env)
            finally:
                os._exit(127)
        self.term = FakeKitty(self.master)
        self.status: int | None = None

    def pump(self, seconds: float, *, until_frame: bool = False) -> bytes:
        """Serve the terminal for `seconds` (or until a frame arrives, with
        `until_frame`); returns what the game wrote."""
        mark = len(self.term.out)
        deadline = time.monotonic() + seconds
        while self.status is None:
            if until_frame and _SYNC_END in self.term.out[mark:]:
                break
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            ready, _, _ = select.select([self.master], [], [], min(remaining, 0.05))
            if ready:
                try:
                    data = os.read(self.master, 1 << 16)
                except OSError:
                    data = b""
                if data:
                    self.term.feed(data)
            done, raw = os.waitpid(self.pid, os.WNOHANG)
            if done:
                self.status = os.waitstatus_to_exitcode(raw)
        return bytes(self.term.out[mark:])

    def press(self, name: str, seconds: float = 1.0, *, until_frame: bool = False) -> bytes:
        os.write(self.master, self.term.key(name))
        return self.pump(seconds, until_frame=until_frame)

    def cpu_seconds(self) -> float | None:
        try:
            fields = Path(f"/proc/{self.pid}/stat").read_text().rsplit(")", 1)[1].split()
        except OSError:
            return None
        return (int(fields[11]) + int(fields[12])) / os.sysconf("SC_CLK_TCK")

    def close(self) -> None:
        if self.status is None:
            try:
                os.kill(self.pid, signal.SIGKILL)
                os.waitpid(self.pid, 0)
            except OSError:
                pass
        os.close(self.master)


def updates(stream: bytes) -> int:
    """Completed synchronized updates in the terminal stream."""
    return stream.count(_SYNC_END)


def image_ops(stream: bytes) -> int:
    """Whole-image operations the terminal performs: new images and edits."""
    ops = 0
    for control in _APC.findall(stream):
        # Only the first chunk carries the width of a new image or edit.
        if control.startswith((b"a=T,", b"a=f,")) and b",s=" in control:
            ops += 1
    return ops


@unittest.skipUnless(BIN and os.access(BIN, os.X_OK), "set KILIX_SOLITAIRE_BIN to the built kilix-solitaire")
class GraphicalPlayTest(unittest.TestCase):
    MOVES = ("right", "right", "down", "left", "d", "d", "h", "u", "1", "tab")

    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.data = self._tmp.name
        # The launcher may supply a linked data home. Exercise the real
        # default save path, including a restart through that same link.
        self.storage = Path(self.data) / "storage"
        self.storage.mkdir(mode=0o700)
        (Path(self.data) / "share").symlink_to(self.storage)
        audio = Path(self.data) / "audio-bin"
        audio.mkdir()
        self.pcm = Path(self.data) / "pcm.raw"
        player = audio / "pacat"
        player.write_text(_PLAYER.format(python=sys.executable, out=str(self.pcm)))
        player.chmod(0o755)
        self.audio = audio
        self.games: list[Game] = []

    def tearDown(self):
        for game in self.games:
            game.close()
        self._tmp.cleanup()

    def start(self, transport: str = "auto") -> Game:
        game = Game(self.data, self.audio, transport)
        self.games.append(game)
        shown = game.pump(4.0)
        self.assertIsNone(game.status, "the game exited before its title")
        self.assertGreater(updates(shown), 0, "the title was never drawn")
        game.pump(1.0)              # the title's fade-in
        return game

    def pcm_size(self) -> int:
        return self.pcm.stat().st_size if self.pcm.exists() else 0

    def assert_idle_title(self, game: Game) -> None:
        pcm_mark, cpu0 = self.pcm_size(), game.cpu_seconds()
        idle = game.pump(3.0)
        cpu1 = game.cpu_seconds()
        self.assertEqual(updates(idle), 0, "the idle title kept redrawing")
        with open(self.pcm, "rb") if self.pcm.exists() else open(os.devnull, "rb") as f:
            f.seek(pcm_mark)
            self.assertFalse(any(f.read()), "the idle title played sound")
        if cpu0 is not None and cpu1 is not None:
            self.assertLess((cpu1 - cpu0) / 3.0, 0.10, "the idle title kept the CPU busy")

    def play(self, game: Game, start_key: str, what: str) -> None:
        started = game.press(start_key, 3.0)
        self.assertIsNone(game.status, f"{what} ended the game")
        self.assertGreater(updates(started), 0, f"{what} drew nothing")
        # The terminal redoes the whole image for every frame edit: keep the
        # stream to a few image operations per frame and per second.
        self.assertLessEqual(image_ops(started), 3 * updates(started) + 2, f"{what}: too many edits per frame")
        self.assertLess(image_ops(started) / 3.0, 100, f"{what}: too many image operations a second")
        for key in self.MOVES:
            after = game.press(key, 2.0, until_frame=True)
            self.assertIsNone(game.status, f"{what}: '{key}' ended the game")
            self.assertGreater(updates(after), 0, f"{what}: the picture froze after '{key}'")
        # Once the table settles (hints and notes fade in under 3 s) only the
        # clock changes, once a second.
        game.pump(3.5)
        still = game.pump(3.0)
        self.assertLessEqual(updates(still), 5, f"{what}: a settled table kept redrawing")

    def quit(self, game: Game) -> None:
        game.press("ctrl-c", 0.5)
        self.assertIsNone(game.status, "Ctrl+C ended the session")
        # Q returns from a game to the title. On the title Q quits.
        for _ in range(3):
            game.press("q", 0.8)
            if game.status is not None:
                break
        self.assertEqual(game.status, 0, "Q did not quit cleanly")

    def test_idle_title_repaints_after_resize_resume_and_focus(self):
        game = self.start("inline")

        def resize(rows, cols):
            fcntl.ioctl(game.master, termios.TIOCSWINSZ, struct.pack(
                "HHHH", rows, cols, cols * CELL_W, rows * CELL_H))

        def expect_title(width, height):
            shown = game.pump(2.0, until_frame=True)
            self.assertIsNone(game.status, "lost terminal on resume")
            size = b",s=%d,v=%d," % (width, height)
            self.assertTrue(any(cmd.startswith(b"a=T,") and size in cmd
                                for cmd in _APC.findall(shown)),
                            "missing full title at %dx%d" % (width, height))
            self.assertEqual(image_ops(game.pump(0.5)), 0, "idle title kept repainting")

        def suspend():
            os.kill(game.pid, signal.SIGTSTP)
            deadline = time.monotonic() + 3.0
            while time.monotonic() < deadline:
                game.pump(0.05)
                self.assertIsNone(game.status, "game quit instead of suspending")
                done, status = os.waitpid(game.pid, os.WUNTRACED | os.WNOHANG)
                if done:
                    self.assertTrue(os.WIFSTOPPED(status))
                    return
            self.fail("game never suspended")

        resize(20, 64)
        expect_title(640, 380)
        suspend()
        os.kill(game.pid, signal.SIGCONT)
        expect_title(640, 380)
        suspend()
        resize(30, 80)
        os.kill(game.pid, signal.SIGCONT)
        expect_title(800, 580)
        os.write(game.master, b"\x1b[O\x1b[I")
        expect_title(800, 580)
        # Only the origin changes once the image reaches its width cap.
        resize(30, 200)
        expect_title(1920, 580)
        resize(30, 220)
        expect_title(1920, 580)
        self.quit(game)

    def test_new_game_then_continue(self):
        game = self.start()
        self.assert_idle_title(game)
        self.play(game, "enter", "New Game")        # no save yet: New Game is first
        self.quit(game)
        saved = self.storage / "kilix-solitaire" / "save.dat"
        self.assertTrue(saved.is_file(), "no save was written through the data link")

        game = self.start()
        self.assert_idle_title(game)
        self.play(game, "enter", "Continue")        # a saved game: Continue is first
        self.quit(game)

    def test_new_game_inline_frames(self):
        # Frames written down the terminal connection, as patches (the
        # default shared-memory transport always sends whole frames).
        game = self.start("inline")
        self.assert_idle_title(game)
        self.play(game, "n", "New Game (inline)")
        self.quit(game)


if __name__ == "__main__":
    unittest.main()
