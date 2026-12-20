/* Host test of the download queue with real threads: test_queue <data> <sandbox> <key> [<key> ...]; "x" before a key cancels it again. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "queue.h"
static int installed; static void hook(const WebSong *w) { (void)w; installed++; }
int main(int argc, char **argv) {
    Cfg c = {argv[1], argv[2], "", (const unsigned char *)"", 0, NULL, NULL}; QItem it; char line[200]; int seen = 0;
    if (argc < 4 && !getenv("RENEW")) return 2;
    mb_web_api = "https://api.test";
    mb_clean_leftovers(&c); q_start(&c, hook);
    for (int i = 3; i < argc; i++) {
        const char *k = argv[i]; int cancel = k[0] == 'x'; if (cancel) k++;
        int r = q_add_key(k); printf("add %s %d", k, r);
        if (cancel) printf(" cancel %d", q_cancel(k));
        printf("\n");
    }
    if (getenv("RENEW")) {   /* every installed song again */
        static Song s[64]; int k = mb_installed(&c, s, 64);
        for (int i = 0; i < k; i++) printf("renew %s old %d -> %d\n", s[i].file, s[i].old, q_renew(&s[i]));
        printf("renewing %d, twice %d\n", q_renewing(), k ? q_renew(&s[0]) : 0);
    }
    for (int t = 0; q_pending() && t < 12000; t++) { if (q_summary(line, sizeof line)) seen = 1; usleep(5000); }
    while (q_take_finished(&it)) printf("%s %s: %s\n", it.state == Q_DONE ? "DONE" : "FAILED", it.id, it.msg);
    printf("installed %d pending %d summary %d\n", installed, q_pending(), seen);
    return 0;
}
