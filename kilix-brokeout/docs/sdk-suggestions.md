# SDK suggestions

Kilix Brokeout builds against the pinned kilix-game-sdk as is. These are
changes that belong in the SDK (kilix-game-sdk and its libraries), not in
this directory. Each has a local workaround that stays until the SDK offers
the feature. They are deferred to the SDK, which has its own repository and
release cycle; nothing here edits the SDK submodule.

| # | Suggestion | SDK part | Local workaround today |
|---|---|---|---|
| 1 | A scaled, filtered blit, e.g. `sr_blit_scaled(dst, src, rect, filter)` | soft-raster | `scale_into()` in `src/render.c`: a box-filter downscaler for backdrops, icons and the emblem, cached per size |
| 2 | Cheaper inline frames: a dirty-rectangle or tile-diff present path, or a static background image placed once beneath a transparent frame (kitty z-index) so only the moving layer is sent | kitty-framebuffer | The BACKDROP setting: AUTO draws plain gradients when `kittyts_active_transport()` is not SHM (about 61 KiB per 1000x640 frame instead of about 620 KiB) |
| 3 | Document that `kilix_asset_image_load_png` always returns tightly packed RGBA (stride = width * 4) | kilix-assets | `src/art.c` rejects any image whose stride is not width * 4 |
| 4 | A shared pty test harness: forkpty, decoding kitty APC frames (including chunked `m=1` continuations, which carry only `m=`, not the image id), SGR pixel mouse, SIGWINCH | kilix-game-sdk (Python helper) | `tests/pty_smoke.py` in this directory |

When one lands, bump the SDK at the kilix-games root, drop the matching
workaround here and run `make test`.
