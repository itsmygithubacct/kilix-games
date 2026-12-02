#!/usr/bin/env python3
"""Synthesise kilix-solitaire's sound effects (original, standard library only).

Writes mono 16-bit 44100 Hz WAVs to assets/sfx/. Every sound is built here
from noise, sine partials and envelopes; the seed is fixed, so the output is
byte-for-byte reproducible.

    python3 tools/make_sfx.py
"""
import math
import os
import random
import struct
import wave

RATE = 44100
OUT = os.path.join(os.path.dirname(__file__), "..", "assets", "sfx")


def env(i, n, attack, release_pow=2.0):
    a = int(attack * RATE)
    if i < a:
        return i / max(1, a)
    t = (i - a) / max(1, n - a)
    return (1.0 - t) ** release_pow


def lowpass(xs, k):
    out, y = [], 0.0
    for x in xs:
        y += k * (x - y)
        out.append(y)
    return out


def highpass(xs, k):
    lp = lowpass(xs, k)
    return [x - y for x, y in zip(xs, lp)]


def noise(n, rng):
    return [rng.uniform(-1.0, 1.0) for _ in range(n)]


def tone(freq, dur, partials=((1, 1.0),), attack=0.004, decay=2.0, vib=0.0):
    n = int(dur * RATE)
    out = []
    for i in range(n):
        t = i / RATE
        f = freq * (1.0 + vib * math.sin(2 * math.pi * 5.5 * t))
        s = sum(a * math.sin(2 * math.pi * f * m * t) for m, a in partials)
        out.append(s * env(i, n, attack, decay))
    return out


def mix(*tracks, offsets=None):
    offsets = offsets or [0.0] * len(tracks)
    n = max(int(o * RATE) + len(t) for t, o in zip(tracks, offsets))
    out = [0.0] * n
    for t, o in zip(tracks, offsets):
        start = int(o * RATE)
        for i, x in enumerate(t):
            out[start + i] += x
    return out


def normalise(xs, peak=0.8):
    m = max(1e-9, max(abs(x) for x in xs))
    return [x * peak / m for x in xs]


def write(name, xs, peak=0.8):
    xs = normalise(xs, peak)
    fade = min(len(xs), 64)
    for i in range(fade):                      # no click at the end
        xs[-1 - i] *= i / fade
    with wave.open(os.path.join(OUT, name + ".wav"), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1, min(1, x)) * 32767)) for x in xs))


def card_snap(rng, dur=0.07, bright=0.35, body=0.12):
    """A card landing: a filtered paper slap with a short low body."""
    n = int(dur * RATE)
    slap = highpass(lowpass(noise(n, rng), bright), 0.02)
    slap = [x * env(i, n, 0.001, 4.0) for i, x in enumerate(slap)]
    thump = tone(140 + rng.uniform(-15, 15), dur, ((1, 1.0), (2, 0.3)), 0.001, 5.0)
    return mix(slap, [x * body for x in thump])


def swish(rng, dur=0.09, rise=True):
    n = int(dur * RATE)
    xs = noise(n, rng)
    out, y = [], 0.0
    for i, x in enumerate(xs):
        t = i / n
        k = 0.05 + 0.45 * (t if rise else 1 - t)
        y += k * (x - y)
        out.append(y * math.sin(math.pi * t) ** 1.5)
    return highpass(out, 0.05)


def bell(freq, dur=0.6, decay=2.6):
    return tone(freq, dur, ((1, 1.0), (2.01, 0.35), (3.02, 0.12), (4.2, 0.05)), 0.002, decay)


def main():
    os.makedirs(OUT, exist_ok=True)
    rng = random.Random(20261202)
    for v in range(3):
        write(f"place{v + 1}", card_snap(rng, 0.075 + 0.01 * v, 0.3 + 0.08 * v), 0.7)
    write("pick", swish(rng, 0.06, True), 0.45)
    write("flip", mix(swish(rng, 0.07, False), [x * 0.5 for x in card_snap(rng, 0.05, 0.5, 0.0)],
                      offsets=[0.0, 0.045]), 0.55)
    # deal: a quick riffle of eight soft snaps
    riffle = [card_snap(rng, 0.05, 0.4 + rng.uniform(-0.05, 0.05), 0.05) for _ in range(9)]
    write("shuffle", mix(*riffle, offsets=[i * 0.045 + rng.uniform(0, 0.01) for i in range(9)]), 0.6)
    write("tick", card_snap(rng, 0.04, 0.55, 0.0), 0.35)
    write("home", mix(bell(1046.5, 0.55), [x * 0.4 for x in bell(1568.0, 0.45, 3.5)],
                      offsets=[0.0, 0.012]), 0.5)
    write("invalid", mix(tone(196, 0.16, ((1, 1.0), (1.5, 0.3)), 0.003, 3.0),
                         tone(185, 0.16, ((1, 0.6),), 0.003, 3.0), offsets=[0.0, 0.06]), 0.45)
    write("click", mix(tone(1800, 0.025, ((1, 1.0),), 0.001, 6.0),
                       [x * 0.3 for x in card_snap(rng, 0.025, 0.7, 0.0)]), 0.35)
    write("hint", mix(*[bell(f, 0.35, 3.0) for f in (1318.5, 1760.0, 2349.3)],
                      offsets=[0.0, 0.07, 0.14]), 0.4)
    write("undo", swish(rng, 0.12, False), 0.45)
    write("stuck", mix(tone(392.0, 0.35, ((1, 1.0), (2, 0.2)), 0.01, 2.0),
                       tone(311.1, 0.5, ((1, 1.0), (2, 0.2)), 0.01, 2.0), offsets=[0.0, 0.22]), 0.4)
    # win: a rising arpeggio over a warm pad, then a sparkle
    notes = [523.25, 659.25, 783.99, 1046.5, 1318.5, 1568.0]
    arp = [bell(f, 0.9, 2.2) for f in notes]
    pad = [x * 0.35 for x in tone(261.63, 2.2, ((1, 1.0), (1.5, 0.4), (2, 0.3)), 0.25, 1.4, 0.004)]
    sparkle = [bell(2093.0 * (1 + 0.5 * (i % 3)), 0.3, 4.0) for i in range(6)]
    write("win", mix(pad, *arp, *sparkle,
                     offsets=[0.0] + [i * 0.11 for i in range(6)] + [0.75 + i * 0.07 for i in range(6)]), 0.75)
    write("start", mix(bell(784.0, 0.5, 3.0), bell(1046.5, 0.6, 3.0), offsets=[0.0, 0.1]), 0.45)
    print("make_sfx: wrote", len(os.listdir(OUT)), "files to", os.path.normpath(OUT))


if __name__ == "__main__":
    main()
