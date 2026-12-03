#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"
#include "web.h"
static void track(void *u, int p) { (void)u; (void)p; }
int main(int argc, char **argv) {
    if (argc < 7) return 2;
    Cfg c = {argv[1], argv[2], argv[3], (const unsigned char *)"", 0, track, NULL};
    static WebSong r[WEB_PAGE]; char err[300] = "", msg[300] = ""; int pages = 0;
    const char *cmd = argv[4], *q = argv[5]; int sort = atoi(argv[6]), page = argc > 7 ? atoi(argv[7]) : 0;
    mb_web_api = "https://api.test";
    if (!strcmp(cmd, "parse")) {
        char keys[12][16]; int unk = 0, k = mb_web_parse_keys(q, keys, 12, &unk);
        printf("%d %d", k, unk); for (int i = 0; i < k; i++) printf(" %s", keys[i]); printf("\n"); return 0;
    }
    if (!strcmp(cmd, "byhash")) {
        WebSong w;
        if (mb_web_by_hash(q, &w, err, sizeof err)) { printf("ERR %s\n", err); return 0; }
        printf("%s|%s|%s|%d|%d|%d|%s\n", w.id, w.mapper, w.level_author, w.score, w.up, w.down, w.tags); return 0;
    }
    if (!strcmp(cmd, "bykey")) {
        WebSong w;
        if (mb_web_by_key(q, &w, err, sizeof err)) { printf("ERR %s\n", err); return 0; }
        printf("%s|%s|%s|%s\n", w.id, w.name, w.blocked, w.hash); return 0;
    }
    if (!strcmp(cmd, "cover")) { /* argv[5] = key of the map whose cover to decode */
        WebSong w; static uint32_t px[64 * 64];
        if (mb_web_by_key(q, &w, err, sizeof err)) { printf("ERR %s\n", err); return 0; }
        printf("url=%s ", w.cover);
        if (mb_web_cover(&w, px, 64, err, sizeof err)) { printf("ERR %s\n", err); return 0; }
        printf("%06X %06X\n", px[8 * 64 + 8] & 0xFFFFFF, px[56 * 64 + 56] & 0xFFFFFF); return 0;
    }
    int n = mb_web_search(q, sort, page, r, WEB_PAGE, &pages, err, sizeof err);
    if (n < 0) { printf("ERR %s\n", err); return 0; }
    if (!strcmp(cmd, "search")) {
        printf("%d %d\n", n, pages);
        for (int i = 0; i < n; i++) printf("%s|%s|%s|%d|%d|%d|%s|%s\n", r[i].id, r[i].name, r[i].mapper, r[i].score, r[i].seconds, r[i].bpm, r[i].blocked, r[i].diffs);
    } else {
        int i = atoi(argv[8]); char dst[400], file[100];
        snprintf(file, sizeof file, "%s.zip", r[i].id); snprintf(dst, sizeof dst, "%s/songs/%s", argv[3], file);
        if (mb_web_download(&r[i], dst, NULL, NULL, err, sizeof err)) { printf("DL-ERR %s\n", err); return 0; }
        int rc = mb_import_checked(&c, file, r[i].hash, msg, sizeof msg);
        printf("%d %s\n", rc, msg);
    }
    return 0;
}
