#!/usr/bin/env python3
"""Validate committed visual/audio assets without mutating them."""

from __future__ import annotations

import argparse
import hashlib
import math
from pathlib import Path
import wave

from PIL import Image


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[1])
    args = parser.parse_args()
    root = args.root.resolve()
    rooms = ("title", "room", "greenhouse", "observatory", "theatre", "power-station")
    checks = tuple(
        (root / f"assets/art/{name}.ppm", (640, 400), "RGB") for name in rooms
    ) + (
        (root / "assets/art/switch.ppm", (96, 96), "RGB"),
        (root / "assets/art/switch-mask.ppm", (96, 96), "RGB"),
    )
    for path, size, mode in checks:
        with Image.open(path) as image:
            image.load()
            if image.size != size or image.mode != mode:
                raise SystemExit(f"invalid {path.name}: {image.size} {image.mode}")
            colors = image.getcolors(maxcolors=size[0] * size[1])
            if size == (640, 400) and (colors is None or len(colors) < 256):
                raise SystemExit(f"{path.name} is unexpectedly flat")
        print(f"visual: {path.name} {size[0]}x{size[1]} sha256={digest(path)[:16]}")

    mask_path = root / "assets/art/switch-mask.ppm"
    with Image.open(mask_path) as mask_image:
        channels = mask_image.split()
        if channels[0].tobytes() != channels[1].tobytes() or channels[0].tobytes() != channels[2].tobytes():
            raise SystemExit("switch mask is not grayscale")
        histogram = channels[0].histogram()
        if histogram[0] < 100 or histogram[255] < 2_000 or sum(histogram[1:255]) < 10:
            raise SystemExit("switch mask lacks transparent/solid/antialiased pixels")

    wav_path = root / "assets/sfx/light-switch.wav"
    with wave.open(str(wav_path), "rb") as wav:
        if (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) != (1, 2, 44_100):
            raise SystemExit("light-switch.wav must be mono PCM16 at 44.1kHz")
        frames = wav.getnframes()
        if not 4_000 <= frames <= 10_000:
            raise SystemExit(f"light-switch.wav has unexpected length: {frames}")
        payload = wav.readframes(frames)
        if payload == bytes(len(payload)):
            raise SystemExit("light-switch.wav is silent")
    print(f"audio: {wav_path.name} {frames} frames sha256={digest(wav_path)[:16]}")

    cues = {
        "sfx/ui-move.wav": (0.01, 0.2), "sfx/ui-select.wav": (0.05, 0.5),
        "sfx/ui-back.wav": (0.05, 0.5), "sfx/deny.wav": (0.05, 0.5),
        "sfx/hint.wav": (0.2, 1.5), "sfx/star.wav": (0.1, 1.0),
        "sfx/spark.wav": (0.03, 0.5), "sfx/unlock.wav": (0.3, 2.0),
        "sfx/solve.wav": (0.5, 3.0), "music/workshop-loop.wav": (10.0, 60.0),
        "music/greenhouse-loop.wav": (10.0, 60.0),
        "music/observatory-loop.wav": (10.0, 60.0),
        "music/theatre-loop.wav": (10.0, 60.0),
        "music/power-station-loop.wav": (10.0, 60.0),
    }
    music_rms = []
    for relative, (shortest, longest) in cues.items():
        path = root / "assets" / relative
        with wave.open(str(path), "rb") as wav:
            if (wav.getnchannels(), wav.getsampwidth(), wav.getframerate()) != (1, 2, 44_100):
                raise SystemExit(f"{relative} must be mono PCM16 at 44.1kHz")
            seconds = wav.getnframes() / 44_100
            payload = wav.readframes(wav.getnframes())
        if not shortest <= seconds <= longest:
            raise SystemExit(f"{relative} has unexpected length {seconds:.3f}s")
        if payload == bytes(len(payload)):
            raise SystemExit(f"{relative} is silent")
        if relative.startswith("music/"):
            samples = memoryview(payload).cast("h")
            rms = math.sqrt(sum(v * v for v in samples) / len(samples)) / 32767
            music_rms.append((relative, rms))
        print(f"audio: {relative} {seconds:.3f}s sha256={digest(path)[:16]}")
    # Room loops crossfade into each other: keep them within 1.5 dB.
    loudest = max(r for _, r in music_rms)
    for relative, rms in music_rms:
        if 20 * math.log10(loudest / rms) > 1.5:
            raise SystemExit(f"{relative} is {20 * math.log10(loudest / rms):.1f} dB "
                             "quieter than the loudest music loop")
    print(f"audio: {len(music_rms)} music loops levelled within 1.5 dB")
    print("asset validation: ok")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
