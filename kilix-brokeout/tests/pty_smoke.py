#!/usr/bin/env python3
"""End-to-end smoke test of the interactive game (run by `make test`).

Runs the real binary on a pseudo-terminal with the graphics probe skipped and
the inline kitty transport, decodes the frames it draws, and drives it with
keys, SGR pixel mouse reports and a window resize. KITTY_BROKEOUT_TRACE gives
a line of game state per frame to check against. Storage is a scratch XDG
directory: the test checks that settings persist across two launches.

usage: pty_smoke.py BINARY [FRAME_DIR]   (FRAME_DIR: save frames as PPM)
"""
import os
from pathlib import Path
import re
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tests"))
from kitty_pty import InlineGame, brightness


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


class Game(InlineGame):
    trace_var = "KITTY_BROKEOUT_TRACE"
    skip_probe = "KITTY_BROKEOUT_SKIP_PROBE"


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
        check(g.ready(), "Kitty key events negotiated and the title is running")
        st = g.state()
        check(st.get("state") == "0", "it opens on the title menu")
        check(st.get("inline") == "1", "it knows its frames travel inline (plain AUTO backdrops)")
        check(st.get("menu") == "0", "the title stays on the first row until input")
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
        check(g.pump(0.4), "Ctrl+C keeps the title open")
        g.key("esc")
        os.write(g.fd, b"\r")
        code = g.exit_code()
        check(code == 0, "explicit quit restores the terminal")

    if failures:
        print("pty-smoke: %d failure(s)" % len(failures))
        return 1
    print("pty-smoke: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
