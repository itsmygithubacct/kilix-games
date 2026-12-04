# Asset provenance

Both original illustrations were created for Tideglass Station using OpenAI image generation. The complete generation requests are in [prompts.json](prompts.json).

| Runtime file | Preparation and use |
|---|---|
| coast.png | Resampled to 960 × 640 RGB with Lanczos filtering. The cover uses the full illustration and the field log crops the station detail. |
| symbols.png | Resampled to a 192 × 192 RGB atlas. Four equal quadrants supply the wave tile, survey pennant, completion shell and mine. |

Cairo draws the board geometry, lettering, cursor, reveal waves and result effects at runtime. Text uses the system's serif, sans and monospace families. The four original sound cues are synthesized at start-up in `src/cues.c` from sine oscillators, a seeded noise generator and envelopes, written for this game with no recorded or sampled material; `--sound-render DIR` writes them as WAV files, and their levels are recorded in `docs/audio-levels.json`. The screenshots in `docs/` are captures of the game's headless renderer. The project license covers the shipped assets.
