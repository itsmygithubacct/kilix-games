/* paths.c - executable-relative asset discovery. Contract: src/paths.h. */
#include "paths.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static bool copy_string(char *dst, size_t size, const char *src)
{
    int n;
    if (dst == NULL || size == 0 || src == NULL) return false;
    n = snprintf(dst, size, "%s", src);
    return n >= 0 && (size_t)n < size;
}

bool paths_join(char *dst, size_t size, const char *a, const char *b)
{
    size_t length;
    int n;
    if (dst == NULL || a == NULL || b == NULL) return false;
    length = strlen(a);
    n = snprintf(dst, size, "%s%s%s", a,
                 length > 0 && a[length - 1] == '/' ? "" : "/", b);
    return n >= 0 && (size_t)n < size;
}

static bool executable_dir(const char *argv0, char *dst, size_t size)
{
    char resolved[PATH_MAX];
    char *slash;
    bool found = false;
#if defined(__linux__)
    ssize_t n = readlink("/proc/self/exe", resolved, sizeof resolved - 1u);
    if (n > 0 && (size_t)n < sizeof resolved) {
        resolved[n] = '\0';
        found = true;
    }
#endif
    if (!found && argv0 != NULL && strchr(argv0, '/') != NULL &&
        realpath(argv0, resolved) != NULL)
        found = true;
    if (!found) return false;
    slash = strrchr(resolved, '/');
    if (slash == NULL) return false;
    if (slash == resolved) slash[1] = '\0';
    else *slash = '\0';
    return copy_string(dst, size, resolved);
}

static bool has_bundle(const char *root)
{
    char probe[PATH_MAX];
    return paths_join(probe, sizeof probe, root, "art/room.ppm") &&
           access(probe, R_OK) == 0;
}

bool paths_assets_root(const char *argv0, char *out, size_t size)
{
    const char *override = getenv("KILIX_LIGHTS_ASSETS");
    char directory[PATH_MAX];
    char candidate[PATH_MAX];

    if (override != NULL && override[0] != '\0') {
        if (has_bundle(override)) return copy_string(out, size, override);
        /* Older releases also accepted the art directory itself. */
        if (paths_join(candidate, sizeof candidate, override, "..") &&
            has_bundle(candidate))
            return copy_string(out, size, candidate);
    }
    if (executable_dir(argv0, directory, sizeof directory) &&
        paths_join(candidate, sizeof candidate, directory, "../assets") &&
        has_bundle(candidate))
        return copy_string(out, size, candidate);
    if (has_bundle("assets")) return copy_string(out, size, "assets");
    if (override != NULL && override[0] != '\0')
        return copy_string(out, size, override);
    return copy_string(out, size, "assets");
}
