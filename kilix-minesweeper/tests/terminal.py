"""Play a survey across two Kitty sessions, including a resize and a mouse mark."""
import fcntl
import os
import pty
import select
import struct
import subprocess
import sys
import tempfile
import termios
import time
from pathlib import Path

def session(binary, data, resume):
    master, slave = pty.openpty()
    flags = termios.tcgetattr(slave)
    def resize(cols, rows):
        fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, cols*10, rows*20))
    resize(90, 26)
    env = dict(os.environ, XDG_DATA_HOME=data, KITTYFB_SKIP_PROBE="1",
               KILIX_MINESWEEPER_SILENT="1", KITTYFB_TRANSPORT="inline")
    process = subprocess.Popen([binary,"--seed","811"], stdin=slave, stdout=slave, stderr=slave, env=env)
    stream = bytearray()
    def pump(duration):
        end = time.monotonic() + duration
        while time.monotonic() < end:
            if select.select([master], [], [], max(0, end-time.monotonic()))[0]:
                stream.extend(os.read(master, 65536))
    def wait_for_move(cell, cover):
        # Rendering can still be writing the previous frame. Let the game
        # handle the click at the original size before resizing its grid.
        deadline = time.monotonic() + 8
        journal = Path(data, "kilix-minesweeper", "journal-v1")
        while process.poll() is None and time.monotonic() < deadline:
            pump(.05)
            if journal.is_file():
                cells = journal.read_bytes()[16+60+600:16+60+1200]
                if cell == 0:
                    assert cells[40] == 0, "held Escape dismissed pause before Resume"
                if cells[cell] == cover:
                    return
        raise AssertionError(f"missing survey move at cell {cell}")
    try:
        deadline = time.monotonic()+8
        while b"\x1b_G" not in stream and time.monotonic()<deadline:
            pump(.05)
        assert b"\x1b_G" in stream, "missing Kitty frame"
        os.write(master,b"\r")
        pump(.15)
        if not resume:
            # Hold Escape through one repeat, then select Resume. If the
            # repeat dismissed the menu, Enter would open the center cell.
            os.write(master,b"\x1b[27;1:1u\x1b[27;1:2u\x1b[27;1:3u\r")
            # Right-click the top left of the 9x9 board in pixel coordinates.
            os.write(master,b"\x1b[<2;433;94M")
            wait_for_move(0, 1)
            os.write(master,b"lllljjjj ")
            wait_for_move(40, 3)
        else:
            os.write(master,b"p")
            pump(.12)
            os.write(master,b"\r")
        pump(.2)
        resize(72, 23)
        pump(.2)
        os.write(master,b"q")
        deadline=time.monotonic()+5
        while process.poll() is None and time.monotonic()<deadline:
            pump(.05)
        assert process.poll()==0, stream[-300:]
        assert termios.tcgetattr(slave)==flags, "terminal mode leaked"
        assert b"\x1b[?1049l" in stream
    finally:
        if process.poll() is None:
            process.kill()
        process.wait()
        os.close(master)
        os.close(slave)

with tempfile.TemporaryDirectory() as data:
    binary = sys.argv[1]
    session(binary, data, False)
    journal=Path(data,"kilix-minesweeper","journal-v1")
    def board_snapshot():
        # The SDK envelope precedes the version-one journal. This checks the
        # state produced by real terminal events across process boundaries.
        raw=journal.read_bytes()[16:]
        version,preset,logic,volume,transport,cw,ch,cm=struct.unpack_from("=8i",raw)
        w,h,mines,phase,opened,hit,seed=struct.unpack_from("=6iI",raw,32)
        assert (version,w,h,mines,phase)==(1,9,9,10,1)
        assert 0<opened<71
        cover=raw[60+600:60+1200]
        assert cover[0]==1 and cover[40]==3
        return raw[32:1260]
    before=board_snapshot()
    session(binary, data, True)
    assert board_snapshot()==before
    render=Path(data,"renders")
    subprocess.run([binary,"--render-test",render],check=True)
    for name, size in (("title",(900,500)),("inlet",(900,500)),("strait",(720,432)),("strike",(900,500)),("complete",(900,500))):
        png=(render/(name+".png")).read_bytes()
        assert png[:8]==b"\x89PNG\r\n\x1a\n" and struct.unpack(">II",png[16:24])==size
        assert len(png)>10000
    before={p.name:p.read_bytes() for p in render.glob("*.png")}
    subprocess.run([binary,"--render-test",render],check=True)
    assert before=={p.name:p.read_bytes() for p in render.glob("*.png")}
print("Terminal play passed: launch, pointer, reveal, resize, resume, pause, quit and 5 deterministic PNG renders.")
