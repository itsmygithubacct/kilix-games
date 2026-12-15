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
import os
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tests"))
from kitty_pty import InlineGame, brightness


class Game(InlineGame):
    trace_var = "BASHED_EARTH_TRACE"
    skip_probe = "BASHED_EARTH_SKIP_PROBE"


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
        check(g.ready(), "Kitty key events negotiated and the title is running")
        st = g.wait_for(lambda s: s.get("screen") == "1")
        check(st.get("state") == "0" and st.get("screen") == "1", "it opens on the title")
        check(st.get("inline") == "1", "it knows its frames travel inline (plain Auto backdrops)")
        check(st.get("cursor") == "0", "the title stays on the first row until input")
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

        g.send(b"\x1b[27;1:1u\x1b[27;1:2u\x1b[27;1:3u", 0.4)
        st = g.wait_for(lambda s: s.get("state") == "6")
        check(st.get("state") == "6", "held Escape pauses once")
        g.key("esc")
        st = g.wait_for(lambda s: s.get("state") == "2")
        check(st.get("state") == "2", "a fresh Escape resumes")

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
        check(g.pump(0.4), "Ctrl+C keeps the title open")
        g.key("esc")
        os.write(g.fd, b"\r")
        code = g.exit_code()
        check(code == 0, "explicit quit restores the terminal")
        check(b"\x1b[?1049l" in g.output, "and restores the terminal")

    if failures:
        print("pty-smoke: %d failure(s)" % len(failures))
        return 1
    print("pty-smoke: all checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
