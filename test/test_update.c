#include <stdio.h>
#include <string.h>
#include "update.h"
int main(int argc, char **argv) {
    char err[200] = ""; UpdateInfo u; mb_update_api = "https://api.test";
    if (!strcmp(argv[1], "ver")) { printf("%d\n", mb_version_newer(argv[2], argv[3])); return 0; }
    if (!strcmp(argv[1], "check")) { int r = mb_update_check(argv[2], argv[3], argc > 5 ? argv[5] : "Alpha", &u, err, sizeof err); printf("%d %s|%s|%ld %s\n", r, u.tag, u.name, u.size, err); return 0; }
    int r = mb_update_check(argv[2], argv[3], argc > 5 ? argv[5] : "Alpha", &u, err, sizeof err);
    if (r != 1) { printf("NOUPDATE %d\n", r); return 0; }
    printf("%d %s\n", mb_update_download(&u, argv[4], NULL, NULL, err, sizeof err), err); return 0;
}
