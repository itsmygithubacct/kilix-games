#!/usr/bin/env python3
"""Measure, check and set the playback loudness of a game's sound cues.

Loudness is ITU-R BS.1770 K-weighted loudness (LUFS), the measure the other
kilix-games level passes use. A one-shot cue is judged by its maximum
momentary loudness (400 ms window, 10 ms hop, zero padded), which is what the
ear notices for a short sound; a loop or ambience bed by its gated
integrated loudness.

The table (docs/audio-levels.json) gives, for every cue bank, the gain the
game plays it at (`play_gain`, the typical call-site volume) and the
loudness the player should hear at the default volume (`target_lufs`).
A file therefore sits at `target_lufs - 20*log10(play_gain * master_gain)`.
Every variant of a bank is levelled on its own, so variants match.
Samples never go above the table's peak ceiling: a very peaky cue that
cannot reach its target is held at the ceiling instead (reported as such),
unless its bank sets max_crest_db, in which case a smooth limiter first
brings its peak-to-loudness ratio down to that value.

    tools/audio-levels.py measure [--table T] [--root DIR]
    tools/audio-levels.py check   [--table T] [--root DIR]
    tools/audio-levels.py apply   [--table T]

`check` exits non-zero when a file is off target by more than the table's
tolerance (and not held by the ceiling) or peaks above the ceiling. `apply`
rescales the WAVs in place (one linear gain per file; deterministic) and
records the new hashes in the manifests the table lists. It needs only the
Python standard library; numpy and scipy are used when present for speed.
"""
import argparse
import glob
import hashlib
import json
import math
import os
import sys
import wave
from array import array

HERE = os.path.dirname(os.path.abspath(__file__))
GAME = os.path.dirname(HERE)

try:  # optional fast path
    import numpy as np
    try:
        from scipy.signal import lfilter
    except ImportError:
        lfilter = None
except ImportError:
    np = None
    lfilter = None


def read_wav(path):
    with wave.open(path, "rb") as w:
        if w.getsampwidth() != 2:
            raise ValueError(f"{path}: not 16-bit PCM")
        ch, rate, n = w.getnchannels(), w.getframerate(), w.getnframes()
        raw = w.readframes(n)
    data = array("h")
    data.frombytes(raw)
    if sys.byteorder != "little":
        data.byteswap()
    if ch > 1:
        data = array("h", (int(sum(data[i:i + ch]) / ch)
                          for i in range(0, len(data), ch)))
    return data, rate


def biquad(b, a, x):
    if np is not None and lfilter is not None:
        return lfilter(b, a, x)
    b0, b1, b2 = b
    _, a1, a2 = a
    y = [0.0] * len(x)
    x1 = x2 = y1 = y2 = 0.0
    for i, v in enumerate(x):
        o = b0 * v + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2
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


def block_loudness(samples, rate):
    """Momentary loudness of every 400 ms block, 10 ms apart."""
    pad = int(0.4 * rate)
    win, hop = pad, int(0.01 * rate)
    if np is not None:
        x = np.concatenate([np.asarray(samples, dtype=np.float64) / 32768.0,
                            np.zeros(pad)])
        y = np.asarray(k_weight(x, rate))
        c = np.concatenate([[0.0], np.cumsum(y * y)])
        starts = np.arange(0, max(1, len(y) - win + 1), hop)
        ms = (c[starts + win] - c[starts]) / win
        return [-0.691 + 10 * math.log10(v + 1e-20) for v in ms.tolist()]
    x = [s / 32768.0 for s in samples] + [0.0] * pad
    y = k_weight(x, rate)
    c = [0.0]
    total = 0.0
    for v in y:
        total += v * v
        c.append(total)
    out = []
    for start in range(0, max(1, len(y) - win + 1), hop):
        ms = (c[start + win] - c[start]) / win
        out.append(-0.691 + 10 * math.log10(max(ms, 0.0) + 1e-20))
    return out


def momentary_max(samples, rate):
    return max(block_loudness(samples, rate))


def integrated(samples, rate):
    lk = [v for v in block_loudness(samples, rate) if v > -70]
    if not lk:
        return -70.0

    def power_mean(values):
        return 10 * math.log10(sum(10 ** ((v + 0.691) / 10) for v in values)
                               / len(values)) - 0.691

    rel = power_mean(lk) - 10
    return power_mean([v for v in lk if v > rel])


def peak_db(samples):
    top = max((abs(s) for s in samples), default=0)
    return 20 * math.log10(top / 32768.0 + 1e-12)


def loudness(path, method):
    samples, rate = read_wav(path)
    level = integrated(samples, rate) if method == "integrated" \
        else momentary_max(samples, rate)
    return level, peak_db(samples)


