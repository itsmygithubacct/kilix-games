/* paths.h - locate the runtime asset directory from any working directory.
 *
 * The root is the first of $KILIX_LIGHTS_ASSETS, <exe>/../assets and
 * ./assets that holds art/room.ppm. An explicit override that lacks it is
 * still returned, so the loaders can report what is missing there.
 */
#ifndef KILIX_LIGHTS_PATHS_H
#define KILIX_LIGHTS_PATHS_H

#include <stdbool.h>
#include <stddef.h>

bool paths_assets_root(const char *argv0, char *out, size_t size);
bool paths_join(char *out, size_t size, const char *a, const char *b);

#endif
