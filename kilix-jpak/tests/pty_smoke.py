#!/usr/bin/env python3
"""End-to-end smoke test of the interactive game (run by `make test`).

Runs the real binary on a pseudo-terminal with the graphics probe skipped and
the inline kitty transport, decodes the frames it draws, and drives it with
keys, SGR pixel mouse reports and a window resize. KILIX_JPAK_TRACE gives a
line of game state per frame to check against. Storage is a scratch XDG
directory: the test checks that settings persist across two launches.

usage: pty_smoke.py BINARY [FRAME_DIR]   (FRAME_DIR: save frames as PPM)
"""
import os
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tests"))
from kitty_pty import InlineGame, brightness


class Game(InlineGame):
    trace_var = "KILIX_JPAK_TRACE"
    skip_probe = "KILIX_JPAK_SKIP_PROBE"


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
        check(g.ready(), "Kitty key events negotiated and the title is running")
        st = g.wait_for(lambda s: s.get("state") == TITLE, 3)
        check(st.get("state") == TITLE, "it opens on the title menu")
        check(st.get("menu") == "0", "the title stays on the first row until input")
        if g.frame:
            check(brightness(g.frame) > 8, "the title frame is not blank")
            if out:
                g.save(os.path.join(out, "pty_title.ppm"))

        # settings: lower the volume, then back out
        check(g.menu_steps("down", "menu", (1, 2)), "arrow keys move through the title menu")
        g.key("enter", 0.4)
        st = g.wait_for(lambda s: s.get("state") == SETTINGS)
        check(st.get("state") == SETTINGS, "ENTER opens the settings")
        check(g.menu_steps("left", "volume", (6, 5)), "LEFT lowers the volume")
        g.key("esc", 0.4)
        st = g.wait_for(lambda s: s.get("state") == TITLE)
        check(st.get("state") == TITLE, "Esc returns to the title")

        check(g.menu_steps("up", "menu", (1, 0)), "return to NEW GAME")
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
        g.send(b"\x1b[27;1:1u\x1b[27;1:2u\x1b[27;1:3u", 0.4)
        st = g.wait_for(lambda s: s.get("state") == PAUSE)
        check(st.get("state") == PAUSE, "held Escape pauses once")
        g.key("esc")
        st = g.wait_for(lambda s: s.get("state") == PLAY)
        check(st.get("state") == PLAY, "a fresh Escape resumes")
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

        st = g.wait_for(lambda s: s.get("demo") == "1", 25)
        check(st.get("demo") == "1", "an idle title starts the attract demo")
        if out:
            g.pump(3.0)
            g.save(os.path.join(out, "pty_demo.ppm"))
        g.key("x", 0.3)
        st = g.wait_for(lambda s: s.get("demo") == "0" and s.get("state") == TITLE)
        check(st.get("demo") == "0" and st.get("state") == TITLE, "a key ends the demo")
        os.write(g.fd, b"\x03")
        check(g.pump(0.4), "Ctrl+C keeps the title open")
        os.write(g.fd, b"q")
        code = g.exit_code()
        check(code == 0, "explicit quit restores the terminal")

    if failures:
        print("pty-smoke: %d failure(s)" % len(failures))
        return 1
    print("pty-smoke: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
