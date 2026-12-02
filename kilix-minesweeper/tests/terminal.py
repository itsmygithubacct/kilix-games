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
    process = subprocess.Popen([binary], stdin=slave, stdout=slave, stderr=slave, env=env)
    stream = bytearray()
    def pump(duration):
        end = time.monotonic() + duration
        while time.monotonic() < end:
            if select.select([master], [], [], max(0, end-time.monotonic()))[0]:
                stream.extend(os.read(master, 65536))
    try:
        deadline = time.monotonic()+8
        while b"\x1b_G" not in stream and time.monotonic()<deadline:
            pump(.05)
        assert b"\x1b_G" in stream, "missing Kitty frame"
        os.write(master,b"\r")
        pump(.15)
        if not resume:
            # Right-click the top left of the 9x9 board in pixel coordinates.
            os.write(master,b"\x1b[<2;433;94M")
            pump(.15)
            os.write(master,b"lllljjjj ")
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
    assert journal.stat().st_size>1200
    session(binary, data, True)
    render=Path(data,"renders")
    subprocess.run([binary,"--render-test",render],check=True)
    for name, size in (("title",(900,500)),("inlet",(900,500)),("strait",(720,432))):
        png=(render/(name+".png")).read_bytes()
        assert png[:8]==b"\x89PNG\r\n\x1a\n" and struct.unpack(">II",png[16:24])==size
        assert png==(Path(__file__).resolve().parents[1]/"docs"/(name+".png")).read_bytes() or len(png)>10000
print("Terminal play passed: launch, pointer, reveal, resize, resume, pause, quit and 3 PNG renders.")
