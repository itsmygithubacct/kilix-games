"""Rebuild the seven original touchdown and hull-break cues."""
from array import array
from math import exp, sin, tau
from pathlib import Path
from random import Random
import sys
import wave

ROOT = Path(__file__).resolve().parents[1] / "assets" / "sfx"
RATE = 44100

for cue, count in (("landing", 3), ("crash", 4)):
    for variant in range(1, count + 1):
        rng = Random(4800 + variant)
        shift = 0.92 + variant * 0.035
        duration = 0.65 if cue == "landing" else 1.05
        samples = array("h")
        noise = 0
        for i in range(round(duration * RATE)):
            t = i / RATE
            noise += 0.17 * (rng.uniform(-1, 1) - noise)
            if cue == "landing":
                v = 0.42 * sin(tau * 76 * t) * exp(-22 * t)
                for delay, hz in ((0.04, 310), (0.14, 465), (0.23, 620)):
                    age = t - delay
                    if age > 0:
                        v += 0.18 * sin(tau * hz * shift * age) * exp(-10 * age)
            else:
                v = (1.4 * noise + 0.44 * sin(tau * (46*t + 9*(1-exp(-7*t))))) * exp(-4.5*t)
                for delay, hz in ((0, 317), (0.07, 511), (0.18, 733)):
                    age = t - delay
                    if age > 0:
                        v += 0.16 * sin(tau * hz * shift * age) * exp(-16 * age)
            envelope = min(1, t*550, (duration-t)*80)
            samples.append(round(27000 * max(-1, min(1, v)) * envelope))
        suffix = "" if variant == 1 else f"_v{variant:02}"
        with wave.open(str(ROOT / f"{cue}{suffix}.wav"), "wb") as wav:
            wav.setparams((1, 2, RATE, 0, "NONE", ""))
            if sys.byteorder != "little":
                samples.byteswap()
            wav.writeframes(samples.tobytes())

# Level the rebuilt cues to their loudness plan (docs/audio-levels.json) and
# record the new hashes, exactly as the committed files were levelled.
import subprocess
subprocess.run([sys.executable, str(Path(__file__).resolve().parent / "audio-levels.py"), "apply"],
               check=True, stdout=subprocess.DEVNULL)
