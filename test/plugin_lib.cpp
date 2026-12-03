/* Feeds a console library.bin to the plugin's own decoder. */
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "additive_runtime_library.h"
int main(int argc, char **argv) {
    static unsigned char b[200000]; static BsdAdditive::RuntimeLibrary lib;
    FILE *f = fopen(argv[1], "rb"); if (!f) return 2;
    size_t n = fread(b, 1, sizeof b, f); fclose(f);
    if (!BsdAdditive::decode_library(lib, b, n)) { puts("REJECTED"); return 1; }
    printf("OK %zu\n", lib.count);
    return 0;
}
