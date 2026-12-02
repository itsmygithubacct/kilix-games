#!/usr/bin/env python3
"""Synthesize Kilix Lights' interface cues and music loop deterministically.

Every sound is built here from sine partials, filtered pseudo-random noise and
simple envelopes; nothing is sampled or recorded. Output is mono PCM16 at
44.1 kHz, the only format pcm-mixer loads. Run from the game directory:

    python3 tools/generate_audio.py assets

The light-switch cue has its own generator (tools/generate_lightswitch.py).
"""

from __future__ import annotations

import argparse
import math
from pathlib import Path
import struct
import wave

RATE = 44_100
TAU = 2.0 * math.pi


class Noise:
    """Deterministic white noise (32-bit LCG)."""

    def __init__(self, seed: int) -> None:
        self.state = seed & 0xFFFFFFFF

    def next(self) -> float:
        self.state = (self.state * 1_664_525 + 1_013_904_223) & 0xFFFFFFFF
        return ((self.state >> 8) / 0xFFFFFF) * 2.0 - 1.0


def midi_hz(note: float) -> float:
    return 440.0 * 2.0 ** ((note - 69.0) / 12.0)


def buffer(seconds: float) -> list[float]:
    return [0.0] * round(seconds * RATE)


def add_tone(buf: list[float], start: float, freq: float, length: float,
             gain: float, decay: float, partials=((1.0, 1.0),),
             attack: float = 0.004, wrap: bool = False,
             tremolo: float = 0.0) -> None:
    """Add a decaying tone made of (ratio, amplitude) partials."""
    n = len(buf)
    first = round(start * RATE)
    count = round(length * RATE)
    for i in range(count):
        t = i / RATE
        env = (min(1.0, t / attack) if attack > 0 else 1.0) * math.exp(-t * decay)
        if env < 1e-4 and t > attack:
            break
        # Short release so a note never clicks at its cut-off.
        remaining = length - t
        if remaining < 0.01:
            env *= max(0.0, remaining / 0.01)
        value = 0.0
        for ratio, amp in partials:
            value += amp * math.sin(TAU * freq * ratio * t)
        if tremolo:
            value *= 1.0 - tremolo * (0.5 + 0.5 * math.sin(TAU * 4.2 * t))
        index = first + i
        if wrap:
            index %= n
        elif index >= n:
            break
        buf[index] += gain * env * value


def add_noise(buf: list[float], start: float, length: float, gain: float,
              decay: float, seed: int, brightness: float = 0.6,
              wrap: bool = False) -> None:
    noise = Noise(seed)
    n = len(buf)
    first = round(start * RATE)
    previous = 0.0
    for i in range(round(length * RATE)):
        t = i / RATE
        raw = noise.next()
        value = raw - previous * brightness
        previous = raw
        index = first + i
        if wrap:
            index %= n
        elif index >= n:
            break
        buf[index] += gain * math.exp(-t * decay) * value


