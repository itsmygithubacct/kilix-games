/* Where the game's assets live, and the PNG art (backdrops, the title
 * emblem, the capsule icons) loaded through kilix-assets. Every image is
 * optional: the renderer draws a procedural stand-in when one is missing. */
#include "kitty_brokeout.h"
#include "kilix_assets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *const ART_FILES[ART_COUNT] = {
    [ART_TITLE] = "art/backdrop_title.png",
    [ART_ZONE1] = "art/zone1.png",
    [ART_ZONE2] = "art/zone2.png",
    [ART_ZONE3] = "art/zone3.png",
    [ART_CAPSULES] = "art/capsules.png",
    [ART_EMBLEM] = "art/emblem.png",
};

static kilix_asset_image images[ART_COUNT];
static bool loaded[ART_COUNT];
static char root[512];
static bool rootResolved;

/* KITTY_BROKEOUT_ASSETS wins, then assets/ beside the binary, then an
   installed share/kitty-brokeout/assets, then ./assets. */
const char *art_root(void)
{
    if (rootResolved) return root;
    rootResolved = true;
    snprintf(root, sizeof root, "assets");
    const char *override = getenv("KITTY_BROKEOUT_ASSETS");
    if (override && *override) {
        snprintf(root, sizeof root, "%s", override);
        return root;
    }
    char executable[400];
    char candidate[512];
    ssize_t length = readlink("/proc/self/exe", executable, sizeof executable - 1);
    if (length <= 0) return root;
    executable[length] = '\0';
    char *slash = strrchr(executable, '/');
    if (!slash) return root;
    *slash = '\0';
    snprintf(candidate, sizeof candidate, "%s/assets", executable);
    if (access(candidate, F_OK) == 0) {
        snprintf(root, sizeof root, "%s", candidate);
        return root;
    }
    snprintf(candidate, sizeof candidate, "%s/../share/kitty-brokeout/assets", executable);
    if (access(candidate, F_OK) == 0) snprintf(root, sizeof root, "%s", candidate);
    return root;
}

void art_init(void)
{
    kilix_asset_limits limits;
    kilix_asset_limits_init(&limits);
    limits.max_dimension = 4096u;
    for (int i = 0; i < ART_COUNT; i++) {
        if (loaded[i]) continue;
        char path[768];
        if (snprintf(path, sizeof path, "%s/%s", art_root(), ART_FILES[i]) >= (int)sizeof path)
            continue;
        loaded[i] = kilix_asset_image_load_png(&images[i], path, &limits) == KILIX_ASSET_OK &&
                    kilix_asset_image_is_valid(&images[i]);
        if (loaded[i] && images[i].stride != (size_t)images[i].width * 4u) {
            kilix_asset_image_clear(&images[i]);
            loaded[i] = false;
        }
    }
}

void art_shutdown(void)
{
    for (int i = 0; i < ART_COUNT; i++) {
        if (loaded[i]) kilix_asset_image_clear(&images[i]);
        loaded[i] = false;
    }
}

bool art_ready(int id)
{
    return id >= 0 && id < ART_COUNT && loaded[id];
}

const uint8_t *art_pixels(int id, int *w, int *h)
{
    if (!art_ready(id)) return NULL;
    if (w) *w = (int)images[id].width;
    if (h) *h = (int)images[id].height;
    return images[id].pixels;
}
