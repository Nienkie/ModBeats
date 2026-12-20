#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "mbjson.h"
#include "web.h"
#include "cover.h"

const char *mb_web_api = "https://api.beatsaver.com";
#define MAX_REPLY (2u << 20)
#define MAX_ZIP (90u << 20)

typedef struct { uint8_t *d; size_t n, cap; int over; } Body;
static int body_add(void *user, const uint8_t *p, size_t n) {
    Body *b = user;
    if (b->n + n > MAX_REPLY) { b->over = 1; return 1; }
    if (b->n + n > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 65536; while (cap < b->n + n) cap *= 2;
        uint8_t *g = realloc(b->d, cap); if (!g) { b->over = 1; return 1; }
        b->d = g; b->cap = cap;
    }
    memcpy(b->d + b->n, p, n); b->n += n;
    return 0;
}
static void encode(char *out, size_t cap, const char *s) {
    size_t n = 0;
    for (; *s && n + 4 < cap; s++) {
        unsigned char c = (unsigned char)*s;
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out[n++] = (char)c;
        else n += (size_t)snprintf(out + n, cap - n, "%%%02X", c);
    }
    out[n] = 0;
}
static const char *str(const JV *o, const char *k) { JV *v = o ? jget(o, k) : NULL; return v && v->t == J_STR && v->s ? v->s : ""; }
static void clean(char *dst, size_t cap, const char *s) {
    size_t n = 0;
    for (; *s && n + 1 < cap; s++) { unsigned char c = (unsigned char)*s; if (c >= 32 && c != 127) dst[n++] = (char)c; else if (n && dst[n - 1] != ' ') dst[n++] = ' '; }
    while (n && dst[n - 1] == ' ') n--;
    dst[n] = 0;
}
static int valid_host(const char *u) {
    if (strncmp(u, "https://", 8)) return 0;
    const char *h = u + 8; size_t n = strcspn(h, "/:?#");
    if (n < 15 || n > 80) return 0;
    const char *suffix = ".beatsaver.com";
    return !strncmp(h + n - strlen(suffix), suffix, strlen(suffix));
}
static int is_hex(const char *s, size_t n) {
    if (strlen(s) != n) return 0;
    for (; *s; s++) if (!isxdigit((unsigned char)*s)) return 0;
    return 1;
}

/* One BeatSaver map object -> WebSong. 0 when it has no usable version. */
static int doc_to_song(const JV *d, WebSong *w) {
    if (!d || d->t != J_OBJ) return 0;
        JV *vs = jget(d, "versions");
        JV *v = vs && vs->t == J_ARR && vs->n ? vs->v[0] : NULL;
        if (!v || v->t != J_OBJ) return 0;
        const char *id = str(d, "id"), *hash = str(v, "hash"), *dl = str(v, "downloadURL");
        if (!id[0] || strlen(id) > 12 || strspn(id, "0123456789abcdefABCDEF") != strlen(id)) return 0;
        if (!is_hex(hash, 40) || !valid_host(dl) || strlen(dl) >= sizeof w->url) return 0;
        memset(w, 0, sizeof *w);
        snprintf(w->id, sizeof w->id, "%s", id);
        snprintf(w->hash, sizeof w->hash, "%s", hash);
        snprintf(w->url, sizeof w->url, "%s", dl);
        { const char *cu = str(v, "coverURL"); if (valid_host(cu) && strlen(cu) < sizeof w->cover) snprintf(w->cover, sizeof w->cover, "%s", cu); }
        clean(w->name, sizeof w->name, str(d, "name"));
        if (!w->name[0]) snprintf(w->name, sizeof w->name, "%s", id);
        JV *up = jget(d, "uploader");
        clean(w->mapper, sizeof w->mapper, str(up, "name"));
        JV *meta = jget(d, "metadata"), *stats = jget(d, "stats");
        if (meta) {
            clean(w->song, sizeof w->song, str(meta, "songName"));
            clean(w->artist, sizeof w->artist, str(meta, "songAuthorName"));
            clean(w->level_author, sizeof w->level_author, str(meta, "levelAuthorName"));
        }
        JV *x = meta ? jget(meta, "duration") : NULL; w->seconds = x && jis_num(x) ? (int)jnum(x) : 0;
        x = meta ? jget(meta, "bpm") : NULL; w->bpm = x && jis_num(x) ? (int)(jnum(x) + 0.5) : 0;
        x = stats ? jget(stats, "score") : NULL; w->score = x && jis_num(x) ? (int)(jnum(x) * 100 + 0.5) : -1;
        x = stats ? jget(stats, "upvotes") : NULL; w->up = x && jis_num(x) ? (int)jnum(x) : 0;
        x = stats ? jget(stats, "downvotes") : NULL; w->down = x && jis_num(x) ? (int)jnum(x) : 0;
        { JV *tg = jget(d, "tags"); size_t tl = 0;
          for (size_t k = 0; tg && tg->t == J_ARR && k < tg->n; k++) {
              JV *e = tg->v[k]; if (!e || e->t != J_STR || !e->s || tl + strlen(e->s) + 3 >= sizeof w->tags) continue;
              tl += (size_t)snprintf(w->tags + tl, sizeof w->tags - tl, "%s%s", tl ? ", " : "", e->s);
          } }
        JV *df = jget(v, "diffs");
        size_t dn = 0;
        for (size_t k = 0; df && df->t == J_ARR && k < df->n; k++) {
            JV *e = df->v[k]; if (!e || e->t != J_OBJ) continue;
            const char *names[3] = {"ne", "me", "chroma"}, *label[3] = {"Noodle Extensions", "Mapping Extensions", "Chroma"};
            for (int m = 0; m < 3; m++) {
                JV *f = jget(e, names[m]);
                if (f && f->t == J_BOOL && f->i && !strstr(w->blocked, label[m])) {
                    size_t l = strlen(w->blocked);
                    snprintf(w->blocked + l, sizeof w->blocked - l, "%s%s", l ? ", " : "", label[m]);
                }
            }
            const char *ch = str(e, "characteristic"), *df_name = str(e, "difficulty");
            if (!strcmp(ch, "Standard") && df_name[0] && dn + 14 < sizeof w->diffs && !strstr(w->diffs, df_name))
                dn += (size_t)snprintf(w->diffs + dn, sizeof w->diffs - dn, "%s%s", dn ? ", " : "", df_name);
        }
    return 1;
}

