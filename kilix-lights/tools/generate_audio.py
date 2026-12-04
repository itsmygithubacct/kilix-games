#!/usr/bin/env python3
"""Synthesize Kilix Lights' interface cues and room music loops deterministically.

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


# ------------------------------------------------------------ room music
#
# Each room has its own loop, written for this game in the same way as the
# workshop tune: every note below is placed by hand and synthesized from sine
# partials and filtered noise. Notes that ring past the end wrap round to the
# start so each loop is seamless, and every loop is levelled to the workshop
# loop's loudness (RMS) so a room change never jumps in volume.

MUSIC_RMS = 0.118
MUSIC_PEAK = 0.62


def add_sweep(buf: list[float], start: float, f0: float, f1: float,
              length: float, gain: float, attack: float = 0.004,
              wrap: bool = True) -> None:
    """A sine whose pitch glides exponentially from f0 to f1."""
    n = len(buf)
    first = round(start * RATE)
    count = round(length * RATE)
    phase = 0.0
    for i in range(count):
        t = i / RATE
        freq = f0 * (f1 / f0) ** (t / length)
        phase += TAU * freq / RATE
        env = min(1.0, t / attack) * (1.0 - t / length) ** 2
        index = first + i
        if wrap:
            index %= n
        elif index >= n:
            break
        buf[index] += gain * env * math.sin(phase)


def add_kick(buf: list[float], start: float, gain: float) -> None:
    add_sweep(buf, start, 110.0, 42.0, 0.28, gain, attack=0.002)


def echo(buf: list[float], delay_seconds: float, feedback: float,
         passes: int) -> list[float]:
    """Circular feedback echo, so the tail of the loop feeds its start."""
    delay = round(delay_seconds * RATE)
    out = buf[:]
    n = len(out)
    for _ in range(passes):
        out = [out[i] + feedback * out[(i - delay) % n] for i in range(n)]
    return out


def level_music(buf: list[float]) -> list[int]:
    """Scale to the shared music loudness; a soft knee above 0.5 rounds off
    the few transients (kicks, plucks) that would pass the shared peak."""
    knee = 0.5
    room = MUSIC_PEAK - knee

    def soft(v: float) -> float:
        a = abs(v)
        if a <= knee:
            return v
        return math.copysign(knee + room * math.tanh((a - knee) / room), v)

    out = buf
    for _ in range(3):
        rms = math.sqrt(sum(v * v for v in out) / len(out)) or 1.0
        out = [soft(v * MUSIC_RMS / rms) for v in out]
    return [round(max(-0.95, min(0.95, v)) * 32767) for v in out]


def play_line(buf: list[float], start: float, beat: float, line, gain: float,
              decay: float, partials, attack: float = 0.004,
              tail: float = 0.3, tremolo: float = 0.0) -> None:
    """Place a list of (midi note or None, beats) one after another."""
    at = 0.0
    for note, length in line:
        if note is not None:
            add_tone(buf, start + at * beat, midi_hz(note), length * beat + tail,
                     gain, decay, partials, attack=attack, wrap=True,
                     tremolo=tremolo)
        at += length


KALIMBA = ((1.0, 1.0), (2.0, 0.08), (5.4, 0.12), (8.9, 0.03))
FLUTE = ((1.0, 1.0), (2.0, 0.12), (3.0, 0.04))
PAD = ((1.0, 1.0), (2.0, 0.35), (3.0, 0.12), (4.0, 0.06))
GLASS = ((1.0, 1.0), (2.76, 0.28), (5.4, 0.09), (8.93, 0.03))
CELESTA = ((1.0, 1.0), (2.0, 0.4), (4.0, 0.12), (6.0, 0.03))
PIZZ = ((1.0, 1.0), (2.0, 0.5), (3.0, 0.25), (4.0, 0.12))
REED = ((1.0, 1.0), (3.0, 0.3), (5.0, 0.16), (7.0, 0.08), (9.0, 0.04))
PLUCK = ((1.0, 1.0), (2.0, 0.6), (3.0, 0.35), (4.0, 0.2), (5.0, 0.1))
WARM_BASS = ((1.0, 1.0), (2.0, 0.3), (3.0, 0.08))


def music_greenhouse() -> list[int]:
    """Greenhouse: 8 bars at 104 BPM in D major; kalimba arpeggios over soft
    pads, a breathy flute tune, a shaker and two faint bird calls."""
    beat = 60.0 / 104.0
    bar = 4 * beat
    buf = buffer(8 * bar)
    chords = [
        (38, (62, 66, 69, 73)),   # Dmaj7
        (35, (62, 66, 69, 71)),   # Bm7
        (40, (62, 67, 71, 74)),   # Em7
        (45, (61, 64, 67, 69)),   # A7
        (42, (62, 66, 69, 73)),   # D/F#
        (43, (62, 66, 71, 74)),   # Gmaj7
        (40, (62, 67, 71, 74)),   # Em7
        (45, (61, 64, 67, 71)),   # A9
    ]
    melody = [
        [(None, 1), (78, 1), (76, .5), (74, .5), (73, 1)],
        [(71, 1.5), (73, .5), (74, 2)],
        [(None, .5), (71, .5), (74, .5), (79, .5), (78, 1), (76, 1)],
        [(76, 2.5), (73, .5), (69, 1)],
        [(None, 1), (78, .5), (81, .5), (83, 1), (81, .5), (78, .5)],
        [(79, 1.5), (78, .5), (74, 2)],
        [(76, 1), (74, .5), (71, .5), (74, 1), (76, 1)],
        [(73, 3), (None, 1)],
    ]
    for b, (root, voicing) in enumerate(chords):
        t0 = b * bar
        for note in voicing:
            add_tone(buf, t0, midi_hz(note - 12), bar + 0.4, 0.035, 0.5, PAD,
                     attack=0.35, wrap=True)
        order = (0, 2, 1, 3, 2, 1, 3, 2)
        for k, idx in enumerate(order):
            add_tone(buf, t0 + k * beat / 2, midi_hz(voicing[idx] + 12),
                     0.5, 0.09 if k % 2 == 0 else 0.065, 9.0, KALIMBA,
                     attack=0.002, wrap=True)
        for hit, interval, length in ((0.0, 0, 1.5), (1.5, 7, 0.5), (2.0, 12, 1.5)):
            add_tone(buf, t0 + hit * beat, midi_hz(root + interval),
                     length * beat, 0.24, 2.6, WARM_BASS, attack=0.012, wrap=True)
        play_line(buf, t0, beat, melody[b], 0.15, 1.6, FLUTE, attack=0.04,
                  tail=0.25, tremolo=0.08)
        for k in range(16):
            gain = 0.028 if k % 4 == 2 else 0.012
            add_noise(buf, t0 + k * beat / 4, 0.05, gain, 70.0,
                      900 + b * 16 + k, 0.95, wrap=True)
    for start, f0 in ((2.3 * bar, 3_100.0), (5.6 * bar, 3_500.0)):
        for k in range(3):
            add_sweep(buf, start + 0.09 * k, f0, f0 * 1.35, 0.06, 0.035)
    return level_music(echo(buf, beat * 0.75, 0.2, 2))


def music_observatory() -> list[int]:
    """Observatory: 6 slow bars at 70 BPM; long pads, glassy bell arpeggios
    and a sparse tune under a wide echo, like looking up at a clear sky."""
    beat = 60.0 / 70.0
    bar = 4 * beat
    buf = buffer(6 * bar)
    chords = [
        (36, (55, 59, 62, 66)),   # Cmaj7#11 colour (G B D F#) over C
        (40, (55, 59, 62, 66)),   # Em9 (G B D F#) over E
        (33, (55, 60, 64, 71)),   # Am9 over A
        (38, (54, 57, 60, 64)),   # D9 colour
        (36, (55, 59, 64, 66)),   # Cmaj9#11
        (35, (54, 57, 63, 66)),   # B7sus colour, back to C
    ]
    melody = [
        [(None, 2), (83, 1), (81, 1)],
        [(79, 3), (78, 1)],
        [(76, 2), (None, 1), (74, 1)],
        [(78, 3), (None, 1)],
        [(None, 1), (79, 1), (83, 1), (86, 1)],
        [(85, 2), (81, 2)],
    ]
    for b, (root, voicing) in enumerate(chords):
        t0 = b * bar
        for note in voicing:
            add_tone(buf, t0, midi_hz(note), bar + 0.8, 0.045, 0.35, PAD,
                     attack=0.9, wrap=True, tremolo=0.12)
        add_tone(buf, t0, midi_hz(root), bar + 0.4, 0.26, 0.6, WARM_BASS,
                 attack=0.2, wrap=True)
        arp = (0, 1, 2, 3, 2, 1, 3, 2)
        for k, idx in enumerate(arp):
            add_tone(buf, t0 + k * beat / 2, midi_hz(voicing[idx] + 12), 1.1,
                     0.07 if k % 4 == 0 else 0.05, 4.0, GLASS,
                     attack=0.003, wrap=True)
        play_line(buf, t0, beat, melody[b], 0.13, 1.2, GLASS, attack=0.006,
                  tail=0.8)
        add_noise(buf, t0, 0.5, 0.012, 3.0, 1_300 + b, 0.98, wrap=True)
    return level_music(echo(buf, beat * 1.5, 0.32, 3))


def music_theatre() -> list[int]:
    """Theatre: a 16-bar waltz at 138 BPM in A minor; pizzicato oom-pah-pah,
    a celesta tune and a reed counter-line in the second half."""
    beat = 60.0 / 138.0
    bar = 3 * beat
    buf = buffer(16 * bar)
    chords = [
        (45, (60, 64, 69)), (40, (59, 64, 68)), (45, (60, 64, 69)),
        (45, (61, 64, 67)), (38, (62, 65, 69)), (45, (60, 64, 69)),
        (47, (59, 63, 66)), (40, (59, 64, 68)), (41, (60, 65, 69)),
        (36, (60, 64, 67)), (38, (62, 65, 69)), (45, (60, 64, 69)),
        (38, (62, 65, 69)), (40, (59, 62, 68)), (45, (60, 64, 69)),
        (40, (59, 62, 68)),
    ]
    melody = [
        [(76, 2), (72, 1)], [(71, 2), (68, 1)], [(69, 1), (72, 1), (76, 1)],
        [(79, 2), (76, 1)], [(77, 2), (74, 1)], [(72, 1.5), (71, .5), (69, 1)],
        [(71, 1), (75, 1), (78, 1)], [(76, 3)], [(77, 2), (81, 1)],
        [(79, 2), (76, 1)], [(77, 1), (76, 1), (74, 1)], [(72, 2), (76, 1)],
        [(74, 1.5), (72, .5), (71, 1)], [(68, 1), (71, 1), (74, 1)],
        [(72, 1), (71, 1), (69, 1)], [(68, 2), (71, 1)],
    ]
    counter = [
        [(69, 3)], [(67, 3)], [(65, 3)], [(64, 3)],
        [(62, 2), (65, 1)], [(64, 2), (62, 1)], [(60, 3)], [(64, 3)],
    ]
    for b, (root, voicing) in enumerate(chords):
        t0 = b * bar
        add_tone(buf, t0, midi_hz(root), beat * 1.2, 0.3, 5.0, PIZZ,
                 attack=0.004, wrap=True)
        for k in (1, 2):
            for note in voicing:
                add_tone(buf, t0 + k * beat, midi_hz(note), beat * 0.8, 0.06,
                         9.0, PIZZ, attack=0.004, wrap=True)
        play_line(buf, t0, beat, melody[b], 0.16, 3.4, CELESTA, attack=0.003,
                  tail=0.35)
        if b >= 8:
            play_line(buf, t0, beat, counter[b - 8], 0.055, 0.9, REED,
                      attack=0.05, tail=0.1, tremolo=0.1)
        add_noise(buf, t0 + beat, 0.04, 0.01, 90.0, 1_500 + b, 0.9, wrap=True)
    return level_music(echo(buf, beat, 0.18, 2))


def music_power() -> list[int]:
    """Power Station: 8 bars at 112 BPM in C minor; a plucked bass ostinato,
    a muted sixteenth arpeggio, soft kick and hats, a low mains hum and a
    reedy lead that answers itself."""
    beat = 60.0 / 112.0
    bar = 4 * beat
    buf = buffer(8 * bar)
    chords = [
        (36, (60, 63, 67, 70)),   # Cm7
        (36, (60, 63, 67, 70)),   # Cm7
        (32, (60, 63, 67, 68)),   # Abmaj7
        (34, (62, 65, 67, 70)),   # Bb6
        (36, (60, 63, 67, 70)),   # Cm7
        (36, (60, 63, 65, 70)),   # Cm11
        (41, (60, 63, 65, 68)),   # Fm7
        (43, (62, 65, 67, 71)),   # G7sus to G7
    ]
    ostinato = (0, 0, 12, 0, 7, 0, 10, 12)
    lead = [
        [(None, 2), (72, .5), (75, .5), (79, 1)],
        [(77, 1.5), (75, .5), (74, 1), (72, 1)],
        [(None, 2), (72, .5), (75, .5), (80, 1)],
        [(79, 2), (77, 1), (74, 1)],
        [(None, 2), (79, .5), (82, .5), (84, 1)],
        [(82, 1.5), (79, .5), (77, 1), (75, 1)],
        [(77, 1), (75, .5), (72, .5), (75, 1), (77, 1)],
        [(74, 3), (71, 1)],
    ]
    for b, (root, voicing) in enumerate(chords):
        t0 = b * bar
        for k, interval in enumerate(ostinato):
            if interval == 10 and b == 2:
                interval = 11   # Abmaj7 takes its major seventh
            add_tone(buf, t0 + k * beat / 2, midi_hz(root + interval),
                     beat * 0.45, 0.2, 7.0, PLUCK, attack=0.003, wrap=True)
        for k in range(16):
            note = voicing[(k * 3) % 4] + 12
            add_tone(buf, t0 + k * beat / 4, midi_hz(note), beat * 0.22,
                     0.04 if k % 4 else 0.055, 18.0, REED, attack=0.002,
                     wrap=True)
        for note in voicing:
            add_tone(buf, t0, midi_hz(note - 12), bar + 0.3, 0.025, 0.6, PAD,
                     attack=0.25, wrap=True)
        for k in (0, 2):
            add_kick(buf, t0 + k * beat, 0.32)
        for k in range(8):
            add_noise(buf, t0 + k * beat / 2, 0.04,
                      0.03 if k % 2 else 0.012, 110.0, 1_700 + b * 8 + k,
                      0.95, wrap=True)
        add_noise(buf, t0 + beat, 0.16, 0.03, 18.0, 1_800 + b, 0.5, wrap=True)
        add_noise(buf, t0 + 3 * beat, 0.16, 0.03, 18.0, 1_850 + b, 0.5, wrap=True)
        play_line(buf, t0, beat, lead[b], 0.11, 2.2, REED, attack=0.02,
                  tail=0.2, tremolo=0.06)
    # Mains hum: two partials of low C, steady across the loop (whole cycles).
    n = len(buf)
    hum = midi_hz(36)
    cycles = round(hum * n / RATE)
    for i in range(n):
        x = TAU * cycles * i / n
        buf[i] += 0.02 * math.sin(x) + 0.008 * math.sin(2 * x)
    return level_music(echo(buf, beat * 0.75, 0.22, 2))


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
    "music/greenhouse-loop.wav": music_greenhouse,
    "music/observatory-loop.wav": music_observatory,
    "music/theatre-loop.wav": music_theatre,
    "music/power-station-loop.wav": music_power,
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
