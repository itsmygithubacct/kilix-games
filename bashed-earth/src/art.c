/* Where the game's assets live, and the PNG art (title, battlefield skies,
 * commander portraits, weapon icons) loaded through kilix-assets. Every image
 * is optional: the renderer draws a procedural stand-in when one is missing. */
#include "bashed_earth.h"
#include "kilix_assets.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *const ART_FILES[ART_COUNT] = {
    [ART_TITLE] = "art/title.png",
    [ART_SKY_MEADOW] = "art/sky_meadow.png",
    [ART_SKY_DESERT] = "art/sky_desert.png",
    [ART_SKY_TUNDRA] = "art/sky_tundra.png",
    [ART_SKY_VOLCANO] = "art/sky_volcano.png",
    [ART_SKY_LUNAR] = "art/sky_lunar.png",
    [ART_SKY_CANYON] = "art/sky_canyon.png",
    [ART_PORTRAITS] = "art/portraits.png",
    [ART_ICONS] = "art/icons.png",
};

static kilix_asset_image images[ART_COUNT];
static bool loaded[ART_COUNT];
static char root[512];
static bool rootResolved;

/* BASHED_EARTH_ASSETS wins, then assets/ beside the binary, then an
 * installed share/bashed-earth/assets, then ./assets. */
const char *art_root(void)
{
    if (rootResolved) return root;
    rootResolved = true;
    snprintf(root, sizeof root, "assets");
    const char *override = getenv("BASHED_EARTH_ASSETS");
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
    snprintf(candidate, sizeof candidate, "%s/../share/bashed-earth/assets", executable);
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

/* Names of the art files that are not there, for the start-up warning. */
int art_missing(char *buf, size_t n)
{
    int count = 0;
    size_t used = 0;
    if (n) buf[0] = '\0';
    for (int i = 0; i < ART_COUNT; i++) {
        char path[768];
        snprintf(path, sizeof path, "%s/%s", art_root(), ART_FILES[i]);
        if (access(path, R_OK) == 0) continue;
        count++;
        if (used < n) {
            int k = snprintf(buf + used, n - used, "%s%s", used ? ", " : "", ART_FILES[i]);
            if (k > 0) used += (size_t)k;
        }
    }
    return count;
}