static int fetch(const char *query, int sort, int page, int automapper, WebSong *out, int max, int *pages, char *err, size_t es) {
    static const char *const order[WEB_SORTS] = {"Relevance", "Rating", "Latest"};
    char q[300], url[512];
    encode(q, sizeof q, query ? query : "");
    if (sort < 0 || sort >= WEB_SORTS) sort = WEB_SORT_RATING;
    if (page < 0) page = 0;
    /* Same request as the BeatSaver website: automapper is only sent when it is wanted. */
    snprintf(url, sizeof url, "%s/search/text/%d?q=%s&sortOrder=%s%s", mb_web_api, page, q, order[sort], automapper ? "&automapper=true" : "");
    Body b = {0};
    if (mb_net_get(url, body_add, &b, NULL, NULL, err, es)) { free(b.d); if (b.over) snprintf(err, es, "BeatSaver sent an unexpectedly large answer."); return -1; }
    char jerr[120];
    JV *root = jparse((const char *)b.d, b.n, jerr, sizeof jerr);
    free(b.d);
    JV *docs = root ? jget(root, "docs") : NULL;
    if (!root || root->t != J_OBJ || !docs || docs->t != J_ARR) { jfree(root); snprintf(err, es, "BeatSaver sent an answer this app does not understand."); return -1; }
    int n = 0;
    for (size_t i = 0; i < docs->n && n < max; i++)
        if (doc_to_song(docs->v[i], &out[n])) n++;
    int total_pages = 0;
    JV *info = jget(root, "info"), *pg = info ? jget(info, "pages") : NULL;
    if (pg && jis_num(pg)) total_pages = (int)jnum(pg);
    if (total_pages <= 0) total_pages = (int)docs->n >= WEB_PAGE ? page + 2 : page + 1;
    if (pages) *pages = total_pages;
    jfree(root);
    return n;
}

