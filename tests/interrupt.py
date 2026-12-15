"""Exercise Ctrl+C on raw and extended keyboards through a real PTY."""
import os
import sys
import tempfile

from kitty_pty import InlineGame


class KeyboardGame(InlineGame):
    trace_var = "INTERRUPT_TEST_TRACE"


def check(binary, interrupt):
    with tempfile.TemporaryDirectory() as home:
        game = KeyboardGame(binary, home, cols=84, rows=27)
        try:
            if not game.wait_frame() or game.flags is None or game.flags & 10 != 10:
                raise AssertionError("no frame or extended keyboard negotiation")
            # An unmodified letter and an isolated Ctrl+C release must not quit.
            game.send(b"\x1b[1089::99;1:1u\x1b[1089::99;1:3u\x1b[99;5:3u")
            if not game.pump(0.1):
                raise AssertionError("quit on plain text or key release")
            game.send(interrupt)
        finally:
            code = game.exit_code()
        if code != 0 or b"\x1b[<u" not in game.output:
            raise AssertionError(f"interrupt {interrupt!r} exited {code} or left the keyboard active")


if __name__ == "__main__":
    for sequence in (b"\x03", b"\x1b[1089::99;5:1u", b"\x1b[67;5:1u"):
        check(os.path.abspath(sys.argv[1]), sequence)
    print("ok - raw, base-layout and uppercase Ctrl+C")
