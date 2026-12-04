/* Minimal PNG reader for the plates embedded in the executable.
 *
 * The plates are 8-bit RGB or RGBA, non-interlaced PNGs. Embedding them as
 * they are (src/plates.S) and decoding them here with zlib means building
 * the game needs only a C toolchain and zlib, not an image library. */
#include "fishtank.h"

#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint8_t paeth(int a, int b, int c)
{
    int p = a + b - c;
    int pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    if (pa <= pb && pa <= pc) return (uint8_t)a;
    return (uint8_t)(pb <= pc ? b : c);
}

uint8_t *png_decode_rgba(const uint8_t *data, size_t length, int want_w, int want_h)
{
    static const uint8_t signature[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (length < 8 + 25 || memcmp(data, signature, 8) != 0) return NULL;
    size_t at = 8, idat_size = 0;
    uint32_t width = 0, height = 0;
    int channels = 0;
    /* first pass: header and total compressed size */
    while (at + 12 <= length) {
        uint32_t size = be32(data + at);
        const uint8_t *type = data + at + 4;
        if (size > length - at - 12) return NULL;
        if (!memcmp(type, "IHDR", 4)) {
            if (size != 13) return NULL;
            const uint8_t *h = data + at + 8;
            width = be32(h);
            height = be32(h + 4);
            /* depth 8; colour type 2 (RGB) or 6 (RGBA); standard
             * compression and filtering; no interlace */
            if (h[8] != 8 || (h[9] != 2 && h[9] != 6) || h[10] || h[11] || h[12]) return NULL;
            channels = h[9] == 6 ? 4 : 3;
        } else if (!memcmp(type, "IDAT", 4)) {
            idat_size += size;
        } else if (!memcmp(type, "IEND", 4)) {
            break;
        }
        at += 12 + size;
    }
    if (!channels || (int)width != want_w || (int)height != want_h || !idat_size) return NULL;

    uint8_t *packed = malloc(idat_size);
    size_t stride = (size_t)width * channels;
    uLongf raw_size = (uLongf)((stride + 1) * height);
    uint8_t *raw = malloc(raw_size);
    uint8_t *out = malloc((size_t)width * height * 4);
    if (!packed || !raw || !out) goto fail;
    size_t filled = 0;
    for (at = 8; at + 12 <= length;) {
        uint32_t size = be32(data + at);
        if (!memcmp(data + at + 4, "IDAT", 4)) {
            memcpy(packed + filled, data + at + 8, size);
            filled += size;
        }
        if (!memcmp(data + at + 4, "IEND", 4)) break;
        at += 12 + size;
    }
    uLongf got = raw_size;
    if (uncompress(raw, &got, packed, (uLong)idat_size) != Z_OK || got != raw_size) goto fail;

    /* undo the per-row filters in place */
    for (uint32_t y = 0; y < height; y++) {
        uint8_t *row = raw + y * (stride + 1);
        uint8_t filter = row[0], *cur = row + 1;
        const uint8_t *prev = y ? raw + (y - 1) * (stride + 1) + 1 : NULL;
        for (size_t i = 0; i < stride; i++) {
            int a = i >= (size_t)channels ? cur[i - channels] : 0;
            int b = prev ? prev[i] : 0;
            int c = prev && i >= (size_t)channels ? prev[i - channels] : 0;
            switch (filter) {
            case 0: break;
            case 1: cur[i] = (uint8_t)(cur[i] + a); break;
            case 2: cur[i] = (uint8_t)(cur[i] + b); break;
            case 3: cur[i] = (uint8_t)(cur[i] + ((a + b) >> 1)); break;
            case 4: cur[i] = (uint8_t)(cur[i] + paeth(a, b, c)); break;
            default: goto fail;
            }
        }
        uint8_t *dst = out + (size_t)y * width * 4;
        for (uint32_t x = 0; x < width; x++) {
            const uint8_t *px = cur + (size_t)x * channels;
            dst[x * 4 + 0] = px[0];
            dst[x * 4 + 1] = px[1];
            dst[x * 4 + 2] = px[2];
            dst[x * 4 + 3] = channels == 4 ? px[3] : 255;
        }
    }
    free(packed);
    free(raw);
    return out;
fail:
    free(packed);
    free(raw);
    free(out);
    return NULL;
}
