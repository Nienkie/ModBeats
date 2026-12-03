#define _GNU_SOURCE
#include <ctype.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mbjson.h"
#include "update.h"

const char *mb_update_api = "https://api.github.com";
#define MAX_REPLY (1u << 20)
#define MAX_PKG (80u << 20)

typedef struct { uint8_t *d; size_t n, cap; int over; } Body;
static int body_add(void *user, const uint8_t *p, size_t n) {
    Body *b = user;
    if (b->n + n > MAX_REPLY) { b->over = 1; return 1; }
    if (b->n + n > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 32768; while (cap < b->n + n) cap *= 2;
        uint8_t *g = realloc(b->d, cap); if (!g) { b->over = 1; return 1; }
        b->d = g; b->cap = cap;
    }
    memcpy(b->d + b->n, p, n); b->n += n;
    return 0;
}
static int parse_ver(const char *s, int v[4]) {
    int n = 0; memset(v, 0, 4 * sizeof *v);
    while (*s && !isdigit((unsigned char)*s)) s++;
    while (isdigit((unsigned char)*s) && n < 4) {
        v[n++] = atoi(s);
        while (isdigit((unsigned char)*s)) s++;
        if (*s == '.' && isdigit((unsigned char)s[1])) s++; else break;
    }
    return n;
}
int mb_version_newer(const char *a, const char *b) {
    int x[4], y[4];
    if (!parse_ver(a, x) || !parse_ver(b, y)) return 0;
    for (int i = 0; i < 4; i++) if (x[i] != y[i]) return x[i] > y[i];
    return 0;
}
static int repo_ok(const char *r) {
    const char *slash = strchr(r, '/');
    if (!slash || slash == r || !slash[1] || strchr(slash + 1, '/') || strlen(r) > 100) return 0;
    for (; *r; r++) if (!isalnum((unsigned char)*r) && *r != '/' && *r != '-' && *r != '_' && *r != '.') return 0;
    return 1;
}
static const char *str(const JV *o, const char *k) { JV *v = o ? jget(o, k) : NULL; return v && v->t == J_STR && v->s ? v->s : ""; }

int mb_update_check(const char *repo, const char *current, const char *needle, UpdateInfo *u, char *err, size_t es) {
    if (!repo_ok(repo)) { snprintf(err, es, "The update address is not valid."); return -1; }
    char url[300]; snprintf(url, sizeof url, "%s/repos/%s/releases?per_page=15", mb_update_api, repo);
    Body b = {0};
    if (mb_net_get(url, body_add, &b, NULL, NULL, err, es)) { free(b.d); return -1; }
    char jerr[120];
    JV *root = jparse((const char *)b.d, b.n, jerr, sizeof jerr);
    free(b.d);
    if (!root || root->t != J_ARR) { jfree(root); snprintf(err, es, "GitHub sent an answer this app does not understand."); return -1; }
    char prefix[160]; snprintf(prefix, sizeof prefix, "https://github.com/%s/releases/download/", repo);
    int found = 0; UpdateInfo best; memset(&best, 0, sizeof best);
    for (size_t r = 0; r < root->n; r++) {
        const JV *rel = root->v[r]; if (!rel || rel->t != J_OBJ) continue;
        const JV *draft = jget(rel, "draft"); if (draft && draft->t == J_BOOL && draft->i) continue;
        const char *tag = str(rel, "tag_name");
        if (!tag[0] || strlen(tag) >= sizeof best.tag || !mb_version_newer(tag, current) || (found && !mb_version_newer(tag, best.tag))) continue;
        JV *as = jget(rel, "assets");
        for (size_t i = 0; as && as->t == J_ARR && i < as->n; i++) {
            const char *name = str(as->v[i], "name"), *dl = str(as->v[i], "browser_download_url");
            size_t nl = strlen(name);
            if (nl < 5 || strcasecmp(name + nl - 4, ".pkg") || (needle && needle[0] && !strcasestr(name, needle))) continue;
            if (strncmp(dl, prefix, strlen(prefix)) || strlen(dl) >= sizeof best.url || nl >= sizeof best.name) continue;
            memset(&best, 0, sizeof best);
            snprintf(best.tag, sizeof best.tag, "%s", tag); snprintf(best.name, sizeof best.name, "%s", name); snprintf(best.url, sizeof best.url, "%s", dl);
            JV *sz = jget(as->v[i], "size"); best.size = sz && jis_num(sz) ? (long)jnum(sz) : 0;
            found = 1; break;
        }
    }
    jfree(root);
    if (found) *u = best;
    return found;
}

typedef struct { FILE *f; size_t n; int bad; } Out;
static int out_add(void *user, const uint8_t *p, size_t n) {
    Out *o = user;
    if (o->n + n > MAX_PKG) { o->bad = 2; return 1; }
    if (fwrite(p, 1, n, o->f) != n) { o->bad = 1; return 1; }
    o->n += n; return 0;
}
int mb_update_download(const UpdateInfo *u, const char *dst, NetProgress prog, void *puser, char *err, size_t es) {
    char part[600]; snprintf(part, sizeof part, "%s.part", dst);
    Out o = {fopen(part, "wb"), 0, 0};
    if (!o.f) { snprintf(err, es, "Cannot write the update file."); return -1; }
    int r = mb_net_get(u->url, out_add, &o, prog, puser, err, es);
    int closed = fclose(o.f);
    if (r || o.bad || closed || !o.n || (u->size > 0 && (long)o.n != u->size)) {
        remove(part);
        if (!r) snprintf(err, es, "The update download was incomplete.");
        return -1;
    }
    if (rename(part, dst)) { remove(part); snprintf(err, es, "Cannot write the update file."); return -1; }
    return 0;
}
