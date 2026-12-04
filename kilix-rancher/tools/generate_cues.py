#!/usr/bin/env python3
"""Synthesize Kilix Rancher's procedural event cues.

Writes six original sound effects into assets/sfx/:

  parry.wav, parry_v02.wav      a bright ringing deflection (guard parry)
  stagger.wav, stagger_v02.wav  a dizzy, wobbling thump (a fighter staggers)
  cup_win.wav                   a festival fanfare for sweeping a seasonal cup
  hall_entry.wav                a warm, stately chime for joining the Hall of Embers

Everything is built from sine partials, simple envelopes and a seeded
pseudo-random noise source (no samples, recordings or third-party audio), so
the files are covered by the repository's MIT licence. Python 3 standard
library only; the same Python on the same platform writes identical bytes.

Levels match the rest of the bank, measured as the loudest 100 ms window:
parry and stagger sit with the hits (about -14 dB, peaks at most -9 dBFS),
the cup and Hall fanfares with the victory cue (about -10 dB, peaks at most
-7 dBFS). Mono, 44.1 kHz, signed 16-bit PCM.

Usage: python3 tools/generate_cues.py [--out DIR]
"""

import argparse
import hashlib
import math
import os
import struct
import sys
import wave

RATE = 44100
TAU = 2.0 * math.pi


class Noise:
    """Deterministic white noise (xorshift32), independent of Python's RNG."""

    def __init__(self, seed):
        self.state = seed & 0xFFFFFFFF or 1

    def __call__(self):
        x = self.state
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        self.state = x
        return x / 2147483647.5 - 1.0


def silence(seconds):
    return [0.0] * int(round(seconds * RATE))


def mix_into(buf, start, samples, gain=1.0):
    """Add a segment at `start` seconds. Every segment gets a 1 ms raised-
    cosine fade-in and an 8 ms fade-out so no layer ends in a click."""
    samples = list(samples)
    n = len(samples)
    for count, at_end in ((int(0.001 * RATE), False), (int(0.008 * RATE), True)):
        for i in range(min(count, n)):
            w = 0.5 - 0.5 * math.cos(math.pi * i / count)
            samples[n - 1 - i if at_end else i] *= w
    offset = int(round(start * RATE))
    need = offset + len(samples)
    if need > len(buf):
        buf.extend([0.0] * (need - len(buf)))
    for i, s in enumerate(samples):
        buf[offset + i] += s * gain


def bell(freq, seconds, partials, decay, attack=0.002):
    """Additive bell/chime: partials are (ratio, amplitude, decay multiplier)."""
    n = int(round(seconds * RATE))
    out = [0.0] * n
    for ratio, amp, dmul in partials:
        f = freq * ratio
        if f >= RATE * 0.45:
            continue
        k = decay * dmul
        step = TAU * f / RATE
        for i in range(n):
            t = i / RATE
            env = math.exp(-t * k)
            if t < attack:
                env *= t / attack
            out[i] += amp * env * math.sin(step * i)
    return out


def tone(freq_fn, seconds, env_fn, harmonics=((1, 1.0),)):
    """A tone whose frequency follows freq_fn(t); phase-accumulated."""
    n = int(round(seconds * RATE))
    out = [0.0] * n
    phase = 0.0
    for i in range(n):
        t = i / RATE
        phase += TAU * freq_fn(t) / RATE
        s = 0.0
        for h, a in harmonics:
            s += a * math.sin(phase * h)
        out[i] = s * env_fn(t)
    return out


def noise_burst(seed, seconds, decay, lowpass_hz):
    rnd = Noise(seed)
    n = int(round(seconds * RATE))
    alpha = 1.0 - math.exp(-TAU * lowpass_hz / RATE)
    y = 0.0
    out = [0.0] * n
    for i in range(n):
        y += alpha * (rnd() - y)
        out[i] = y * math.exp(-(i / RATE) * decay)
    return out


def loudness_db(samples):
    """Loudest 100 ms window, in dB RMS: the bank's level measure."""
    win = min(len(samples), int(0.1 * RATE))
    acc = sum(x * x for x in samples[:win])
    best = acc
    for i in range(win, len(samples)):
        acc += samples[i] * samples[i] - samples[i - win] * samples[i - win]
        best = max(best, acc)
    return 10.0 * math.log10(max(best / win, 1e-12))


