"""Exercise --validate-assets using disposable strips and the shipping decoder."""
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zlib


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))


def strip(case):
    """Six synthetic RGBA cells with controlled bounds, alpha and duplicates."""
    width = 6 * 320
    pixels = bytearray((width * 4 + 1) * 320)
    for pose in range(6):
        color = bytes((100, 180, 130 + pose, 255))
        base = 286 if pose == 4 else 304
        x = 120
        if pose == 1:
            if case == "empty":
                continue
            if case == "duplicate":
                color = bytes((100, 180, 130, 255))
            if case == "off ground":
                base -= 8
            if case == "clipped":
                x = 0
        for y in range(base - 100, base):
            offset = y * (width * 4 + 1) + 1 + (pose * 320 + x) * 4
            pixels[offset:offset + 320] = color * 80
    header = struct.pack(">IIBBBBB", width, 320, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
            chunk(b"IDAT", zlib.compress(pixels)) + chunk(b"IEND", b""))


def main():
    root = Path(__file__).resolve().parents[1]
    target = Path("rivals/tuftle_atlas.png")
    with tempfile.TemporaryDirectory() as temp:
        assets = Path(temp)
        for file in (root / "assets").rglob("*"):
            relative = file.relative_to(root / "assets")
            if file.is_file() and relative != target:
                dest = assets / relative
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.symlink_to(file)
        for case in ("missing", "valid", "empty", "duplicate", "off ground", "clipped"):
            if case != "missing":
                (assets / target).write_bytes(strip(case))
            check = subprocess.run([str(root / "kilix-rancher"), "--validate-assets"],
                                   env=dict(os.environ, KILIX_RANCHER_ASSETS=temp),
                                   cwd=temp, capture_output=True, text=True, timeout=15)
            if case == "valid":
                if check.returncode != 0:
                    raise AssertionError(check.stderr)
            elif check.returncode != 1 or f"rival atlas {target}" not in check.stderr:
                raise AssertionError(f"{case}: {check.returncode} {check.stderr}")
    print("PASS: accepted valid poses and rejected five bad rival strips")


if __name__ == "__main__":
    main()
