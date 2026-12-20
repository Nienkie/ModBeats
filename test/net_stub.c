/* Test double for the console network code: answers from files in $MB_STUB_DIR named after the URL. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "net.h"
int mb_net_fast;
void mb_net_background(void) {}
int mb_net_get(const char *url, NetSink sink, void *user, NetProgress prog, void *puser, char *err, size_t es) {
    char name[600], path[900]; size_t n = 0;
    for (; url[n] && n < 590; n++) name[n] = isalnum((unsigned char)url[n]) ? url[n] : '_';
    name[n] = 0;
    snprintf(path, sizeof path, "%s/%s", getenv("MB_STUB_DIR"), name);
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, es, "BeatSaver does not have this file (404)."); fprintf(stderr, "stub miss: %s\n", url); return -1; }
    static unsigned char buf[4096]; long got = 0; size_t k;
    fseek(f, 0, SEEK_END); long total = ftell(f); fseek(f, 0, SEEK_SET);
    while ((k = fread(buf, 1, sizeof buf, f)) > 0) {
        if (sink(user, buf, k)) { fclose(f); snprintf(err, es, "The download was stopped."); return -1; }
        got += (long)k; if (prog) prog(puser, got, total);
    }
    fclose(f);
    return 0;
}