def limit(samples, ceiling):
    """Look-ahead peak limiter: a smoothed gain envelope, no hard clipping."""
    n = len(samples)
    look = int(0.003 * RATE)
    need = [min(1.0, ceiling / abs(x)) if x else 1.0 for x in samples]
    # Each sample's gain is the smallest gain needed within the look-ahead
    # window, then released slowly so the ring does not pump.
    gain = [1.0] * n
    window = []
    for i in range(n + look):
        if i < n:
            while window and window[-1][1] >= need[i]:
                window.pop()
            window.append((i, need[i]))
        j = i - look
        if j < 0:
            continue
        while window[0][0] < j - look:
            window.pop(0)
        gain[j] = window[0][1]
    release = math.exp(-1.0 / (0.060 * RATE))
    g = 1.0
    for i in range(n):
        g = gain[i] if gain[i] < g else gain[i] + (g - gain[i]) * release
        gain[i] = g
    return [x * gn for x, gn in zip(samples, gain)]


def finish(samples, loud_db, ceiling_dbfs, fade_out=0.02):
    """Remove DC, fade the edges, then match the bank's loudness under a
    peak ceiling (the existing cues are mastered the same way)."""
    n = len(samples)
    mean = sum(samples) / n
    samples = [s - mean for s in samples]
    fade = int(fade_out * RATE)
    for i in range(min(fade, n)):
        samples[n - 1 - i] *= i / fade
    edge = int(0.001 * RATE)
    for i in range(min(edge, n)):
        samples[i] *= i / edge
    ceiling = 10.0 ** (ceiling_dbfs / 20.0)
    for _ in range(4):
        scale = 10.0 ** ((loud_db - loudness_db(samples)) / 20.0)
        samples = limit([s * scale for s in samples], ceiling * 0.98)
    peak = max(abs(s) for s in samples)
    if peak > ceiling:
        samples = [s * ceiling / peak for s in samples]
    return samples


def write_wav(path, samples):
    data = bytearray()
    for s in samples:
        v = int(round(s * 32767.0))
        data += struct.pack("<h", max(-32768, min(32767, v)))
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(bytes(data))


# ---- the cues -------------------------------------------------------------

METAL = ((1.0, 1.0, 1.0), (2.76, 0.55, 1.5), (5.40, 0.30, 2.2), (8.93, 0.16, 3.0))
CHIME = ((1.0, 1.0, 1.0), (2.0, 0.35, 1.4), (3.0, 0.12, 2.0), (4.2, 0.06, 2.6))


def parry(base, seed, sweep):
    """Guard parry: a short whoosh, a padded knock, then a bright ring."""
    buf = silence(0.48)
    # The swipe being turned aside: filtered noise with a quick swell.
    swish = noise_burst(seed, 0.09, 30.0, 2600.0)
    swish = [s * min(1.0, i / (0.02 * RATE)) for i, s in enumerate(swish)]
    mix_into(buf, 0.0, swish, 0.55)
    # Padded knock of paw on paw.
    knock = tone(lambda t: 180.0 - 900.0 * t, 0.07,
                 lambda t: math.exp(-t * 55.0), ((1, 1.0), (2, 0.3)))
    mix_into(buf, 0.03, knock, 0.6)
    # The ring: an inharmonic, quickly glinting bell with a slight upward glide.
    ring = bell(base, 0.42, METAL, 9.0, attack=0.001)
    mix_into(buf, 0.035, ring, 0.75)
    glint = tone(lambda t: base * 2.0 * (1.0 + sweep * t), 0.12,
                 lambda t: math.exp(-t * 30.0))
    mix_into(buf, 0.04, glint, 0.25)
    return finish(buf, -13.3, -9.0, 0.05)


def stagger(base, seed, wobble_hz):
    """A fighter staggers: a soft body thump and a dizzy, sagging warble."""
    buf = silence(0.62)
    thump = tone(lambda t: 120.0 * math.exp(-t * 9.0) + 45.0, 0.16,
                 lambda t: math.exp(-t * 22.0), ((1, 1.0), (2, 0.25)))
    mix_into(buf, 0.0, thump, 0.9)
    mix_into(buf, 0.0, noise_burst(seed, 0.05, 60.0, 900.0), 0.35)

    def sag(t):
        return base * (1.0 - 0.32 * t / 0.5) * (1.0 + 0.06 * math.sin(TAU * wobble_hz * t))

    def env(t):
        rise = min(1.0, t / 0.03)
        return rise * math.exp(-t * 4.5) * (0.75 + 0.25 * math.sin(TAU * wobble_hz * t))

    warble = tone(sag, 0.52, env, ((1, 1.0), (3, 0.18)))
    mix_into(buf, 0.06, warble, 0.55)
    return finish(buf, -14.0, -9.0, 0.08)


