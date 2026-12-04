#!/usr/bin/env python3
"""Measure and normalise the loudness of Chess Bash's WAV assets.

Loudness is ITU-R BS.1770 K-weighted loudness (LUFS). Short effects are
judged by their maximum momentary loudness (400 ms window, 10 ms hop,
zero padded), which is what the ear notices for a cue; music loops by
their gated integrated loudness.

    tools/audio_loudness.py measure DIR_OR_WAV...
    tools/audio_loudness.py normalise --check
    tools/audio_loudness.py normalise --write
    tools/audio_loudness.py check-export DIR   (output of --sound-export DIR)

`normalise` applies one gain per cue bank (all variants of a cue share the
gain so their small differences survive) to reach the targets below, with a
-1 dBFS peak ceiling. It only rescales samples; it is deterministic.
"""
import glob
import math
import os
import struct
import sys
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.join(HERE, "..", "assets")

# Targets (LUFS), chosen from a survey of the other kilix-games WAV banks
# (median cue about -21.7 LUFS momentary max, kilix-lights music -19.6 LUFS
# integrated); see docs/asset-sources.md, "Loudness". The game bakes its
# synthesized cues to the same SFX target (SFX_LUFS in src/sound.c).
SFX_TARGET = -20.0
MUSIC_TARGET = -18.0
TOLERANCE_DB = 1.0
PEAK_CEILING_DB = -1.0

BANKS = {
    "sfx/select": SFX_TARGET,
    "sfx/move_step": SFX_TARGET,
    "sfx/capture_clank": SFX_TARGET,
    "sfx/fall_thud": SFX_TARGET,
    "sfx/check": SFX_TARGET,
    "sfx/start_trumpet": SFX_TARGET,
    "sfx/win_trumpet": SFX_TARGET,
    "music/thinking_loop": MUSIC_TARGET,
    "music/battle_loop": MUSIC_TARGET,
    "music/victory_fanfare": MUSIC_TARGET,
}


def read_wav(path):
    with wave.open(path, "rb") as w:
        if w.getsampwidth() != 2:
            raise ValueError(f"{path}: not 16-bit PCM")
        ch = w.getnchannels()
        rate = w.getframerate()
        data = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2")
    x = data.astype(np.float64) / 32768.0
    if ch > 1:
        x = x.reshape(-1, ch).mean(axis=1)
    return x, rate, ch


def biquad(b, a, x):
    try:
        from scipy.signal import lfilter
        return lfilter(b, a, x)
    except ImportError:
        y = np.zeros_like(x)
        x1 = x2 = y1 = y2 = 0.0
        for i, v in enumerate(x):
            o = b[0] * v + b[1] * x1 + b[2] * x2 - a[1] * y1 - a[2] * y2
            x2, x1, y2, y1 = x1, v, y1, o
            y[i] = o
        return y


def k_weight(x, rate):
    # BS.1770 pre-filter (high shelf) and RLB high-pass, derived for any rate.
    f0, g, q = 1681.974450955533, 3.999843853973347, 0.7071752369554196
    k = math.tan(math.pi * f0 / rate)
    vh = 10 ** (g / 20)
    vb = vh ** 0.4996667741545416
    a0 = 1 + k / q + k * k
    b = [(vh + vb * k / q + k * k) / a0, 2 * (k * k - vh) / a0,
         (vh - vb * k / q + k * k) / a0]
    a = [1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0]
    x = biquad(b, a, x)
    f0, q = 38.13547087602444, 0.5003270373238773
    k = math.tan(math.pi * f0 / rate)
    a0 = 1 + k / q + k * k
    a = [1, 2 * (k * k - 1) / a0, (1 - k / q + k * k) / a0]
    return biquad([1, -2, 1], a, x)


def block_loudness(x, rate):
    y = k_weight(np.concatenate([x, np.zeros(int(0.4 * rate))]), rate)
    win, hop = int(0.4 * rate), int(0.01 * rate)
    c = np.concatenate([[0.0], np.cumsum(y * y)])
    starts = np.arange(0, max(1, len(y) - win + 1), hop)
    ms = (c[starts + win] - c[starts]) / win
    return -0.691 + 10 * np.log10(ms + 1e-20)


