# Asset provenance

The following production illustrations were made specifically for the Basalt Circuit with OpenAI’s built-in image generation tool. The prompts are recorded in [prompts.json](prompts.json). All text, menus, highlights, HUD elements, particles and vent chevrons are drawn at runtime.

| Installed file | Source prompt | Preparation |
|---|---|---|
| cover.ppm | cover | Illustrated departure desk, resized to 640 × 360 RGB |
| stage.ppm | ridge | Basalt landscape, resized to 640 × 360 RGB |
| gameover.ppm | rest | Resting courier at sunset, resized to 640 × 360 RGB |
| wings.ppm | wings | Four transparent gold/blue moth poses, normalized into a 384 × 288 keyed sheet |
| specialists.ppm | kit | Scarlet barbwing and violet bellguard extracted into a 320 × 144 keyed sheet |
| platform.ppm | kit | Flat basalt ledge cropped and resized to 640 × 128 |
| props.ppm | kit | Whole egg, cracked egg and molten creature arranged in a 512 × 512 sheet. Both creature slots use the same drawing, animated vertically in game. |

Transparent subjects were isolated by connected alpha masks, scaled and placed on the software renderer’s magenta key. Each delivered sheet and the rendered screens were visually reviewed.

The three returning enemy rider sheets (bounder.ppm, hunter.ppm and shadow.ppm) originated in the earlier Joustix release. Each is original image-generated artwork normalized into eight poses in a 512 × 768 sheet. The original prompts for those sheets were not archived in the public repository.

The 40 mono PCM WAV files in sfx/ are the existing locally generated CC0-derived variation banks. Per-file hashes, generator seeds and source recordings are recorded in the [audio manifest](../docs/audio-provenance.json). The compiled policy and policy/joustix-neural.kxpol contain weights trained in Joustix’s own simulator. See the [policy manifest](../docs/neural-policy-provenance.json).

Project-specific visual assets are MIT licensed to the extent applicable. See the [license](../LICENSE).
