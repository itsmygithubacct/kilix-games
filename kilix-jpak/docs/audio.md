# Audio provenance

Every sound in Kilix JPAK is synthesized at start-up by `src/sound.c`. The
game ships no sample, recording or sound file, and nothing is taken from
another work.

## Sound effects

26 effects (jump, jet, blaster, pickups, hits, explosions, splashes, menu
and fanfare cues) built from sine, triangle, square, saw and filtered-noise
oscillators with exponential envelopes, written for this game in the 1.0.0
overhaul (2026-12-02). Each is peak-normalized when it is baked.

## Music

Seven tracks: title, one per world (Rust Docks, Glow Mines, Hydro Gardens,
Star Core), guardian and ending. Each is generated from a small song record
(tempo, root, scale, two four-chord progressions, waveforms, swing, seed)
by a deterministic arranger. Melodic motifs come from a seeded xorshift
generator, so a track is the same on every machine.

The 1.0.0 tracks were 8-bar loops. Since the 0.2.4 TODO pass (2026-12-03)
each track is 32 bars in four 8-bar sections, written for this game:

| Section | Content |
|---|---|
| A | the groove: bass on eighths, climbing arpeggio, the lead motif, kick, snare and hats |
| B | the second progression and a second motif, lower and longer, over soft detuned pads; descending arpeggio, an extra kick |
| A' | the A progression with the motif answered a third higher every other bar, doubled an octave below; snare fills at the end of each phrase |
| breakdown | pedal bass, pads and a sparse lead over hats, building back with kicks and a snare roll into A |

Lengths are 52 s (guardian, 148 BPM) to 80 s (Glow Mines, 96 BPM). The loop
seam has a 20 ms fade, so it does not click. Tracks are peak-normalized to
the same level as before; `KILIX_JPAK_SOUND_STATS=1 ./kilix-jpak --sound-test`
prints their RMS loudness (-24.1 to -20.2 dBFS, against -23.5 to -19.3 dBFS
for the old loops), and `--sound-test` fails a track outside -27 to -17 dBFS.
`KILIX_JPAK_SOUND_DUMP=DIR` writes the tracks as WAV files for listening.

All of it is original to this game and covered by the project's MIT
license.
