# Asset provenance

| Asset | Origin and preparation |
| --- | --- |
| plates/copperband.png | Original image-generation output for the title, resized to 960 × 640 RGB. The game draws all lettering and menu elements. |
| plates/channel.png | Original image-generation output for the channel habitat, resized to 800 × 480 RGB and composited with the simulation's water, sand and plants. |
| plates/specimens_atlas.png | Original transparent sprite strip. The three ornaments were cropped independently, resized with Lanczos sampling and aligned to a shared baseline in three 128 × 112 RGBA cells. |
| src/embedded_assets.h (in the game source directory) | Existing project artwork for the eight species, shark, boat, environment pieces and turn atlases. Retained from the earlier release. The original generation prompts for these embedded assets are unavailable here. |
| images/ (in the game directory) | Captures of the game's own software framebuffer. The shark turnaround capture predates this release. |
| audio/ | The existing ambience and water cues use CC0 water recordings. Creature and UI cues include procedural synthesis. The audio directory records source credits, generation settings and output hashes. |

The three new paintings were made with the built-in image generation tool. Exact prompts are in [prompts.json](prompts.json). The build embeds the PNG files unchanged and the game decodes them at start-up (src/png.c). The existing audio credits and license details are in [audio/README.md](audio/README.md).
