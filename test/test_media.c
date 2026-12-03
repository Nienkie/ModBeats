/* test_media png|wav FILE OUT : decodes with the app's own code and writes raw output */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "media.h"
int main(int argc, char **argv) {
    static uint8_t in[1 << 24]; static uint32_t px[256 * 256]; static int16_t pcm[48000 * 20 * 2];
    FILE *f = fopen(argv[2], "rb"); size_t n = fread(in, 1, sizeof in, f); fclose(f);
    FILE *o = fopen(argv[3], "wb");
    if (!strcmp(argv[1], "png")) { int rc = png_thumb(in, n, px, 256); if (rc) { printf("fail\n"); return 0; }
        for (int i = 0; i < 256 * 256; i++) { unsigned char c[3] = {px[i] >> 16, px[i] >> 8, px[i]}; fwrite(c, 1, 3, o); } }
    else { long k = wav_to_48k(in, n, pcm, 48000 * 20); if (k < 0) { printf("fail\n"); return 0; } fwrite(pcm, 4, (size_t)k, o); printf("%ld\n", k); }
    fclose(o); printf("ok\n"); return 0;
}