def cup_win():
    """Festival fanfare: a quick rising arpeggio into a ringing major chord."""
    buf = silence(1.7)
    notes = (523.25, 659.25, 783.99, 1046.50)       # C5 E5 G5 C6
    for i, f in enumerate(notes):
        mix_into(buf, 0.09 * i, bell(f, 0.5, CHIME, 6.0), 0.55)
    # Sustained chord, brass-like (odd/even harmonics, soft swell, slow decay).
    chord = (523.25, 659.25, 783.99, 1046.50)
    for f in chord:
        brass = tone(lambda t, f=f: f * (1.0 + 0.004 * math.sin(TAU * 5.5 * t)), 1.32,
                     lambda t: min(1.0, t / 0.06) * math.exp(-t * 1.9),
                     ((1, 1.0), (2, 0.45), (3, 0.22), (4, 0.10)))
        mix_into(buf, 0.36, brass, 0.30)
    # Sparkle on top.
    for i, f in enumerate((2093.0, 2637.0, 3136.0, 2637.0, 3520.0)):
        mix_into(buf, 0.42 + 0.11 * i, bell(f, 0.35, CHIME, 10.0), 0.12)
    # A low festival drum under the chord.
    drum = tone(lambda t: 90.0 * math.exp(-t * 6.0) + 50.0, 0.3,
                lambda t: math.exp(-t * 14.0))
    mix_into(buf, 0.36, drum, 0.6)
    return finish(buf, -8.8, -7.0, 0.25)


def hall_entry():
    """Hall of Embers: slow, warm chimes over a soft rising pad (IV - V - I)."""
    buf = silence(2.3)
    chords = ((349.23, 440.00, 523.25),     # F A C
              (392.00, 493.88, 587.33),     # G B D
              (261.63, 329.63, 392.00, 523.25))  # C E G C
    starts = (0.0, 0.42, 0.84)
    for start, chord in zip(starts, chords):
        last = chord is chords[-1]
        length = 1.45 if last else 0.6
        for f in chord:
            pad = tone(lambda t, f=f: f, length,
                       lambda t, length=length: min(1.0, t / 0.12) *
                       math.exp(-t * (1.4 if last else 3.0)),
                       ((1, 1.0), (2, 0.20), (3, 0.06)))
            mix_into(buf, start, pad, 0.20)
        mix_into(buf, start, bell(chord[-1] * 2.0, 1.2 if last else 0.6, CHIME, 3.5), 0.40)
    # Hearth embers: a faint crackle that fades in under the final chord.
    rnd = Noise(0x4A11E)
    crackle = [0.0] * int(1.3 * RATE)
    for i in range(len(crackle)):
        if rnd() > 0.9965:
            for j in range(min(90, len(crackle) - i)):
                crackle[i + j] += math.exp(-j / 12.0) * (rnd() * 0.5 + 0.5) * \
                    math.sin(j * 1.9)
    mix_into(buf, 0.9, [c * min(1.0, i / (0.4 * RATE)) * math.exp(-i / RATE * 1.2)
                        for i, c in enumerate(crackle)], 0.10)
    return finish(buf, -9.8, -7.0, 0.35)


CUES = (
    ("parry.wav", lambda: parry(1760.0, 0x9A21, 0.25)),
    ("parry_v02.wav", lambda: parry(1568.0, 0x9A22, 0.35)),
    ("stagger.wav", lambda: stagger(330.0, 0x57A1, 7.0)),
    ("stagger_v02.wav", lambda: stagger(294.0, 0x57A2, 5.5)),
    ("cup_win.wav", cup_win),
    ("hall_entry.wav", hall_entry),
)


def main(argv):
    here = os.path.dirname(os.path.abspath(__file__))
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", default=os.path.join(here, "..", "assets", "sfx"))
    args = parser.parse_args(argv)
    os.makedirs(args.out, exist_ok=True)
    for name, make in CUES:
        path = os.path.join(args.out, name)
        tmp = path + ".tmp"
        write_wav(tmp, make())
        os.replace(tmp, path)
        with open(path, "rb") as f:
            digest = hashlib.sha256(f.read()).hexdigest()
        print(f"{name} {digest}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
