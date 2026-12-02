# Sound sources

All 21 mono 44.1 kHz PCM files are synthesized. The thruster loops and instrument cues retain their procedural spacecraft and UI generators. Hull-break variants combine a decaying swept oscillator, filtered noise and struck partials. Touchdown combines a damped gear note and three rising confirmation tones.

Run `python3 tools/render-contact.py` from the game directory to rebuild the seven contact cues. Generator information and artifact hashes are in [audio-provenance.json](audio-provenance.json). The game keeps its C synthesizer as a fallback when a bank is unavailable.
