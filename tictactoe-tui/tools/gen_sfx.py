#!/usr/bin/env python3
"""Deterministic sound bank generator for the graphical tic-tac-toe.

Renders every WAV in assets/sfx/: the board sounds, the menu sounds, the
round stingers and a short looping garden tune. Standard library only; every
sound is synthesised here from sine waves and noise, with no samples or
recordings.

The signal path is pure integer arithmetic. Floating-point transcendentals
(math.sin, math.exp) may differ in the last bit between C libraries, and
`--check` byte-compares a fresh render with the committed files, so the sine
table is built from an integer Taylor series and envelopes are integer
polynomials. The same bytes come out on every machine.

Usage:
  gen_sfx.py --out assets/sfx     write the bank
  gen_sfx.py --check assets/sfx   render in memory and compare byte for byte
"""

from __future__ import annotations

import argparse
import struct
import sys
from array import array
from functools import lru_cache
from itertools import accumulate
from pathlib import Path

SR = 44100
ONE = 1 << 15                  # amplitude scale (Q15)
PHASE_BITS = 24
PHASE_ONE = 1 << PHASE_BITS
TABLE_BITS = 12
TABLE_N = 1 << TABLE_BITS


# ---------- an exact sine table ----------

def _pi_fixed(bits: int) -> int:
    """pi * 2**bits by Machin's formula, in integers."""
    scale = 1 << (bits + 16)

    def atan_inv(n: int) -> int:
        total, term, k, sign = 0, scale // n, 1, 1
        n2 = n * n
        while term:
            total += sign * (term // k)
            term //= n2
            k += 2
            sign = -sign
        return total

    return (16 * atan_inv(5) - 4 * atan_inv(239)) >> 16


def _sine_table() -> list[int]:
    bits = 64
    one = 1 << bits
    pi = _pi_fixed(bits)
    quarter = TABLE_N // 4
    first = []
    for i in range(quarter + 1):
        x = pi * i // (2 * quarter)        # 0 .. pi/2
        term, total, k = x, 0, 1
        while term:
            total += term
            term = -term * x // one * x // one // ((k + 1) * (k + 2))
            k += 2
        first.append((total * ONE + one // 2) >> bits)
    table = []
    for i in range(TABLE_N):
        q, r = divmod(i, quarter)
        if q == 0:
            v = first[r]
        elif q == 1:
            v = first[quarter - r]
        elif q == 2:
            v = -first[r]
        else:
            v = -first[quarter - r]
        table.append(v)
    return table


SINE = _sine_table()


def sine(phase: int) -> int:
    return SINE[(phase >> (PHASE_BITS - TABLE_BITS)) & (TABLE_N - 1)]


# ---------- building blocks ----------

def ms(n: int) -> int:
    return SR * n // 1000


def inc(freq_mhz: int) -> int:
    """Phase increment for a frequency in milli-hertz."""
    return freq_mhz * PHASE_ONE // (SR * 1000)


def hz(f: float) -> int:
    """Hertz (as written in the tables below) to milli-hertz, exactly."""
    return int(round(f * 1000))


def env(i: int, n: int, attack: int, power: int) -> int:
    """Q15 envelope: a linear attack then a (1 - t)^power fall to zero."""
    if i < attack:
        return ONE * i // max(1, attack)
    rest = n - attack
    return ONE * (n - i) ** power // rest ** power


@lru_cache(maxsize=None)
def envelope_list(n: int, attack: int, power: int) -> list[int]:
    attack = min(attack, n)
    head = [ONE * i // max(1, attack) for i in range(attack)]
    rest = max(1, n - attack)
    # (1 - t)^power in Q15, built by repeated Q15 products of a linear ramp
    ramp = [ONE * (n - i) // rest for i in range(attack, n)]
    tail = ramp
    for _ in range(power - 1):
        tail = [x * r >> 15 for x, r in zip(tail, ramp)]
    return head + tail


@lru_cache(maxsize=None)
def voice(length: int, a: int, b: int, gain: int, attack: int, power: int,
          harmonics: tuple[tuple[int, int], ...]) -> list[int]:
    """One enveloped voice, from a milli-hertz to b milli-hertz."""
    if length <= 0:
        return []
    if a == b:
        step = inc(a)
        phases = [step * i for i in range(1, length + 1)]
    else:
        phases = list(accumulate(inc(a + (b - a) * i // length) for i in range(length)))
    shift = PHASE_BITS - TABLE_BITS
    mask = TABLE_N - 1
    tab = wavetable(harmonics)
    g = gain
    return [tab[(p >> shift) & mask] * e // ONE * g // ONE
            for p, e in zip(phases, envelope_list(length, attack, power))]


@lru_cache(maxsize=None)
def wavetable(harmonics: tuple[tuple[int, int], ...]) -> list[int]:
    """One period of the summed harmonics."""
    mask = TABLE_N - 1
    return [sum(SINE[(k * mult) & mask] * amp >> 15 for mult, amp in harmonics)
            for k in range(TABLE_N)]


class Bus:
    def __init__(self, length: int):
        self.buf = [0] * length

    def tone(self, start: int, length: int, f0: float, f1: float | None = None,
             gain: int = ONE // 2, attack: int = 40, power: int = 3,
             harmonics: tuple[tuple[int, int], ...] = ((1, ONE),), wrap: bool = False):
        """A sine voice (with optional harmonics) gliding from f0 to f1."""
        f1 = f0 if f1 is None else f1
        n = len(self.buf)
        sig = voice(length, hz(f0), hz(f1), gain, attack, power, harmonics)
        if not wrap:
            sig = sig[:max(0, n - start)]
        self.add(start, sig)

    def add(self, start: int, sig: list[int]):
        n = len(self.buf)
        while sig:
            start %= n
            part = sig[:n - start]
            end = start + len(part)
            self.buf[start:end] = [x + y for x, y in zip(self.buf[start:end], part)]
            sig = sig[len(part):]
            start = end

    def noise(self, start: int, length: int, gain: int, cutoff: int, seed: int,
              attack: int = 8, power: int = 4):
        """Filtered white noise. cutoff is a one-pole coefficient in Q16."""
        x = seed or 1
        y = 0
        n = len(self.buf)
        for i in range(length):
            t = start + i
            if t >= n:
                break
            x ^= (x << 13) & 0xFFFFFFFF
            x ^= x >> 17
            x ^= (x << 5) & 0xFFFFFFFF
            w = (x & 0xFFFF) - 0x8000
            y += (w - y) * cutoff >> 16
            e = env(i, length, attack, power)
            self.buf[t] += y * e // ONE * gain // ONE

    def pcm(self, peak: int = 26000) -> bytes:
        top = max(1, max(map(abs, self.buf)))
        if top > peak:
            vals = [v * peak // top for v in self.buf]
        else:
            vals = [max(-32768, min(32767, v)) for v in self.buf]
        out = array("h", vals)
        if sys.byteorder != "little":
            out.byteswap()
        return out.tobytes()


def wav(pcm: bytes) -> bytes:
    fmt = struct.pack("<HHIIHH", 1, 1, SR, SR * 2, 2, 16)
    body = b"WAVE" + b"fmt " + struct.pack("<I", len(fmt)) + fmt + \
        b"data" + struct.pack("<I", len(pcm)) + pcm
    return b"RIFF" + struct.pack("<I", len(body)) + body


BELL = ((1, ONE), (2, ONE * 3 // 10), (3, ONE // 8), (5, ONE // 20))
SOFT = ((1, ONE), (2, ONE // 6))
REED = ((1, ONE), (3, ONE // 3), (5, ONE // 6), (7, ONE // 12))

# Note names to Hz (equal temperament, A4 = 440), written out so no pow()
# is needed.
NOTE = {
    "D3": 146.832, "E3": 164.814, "F#3": 184.997, "G3": 195.998, "A3": 220.0,
    "B3": 246.942, "C4": 261.626, "D4": 293.665, "E4": 329.628, "F#4": 369.994,
    "G4": 391.995, "A4": 440.0, "B4": 493.883, "C5": 523.251, "D5": 587.330,
    "E5": 659.255, "F#5": 739.989, "G5": 783.991, "A5": 880.0, "B5": 987.767,
    "D6": 1174.659, "E6": 1318.510, "A2": 110.0, "B2": 123.471, "G2": 97.999,
}


# ---------- the sounds ----------

def place_x(variant: int) -> bytes:
    # a bright wooden tap with a short chime above it
    pitch = (NOTE["A5"], NOTE["B5"], NOTE["G5"])[variant]
    b = Bus(ms(260))
    b.noise(0, ms(35), ONE * 7 // 10, 22000, 0x51 + variant, attack=4, power=5)
    b.tone(0, ms(70), 240 + 20 * variant, 150, ONE * 6 // 10, attack=20, power=3)
    b.tone(ms(4), ms(240), pitch, None, ONE * 4 // 10, attack=60, power=4, harmonics=BELL)
    return wav(b.pcm(22000))


def place_o(variant: int) -> bytes:
    # a rounder glass "bloop" that rises a little
    root = (NOTE["E5"], NOTE["D5"], NOTE["F#5"])[variant]
    b = Bus(ms(300))
    b.noise(0, ms(20), ONE * 3 // 10, 9000, 0x77 + variant, attack=4, power=5)
    b.tone(0, ms(280), root * 0.8, root, ONE * 6 // 10, attack=120, power=3, harmonics=SOFT)
    b.tone(ms(10), ms(220), root * 2, None, ONE // 7, attack=200, power=4)
    return wav(b.pcm(21000))


def drop(variant: int) -> bytes:
    # a disc sliding down a slot and settling
    b = Bus(ms(240))
    b.tone(0, ms(150), 520 - 40 * variant, 190, ONE // 3, attack=80, power=2, harmonics=SOFT)
    b.noise(ms(140), ms(60), ONE * 6 // 10, 14000, 0x91 + variant, attack=4, power=4)
    b.tone(ms(140), ms(100), 130, 95, ONE * 7 // 10, attack=20, power=3)
    return wav(b.pcm(22000))


def hover() -> bytes:
    b = Bus(ms(45))
    b.tone(0, ms(45), 2100, 2300, ONE // 2, attack=30, power=4)
    return wav(b.pcm(9000))


def select() -> bytes:
    b = Bus(ms(220))
    b.tone(0, ms(120), NOTE["E5"], None, ONE // 2, attack=40, power=3, harmonics=BELL)
    b.tone(ms(60), ms(160), NOTE["B5"], None, ONE // 2, attack=40, power=3, harmonics=BELL)
    return wav(b.pcm(15000))


def back() -> bytes:
    b = Bus(ms(220))
    b.tone(0, ms(120), NOTE["B4"], None, ONE // 2, attack=40, power=3, harmonics=BELL)
    b.tone(ms(60), ms(160), NOTE["E4"], None, ONE // 2, attack=40, power=3, harmonics=BELL)
    return wav(b.pcm(14000))


def win() -> bytes:
    # a rising major arpeggio that rings out over a soft chord
    b = Bus(ms(1500))
    for k, name in enumerate(("D5", "F#5", "A5", "D6", "E6")):
        b.tone(ms(90 * k), ms(900), NOTE[name], None, ONE * 4 // 10, attack=50, power=3, harmonics=BELL)
    for name in ("D4", "A4", "F#4"):
        b.tone(ms(300), ms(1200), NOTE[name], None, ONE // 5, attack=ms(120), power=2, harmonics=SOFT)
    b.noise(ms(360), ms(700), ONE // 10, 30000, 0x3a, attack=ms(50), power=3)
    return wav(b.pcm(26000))


def lose() -> bytes:
    # three slow falling notes, warm rather than harsh
    b = Bus(ms(1300))
    for k, name in enumerate(("A4", "F#4", "D4")):
        b.tone(ms(220 * k), ms(700), NOTE[name], NOTE[name] * 0.985, ONE * 4 // 10,
               attack=ms(20), power=3, harmonics=SOFT)
    b.tone(ms(440), ms(850), NOTE["D3"], None, ONE // 4, attack=ms(60), power=2, harmonics=SOFT)
    return wav(b.pcm(22000))


def draw() -> bytes:
    b = Bus(ms(1000))
    b.tone(0, ms(700), NOTE["A4"], None, ONE * 4 // 10, attack=ms(15), power=3, harmonics=BELL)
    b.tone(ms(200), ms(780), NOTE["E5"], None, ONE * 4 // 10, attack=ms(15), power=3, harmonics=BELL)
    b.tone(ms(200), ms(780), NOTE["A3"], None, ONE // 5, attack=ms(60), power=2, harmonics=SOFT)
    return wav(b.pcm(20000))


def undo() -> bytes:
    b = Bus(ms(200))
    b.tone(0, ms(190), 900, 420, ONE // 2, attack=40, power=2, harmonics=SOFT)
    b.noise(0, ms(120), ONE // 6, 8000, 0x12, attack=ms(20), power=2)
    return wav(b.pcm(14000))


def deny() -> bytes:
    b = Bus(ms(200))
    b.tone(0, ms(80), 170, 160, ONE // 2, attack=30, power=2, harmonics=REED)
    b.tone(ms(100), ms(90), 160, 150, ONE // 2, attack=30, power=2, harmonics=REED)
    return wav(b.pcm(13000))


def capture() -> bytes:
    # a sweep up into a bright three-note chord
    b = Bus(ms(800))
    b.tone(0, ms(180), 300, 1200, ONE // 3, attack=ms(120), power=1, harmonics=SOFT)
    b.noise(0, ms(200), ONE // 6, 20000, 0x44, attack=ms(150), power=1)
    for name in ("D5", "A5", "F#5"):
        b.tone(ms(170), ms(620), NOTE[name], None, ONE * 3 // 10, attack=30, power=3, harmonics=BELL)
    return wav(b.pcm(24000))


def lantern() -> bytes:
    # a shimmer of small bells, like a lantern catching
    b = Bus(ms(1800))
    seq = ("A5", "D6", "B5", "E6", "F#5", "A5", "D6")
    for k, name in enumerate(seq):
        b.tone(ms(70 * k), ms(1100), NOTE[name], None, ONE * 3 // 10, attack=40, power=4, harmonics=BELL)
    b.tone(0, ms(1700), NOTE["D4"], None, ONE // 5, attack=ms(300), power=2, harmonics=SOFT)
    b.noise(ms(100), ms(1200), ONE // 12, 34000, 0x6e, attack=ms(200), power=3)
    return wav(b.pcm(24000))


def garden_loop() -> bytes:
    """Four bars at 72 beats a minute: a soft pad, a low pulse and a
    pentatonic pluck tune chosen by a fixed-seed generator. Tails wrap
    round to the start so the loop has no seam."""
    beat = SR * 60 // 72
    bars = 4
    n = beat * 4 * bars
    b = Bus(n)
    chords = (("D3", "A3", "F#4"), ("B2", "F#3", "D4"), ("G2", "D4", "B3"), ("A2", "E4", "C5"))
    for bar, chord in enumerate(chords):
        start = bar * 4 * beat
        for name in chord:
            b.tone(start, 4 * beat + beat // 2, NOTE[name], None, ONE // 7,
                   attack=beat, power=1, harmonics=SOFT, wrap=True)
        b.tone(start, beat * 2, NOTE[chord[0]] / 2 if NOTE[chord[0]] > 120 else NOTE[chord[0]],
               None, ONE // 6, attack=ms(30), power=2, wrap=True)
        b.tone(start + 2 * beat, beat * 2, NOTE[chord[0]] * 1.4983 / 2 if NOTE[chord[0]] > 120
               else NOTE[chord[0]] * 1.4983, None, ONE // 9, attack=ms(30), power=2, wrap=True)
    scale = ("D5", "E5", "F#5", "A5", "B5", "D6", "A4", "B4")
    x = 0x2468ACE1
    eighth = beat // 2
    for step in range(bars * 8):
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        if step % 8 in (3, 7) or (x >> 8) % 5 == 0:
            continue                       # rests keep it airy
        name = scale[(x >> 3) % len(scale)]
        b.tone(step * eighth, ms(900), NOTE[name], None, ONE // 6, attack=30, power=4,
               harmonics=BELL, wrap=True)
    return wav(b.pcm(16000))


def bank() -> dict[str, bytes]:
    files: dict[str, bytes] = {}
    for v in range(3):
        suffix = "" if v == 0 else f"_v{v + 1}"
        files[f"place_x{suffix}.wav"] = place_x(v)
        files[f"place_o{suffix}.wav"] = place_o(v)
    for v in range(2):
        suffix = "" if v == 0 else f"_v{v + 1}"
        files[f"drop{suffix}.wav"] = drop(v)
    for name, fn in (("hover", hover), ("select", select), ("back", back), ("win", win),
                     ("lose", lose), ("draw", draw), ("undo", undo), ("deny", deny),
                     ("capture", capture), ("lantern", lantern), ("garden_loop", garden_loop)):
        files[f"{name}.wav"] = fn()
    return files


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    g = ap.add_mutually_exclusive_group(required=True)
    g.add_argument("--out", type=Path, help="write the bank into this directory")
    g.add_argument("--check", type=Path, help="compare the bank in this directory")
    args = ap.parse_args()
    files = bank()
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)
        for name, data in sorted(files.items()):
            (args.out / name).write_bytes(data)
        print(f"gen_sfx: wrote {len(files)} files to {args.out}")
        return 0
    bad = 0
    for name, data in sorted(files.items()):
        path = args.check / name
        if not path.is_file():
            print(f"gen_sfx: missing {path}", file=sys.stderr)
            bad += 1
        elif path.read_bytes() != data:
            print(f"gen_sfx: {path} differs from a fresh render", file=sys.stderr)
            bad += 1
    extra = sorted(p.name for p in args.check.glob("*.wav") if p.name not in files)
    for name in extra:
        print(f"gen_sfx: unexpected {args.check / name}", file=sys.stderr)
        bad += 1
    if bad:
        return 1
    print(f"gen_sfx: {len(files)} sound files match a fresh render")
    return 0


if __name__ == "__main__":
    sys.exit(main())