def momentary_max(x, rate):
    return float(block_loudness(x, rate).max())


def integrated(x, rate):
    lk = block_loudness(x, rate)
    lk = lk[lk > -70]
    if not len(lk):
        return -70.0
    rel = 10 * math.log10(np.mean(10 ** ((lk + 0.691) / 10))) - 0.691 - 10
    lk = lk[lk > rel]
    return float(10 * math.log10(np.mean(10 ** ((lk + 0.691) / 10))) - 0.691)


def peak_db(x):
    return 20 * math.log10(float(np.abs(x).max()) + 1e-12)


def loudness(path):
    x, rate, _ = read_wav(path)
    music = os.sep + "music" + os.sep in path
    return (integrated(x, rate) if music else momentary_max(x, rate)), peak_db(x)


def bank_files(prefix):
    base = os.path.join(ASSETS, prefix)
    return sorted([base + ".wav"] + glob.glob(base + "_v[0-9][0-9].wav"))


def scale_wav(path, gain):
    with wave.open(path, "rb") as w:
        params = w.getparams()
        data = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2")
    out = np.clip(np.round(data.astype(np.float64) * gain), -32768, 32767)
    with wave.open(path, "wb") as w:
        w.setparams(params)
        w.writeframes(out.astype("<i2").tobytes())


def normalise(write):
    worst = 0.0
    for prefix, target in BANKS.items():
        files = bank_files(prefix)
        levels = [loudness(f) for f in files]
        mean = 10 * math.log10(np.mean([10 ** (l / 10) for l, _ in levels]))
        gain_db = target - mean
        top = max(p for _, p in levels)
        gain_db = min(gain_db, PEAK_CEILING_DB - top)
        worst = max(worst, abs(gain_db))
        print(f"{prefix:24s} {len(files)} file(s) {mean:6.1f} LUFS -> "
              f"{mean + gain_db:6.1f} (gain {gain_db:+5.1f} dB, peak {top + gain_db:5.1f} dBFS)")
        if write and abs(gain_db) > 0.05:
            for f in files:
                scale_wav(f, 10 ** (gain_db / 20))
    if not write and worst > 0.5:
        print(f"normalise --check: a bank is {worst:.1f} dB off target", file=sys.stderr)
        return 1
    return 0


def check_export(root):
    """Every exported cue bank and music track must sit on its target, or be
    held below it by the peak ceiling (very short clicks)."""
    banks = {}
    for path in sorted(glob.glob(os.path.join(root, "sfx", "*.wav"))):
        banks.setdefault(os.path.basename(path).rsplit("_", 1)[0], []).append(path)
    for path in sorted(glob.glob(os.path.join(root, "music", "*.wav"))):
        banks["music/" + os.path.basename(path)[:-4]] = [path]
    bad = 0
    for name, files in sorted(banks.items()):
        target = MUSIC_TARGET if name.startswith("music/") else SFX_TARGET
        levels = [loudness(f) for f in files]
        mean = 10 * math.log10(np.mean([10 ** (l / 10) for l, _ in levels]))
        top = max(p for _, p in levels)
        ok = abs(mean - target) <= TOLERANCE_DB or \
            (mean < target and top >= PEAK_CEILING_DB - 0.5)
        bad += not ok
        print(f"{'ok ' if ok else 'BAD'} {name:24s} {len(files)} file(s) "
              f"{mean:6.1f} LUFS (target {target:.0f}) peak {top:5.1f} dBFS")
    if len(banks) < 3:
        print("check-export: nothing exported", file=sys.stderr)
        return 1
    return 1 if bad else 0


def main(argv):
    if len(argv) == 3 and argv[1] == "check-export":
        return check_export(argv[2])
    if len(argv) >= 2 and argv[1] == "measure":
        paths = []
        for p in argv[2:]:
            paths += sorted(glob.glob(os.path.join(p, "**", "*.wav"), recursive=True)) \
                if os.path.isdir(p) else [p]
        for p in paths:
            l, pk = loudness(p)
            print(f"{l:6.1f} LUFS  peak {pk:6.1f} dBFS  {p}")
        return 0
    if len(argv) == 3 and argv[1] == "normalise" and argv[2] in ("--check", "--write"):
        return normalise(argv[2] == "--write")
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