/* ---- smarter search: the BeatSaver search wants every word in one place, but people type "artist song" ---- */
#define MAXTOK 6
static int tokens(const char *q, char tok[][40]) {
    int n = 0;
    while (*q && n < MAXTOK) {
        while (*q && !isalnum((unsigned char)*q) && !((unsigned char)*q >= 0x80)) q++;
        int k = 0;
        while (*q && (isalnum((unsigned char)*q) || (unsigned char)*q >= 0x80) && k < 39) { tok[n][k++] = (char)tolower((unsigned char)*q); q++; }
        while (*q && (isalnum((unsigned char)*q) || (unsigned char)*q >= 0x80)) q++;
        if (k) { tok[n][k] = 0; n++; }
    }
    return n;
}
static void lower_copy(char *dst, size_t cap, const WebSong *w) {
    snprintf(dst, cap, "%s %s %s %s %s %s", w->name, w->song, w->artist, w->mapper, w->level_author, w->id);
    for (char *p = dst; *p; p++) *p = (char)tolower((unsigned char)*p);
}
static int score(const WebSong *w, char tok[][40], int nt) {
    char hay[500]; lower_copy(hay, sizeof hay, w);
    int s = 0;
    for (int i = 0; i < nt; i++) if (strstr(hay, tok[i])) s++;
    return s;
}
int mb_web_search(const char *query, int sort, int page, WebSong *out, int max, int *pages, char *err, size_t es) {
    /* What BeatSaver finds is shown as it comes (its own ranking). Only when it finds nothing at all, the words are tried one by one. */
    int n = fetch(query, sort, page, 0, out, max, pages, err, es);
    if (n != 0 || page > 0) return n;
    char tok[MAXTOK][40]; int nt = tokens(query ? query : "", tok);
    if (nt < 2) return n;
    int cap = 6 * WEB_PAGE; WebSong *pool = malloc(sizeof *pool * (size_t)cap), *got = malloc(sizeof *got * WEB_PAGE);
    if (!pool || !got) { free(pool); free(got); return n; }
    int np = 0; char e2[200];
    int order[MAXTOK];
    for (int i = 0; i < nt; i++) order[i] = i;
    for (int i = 0; i < nt; i++) for (int j = i + 1; j < nt; j++) if (strlen(tok[order[j]]) > strlen(tok[order[i]])) { int t = order[i]; order[i] = order[j]; order[j] = t; }
    int tries = nt < 3 ? nt : 3;
    for (int t = 0; t < tries; t++)
        for (int p = 0; p < 2; p++) {
            int g = fetch(tok[order[t]], WEB_SORT_RELEVANCE, p, 0, got, WEB_PAGE, NULL, e2, sizeof e2);
            if (g <= 0) break;
            for (int k = 0; k < g && np < cap; k++) {
                int dup = 0;
                for (int d = 0; d < np; d++) if (!strcmp(pool[d].id, got[k].id)) { dup = 1; break; }
                if (!dup) pool[np++] = got[k];
            }
            if (g < WEB_PAGE) break;
        }
    int k = 0;
    for (int s2 = nt; s2 >= 1 && k < max; s2--) {   /* most matching words first, but at least half of them */
        if (s2 * 2 < nt) break;
        for (int i = 0; i < np && k < max; i++) if (score(&pool[i], tok, nt) == s2) out[k++] = pool[i];
    }
    if (k && pages) *pages = 1;
    free(pool); free(got);
    return k;
}

typedef struct { FILE *f; size_t n; int bad; volatile int *stop; } Out;
static int out_add(void *user, const uint8_t *p, size_t n) {
    Out *o = user;
    if (o->stop && __atomic_load_n(o->stop, __ATOMIC_RELAXED)) return 1;
    if (o->n + n > MAX_ZIP) { o->bad = 2; return 1; }
    if (fwrite(p, 1, n, o->f) != n) { o->bad = 1; return 1; }
    o->n += n;
    return 0;
}
int mb_web_download(const WebSong *s, const char *dst, NetProgress prog, void *puser, char *err, size_t es) { return mb_web_download_stop(s, dst, prog, puser, NULL, err, es); }
int mb_web_download_stop(const WebSong *s, const char *dst, NetProgress prog, void *puser, volatile int *stop, char *err, size_t es) {
    if (!valid_host(s->url)) { snprintf(err, es, "This download address is not from BeatSaver."); return -1; }
    char part[600]; snprintf(part, sizeof part, "%s.part", dst);
    Out o = {fopen(part, "wb"), 0, 0, stop};
    if (!o.f) { snprintf(err, es, "The song could not be saved. Is the storage full?"); return -1; }
    int r = mb_net_get(s->url, out_add, &o, prog, puser, err, es);
    int closed = fclose(o.f);
    if (r || o.bad || closed || !o.n) {
        remove(part);
        if (o.bad == 2) snprintf(err, es, "This song is too big for the console (over %u MB).", MAX_ZIP >> 20);
        else if (o.bad || closed) snprintf(err, es, "The song could not be saved. Is the storage full?");
        else if (!r) snprintf(err, es, "BeatSaver sent an empty file.");
        return -1;
    }
    if (rename(part, dst)) { remove(part); snprintf(err, es, "The song could not be saved. Is the storage full?"); return -1; }
    return 0;
}

