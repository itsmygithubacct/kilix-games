#!/usr/bin/env python3
"""test-embed-live.py SCRATCH - the sandbox Kilix's panes against a real engine.

Not part of `make test`: it needs a private Kilix engine, its pty broker and a
Kilix CLI checkout, named by PUZZLLM_KILIX_BIN, PUZZLLM_PTY_BROKER and
PUZZLLM_KILIX_CLI_ROOT (PUZZLLM_KITTEN when the kitten is elsewhere), plus
bwrap and Xvfb. The coding agent is a stand-in Codex written here.

PUZZLLM_EMBED_LIVE_EXPECT=embed (the default) requires embedded windows: the
bridge names each pane's cell map, the game's own drawing code paints it, and
typing, keys, the agent's wheel, resizing and Goal reach the panes. =ppm requires the
screenshot path instead (an engine without embedded windows, or
PUZZLLM_KILIX_EMBED=0): pictures appear, no map is named, and typing and Goal
still work.
"""
import base64
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parents[1]

FAKE_CODEX = """#!/bin/bash
# Stand-in Codex: signed in; records each line it is sent.
case " $* " in *" login "*) exit 0 ;; esac
seq 1 120
printf 'embed-agent ready\\n'
: > /kilix/working
while IFS= read -r line; do
    printf '%s\\n' "$line" >> /kilix/received
    printf 'got: %s\\n' "$line"
done
"""


def wait_for(check, what, proc, seconds=30):
    stop = time.monotonic() + seconds
    while time.monotonic() < stop:
        value = check()
        if value:
            return value
        if proc.poll() is not None:
            raise AssertionError(f"the sandbox Kilix exited ({proc.returncode}) waiting for {what}")
        time.sleep(0.15)
    raise AssertionError(f"timed out waiting for {what}")


def text_of(frame):
    lines = []
    for y in range(frame.rows):
        row = frame.cells[y * frame.cols:(y + 1) * frame.cols]
        lines.append("".join(chr(c.ch) if c.ch else " " for c in row).rstrip())
    return lines


