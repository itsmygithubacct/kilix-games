# Asset provenance

The panorama and four landscape plates are original image-generation outputs created for this game. The capsule was generated separately with an alpha channel. The exact prompts and runtime dimensions are in [assets/prompts.json](assets/prompts.json).

The atlas stores tightly packed scanlines, gzip-compressed for the existing zlib runtime. The horizon was resampled to 960 × 600. The four-panel plate was cropped by quadrant with a two-pixel inset and resampled to 640 × 400 per view. Last Lantern looks across the Veil plate in the opposite direction. The capsule was cropped to its silhouette and resampled to 48 × 48 RGBA. The game draws lettering, terrain, pad lights, crew, gauges and particles at runtime. Both README screenshots are headless captures of the game.

The 21 sound files are original procedural renders. The [audio manifest](docs/audio-provenance.json) identifies each file and its hash. The [contact cue generator](tools/render-contact.py) recreates the seven hull-break and landing variants using only the Python standard library.

The [pilot manifest](docs/neural-policy-provenance.json) documents the network trained in the game's flight simulation. The SDK raster font carries its own attribution. See [LICENSE](LICENSE).