typedef struct { uint8_t *d; size_t n; int over; } Img;
static int img_add(void *user, const uint8_t *p, size_t n) {
    Img *b = user;
    if (b->n + n > (3u << 20)) { b->over = 1; return 1; }
    uint8_t *x = realloc(b->d, b->n + n);
    if (!x) { b->over = 1; return 1; }
    b->d = x; memcpy(b->d + b->n, p, n); b->n += n;
    return 0;
}
int mb_web_cover(const WebSong *s, uint32_t *out, int size, char *err, size_t es) {
    if (!s->cover[0] || !valid_host(s->cover)) { snprintf(err, es, "No cover."); return -1; }
    Img b = {0};
    if (mb_net_get(s->cover, img_add, &b, NULL, NULL, err, es)) { free(b.d); return -1; }
    int r = cover_decode(b.d, b.n, out, size);
    free(b.d);
    if (r) snprintf(err, es, "Cover not readable.");
    return r ? -1 : 0;
}

int mb_web_by_hash(const char *hash, WebSong *out, char *err, size_t es) {
    if (!is_hex(hash, 40)) { snprintf(err, es, "Bad hash."); return -1; }
    char url[200]; snprintf(url, sizeof url, "%s/maps/hash/%s", mb_web_api, hash);
    Body b = {0};
    if (mb_net_get(url, body_add, &b, NULL, NULL, err, es)) { free(b.d); return -1; }
    char jerr[120];
    JV *root = jparse((const char *)b.d, b.n, jerr, sizeof jerr);
    free(b.d);
    int ok = root && doc_to_song(root, out);
    jfree(root);
    if (!ok) { snprintf(err, es, "BeatSaver does not know this song."); return -1; }
    return 0;
}

int mb_web_by_key(const char *key, WebSong *out, char *err, size_t es) {
    char url[200]; snprintf(url, sizeof url, "%s/maps/id/%s", mb_web_api, key);
    Body b = {0};
    if (mb_net_get(url, body_add, &b, NULL, NULL, err, es)) {
        free(b.d);
        if (b.over) snprintf(err, es, "BeatSaver sent an unexpectedly large answer.");
        else if (strstr(err, "404")) snprintf(err, es, "This map does not exist on BeatSaver. Check the key.");
        return -1;
    }
    char jerr[120];
    JV *root = jparse((const char *)b.d, b.n, jerr, sizeof jerr);
    free(b.d);
    int ok = root && doc_to_song(root, out);
    jfree(root);
    if (!ok) { snprintf(err, es, "BeatSaver has no downloadable version of this map."); return -1; }
    return 0;
}

/* Same rules as the PC app: keys, beatsaver.com/maps/<key> links, beatsaver://<key> and "!bsr <key>", split on spaces, commas, semicolons. */
int mb_web_parse_keys(const char *text, char keys[][16], int max, int *unknown) {
    int n = 0; if (unknown) *unknown = 0;
    char tok[200]; const char *p = text;
    while (*p) {
        while (*p && (isspace((unsigned char)*p) || *p == ',' || *p == ';')) p++;
        size_t k = 0;
        while (*p && !isspace((unsigned char)*p) && *p != ',' && *p != ';') { if (k + 1 < sizeof tok) tok[k++] = *p; p++; }
        tok[k] = 0;
        if (!k || !strcasecmp(tok, "!bsr")) continue;
        char *t = tok;
        static const char *const pre[] = {"https://", "http://", NULL};
        for (int i = 0; pre[i]; i++) if (!strncasecmp(t, pre[i], strlen(pre[i]))) { t += strlen(pre[i]); break; }
        if (!strncasecmp(t, "www.", 4)) t += 4;
        if (!strncasecmp(t, "beatsaver.com/maps/", 19)) t += 19;
        else if (!strncasecmp(t, "beatsaver://", 12)) t += 12;
        size_t h = strspn(t, "0123456789abcdefABCDEF");
        const char *rest = t + h;
        int tail_ok = !*rest || (*rest == '/' && (!rest[1] || rest[1] == '?' || rest[1] == '#')) || *rest == '?' || *rest == '#';
        if (!h || h > 12 || !tail_ok) { if (unknown) (*unknown)++; continue; }
        char key[16]; for (size_t i = 0; i < h; i++) key[i] = (char)tolower((unsigned char)t[i]); key[h] = 0;
        int dup = 0; for (int i = 0; i < n; i++) if (!strcmp(keys[i], key)) dup = 1;
        if (dup) continue;
        if (n < max) memcpy(keys[n++], key, h + 1);
    }
    return n;
}