def main():
    scratch = Path(sys.argv[1]).resolve()
    expect = os.environ.get("PUZZLLM_EMBED_LIVE_EXPECT", "embed")
    shutil.rmtree(scratch, ignore_errors=True)
    scratch.mkdir(parents=True)
    state = scratch / "state"
    (state / "workspace").mkdir(parents=True)
    fake = scratch / "fake-codex"
    fake.write_text(FAKE_CODEX)
    fake.chmod(0o755)
    env = dict(os.environ, PUZZLLM_STATE=str(state), PUZZLLM_AGENT="codex", PUZZLLM_CODEX=str(fake),
               LIBGL_ALWAYS_SOFTWARE="1")
    log = (scratch / "session.log").open("w")
    kx = state / "kx"
    proc = subprocess.Popen([str(HERE / "libexec" / "puzzllm-kilix"), "session"], env=env,
                            stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
    sock = None
    try:
        wait_for(lambda: (kx / "bridge.sock").exists(), "the bridge socket", proc)
        sock = socket.socket(socket.AF_UNIX)
        sock.connect(str(kx / "bridge.sock"))

        def send(line):
            sock.sendall((line + "\n").encode())

        # What the game sends first: pixel sizes, then its font's grid.
        send("resize agent 960 700")
        send("resize shell 640 360")
        send("cells agent 96 38 10 18")
        send("cells shell 64 18 10 18")
        workspace = state / "workspace"
        wait_for(lambda: (workspace / "working").exists(), "the stand-in agent", proc)

        def type_text(pane, text):
            send(f"type {pane} " + base64.b64encode(text.encode()).decode())

        if expect == "ppm":
            wait_for(lambda: (kx / "frames" / "agent.ppm").exists() and (kx / "frames" / "shell.ppm").exists(),
                     "screenshots", proc)
            assert not (kx / "frames" / "agent.embed").exists(), "a map was named without embedded windows"
            type_text("shell", "echo typed > /kilix/typed\n")
            wait_for(lambda: (workspace / "typed").exists(), "typing into the shell", proc)
            send("goal agent")
            wait_for(lambda: (workspace / "received").exists(), "Goal", proc)
            assert (workspace / "received").read_text() == "complete the goal in GOAL.md\n"
            print("PASS screenshots: pictures, typing and Goal; no cell map named")
            return 0

        sys.path.insert(0, str(HERE / "third_party" / "kilix-embed-pane" / "python"))
        import kilix_embed_pane as kep

        def reader(pane):
            name = wait_for(lambda: (kx / "frames" / f"{pane}.embed").exists() and
                            (kx / "frames" / f"{pane}.embed").read_text().strip(), f"the {pane} map", proc)
            assert name.startswith("rt/embed/") and "/" not in name[9:], name
            return kep.MapReader(str(kx / name))

        agent, shell = reader("agent"), reader("shell")
        latest = {}

        def frame(r, key):
            f = r.read()
            if f:
                latest[key] = f
            return latest.get(key)

        def shell_shows(needle):
            def check():
                f = frame(shell, "shell")
                return f is not None and any(line == needle or line.endswith(" " + needle) or needle == line.strip()
                                             for line in text_of(f))
            return check

        f = wait_for(lambda: frame(agent, "agent"), "an agent frame", proc)
        assert (f.cols, f.rows) == (96, 38), (f.cols, f.rows)
        wait_for(lambda: any("embed-agent ready" in line for line in text_of(frame(agent, "agent"))),
                 "the agent's output in its cells", proc)
        f = wait_for(lambda: frame(shell, "shell"), "a shell frame", proc)
        assert (f.cols, f.rows) == (64, 18), (f.cols, f.rows)

        # One write, as the game types.
        type_text("shell", "echo embed-ok-$((6*7))\n")
        wait_for(shell_shows("embed-ok-42"), "typed text running in the shell", proc)
        # A key: the text is typed without a newline, then Return is a key.
        type_text("shell", "echo key-ok-$((5+5))")
        time.sleep(0.3)
        send("key shell Return")
        wait_for(shell_shows("key-ok-10"), "Return as a key", proc)
        # The wheel: the agent printed history above its screen (the shell
        # pane is tmux on the alternate screen, which has none).
        send("scroll agent -5 20,20")
        wait_for(lambda: frame(agent, "agent") and latest["agent"].view_offset > 0, "the wheel scrolling back", proc)
        send("scroll agent 40 20,20")
        wait_for(lambda: frame(agent, "agent") and latest["agent"].view_offset == 0, "the wheel back to live", proc)
        # A new grid from the game resizes the window.
        send("cells shell 50 12 10 18")
        wait_for(lambda: frame(shell, "shell") and (latest["shell"].cols, latest["shell"].rows) == (50, 12),
                 "the shell resized to 50x12", proc)
        # Goal reaches only the coding window, by send-text and Enter.
        send("goal agent")
        wait_for(lambda: (workspace / "received").exists(), "Goal", proc)
        assert (workspace / "received").read_text() == "complete the goal in GOAL.md\n"
        assert not (kx / "frames" / "agent.ppm").exists(), "the embedded path took a screenshot"

        # The game's drawing code paints the live map.
        draw = HERE / "build" / "embed-live-draw"
        out = subprocess.run([str(draw), str(state), "960", "700"], capture_output=True, text=True, timeout=30)
        print(out.stdout.strip())
        assert out.returncode == 0, out.stdout + out.stderr

        # Closing the agent withdraws its map; focus relaunches it.
        send("close-agent")
        wait_for(lambda: not (kx / "frames" / "agent.embed").exists(), "the closed agent's map withdrawn", proc)
        (workspace / "working").unlink()
        send("focus agent")
        wait_for(lambda: (kx / "frames" / "agent.embed").exists() and (workspace / "working").exists(),
                 "the agent relaunched", proc)
        print("PASS embedded windows: maps named, cells drawn, typing, keys, wheel, resize, Goal, close and relaunch")
        return 0
    finally:
        if sock:
            sock.close()
        try:
            os.killpg(proc.pid, 15)
        except ProcessLookupError:
            pass
        try:
            proc.wait(10)
        except subprocess.TimeoutExpired:
            os.killpg(proc.pid, 9)
            proc.wait()
        log.close()


if __name__ == "__main__":
    sys.exit(main())
