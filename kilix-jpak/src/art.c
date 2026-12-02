/* Painted art (title, world backdrops, bosses, portrait) loaded through
 * kilix-assets.  Every image is optional: the renderer draws a procedural
 * stand-in when one is missing, so a bare binary still plays. */
#include "kilix_jpak.h"
#include "kilix_assets.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *const ART_FILES[ART_COUNT] = {
    [ART_TITLE] = "art/title.png",
    [ART_BG1] = "art/bg_w1.png",
    [ART_BG2] = "art/bg_w2.png",
    [ART_BG3] = "art/bg_w3.png",
    [ART_BG4] = "art/bg_w4.png",
    [ART_BOSS1] = "art/boss_1.png",
    [ART_BOSS2] = "art/boss_2.png",
    [ART_BOSS3] = "art/boss_3.png",
    [ART_BOSS4] = "art/boss_4.png",
    [ART_PORTRAIT] = "art/kilix_portrait.png",
    [ART_KILIX] = "art/kilix_sheet.png",
    [ART_ENEMIES] = "art/enemies.png",
    [ART_ITEMS] = "art/items.png",
    [ART_TILES1] = "art/tiles_w1.png",
    [ART_TILES2] = "art/tiles_w2.png",
    [ART_TILES3] = "art/tiles_w3.png",
    [ART_TILES4] = "art/tiles_w4.png",
};

static kilix_asset_image images[ART_COUNT];
static bool loaded[ART_COUNT];
static char root[512];
static bool root_resolved;

/* KILIX_JPAK_ASSETS wins, then assets/ beside the binary, then an installed
 * share/kilix-jpak/assets, then ./assets. */
static const char *art_root(void)
{
    if (root_resolved) return root;
    root_resolved = true;
    snprintf(root, sizeof root, "assets");
    const char *override = getenv("KILIX_JPAK_ASSETS");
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
    snprintf(candidate, sizeof candidate, "%s/../share/kilix-jpak/assets", executable);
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