def load_table(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def bank_files(root, bank):
    base = os.path.join(root, bank)
    files = sorted(glob.glob(base + "_v[0-9][0-9].wav"))
    if os.path.exists(base + ".wav"):
        files.insert(0, base + ".wav")
    return files


def file_target(table, cue):
    gain = cue["play_gain"] * table.get("master_gain", 1.0)
    return cue["target_lufs"] - 20 * math.log10(gain)


def survey(table, root):
    """Yield (cue, path, file level, peak, file target) for every file."""
    for cue in table["cues"]:
        files = bank_files(root, cue["bank"])
        if not files:
            yield cue, None, None, None, None
            continue
        for path in files:
            level, top = loudness(path, cue.get("measure", "momentary"))
            yield cue, path, level, top, file_target(table, cue)


def verdict(table, level, top, target):
    ceiling = table["peak_ceiling_dbfs"]
    tolerance = table["tolerance_db"]
    if top > ceiling + 0.05:
        return "PEAK"
    if abs(level - target) <= tolerance:
        return "ok"
    if level < target and top >= ceiling - 0.5:
        return "ceil"  # held below target by the peak ceiling
    return "OFF"


def report(table, root, strict):
    bad = held = total = 0
    if not strict:
        print(f"{'':4} {'file':34} {'file':>7} {'peak':>6} {'heard':>7} {'target':>7}")
    for cue, path, level, top, target in survey(table, root):
        if path is None:
            print(f"MISS {cue['bank']}: no WAV found")
            bad += 1
            continue
        heard = level + (cue["target_lufs"] - target)
        v = verdict(table, level, top, target)
        bad += v in ("PEAK", "OFF")
        held += v == "ceil"
        total += 1
        name = os.path.relpath(path, root)
        if strict and v in ("ok", "ceil"):
            continue
        print(f"{v:4} {name:34} {level:7.1f} {top:6.1f} {heard:7.1f} "
              f"{cue['target_lufs']:7.1f}")
    if strict:
        bad += check_manifests(table, root)
    if strict and bad:
        print(f"audio-levels: {bad} problem(s); levels are set with "
              "tools/audio-levels.py apply", file=sys.stderr)
        return 1
    if strict:
        print(f"audio-levels: {total} cue file(s) on their loudness targets"
              + (f" ({held} held by the {table['peak_ceiling_dbfs']:g} dBFS peak ceiling)"
                 if held else ""))
    return 0


def limit_samples(data, rate, reduce_db):
    """Pull the highest peaks down by reduce_db with a smooth limiter: 2 ms
    look-ahead, a gain ramp as long as the look-ahead and a 60 ms release.
    Used only where a bank's plan sets max_crest_db (splashes and bites
    whose single transient would otherwise hold the whole cue below its
    loudness target)."""
    n = len(data)
    top = max((abs(s) for s in data), default=0)
    if not n or not top:
        return data
    threshold = top * 10 ** (-reduce_db / 20)
    look = max(1, int(0.002 * rate))
    # largest magnitude within +-2 look samples (sliding window maximum)
    from collections import deque
    env = [0.0] * n
    window = deque()
    for i in range(n + 2 * look):
        if i < n:
            v = abs(data[i])
            while window and window[-1][1] <= v:
                window.pop()
            window.append((i, v))
        while window[0][0] < i - 4 * look:
            window.popleft()
        if i - 2 * look >= 0:
            env[i - 2 * look] = window[0][1]
    want = [min(1.0, threshold / e) if e > 0 else 1.0 for e in env]
    # average over +-look: every value averaged near a peak already sees that
    # peak, so the ramp is smooth and still reaches the needed gain on it
    c = [0.0]
    for g in want:
        c.append(c[-1] + g)
    smooth = [(c[min(n, i + look)] - c[max(0, i - look)]) / (min(n, i + look) - max(0, i - look))
              for i in range(n)]
    release = 1 - math.exp(-1 / (0.06 * rate))
    g = 1.0
    out = array("h")
    for i, s in enumerate(data):
        target = smooth[i]
        g = target if target < g else g + (target - g) * release
        out.append(max(-32768, min(32767, round(s * g))))
    return out


# A cue whose loudness is all in one click (a tap, a crack) cannot be
# limited usefully: past this much peak reduction the limiter mostly eats
# the sound and the make-up gain lifts its tail and noise floor instead.
MAX_LIMIT_DB = 9.0


def limit_wav(path, max_crest, method):
    """Limit a file until its peak-to-loudness ratio is within 0.3 dB of
    max_crest. Trimming a transient also lowers the loudness it carried, so
    the reduction is solved for on the original samples, then written once."""
    with wave.open(path, "rb") as w:
        params = w.getparams()
        rate = w.getframerate()
        raw = w.readframes(w.getnframes())
    data = array("h")
    data.frombytes(raw)
    if sys.byteorder != "little":
        data.byteswap()

    def crest(samples):
        level = integrated(samples, rate) if method == "integrated" \
            else momentary_max(samples, rate)
        return peak_db(samples) - level

    reduce_db, out, last = 0.0, data, None
    for _ in range(12):
        excess = crest(out) - max_crest
        if excess <= 0.3 or (last is not None and last - excess < 0.1) or \
                reduce_db >= MAX_LIMIT_DB:
            break  # on target, no longer helping, or at the reduction cap
        last = excess
        reduce_db = min(MAX_LIMIT_DB, reduce_db + excess)
        out = limit_samples(data, rate, reduce_db)
    if sys.byteorder != "little":
        out.byteswap()
    with wave.open(path, "wb") as w:
        w.setparams(params)
        w.writeframes(out.tobytes())
    return reduce_db


def sha256(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def scale_wav(path, gain):
    with wave.open(path, "rb") as w:
        params = w.getparams()
        raw = w.readframes(w.getnframes())
    data = array("h")
    data.frombytes(raw)
    if sys.byteorder != "little":
        data.byteswap()
    out = array("h", (max(-32768, min(32767, round(s * gain))) for s in data))
    if sys.byteorder != "little":
        out.byteswap()
    with wave.open(path, "wb") as w:
        w.setparams(params)
        w.writeframes(out.tobytes())


def manifest_entries(table):
    """Yield (manifest, entry, name, hash key) for every file entry."""
    for rel in table.get("manifests", []):
        with open(os.path.join(GAME, rel), encoding="utf-8") as f:
            doc = json.load(f)
        stack = [doc]
        while stack:
            node = stack.pop()
            if isinstance(node, list):
                stack.extend(node)
            elif isinstance(node, dict):
                name = node.get("runtime_file") or node.get("file")
                key = "final_sha256" if "final_sha256" in node else "sha256"
                if isinstance(name, str) and key in node:
                    yield rel, node, name, key
                stack.extend(node.values())


def names_file(wav, name):
    """Does a manifest name (a game-relative path or a bare file name) mean wav?"""
    return wav == name or wav.endswith("/" + name)


def check_manifests(table, root):
    """Every levelled file a manifest lists must carry the hash it records."""
    bad = 0
    if not table.get("manifests"):
        return 0
    entries = list(manifest_entries(table))
    for cue in table["cues"]:
        for path in bank_files(root, cue["bank"]):
            rel = os.path.relpath(path, GAME)
            found = [(m, e, k) for m, e, n, k in entries if names_file(rel, n)]
            digest = sha256(path)
            for manifest, entry, key in found:
                if entry[key] != digest:
                    print(f"HASH {rel}: {manifest} records {entry[key][:12]}, "
                          f"file is {digest[:12]}", file=sys.stderr)
                    bad += 1
    return bad


def update_manifests(table, changes):
    """Point manifest entries for each levelled file at its new bytes."""
    for rel in table.get("manifests", []):
        path = os.path.join(GAME, rel)
        with open(path, encoding="utf-8") as f:
            text = f.read()
        doc = json.loads(text)
        indent = 2
        for line in text.splitlines()[1:]:
            if line.strip():
                indent = len(line) - len(line.lstrip(" "))
                break
        touched = False

        def visit(node):
            nonlocal touched
            if isinstance(node, list):
                for item in node:
                    visit(item)
                return
            if not isinstance(node, dict):
                return
            name = node.get("runtime_file") or node.get("file")
            key = "final_sha256" if "final_sha256" in node else "sha256"
            if isinstance(name, str) and key in node:
                for wav, (new_hash, level, top) in changes.items():
                    if names_file(wav, name):
                        if "generator_sha256" not in node:
                            node["generator_sha256"] = node[key]
                        node[key] = new_hash
                        if "peak_dbfs" in node:
                            node["peak_dbfs"] = round(top, 2)
                        node["level_target_lufs"] = level
                        touched = True
            for value in node.values():
                visit(value)

        visit(doc)
        if touched:
            with open(path, "w", encoding="utf-8") as f:
                f.write(json.dumps(doc, indent=indent, ensure_ascii=False) + "\n")


def apply(table, root):
    ceiling = table["peak_ceiling_dbfs"]
    changes = {}
    for cue, path, level, top, target in list(survey(table, root)):
        if path is None:
            print(f"MISS {cue['bank']}: no WAV found", file=sys.stderr)
            return 1
        rel = os.path.relpath(path, GAME)
        crest = top - level
        if "max_crest_db" in cue and crest - cue["max_crest_db"] > 0.5:
            cut = limit_wav(path, cue["max_crest_db"], cue.get("measure", "momentary"))
            level, top = loudness(path, cue.get("measure", "momentary"))
            print(f"{rel:40} limited {crest:5.1f} -> {top - level:5.1f} dB crest "
                  f"(peaks -{cut:.1f} dB)")
        gain_db = min(target - level, ceiling - top)
        if abs(gain_db) > 0.05:
            scale_wav(path, 10 ** (gain_db / 20))
            print(f"{rel:40} {gain_db:+6.1f} dB")
        changes[rel] = (sha256(path), cue["target_lufs"], top + gain_db)
    update_manifests(table, changes)
    return 0


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("command", choices=["measure", "check", "apply"])
    parser.add_argument("--table", default=os.path.join(GAME, "docs", "audio-levels.json"))
    parser.add_argument("--root", help="directory the table's banks are relative to")
    args = parser.parse_args(argv[1:])
    table = load_table(args.table)
    root = args.root or os.path.join(GAME, table.get("root", "assets"))
    if args.command == "apply":
        if args.root:
            parser.error("apply always works on the game's own assets")
        return apply(table, root)
    return report(table, root, strict=args.command == "check")


if __name__ == "__main__":
    sys.exit(main(sys.argv))