def finish(buf: list[float], peak: float = 0.82, fade: int = 64) -> list[int]:
    top = max(abs(v) for v in buf) or 1.0
    scale = peak / top
    frames = [round(max(-0.95, min(0.95, v * scale)) * 32767) for v in buf]
    for i in range(min(fade, len(frames) // 2)):
        frames[i] = round(frames[i] * i / fade)
        frames[-1 - i] = round(frames[-1 - i] * i / fade)
    return frames


def write(path: Path, frames: list[int]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(RATE)
        wav.writeframes(b"".join(struct.pack("<h", f) for f in frames))
    print(f"wrote {path} ({len(frames)} frames, {len(frames) / RATE:.3f}s)")


BELL = ((1.0, 1.0), (2.0, 0.32), (3.01, 0.12), (4.17, 0.06))
SOFT = ((1.0, 1.0), (2.0, 0.18))


def ui_move() -> list[int]:
    buf = buffer(0.045)
    add_tone(buf, 0.0, 2_100.0, 0.045, 0.5, 140.0, SOFT, attack=0.0015)
    add_noise(buf, 0.0, 0.01, 0.25, 420.0, 11)
    return finish(buf, 0.42)


def ui_select() -> list[int]:
    buf = buffer(0.16)
    add_noise(buf, 0.0, 0.012, 0.35, 380.0, 12)
    add_tone(buf, 0.0, midi_hz(84), 0.12, 0.55, 38.0, BELL)
    add_tone(buf, 0.045, midi_hz(91), 0.11, 0.5, 36.0, BELL)
    return finish(buf, 0.6)


def ui_back() -> list[int]:
    buf = buffer(0.16)
    add_noise(buf, 0.0, 0.012, 0.3, 380.0, 13)
    add_tone(buf, 0.0, midi_hz(88), 0.12, 0.5, 40.0, BELL)
    add_tone(buf, 0.05, midi_hz(81), 0.11, 0.5, 34.0, BELL)
    return finish(buf, 0.55)


def deny() -> list[int]:
    buf = buffer(0.2)
    for k, start in enumerate((0.0, 0.085)):
        add_tone(buf, start, 146.0, 0.075, 0.55, 18.0,
                 ((1.0, 1.0), (3.0, 0.33), (5.0, 0.2), (7.0, 0.12)), attack=0.003)
        add_noise(buf, start, 0.02, 0.12, 200.0, 20 + k, 0.2)
    return finish(buf, 0.5)


def hint() -> list[int]:
    buf = buffer(0.7)
    for k, note in enumerate((88, 95, 100)):
        add_tone(buf, 0.06 * k, midi_hz(note), 0.62 - 0.06 * k, 0.45, 6.5, BELL,
                 tremolo=0.15)
    return finish(buf, 0.6, fade=256)


def star() -> list[int]:
    buf = buffer(0.45)
    add_tone(buf, 0.0, midi_hz(96), 0.45, 0.6, 9.0, BELL)
    add_tone(buf, 0.0, midi_hz(103), 0.3, 0.2, 14.0, SOFT)
    add_noise(buf, 0.0, 0.03, 0.08, 160.0, 31, 0.9)
    return finish(buf, 0.62, fade=128)


def spark() -> list[int]:
    buf = buffer(0.11)
    noise = Noise(41)
    t = 0.0
    while t < 0.08:
        add_noise(buf, t, 0.012, 0.6 * math.exp(-t * 25.0), 520.0,
                  int((noise.next() + 1.0) * 1e6), 0.95)
        t += 0.008 + 0.012 * (noise.next() + 1.0) * 0.5
    add_tone(buf, 0.0, 3_300.0, 0.05, 0.12, 90.0, SOFT, attack=0.001)
    return finish(buf, 0.45)


def unlock() -> list[int]:
    buf = buffer(1.0)
    for k, note in enumerate((79, 84, 88, 91)):
        add_tone(buf, 0.09 * k, midi_hz(note), 0.9 - 0.09 * k, 0.4, 5.0, BELL)
    add_noise(buf, 0.0, 0.25, 0.05, 12.0, 51, 0.95)
    return finish(buf, 0.65, fade=256)


def solve() -> list[int]:
    buf = buffer(2.1)
    # A soft "power-down" swell: falling sine with a breathy noise bed.
    n = round(0.45 * RATE)
    phase = 0.0
    for i in range(n):
        t = i / RATE
        freq = 220.0 * math.exp(-t * 3.2)
        phase += TAU * freq / RATE
        buf[i] += 0.35 * math.sin(phase) * math.exp(-t * 5.0) * min(1.0, t / 0.01)
    add_noise(buf, 0.0, 0.4, 0.06, 7.0, 61, 0.3)
    # Then a bright rising bell arpeggio over a warm chord.
    for k, note in enumerate((77, 81, 84, 89, 93)):
        add_tone(buf, 0.32 + 0.085 * k, midi_hz(note), 1.6 - 0.085 * k, 0.42,
                 3.2, BELL)
    for note in (53, 57, 60, 64):
        add_tone(buf, 0.32, midi_hz(note), 1.7, 0.16, 2.0,
                 ((1.0, 1.0), (2.0, 0.25), (3.0, 0.08)), attack=0.06,
                 tremolo=0.2)
    return finish(buf, 0.75, fade=512)


def music() -> list[int]:
    """Eight bars of a gentle electric-piano tune at 90 BPM, loop-seamless."""
    beat = 60.0 / 90.0
    bar = 4 * beat
    buf = buffer(8 * bar)
    chords = [
        (41, (53, 57, 60, 64)),   # Fmaj7
        (38, (50, 53, 57, 60)),   # Dm7
        (46, (50, 53, 57, 58)),   # Bbmaj7
        (48, (52, 55, 58, 60)),   # C7
        (41, (53, 57, 60, 64)),   # Fmaj7
        (45, (52, 55, 57, 60)),   # Am7
        (43, (50, 53, 55, 58)),   # Gm7
        (48, (52, 55, 58, 60)),   # C7
    ]
    melody = [
        [(72, 1), (69, .5), (72, .5), (76, 1.5), (74, .5)],
        [(74, 1), (72, .5), (69, .5), (65, 2)],
        [(70, .5), (74, .5), (77, 1), (76, .5), (74, .5), (72, 1)],
        [(72, 1.5), (70, .5), (69, 1), (67, 1)],
        [(69, .5), (72, .5), (77, 1), (76, 1), (72, 1)],
        [(76, 1), (74, .5), (72, .5), (69, 2)],
        [(67, .5), (70, .5), (74, 1), (72, .5), (70, .5), (69, 1)],
        [(67, 2), (None, 1), (64, 1)],
    ]
    keys = ((1.0, 1.0), (2.0, 0.22), (3.0, 0.05), (14.1, 0.012))
    box = ((1.0, 1.0), (2.0, 0.4), (3.0, 0.1), (5.4, 0.03))
    for b, (root, voicing) in enumerate(chords):
        t0 = b * bar
        for hit, length, gain in ((0.0, 1.6, 0.11), (2.5, 1.4, 0.08)):
            for note in voicing:
                add_tone(buf, t0 + hit * beat, midi_hz(note), length * beat,
                         gain, 1.4, keys, attack=0.008, wrap=True, tremolo=0.25)
        for hit, interval, length in ((0.0, 0, 1.6), (2.0, 7, 0.9), (3.5, 12, 0.45)):
            add_tone(buf, t0 + hit * beat, midi_hz(root + interval),
                     length * beat, 0.26, 2.2,
                     ((1.0, 1.0), (2.0, 0.3), (3.0, 0.08)), attack=0.012, wrap=True)
        at = 0.0
        for note, length in melody[b]:
            if note is not None:
                add_tone(buf, t0 + at * beat, midi_hz(note), length * beat + 0.4,
                         0.17, 3.0, box, attack=0.003, wrap=True)
            at += length
        # Brushed rhythm: soft swish on 2 and 4, faint ticks on off-beats.
        for k in range(8):
            gain = 0.05 if k in (2, 6) else 0.014
            add_noise(buf, t0 + k * beat / 2, 0.18 if k in (2, 6) else 0.05,
                      gain, 16.0 if k in (2, 6) else 60.0, 700 + b * 8 + k, 0.92,
                      wrap=True)
    # A light, circular echo for a sense of room.
    delay = round(beat * 0.75 * RATE)
    echo = buf[:]
    n = len(buf)
    for _ in range(2):
        echo = [echo[i] + 0.22 * echo[(i - delay) % n] for i in range(n)]
    top = max(abs(v) for v in echo) or 1.0
    return [round(max(-0.95, min(0.95, v * 0.6 / top)) * 32767) for v in echo]


CUES = {
    "sfx/ui-move.wav": ui_move,
    "sfx/ui-select.wav": ui_select,
    "sfx/ui-back.wav": ui_back,
    "sfx/deny.wav": deny,
    "sfx/hint.wav": hint,
    "sfx/star.wav": star,
    "sfx/spark.wav": spark,
    "sfx/unlock.wav": unlock,
    "sfx/solve.wav": solve,
    "music/workshop-loop.wav": music,
}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("assets", type=Path, help="the game's assets directory")
    parser.add_argument("--only", help="generate a single relative path")
    args = parser.parse_args()
    for relative, build in CUES.items():
        if args.only and args.only != relative:
            continue
        write(args.assets / relative, build())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
