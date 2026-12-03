/* BeatSaver cover decoding (JPEG via the stb_image that mbaudio.c compiles, public domain / MIT). */
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "cover.h"
#include "media.h"
#define STBI_NO_STDIO
#include "../conv/third_party/stb_image.h" /* implementation lives in conv/mbaudio.c */

int cover_decode(const uint8_t *data, size_t len, uint32_t *out, int size) {
    if (len < 16 || len > 4u << 20) return -1;
    if (data[0] == 0x89 && data[1] == 'P') return png_thumb(data, len, out, size);
    int w = 0, h = 0, c = 0;
    if (!stbi_info_from_memory(data, (int)len, &w, &h, &c) || w < 8 || h < 8 || w > 2048 || h > 2048) return -1;
    uint8_t *px = stbi_load_from_memory(data, (int)len, &w, &h, &c, 3);
    if (!px) return -1;
    int side = w < h ? w : h, ox = (w - side) / 2, oy = (h - side) / 2;
    for (int j = 0; j < size; j++) {
        int y0 = oy + j * side / size, y1 = oy + (j + 1) * side / size;
        if (y1 <= y0) y1 = y0 + 1;
        for (int i = 0; i < size; i++) {
            int x0 = ox + i * side / size, x1 = ox + (i + 1) * side / size;
            if (x1 <= x0) x1 = x0 + 1;
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int y = y0; y < y1; y++)
                for (int x = x0; x < x1; x++) { const uint8_t *p = px + ((size_t)y * w + x) * 3; r += p[0]; g += p[1]; b += p[2]; n++; }
            out[j * size + i] = 0x80000000u | (r / n) << 16 | (g / n) << 8 | (b / n);
        }
    }
    stbi_image_free(px);
    return 0;
}
