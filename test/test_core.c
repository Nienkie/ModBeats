/* Host driver for the ModBeats console logic: test_core CMD DATA SANDBOX USB PLUGIN [ARG] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"
static int last = -1, bad;
static void track(void *u, int p) { (void)u; if (p < last || p > 100) bad = 1; last = p; }
int main(int argc, char **argv) {
    static unsigned char plugin[1 << 20];
    static Song songs[MAX_SONG_FILES];
    if (argc < 6) return 2;
    FILE *f = fopen(argv[5], "rb"); if (!f) return 2;
    size_t n = fread(plugin, 1, sizeof plugin, f); fclose(f);
    Cfg c = {argv[2], argv[3], argv[4], plugin, n, track, NULL};
    char msg[200] = "";
    const char *cmd = argv[1], *arg = argc > 6 ? argv[6] : "";
    if (!strcmp(cmd, "setup")) printf("%d %s\n", mb_setup(&c, msg, sizeof msg), msg);
    else if (!strcmp(cmd, "export")) printf("%d %s\n", mb_export_template(&c, msg, sizeof msg), msg);
    else if (!strcmp(cmd, "import")) printf("%d %s\n", mb_import(&c, arg, msg, sizeof msg), msg);
    else if (!strcmp(cmd, "usbready")) printf("%d\n", mb_usb_ready(&c));
    else if (!strcmp(cmd, "uninstall")) printf("%d %s\n", mb_uninstall(&c, atoi(arg), msg, sizeof msg), msg);
    else if (!strcmp(cmd, "media")) { static unsigned char b[1 << 24]; long k = mb_media(&c, argv[7][0] == 'i', arg, argv[7][1] == 'p', b, sizeof b); printf("%ld %s\n", k, k > 0 && !memcmp(b + 1, "PNG", 3) ? "PNG" : k > 0 && !memcmp(b, "RIFF", 4) ? "RIFF" : "?"); }
    else if (!strcmp(cmd, "details")) {
        int k = mb_installed(&c, songs, 64);
        for (int i = 0; i < k; i++) { const Song *s = &songs[i]; printf("%s|%s|%s|%d|%d|%d|%d|%d|%d|%d\n", s->title, s->author, s->hash, s->bpm, s->seconds, s->mask, s->modes, s->notes[3], s->bombs[3], s->njs10[3]); }
    }
    else if (!strcmp(cmd, "backup")) printf("%d %s\n", mb_backup_song(&c, arg, msg, sizeof msg), msg);
    else if (!strcmp(cmd, "clean")) { mb_clean_leftovers(&c); printf("0 clean\n"); }
    else if (!strcmp(cmd, "renew")) printf("%d %s\n", mb_renew_zip(&c, arg, argc > 7 ? argv[7] : "", argc > 8 ? argv[8] : NULL, msg, sizeof msg), msg);   /* renew <level id> <zip> [hash] */
    else if (!strcmp(cmd, "old")) { int k = mb_installed(&c, songs, 64); for (int i = 0; i < k; i++) printf("%d %s\n", songs[i].old, songs[i].file); }
    else if (!strcmp(cmd, "chroma")) { int k = mb_installed(&c, songs, 64); for (int i = 0; i < k; i++) printf("%d\n", songs[i].chroma); }
    else if (!strcmp(cmd, "remove")) printf("%d %s\n", mb_remove(&c, arg, msg, sizeof msg), msg);
    else {
        int k = !strcmp(cmd, "scan") ? mb_scan_usb(&c, songs, MAX_SONG_FILES) : mb_installed(&c, songs, 64);
        for (int i = 0; i < k; i++) printf("%d\t%s\t%s\n", songs[i].state, songs[i].file, songs[i].title);
    }
    if (getenv("TEST_PROGRESS")) printf("progress %d %s\n", last, bad ? "BAD" : "ok");
    return 0;
}
