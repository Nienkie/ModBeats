/* ModBeats: installs the plugin, fetches the game template and adds or removes
 * songs. Song conversion happens on the PC; this only verifies, copies and merges. */
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "core.h"
#include "sha256.h"
#include "mbconv.h"

#define P 1024
#define CHUNK (256 * 1024)
#define GAME "CUSA12878"
#define AFR "GoldHEN/AFR/" GAME
#define ADD AFR "/additive"
#define PLUGIN "GoldHEN/plugins/modbeats.prx"
#define PLUGIN_LINE "/data/GoldHEN/plugins/modbeats.prx"
#define ASSET "Media/StreamingAssets/BeatmapLevelsData/100Bills"
#define LIBMAX 131072
#define MAX_FILES 16
#define MAX_TEMPLATE 32000000

/* size = -1 when the file cannot be read completely */
static void sha256_file_hex(const char *path, char out[65], long long *size) {
    static uint8_t buf[CHUNK];
    Sha s; sha_init(&s); out[0] = 0; *size = -1;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return;
    ssize_t n;
    while ((n = read(fd, buf, sizeof buf)) > 0) sha_add(&s, buf, (size_t)n);
    close(fd);
    if (n < 0) return;
    *size = (long long)s.len;
    sha_end(&s, out);
}

/* Progress of the running operation; only one runs at a time. */
static const Cfg *cur_cfg; static long long prog_done, prog_total; static int prog_last = -1;
/* An operation made of several phases maps each phase onto its own share of 0..100. */
static int prog_lo, prog_hi = 100;
static void prog_begin(const Cfg *c, long long total) { cur_cfg = c; prog_done = 0; prog_total = total; prog_last = -1; }
static void prog_set(int pct) {
    if (!cur_cfg || !cur_cfg->progress) return;
    if (pct > 100) pct = 100;
    if (pct < 0) pct = 0;
    pct = prog_lo + pct * (prog_hi - prog_lo) / 100;
    if (pct > 99) pct = 99;
    if (pct <= prog_last) return;
    prog_last = pct; cur_cfg->progress(cur_cfg->user, pct);
}
static void prog_add(long long n) { prog_done += n; if (prog_total > 0) prog_set((int)(prog_done * 100 / prog_total)); }
static void prog_end(void) {
    if (cur_cfg && cur_cfg->progress && prog_last != 100) cur_cfg->progress(cur_cfg->user, 100);
    cur_cfg = NULL; prog_total = 0; prog_last = -1; prog_lo = 0; prog_hi = 100;
}

static int fail(char *msg, size_t n, const char *fmt, ...) {
    va_list a; va_start(a, fmt); vsnprintf(msg, n, fmt, a); va_end(a);
    return -1;
}
static void join(char *out, const char *a, const char *b) { snprintf(out, P, "%s/%s", a, b); }
static int exists(const char *p) { struct stat s; return stat(p, &s) == 0; }

static int mkdirs(const char *path) {
    char t[P]; snprintf(t, P, "%s", path);
    for (char *q = t + 1; ; q++) {
        if (*q == '/' || !*q) {
            char c = *q; *q = 0;
            if (!exists(t)) {
                if (mkdir(t, 0777) && errno != EEXIST) return -1;
                chmod(t, 0777);
            }
            *q = c;
            if (!c) return 0;
        }
    }
}
static int parent_dirs(const char *file) {
    char t[P]; snprintf(t, P, "%s", file);
    char *s = strrchr(t, '/'); if (!s) return 0;
    *s = 0; return mkdirs(t);
}
static int same_file(const char *a, const char *b) {
    char x[65], y[65]; long long m, n;
    sha256_file_hex(a, x, &m); sha256_file_hex(b, y, &n);
    return m >= 0 && m == n && !strcmp(x, y);
}
/* Copy, flush, then read back and compare. */
static int copy_file(const char *src, const char *dst) {
    static uint8_t buf[CHUNK];
    if (parent_dirs(dst)) return -1;
    int in = open(src, O_RDONLY); if (in < 0) return -1;
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0777);
    if (out < 0) { close(in); return -1; }
    ssize_t n; int bad = 0;
    while (!bad && (n = read(in, buf, sizeof buf)) > 0) {
        for (ssize_t done = 0; done < n; ) {
            ssize_t w = write(out, buf + done, (size_t)(n - done));
            if (w <= 0) { bad = 1; break; }
            done += w;
        }
        prog_add(n);
    }
    if (n < 0) bad = 1;
    if (fsync(out)) bad = 1;
    if (close(out)) bad = 1;
    close(in);
    chmod(dst, 0777);
    return bad || !same_file(src, dst) ? -1 : 0;
}
/* ---- library format ---- */
typedef struct { uint8_t data[LIBMAX]; size_t len; int version, count; size_t at[65]; char id[64][84]; char title[64][160]; } Lib;

static uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static void put32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static uint64_t fnv(const uint8_t *p, size_t n) {
    uint64_t h = 14695981039346656037ULL;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ULL;
    return h;
}
static int skip(const Lib *l, size_t *o, size_t n) { if (n > l->len - *o) return -1; *o += n; return 0; }
static int skip_text(const Lib *l, size_t *o) {
    if (l->len - *o < 4) return -1;
    uint32_t n = u32(l->data + *o);
    return n > 256 ? -1 : skip(l, o, 4 + (size_t)n);
}
static int flags_at(const Lib *l, size_t *o, uint32_t max, uint32_t *f) {
    if (l->len - *o < 4) return -1;
    *f = u32(l->data + *o); *o += 4;
    return *f > max ? -1 : 0;
}
static int bits(uint32_t v) { int n = 0; for (; v; v >>= 1) n += v & 1; return n; }

/* Validates the file and records where every song entry starts. */
static int lib_parse(Lib *l) {
    if (l->len < 24 || l->len > LIBMAX || memcmp(l->data, "BSDALIB", 7)) return -1;
    l->version = l->data[7] - '0';
    if (l->version < 1 || l->version > 4) return -1;
    uint64_t h = u32(l->data + 12) | (uint64_t)u32(l->data + 16) << 32;
    if (u32(l->data + 8) != l->len - 20 || fnv(l->data + 20, l->len - 20) != h) return -1;
    uint32_t count = u32(l->data + 20);
    if (count > 64) return -1;
    size_t o = 24;
    for (uint32_t i = 0; i < count; i++) {
        l->at[i] = o;
        if (l->len - o < 4) return -1;
        uint32_t n = u32(l->data + o);
        if (n < 1 || n > 80 || n > l->len - o - 4) return -1;
        memcpy(l->id[i], l->data + o + 4, n); l->id[i][n] = 0;
        if (skip_text(l, &o) || l->len - o < 4) return -1;
        size_t title = o;
        if (skip_text(l, &o)) return -1;
        snprintf(l->title[i], sizeof l->title[i], "%.*s", (int)u32(l->data + title), (const char *)l->data + title + 4);
        for (int k = 0; k < 2; k++) if (skip_text(l, &o)) return -1;
        /* numbers, difficulty stats, cover and preview descriptors */
        if (skip(l, &o, 28 + 100 + 24)) return -1;
        if (l->version >= 2 && skip_text(l, &o)) return -1;
        if (l->version >= 3) {
            if (skip(l, &o, 8)) return -1;
            for (int d = 0; d < 5; d++) { uint32_t f; if (flags_at(l, &o, 511, &f) || skip(l, &o, 16 * (size_t)bits(f))) return -1; }
        }
        if (l->version >= 4) { uint32_t f; if (flags_at(l, &o, 15, &f) || skip(l, &o, 104 * (size_t)bits(f))) return -1; }
    }
    l->at[count] = o; l->count = (int)count;
    return o == l->len ? 0 : -1;
}

/* Fills the details of entry i (title, artist, numbers) of a validated library. */
static float f32at(const uint8_t *p) { uint32_t v = u32(p); float f; memcpy(&f, &v, 4); return f; }
static void lib_details(const Lib *l, int i, Song *s) {
    size_t o = l->at[i];
    for (int k = 0; k < 4; k++) {
        uint32_t n = u32(l->data + o);
        if (k == 2) snprintf(s->author, sizeof s->author, "%.*s", (int)(n < 99 ? n : 99), (const char *)l->data + o + 4);
        o += 4 + n;
    }
    s->bpm = (int)(f32at(l->data + o + 12) + 0.5f);
    s->seconds = (int)(f32at(l->data + o + 16) + 0.5f);
    s->mask = (int)u32(l->data + o + 24) & 31;
    for (int d = 0; d < 5; d++) {
        const uint8_t *q = l->data + o + 28 + 20 * d;
        s->notes[d] = (int)u32(q); s->bombs[d] = (int)u32(q + 4); s->walls[d] = (int)u32(q + 8);
        s->njs10[d] = (int)(f32at(q + 12) * 10 + 0.5f);
    }
    o += 28 + 100 + 24;
    if (l->version >= 2) o += 4 + u32(l->data + o);
    if (l->version >= 3) {
        o += 8;
        for (int d = 0; d < 5; d++) { uint32_t f = u32(l->data + o); o += 4 + 16 * (size_t)bits(f); }
    }
    s->modes = l->version >= 4 ? (int)u32(l->data + o) & 15 : 0;
}
static int lib_load(const char *path, Lib *l) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    l->len = fread(l->data, 1, LIBMAX, f);
    int extra = fgetc(f) != EOF, bad = ferror(f); fclose(f);
    return extra || bad ? -1 : lib_parse(l);
}
/* Puts entry 0 of `add` in place of entry `at` of `base`, or behind the last one when at < 0. Upgrades both to the newer format. */
static int lib_merge(const Lib *base, const Lib *add, int at, Lib *out) {
    int version = base->version > add->version ? base->version : add->version;
    size_t o = 24;
    const int total = base->count + (at < 0);
    for (int i = 0; i < total; i++) {
        const int fresh = at < 0 ? i == base->count : i == at;
        const Lib *src = fresh ? add : base;
        int k = fresh ? 0 : i;
        size_t n = src->at[k + 1] - src->at[k];
        if (o + n + 64 > LIBMAX) return -1;
        memcpy(out->data + o, src->data + src->at[k], n); o += n;
        if (src->version < 2 && version >= 2) { put32(out->data + o, 5); memcpy(out->data + o + 4, "stock", 5); o += 9; }
        if (src->version < 3 && version >= 3) {
            put32(out->data + o, 0xC1600000u); /* -14.0 LUFS */
            memset(out->data + o + 4, 0, 24); o += 28; /* offset 0, five empty palettes */
        }
        if (src->version < 4 && version >= 4) { put32(out->data + o, 0); o += 4; }
    }
    memcpy(out->data, "BSDALIB", 7); out->data[7] = (uint8_t)('0' + version);
    put32(out->data + 20, (uint32_t)total);
    put32(out->data + 8, (uint32_t)(o - 20));
    uint64_t h = fnv(out->data + 20, o - 20);
    put32(out->data + 12, (uint32_t)h); put32(out->data + 16, (uint32_t)(h >> 32));
    out->len = o;
    return lib_parse(out);
}
/* ---- song files ---- */
typedef struct { char rel[200], sha[65]; long long size; long offset; } Entry;
typedef struct { char title[160]; int n; Entry e[MAX_FILES]; } Pack;

static int safe_rel(const char *r) {
    size_t len = strlen(r); int slash = 0;
    if (!len || r[0] == '/' || r[len - 1] == '/' || strstr(r, "..")) return 0;
    for (const char *q = r; *q; q++) {
        if (*q == '/') slash++;
        else if (!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-", *q)) return 0;
    }
    return slash <= 1;
}
/* Reads the table of contents. A file cut short has no END and is rejected. */
static int pack_read(const char *path, Pack *k) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    char line[400]; int ok = 0;
    k->n = 0; k->title[0] = 0;
    if (!fgets(line, sizeof line, f) || strcmp(line, "MODSONG1\n")) goto out;
    if (!fgets(line, sizeof line, f) || strncmp(line, "TITLE ", 6)) goto out;
    line[strcspn(line, "\n")] = 0;
    snprintf(k->title, sizeof k->title, "%s", line + 6);
    while (fgets(line, sizeof line, f)) {
        if (!strcmp(line, "END\n")) { ok = fgetc(f) == EOF; break; }
        if (k->n >= MAX_FILES) break;
        Entry *e = &k->e[k->n];
        if (sscanf(line, "FILE %lld %64[0-9a-f] %199s", &e->size, e->sha, e->rel) != 3 || !safe_rel(e->rel) ||
            e->size < 0 || e->size > 200000000) break;
        e->offset = ftell(f); k->n++;
        if (fseek(f, (long)e->size, SEEK_CUR)) break;
    }
out:
    fclose(f);
    return ok ? 0 : -1;
}
/* Copies one stored file to dst (or only checks it when dst is NULL). */
static int pack_extract(const char *pack, const Entry *e, const char *dst) {
    static uint8_t buf[CHUNK];
    FILE *in = fopen(pack, "rb"), *out = NULL; int bad = 1;
    if (!in || fseek(in, e->offset, SEEK_SET)) goto done;
    if (dst && (parent_dirs(dst) || !(out = fopen(dst, "wb")))) goto done;
    Sha s; sha_init(&s);
    for (long long left = e->size; left > 0; ) {
        size_t want = left > CHUNK ? CHUNK : (size_t)left;
        if (fread(buf, 1, want, in) != want) goto done;
        sha_add(&s, buf, want);
        if (out && fwrite(buf, 1, want, out) != want) goto done;
        left -= (long long)want;
        prog_add((long long)want);
    }
    char hex[65]; sha_end(&s, hex);
    bad = strcmp(hex, e->sha) != 0;
done:
    if (out) {
        if (fflush(out) || fsync(fileno(out))) bad = 1;
        if (fclose(out)) bad = 1;
        chmod(dst, 0777);
        char h[65]; long long n;
        if (!bad) { sha256_file_hex(dst, h, &n); bad = n != e->size || strcmp(h, e->sha); }
    }
    if (in) fclose(in);
    return bad ? -1 : 0;
}
static const Entry *pack_find(const Pack *k, const char *rel) {
    for (int i = 0; i < k->n; i++) if (!strcmp(k->e[i].rel, rel)) return &k->e[i];
    return NULL;
}
static int pack_library(const char *path, const Pack *k, Lib *l) {
    const Entry *e = pack_find(k, "library.bin");
    if (!e || e->size < 24 || e->size > LIBMAX) return -1;
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    int bad = fseek(f, e->offset, SEEK_SET) || fread(l->data, 1, (size_t)e->size, f) != (size_t)e->size;
    fclose(f);
    l->len = (size_t)e->size;
    if (bad || lib_parse(l) || l->count != 1) return -1;
    const char *id = l->id[0];
    if (strlen(id) != 37 || strncmp(id, "bsd_additive_", 13) || strspn(id + 13, "0123456789abcdef") != 24) return -1;
    return 0;
}

/* ---- small files ---- */
/* Reads a whole small text file; -1 if it exists but cannot be read or is too big. */
static long read_text(const char *path, char *out, size_t cap) {
    FILE *f = fopen(path, "rb");
    if (!f) { out[0] = 0; return exists(path) ? -1 : 0; }
    size_t n = fread(out, 1, cap - 1, f);
    int bad = ferror(f) || fgetc(f) != EOF;
    fclose(f);
    out[n] = 0;
    return bad ? -1 : (long)n;
}
/* Writes through a temporary file so an interrupted write keeps the old one. */
static int write_atomic(const char *path, const void *data, size_t len) {
    char tmp[P]; snprintf(tmp, P, "%.1000s.new", path);
    if (parent_dirs(path)) return -1;
    FILE *f = fopen(tmp, "wb"); if (!f) return -1;
    int bad = fwrite(data, 1, len, f) != len || fflush(f) || fsync(fileno(f));
    if (fclose(f)) bad = 1;
    chmod(tmp, 0777);
    if (!bad) {
        char want[65], got[65]; long long size;
        Sha s; sha_init(&s); sha_add(&s, data, len); sha_end(&s, want);
        sha256_file_hex(tmp, got, &size);
        bad = size != (long long)len || strcmp(want, got);
    }
    if (bad || rename(tmp, path)) { unlink(tmp); return -1; }
    return 0;
}
static int write_if_changed(const char *path, const void *data, size_t len) {
    char want[65], got[65]; long long size;
    Sha s; sha_init(&s); sha_add(&s, data, len); sha_end(&s, want);
    sha256_file_hex(path, got, &size);
    if (size == (long long)len && !strcmp(want, got)) return 0;
    return write_atomic(path, data, len);
}

/* ---- plugins.ini ---- */
/* Registers the plugin under [CUSA12878], keeping every other byte. */
static int register_plugin(const char *path, char *msg, size_t n) {
    static char ini[65536], out[65536 + 256];
    long len = read_text(path, ini, sizeof ini);
    if (len < 0 || (long)strlen(ini) != len) return fail(msg, n, "Cannot read plugins.ini. Nothing was changed.");
    int in_game = 0, in_default = 0, found = 0;
    long insert = -1;
    const char *nl = strstr(ini, "\r\n") ? "\r\n" : "\n";
    for (long at = 0; at < len; ) {
        long end = at; while (end < len && ini[end] != '\n') end++;
        long next = end < len ? end + 1 : end;
        long a = at, b = end;
        if (a == 0 && len >= 3 && !memcmp(ini, "\xef\xbb\xbf", 3)) a = 3;
        while (a < b && strchr(" \t\r", ini[a])) a++;
        while (b > a && strchr(" \t\r", ini[b - 1])) b--;
        long size = b - a;
        if (size >= 2 && ini[a] == '[' && ini[b - 1] == ']') {
            in_game = size == 11 && !memcmp(ini + a + 1, GAME, 9);
            in_default = size == 9 && !memcmp(ini + a + 1, "default", 7);
            if (in_game) insert = next;
        } else if (size) {
            if ((in_game || in_default) && size == (long)strlen(PLUGIN_LINE) && !memcmp(ini + a, PLUGIN_LINE, (size_t)size)) found = 1;
            if ((in_game || in_default) && ini[a] != ';' && ini[a] != '#') {
                char line[256]; snprintf(line, sizeof line, "%.*s", (int)(size < 255 ? size : 255), ini + a);
                if (strstr(line, "/orbeats.prx") || strstr(line, "/beat_saber_deluxe"))
                    return fail(msg, n, "Another song plugin is still listed in plugins.ini. Remove that line first.");
            }
            if (in_game) insert = next;
        }
        at = next;
    }
    if (found) return 0;
    int w;
    if (insert >= 0)
        w = snprintf(out, sizeof out, "%.*s%s%s%s%s", (int)insert, ini,
                     insert && ini[insert - 1] != '\n' ? nl : "", PLUGIN_LINE, nl, ini + insert);
    else
        w = snprintf(out, sizeof out, "%s%s%s[" GAME "]%s%s%s", ini,
                     len && ini[len - 1] != '\n' ? nl : "", len ? nl : "", nl, PLUGIN_LINE, nl);
    if (w < 0 || w >= (int)sizeof out) return fail(msg, n, "plugins.ini is too large.");
    if (len) {
        char backup[P]; snprintf(backup, P, "%.1000s.modbeats-backup", path);
        if (!exists(backup) && copy_file(path, backup)) return fail(msg, n, "Cannot make a backup of plugins.ini.");
    }
    return write_atomic(path, out, (size_t)w) ? fail(msg, n, "Could not write plugins.ini.") : 0;
}

static int game_closed(const Cfg *c, char *msg, size_t n) {
    DIR *d = opendir(c->sandbox);
    if (!d) return fail(msg, n, "Cannot check whether Beat Saber is closed. Nothing was changed.");
    struct dirent *e; int open_game = 0, self = 0;
    errno = 0;
    while ((e = readdir(d))) {
        if (strstr(e->d_name, GAME)) open_game = 1;
        if (strstr(e->d_name, APP_ID)) self = 1;
    }
    int err = errno;
    closedir(d);
    /* Seeing our own sandbox proves the listing really works. */
    if (err || !self) return fail(msg, n, "Cannot check whether Beat Saber is closed. Nothing was changed.");
    return open_game ? fail(msg, n, "Close Beat Saber completely, then try again.") : 0;
}

static void data_path(const Cfg *c, char *out, const char *rel) { join(out, c->data, rel); }

static int line_present(const char *text, const char *line, int prefix) {
    size_t len = strlen(line);
    for (const char *p = text; *p; ) {
        const char *nl = strchr(p, '\n');
        size_t k = nl ? (size_t)(nl - p) : strlen(p);
        if ((prefix ? k >= len : k == len) && !memcmp(p, line, len)) return 1;
        if (!nl) break;
        p = nl + 1;
    }
    return 0;
}
static int write_features(const Cfg *c, int extractor) {
    char path[P], text[512];
    data_path(c, path, AFR "/features.json");
    int len = snprintf(text, sizeof text,
        "{\"enable_plugin\":true,\"enable_additive_song_packs\":true,"
        "\"enable_custom_song_replacements\":false,\"enable_song_metadata_modification\":false,"
        "\"enable_beatmap_mode_mapping\":false,\"enable_song_previews\":false,"
        "\"enable_in_game_plugin_toggle\":false,\"enable_game_data_extractor\":%s}\n",
        extractor ? "true" : "false");
    return write_if_changed(path, text, (size_t)len);
}
/* The plugin appends the asset name to the status file only after a complete copy. */
static int template_ready(const Cfg *c) {
    static char status[65536];
    char path[P]; struct stat s;
    data_path(c, path, AFR "/game_data_status.txt");
    if (read_text(path, status, sizeof status) <= 0 || !line_present(status, ASSET, 0)) return 0;
    data_path(c, path, AFR "/game_data/" ASSET);
    return !stat(path, &s) && s.st_size > 0 && s.st_size <= MAX_TEMPLATE;
}

int mb_setup(const Cfg *c, char *msg, size_t n) {
    static const uint8_t empty_library[24] = {66,83,68,65,76,73,66,49,4,0,0,0,245,19,206,157,127,118,37,77,0,0,0,0};
    static char status[65536];
    char path[P];
    if (game_closed(c, msg, n)) return SETUP_ERROR;
    data_path(c, path, ADD);
    if (mkdirs(path)) { fail(msg, n, "Cannot create the ModBeats folders."); return SETUP_ERROR; }
    data_path(c, path, PLUGIN);
    if (write_if_changed(path, c->plugin, c->plugin_size)) { fail(msg, n, "Cannot install the mod. Is the storage full?"); return SETUP_ERROR; }
    data_path(c, path, ADD "/library.bin");
    if (!exists(path) && write_atomic(path, empty_library, sizeof empty_library)) { fail(msg, n, "Cannot create the song list."); return SETUP_ERROR; }
    data_path(c, path, "GoldHEN/plugins.ini");
    if (register_plugin(path, msg, n)) return SETUP_ERROR;

    if (template_ready(c)) {
        if (write_features(c, 0)) { fail(msg, n, "Cannot write the settings."); return SETUP_ERROR; }
        snprintf(msg, n, "The mod is ready.");
        return SETUP_READY;
    }
    data_path(c, path, AFR "/game_data_status.txt");
    int failed = read_text(path, status, sizeof status) > 0 && line_present(status, "ERR " ASSET " ", 1);
    /* Start clean: a stale or oversized status file would block the next attempt. */
    if (exists(path) && unlink(path)) { fail(msg, n, "Cannot clear the old status file."); return SETUP_ERROR; }
    data_path(c, path, AFR "/game_data_requests.txt");
    if (write_if_changed(path, ASSET "\n", strlen(ASSET "\n")) || write_features(c, 1)) {
        fail(msg, n, "Cannot write the settings."); return SETUP_ERROR;
    }
    sync();
    if (failed) {
        snprintf(msg, n, "Fetching the template failed. Start Beat Saber again and retry.");
        return SETUP_EXTRACT_FAILED;
    }
    snprintf(msg, n, "Mod installed. Now start Beat Saber once.");
    return SETUP_NEEDS_GAME_RUN;
}

int mb_export_template(const Cfg *c, char *msg, size_t n) {
    char a[P], b[P], tmp[P];
    if (!c->usb[0]) return fail(msg, n, "Plug in the USB drive, then refresh.");
    if (!template_ready(c)) return fail(msg, n, "The template is not available yet.");
    join(b, c->usb, "songs");
    if (mkdirs(b)) return fail(msg, n, "Cannot write to the USB drive.");
    data_path(c, a, AFR "/game_data/" ASSET);
    join(b, c->usb, "console/template-source.bundle");
    struct stat st; prog_begin(c, stat(a, &st) ? 1 : (long long)st.st_size + 1);
    if (!same_file(a, b)) {
        snprintf(tmp, P, "%.1000s.new", b);
        if (copy_file(a, tmp) || rename(tmp, b)) { unlink(tmp); prog_end(); return fail(msg, n, "Cannot write to the USB drive."); }
    }
    prog_end();
    sync();
    msg[0] = 0;
    return 0;
}
/* 1 when the USB drive already holds the songs folder and the current game template. */
int mb_usb_ready(const Cfg *c) {
    char a[P], b[P];
    if (!c->usb[0] || !template_ready(c)) return 0;
    join(b, c->usb, "songs");
    if (!exists(b)) return 0;
    data_path(c, a, AFR "/game_data/" ASSET);
    join(b, c->usb, "console/template-source.bundle");
    return exists(b) && same_file(a, b);
}

static int by_title(const void *a, const void *b) { return strcmp(((const Song *)a)->title, ((const Song *)b)->title); }

int mb_scan_usb(const Cfg *c, Song *songs, int max) {
    static Pack k; static Lib have, one;
    char dir[P], path[P], lib[P];
    if (!c->usb[0]) return 0;
    join(dir, c->usb, "songs"); data_path(c, lib, ADD "/library.bin");
    int installed = !lib_load(lib, &have), n = 0;
    DIR *d = opendir(dir); if (!d) return 0;
    struct dirent *e;
    while (n < max && (e = readdir(d))) {
        size_t len = strlen(e->d_name);
        if (len < 5 || len >= sizeof songs->file || e->d_name[0] == '.') continue;
        int zip = !strcasecmp(e->d_name + len - 4, ".zip");
        if (!zip && (len < 9 || strcmp(e->d_name + len - 8, ".modsong"))) continue;
        if (zip) {   /* already converted: the .modsong stands in for it */
            snprintf(path, P, "%.700s/%.*s.modsong", dir, (int)(len - 4), e->d_name);
            if (exists(path)) continue;
            Song *z = &songs[n++];
            snprintf(z->file, sizeof z->file, "%s", e->d_name);
            snprintf(z->title, sizeof z->title, "%.*s", (int)(len - 4 < 150 ? len - 4 : 150), e->d_name);
            z->state = SONG_NEW;
            continue;
        }
        Song *s = &songs[n++];
        snprintf(s->file, sizeof s->file, "%s", e->d_name);
        join(path, dir, e->d_name);
        s->state = SONG_BAD;
        if (!pack_read(path, &k) && !pack_library(path, &k, &one)) {
            s->state = SONG_NEW;
            for (int i = 0; installed && i < have.count; i++)
                if (!strcmp(have.id[i], one.id[0])) s->state = SONG_INSTALLED;
            snprintf(s->title, sizeof s->title, "%s", k.title);
        } else snprintf(s->title, sizeof s->title, "%.150s", e->d_name);
    }
    closedir(d);
    qsort(songs, (size_t)n, sizeof *songs, by_title);
    return n;
}

int mb_installed(const Cfg *c, Song *songs, int max) {
    static Lib have; char lib[P];
    data_path(c, lib, ADD "/library.bin");
    if (lib_load(lib, &have)) return 0;
    int n = have.count < max ? have.count : max;
    for (int i = 0; i < n; i++) {
        snprintf(songs[i].file, sizeof songs[i].file, "%s", have.id[i]);
        snprintf(songs[i].title, sizeof songs[i].title, "%s", have.title[i]);
        songs[i].state = SONG_INSTALLED;
        songs[i].hash[0] = 0; songs[i].author[0] = 0;
        lib_details(&have, i, &songs[i]);
        { /* the BeatSaver hash sits in the score file next to the bundle */
            char sp[P], rel[200]; snprintf(rel, sizeof rel, ADD "/%s-score-source.bin", have.id[i]); data_path(c, sp, rel);
            FILE *f = fopen(sp, "rb"); uint8_t b[149];
            if (f) { if (fread(b, 1, sizeof b, f) == sizeof b && !memcmp(b, "ORBSSRC1", 8)) { memcpy(songs[i].hash, b + 109, 40); songs[i].hash[40] = 0; } fclose(f); }
            for (char *h = songs[i].hash; *h; h++) *h = (char)tolower((unsigned char)*h);
        }
        { /* which converter made it; nothing there = before Beta 1.3 */
            char sp[P], rel[200], t[4096] = ""; snprintf(rel, sizeof rel, ADD "/%s-media/map-info.json", have.id[i]); data_path(c, sp, rel);
            FILE *f = fopen(sp, "rb"); const char *v;
            if (f) { t[fread(t, 1, sizeof t - 1, f)] = 0; fclose(f); }
            songs[i].old = !((v = strstr(t, "\"converter\":")) && atoi(v + 12) >= MB_CONVERTER);
            songs[i].chroma = !songs[i].old && strstr(t, "\"chroma\":1") != NULL;
        }
    }
    qsort(songs, (size_t)n, sizeof *songs, by_title);
    return n;
}

/* Backs up the current library, then replaces it with `next`. */
static int lib_publish(const Cfg *c, const Lib *next, int old_count, char *msg, size_t n) {
    char lib[P], backup[P], tmp[P];
    static Lib check;
    data_path(c, lib, ADD "/library.bin");
    snprintf(backup, P, "%s/modbeats-backup/library-%ld-%d.bin", c->data, (long)time(NULL), old_count);
    if (copy_file(lib, backup)) return fail(msg, n, "Backup failed. Nothing was changed.");
    if (game_closed(c, msg, n)) return -1;
    snprintf(tmp, P, "%.1000s.new", lib);
    if (write_atomic(tmp, next->data, next->len) || lib_load(tmp, &check) || rename(tmp, lib)) {
        unlink(tmp); return fail(msg, n, "Saving the song list failed. The old list is kept.");
    }
    sync();
    return 0;
}

static int import_impl(const Cfg *c, const char *file, char *msg, size_t n) {
    static Pack k; static Lib have, one, merged;
    char pack[P], lib[P], a[P], tmp[P];
    snprintf(pack, P, "%s/songs/%s", c->usb, file);
    data_path(c, lib, ADD "/library.bin");
    if (pack_read(pack, &k) || pack_library(pack, &k, &one)) return fail(msg, n, "This file is damaged. Add the song again on the PC.");
    if (game_closed(c, msg, n)) return -1;
    if (lib_load(lib, &have)) return fail(msg, n, "The song list on the PS4 cannot be read.");
    const char *id = one.id[0];
    for (int i = 0; i < have.count; i++)
        if (!strcmp(have.id[i], id)) { snprintf(msg, n, "Already in Beat Saber."); return 0; }
    if (have.count >= 64) return fail(msg, n, "The list is full (64 songs). Remove a song first.");
    if (lib_merge(&have, &one, -1, &merged)) return fail(msg, n, "This song does not fit in the song list.");

    static const char *need[3] = {"%s.bundle", "%s-media/song-cover.png", "%s-media/preview.wav"};
    for (int i = 0; i < 3; i++) {
        snprintf(a, P, need[i], id);
        if (!pack_find(&k, a)) return fail(msg, n, "This file is incomplete.");
    }
    {   /* verify pass + copy pass */
        long long total = 0;
        for (int i = 0; i < k.n; i++) if (strcmp(k.e[i].rel, "library.bin")) total += k.e[i].size;
        prog_begin(c, total * 2 + 1);
    }
    /* Check everything before writing anything. */
    for (int i = 0; i < k.n; i++) {
        const Entry *e = &k.e[i];
        if (!strcmp(e->rel, "library.bin")) continue;
        if (strncmp(e->rel, id, 37) || pack_extract(pack, e, NULL))
            return fail(msg, n, "This file is damaged. Add the song again on the PC.");
    }
    for (int i = 0; i < k.n; i++) {
        const Entry *e = &k.e[i];
        if (!strcmp(e->rel, "library.bin")) continue;
        data_path(c, a, ADD); snprintf(tmp, P, "%.700s/%s", a, e->rel); snprintf(a, P, "%s", tmp);
        char h[65]; long long size;
        sha256_file_hex(a, h, &size);
        if (size == e->size && !strcmp(h, e->sha)) continue;
        /* Not in the library, so anything here is left over from an interrupted import. */
        if (game_closed(c, msg, n)) return -1;
        snprintf(tmp, P, "%.1000s.new", a);
        if (pack_extract(pack, e, tmp) || rename(tmp, a)) { unlink(tmp); return fail(msg, n, "Copying failed. Is the PS4 storage full?"); }
    }
    if (lib_publish(c, &merged, have.count, msg, n)) return -1;
    snprintf(msg, n, "Added to Beat Saber.");
    return 0;
}

static void conv_step(const char *what, int pct, void *user) { (void)what; (void)user; prog_set(pct); }
static int read_whole(const char *path, uint8_t **out, size_t *len, size_t max) {
    FILE *f = fopen(path, "rb"); if (!f) return -1;
    fseek(f, 0, SEEK_END); long sz = ftell(f); rewind(f);
    if (sz <= 0 || (size_t)sz > max) { fclose(f); return -1; }
    *out = malloc((size_t)sz); if (!*out) { fclose(f); return -1; }
    if (fread(*out, 1, (size_t)sz, f) != (size_t)sz) { free(*out); fclose(f); return -1; }
    fclose(f); *len = (size_t)sz; return 0;
}
/* Converts songs/<name>.zip (a BeatSaver download) into songs/<name>.modsong. */
static char conv_note[240];
static int convert_zip(const Cfg *c, const char *zipname, const char *expect, char *modname, size_t mn, char *msg, size_t n) {
    char path[P], tpl[P]; uint8_t *zip = NULL, *tb = NULL; size_t zl = 0, tl = 0;
    snprintf(path, P, "%s/songs/%s", c->usb, zipname);
    data_path(c, tpl, AFR "/game_data/" ASSET);
    if (!template_ready(c)) return fail(msg, n, "The game template is missing. Run the first-time setup again.");
    if (read_whole(path, &zip, &zl, 100u * 1024 * 1024)) return fail(msg, n, "This zip file cannot be read (or it is larger than 100 MB).");
    if (read_whole(tpl, &tb, &tl, MAX_TEMPLATE)) { free(zip); return fail(msg, n, "The game template cannot be read."); }
    prog_begin(c, 100); prog_lo = 0; prog_hi = 70;
    static MbSong song; char err[256] = "";
    int r = mb_convert_zip(zip, zl, tb, tl, &song, conv_step, NULL, err, sizeof err);
    free(zip); free(tb);
    if (r) return fail(msg, n, "%s", err[0] ? err : "This song cannot be converted.");
    if (expect && strcasecmp(expect, song.sha1)) { mb_song_free(&song); return fail(msg, n, "The downloaded song does not match what BeatSaver lists (hash mismatch). Nothing was added."); }
    snprintf(conv_note, sizeof conv_note, "%s", song.note);
    size_t ml = 0; uint8_t *bytes = mb_modsong_bytes(&song, &ml);
    size_t zn = strlen(zipname);
    snprintf(modname, mn, "%.*s.modsong", (int)(zn - 4), zipname);
    snprintf(path, P, "%s/songs/%s", c->usb, modname);
    int bad = !bytes || write_atomic(path, bytes, ml);
    free(bytes); mb_song_free(&song);
    if (bad) return fail(msg, n, "Cannot write to the USB drive. Is it full or locked?");
    return 0;
}

int mb_import_checked(const Cfg *c, const char *file, const char *expect, char *msg, size_t n) {
    conv_note[0] = 0;
    size_t fl = strlen(file); char conv[260];
    if (fl > 4 && !strcasecmp(file + fl - 4, ".zip")) {
        if (convert_zip(c, file, expect, conv, sizeof conv, msg, n)) { prog_end(); return -1; }
        file = conv; prog_lo = 70; prog_hi = 100;   /* the import below continues the same progress bar */
    }
    int r = import_impl(c, file, msg, n);
    prog_end();
    if(!r && conv_note[0]){ size_t l = strlen(msg); snprintf(msg + l, n - l, " Note: %s", conv_note); }
    conv_note[0] = 0;
    return r;
}
/* Writes one song file next to its final name and moves it into place. The contents come from memory, so there is nothing to compare with. */
static int put_file(const char *path, const void *data, size_t len) {
    char tmp[P]; struct stat st; snprintf(tmp, P, "%.1000s.new", path);
    if (parent_dirs(path)) return -1;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0777), bad = fd < 0;
    for (size_t at = 0; !bad && at < len; ) {
        size_t want = len - at > (4u << 20) ? (4u << 20) : len - at; ssize_t w = write(fd, (const char *)data + at, want);
        if (w <= 0) bad = 1; else { at += (size_t)w; prog_add(w); }
    }
    if (fd >= 0) { if (fsync(fd)) bad = 1; if (close(fd)) bad = 1; }
    chmod(tmp, 0777);
    if (bad || stat(tmp, &st) || (size_t)st.st_size != len || rename(tmp, path)) { unlink(tmp); return -1; }
    return 0;
}
/* Renewing a song. The new files wait in their own folder; "ok" lists them once everything is there. From then on the swap is always
   finished, if needed at the next start, so the song list never points at half a song. */
#define RENEW ADD "/renew"
static void rm_tree(const char *path, int depth);
static int renew_finish(const Cfg *c) {
    char dir[P], path[P], to[P], list[2048]; int bad = 0;
    data_path(c, dir, RENEW); if (!exists(dir)) return 0;
    snprintf(path, P, "%.900s/ok", dir);
    FILE *f = fopen(path, "rb");
    if (f) {
        size_t l = fread(list, 1, sizeof list - 1, f); list[l] = 0; fclose(f); int k = 0;
        for (char *s = strtok(list, "\n"); s; s = strtok(NULL, "\n"), k++) {
            char rel[300]; snprintf(path, P, "%.900s/%d", dir, k); snprintf(rel, sizeof rel, ADD "/%.200s", s); data_path(c, to, rel);
            if (exists(path) && (parent_dirs(to) || rename(path, to))) bad = 1;   /* not there = already moved */
        }
        sync();
    }
    if (!bad) { snprintf(path, P, "%.900s/ok", dir); unlink(path); rm_tree(dir, 0); }   /* the list goes first */
    return bad ? -1 : 0;
}
static int renew_swap(const Cfg *c, const MbSong *song, const Lib *next, char *msg, size_t n) {
    static Lib check;
    char dir[P], path[P], list[2048] = ""; int k = 0; size_t l = 0;
    data_path(c, dir, RENEW); rm_tree(dir, 0);
    if (mkdirs(dir)) return fail(msg, n, "Copying failed. Is the PS4 storage full?");
    for (int i = 0; i <= song->nfiles; i++) {   /* the song list is the last one */
        const int last = i == song->nfiles; const char *name = last ? "library.bin" : song->files[i].name;
        if (!last && !strcmp(name, "library.bin")) continue;
        snprintf(path, P, "%.900s/%d", dir, k++);
        if (put_file(path, last ? next->data : song->files[i].data, last ? next->len : song->files[i].len) || (last && lib_load(path, &check))) { rm_tree(dir, 0); return fail(msg, n, "Copying failed. Is the PS4 storage full?"); }
        l += (size_t)snprintf(list + l, sizeof list - l, "%s\n", name);
    }
    if (game_closed(c, msg, n)) { rm_tree(dir, 0); return -1; }
    sync(); snprintf(path, P, "%.900s/ok", dir);
    if (put_file(path, list, l)) { rm_tree(dir, 0); return fail(msg, n, "Copying failed. Is the PS4 storage full?"); }
    if (renew_finish(c)) return fail(msg, n, "The new version could not be put in place. Close ModBeats and open it again.");
    return 0;
}
/* renew = id of the installed song that is made again, NULL = a new song */
static int install_zip(const Cfg *c, const char *zippath, const char *renew, const char *expect, char *msg, size_t n) {
    static Lib have, one, merged; static MbSong song;
    char lib[P], tpl[P], a[P], err[256] = ""; uint8_t *zip = NULL, *tb = NULL; size_t zl = 0, tl = 0;
    if (game_closed(c, msg, n)) return -1;
    if (!template_ready(c)) return fail(msg, n, "The game template is missing. Run the first-time setup again.");
    data_path(c, lib, ADD "/library.bin"); data_path(c, tpl, AFR "/game_data/" ASSET);
    if (lib_load(lib, &have)) return fail(msg, n, "The song list on the PS4 cannot be read.");
    int at = -1;
    if (renew) {
        if (renew_finish(c) || lib_load(lib, &have)) return fail(msg, n, "The song list on the PS4 cannot be read.");
        for (int i = 0; i < have.count; i++) if (!strcmp(have.id[i], renew)) at = i;
        if (at < 0) return fail(msg, n, "This song is no longer in the list.");
    } else if (have.count >= MAX_INSTALLED) return fail(msg, n, "The list is full (64 songs). Remove a song first.");
    if (read_whole(zippath, &zip, &zl, 100u * 1024 * 1024)) return fail(msg, n, "The download cannot be read (or it is larger than 100 MB).");
    if (read_whole(tpl, &tb, &tl, MAX_TEMPLATE)) { free(zip); return fail(msg, n, "The game template cannot be read."); }
    prog_begin(c, 100); prog_lo = 0; prog_hi = 85;
    mb_keep_id = renew;
    int r = mb_convert_zip(zip, zl, tb, tl, &song, conv_step, NULL, err, sizeof err);
    mb_keep_id = NULL;
    free(zip); free(tb);
    if (r) return fail(msg, n, "%s", err[0] ? err : "This song cannot be converted.");
    r = -1;
    const char *id = song.level_id; long long total = 0; int made = 0;
    for (int i = 0; i < song.nfiles; i++) { total += (long long)song.files[i].len; if (!strcmp(song.files[i].name, "library.bin") && song.files[i].len <= LIBMAX) { memcpy(one.data, song.files[i].data, song.files[i].len); one.len = song.files[i].len; } }
    if (expect && expect[0] && strcasecmp(expect, song.sha1)) { fail(msg, n, "The downloaded song does not match what BeatSaver lists (hash mismatch). Nothing was added."); goto done; }
    if (lib_parse(&one) || one.count != 1 || strcmp(one.id[0], id)) { fail(msg, n, "This song cannot be converted."); goto done; }
    for (int i = 0; !renew && i < have.count; i++) if (!strcmp(have.id[i], id)) { snprintf(msg, n, "Already in Beat Saber."); r = 0; goto done; }
    if (lib_merge(&have, &one, at, &merged)) { fail(msg, n, "This song does not fit in the song list."); goto done; }
    if (game_closed(c, msg, n)) goto done;
    prog_done = 0; prog_total = total + 1; prog_lo = 85; prog_hi = 100;
    if (renew) {
        r = renew_swap(c, &song, &merged, msg, n);
        if (!r) snprintf(msg, n, "Updated.%s%s", song.note[0] ? " Note: " : "", song.note);
        goto done;
    }
    made = 1;
    for (int i = 0; i < song.nfiles; i++) {
        if (!strcmp(song.files[i].name, "library.bin")) continue;
        data_path(c, a, ADD); size_t l = strlen(a); snprintf(a + l, P - l, "/%s", song.files[i].name);
        if (put_file(a, song.files[i].data, song.files[i].len)) { fail(msg, n, "Copying failed. Is the PS4 storage full?"); goto done; }
    }
    if (lib_publish(c, &merged, have.count, msg, n)) goto done;
    r = 0;
    snprintf(msg, n, "Added to Beat Saber.%s%s", song.note[0] ? " Note: " : "", song.note);
done:
    if (r && made) for (int i = 0; i < song.nfiles; i++) {   /* not in the list, so do not leave its files behind */
        data_path(c, a, ADD); size_t l = strlen(a); snprintf(a + l, P - l, "/%s", song.files[i].name);
        if (strcmp(song.files[i].name, "library.bin")) unlink(a);
    }
    mb_song_free(&song);
    return r;
}
int mb_install_zip(const Cfg *c, const char *zip, const char *expect, char *msg, size_t n) { int r = install_zip(c, zip, NULL, expect, msg, n); prog_end(); return r; }
int mb_renew_zip(const Cfg *c, const char *id, const char *zip, const char *expect, char *msg, size_t n) {
    if (strlen(id) != 37 || strncmp(id, "bsd_additive_", 13) || strspn(id + 13, "0123456789abcdef") != 24) return fail(msg, n, "Unknown song.");
    int r = install_zip(c, zip, id, expect, msg, n); prog_end(); return r;
}

int mb_import(const Cfg *c, const char *file, char *msg, size_t n) { return mb_import_checked(c, file, NULL, msg, n); }

int mb_remove(const Cfg *c, const char *id, char *msg, size_t n) {
    static Lib have, next;
    char lib[P], path[P], dir[P];
    data_path(c, lib, ADD "/library.bin");
    if (strlen(id) != 37 || strncmp(id, "bsd_additive_", 13) || strspn(id + 13, "0123456789abcdef") != 24)
        return fail(msg, n, "Unknown song.");
    if (game_closed(c, msg, n)) return -1;
    if (lib_load(lib, &have)) return fail(msg, n, "The song list on the PS4 cannot be read.");
    int at = -1;
    for (int i = 0; i < have.count; i++) if (!strcmp(have.id[i], id)) at = i;
    if (at < 0) return fail(msg, n, "This song is no longer in the list.");
    size_t head = have.at[at], tail = have.at[at + 1];
    memcpy(next.data, have.data, head);
    memcpy(next.data + head, have.data + tail, have.len - tail);
    next.len = have.len - (tail - head);
    if (have.count == 1) next.data[7] = '1';
    put32(next.data + 20, (uint32_t)have.count - 1);
    put32(next.data + 8, (uint32_t)(next.len - 20));
    uint64_t h = fnv(next.data + 20, next.len - 20);
    put32(next.data + 12, (uint32_t)h); put32(next.data + 16, (uint32_t)(h >> 32));
    if (lib_parse(&next)) return fail(msg, n, "Removal failed.");
    if (lib_publish(c, &next, have.count, msg, n)) return -1;
    /* The song is no longer listed; now free its space. */
    static const char *files[] = {"%s.bundle", "%s-score-source.bin", "%s-media/song-cover.png",
                                  "%s-media/preview.wav", "%s-media/map-info.json"};
    data_path(c, dir, ADD);
    for (int i = 0; i < 5; i++) {
        char rel[128]; snprintf(rel, sizeof rel, files[i], id);
        join(path, dir, rel); unlink(path);
    }
    snprintf(path, P, "%.900s/%s-media", dir, id); rmdir(path);
    sync();
    snprintf(msg, n, "Removed from Beat Saber.");
    return 0;
}

/* ---- backup: an installed song back to the USB drive as a .modsong, so it can go to another console ---- */
int mb_backup_song(const Cfg *c, const char *id, char *msg, size_t n) {
    static Lib have, one;
    char lib[P], dir[P], path[P], tmp[P], name[200], safe[80];
    if (!c->usb[0]) return fail(msg, n, "Plug in a USB drive first.");
    if (strlen(id) != 37 || strncmp(id, "bsd_additive_", 13) || strspn(id + 13, "0123456789abcdef") != 24) return fail(msg, n, "Unknown song.");
    data_path(c, lib, ADD "/library.bin");
    if (lib_load(lib, &have)) return fail(msg, n, "The song list on the PS4 cannot be read.");
    int at = -1;
    for (int i = 0; i < have.count; i++) if (!strcmp(have.id[i], id)) at = i;
    if (at < 0) return fail(msg, n, "This song is no longer in the list.");
    /* A library holding only this song, in the same format the PC app writes. */
    size_t head = have.at[at], tail = have.at[at + 1];
    memcpy(one.data, have.data, 24);   /* header and song count */
    memcpy(one.data + 24, have.data + head, tail - head);
    one.len = 24 + (tail - head);
    put32(one.data + 20, 1);
    put32(one.data + 8, (uint32_t)(one.len - 20));
    uint64_t h = fnv(one.data + 20, one.len - 20);
    put32(one.data + 12, (uint32_t)h); put32(one.data + 16, (uint32_t)(h >> 32));
    if (lib_parse(&one) || one.count != 1 || strcmp(one.id[0], id)) return fail(msg, n, "This song cannot be saved.");
    static const char *files[] = {"%s.bundle", "%s-score-source.bin", "%s-media/song-cover.png", "%s-media/preview.wav", "%s-media/map-info.json"};
    static const int needed[5] = {1, 0, 1, 1, 0};
    char rel[5][128], sha[5][65]; long long size[5]; int have_f[5];
    long long total = (long long)one.len;
    data_path(c, dir, ADD);
    for (int i = 0; i < 5; i++) {
        snprintf(rel[i], sizeof rel[i], files[i], id);
        join(path, dir, rel[i]);
        have_f[i] = exists(path);
        if (!have_f[i]) { if (needed[i]) return fail(msg, n, "Some files of this song are missing, so it cannot be saved."); continue; }
        sha256_file_hex(path, sha[i], &size[i]);
        total += size[i];
    }
    const char *title = have.title[at];
    size_t k = 0;
    for (const char *t = title; *t && k < sizeof safe - 1; t++)
        if (isalnum((unsigned char)*t) || *t == ' ' || *t == '-' || *t == '_') safe[k++] = *t;
    while (k && safe[k - 1] == ' ') k--;
    safe[k] = 0;
    snprintf(name, sizeof name, "%s [%.8s].modsong", k ? safe : "song", id + 13);
    snprintf(path, P, "%s/songs", c->usb);
    if (mkdirs(path)) return fail(msg, n, "Cannot write to the USB drive.");
    snprintf(path, P, "%s/songs/%s", c->usb, name);
    snprintf(tmp, P, "%.1000s.new", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) return fail(msg, n, "Cannot write to the USB drive. Is it full or locked?");
    prog_begin(c, total + 1);
    int bad = 0;
    char line[512], lh[65]; long long ls;
    {   /* the library entry needs its own hash */
        char lp[P]; snprintf(lp, P, "%s.lib.tmp", tmp);
        FILE *lf = fopen(lp, "wb"); bad = !lf || fwrite(one.data, 1, one.len, lf) != one.len; if (lf) fclose(lf);
        if (!bad) sha256_file_hex(lp, lh, &ls);
        unlink(lp);
    }
    char t1[160]; snprintf(t1, sizeof t1, "%s", title); for (char *t = t1; *t; t++) if (*t == '\n' || *t == '\r') *t = ' ';
    snprintf(line, sizeof line, "MODSONG1\nTITLE %s\n", t1);
    bad = bad || fputs(line, f) < 0;
    snprintf(line, sizeof line, "FILE %zu %s library.bin\n", one.len, lh);
    bad = bad || fputs(line, f) < 0 || fwrite(one.data, 1, one.len, f) != one.len;
    prog_add((long long)one.len);
    static uint8_t buf[65536];
    for (int i = 0; i < 5 && !bad; i++) {
        if (!have_f[i]) continue;
        snprintf(line, sizeof line, "FILE %lld %s %s\n", size[i], sha[i], rel[i]);
        if (fputs(line, f) < 0) { bad = 1; break; }
        join(path, dir, rel[i]);
        FILE *in = fopen(path, "rb"); long long left = size[i];
        if (!in) { bad = 1; break; }
        while (left > 0) {
            size_t want = left > (long long)sizeof buf ? sizeof buf : (size_t)left, got = fread(buf, 1, want, in);
            if (!got || fwrite(buf, 1, got, f) != got) { bad = 1; break; }
            left -= (long long)got; prog_add((long long)got);
        }
        fclose(in);
        if (left) bad = 1;
    }
    bad = bad || fputs("END\n", f) < 0;
    bad = (fclose(f) != 0) || bad;
    snprintf(path, P, "%s/songs/%s", c->usb, name);
    if (bad || rename(tmp, path)) { unlink(tmp); prog_end(); return fail(msg, n, "Cannot write to the USB drive. Is it full or locked?"); }
    sync(); prog_end();
    snprintf(msg, n, "Saved to your USB drive.");
    return 0;
}

/* ---- uninstall / reinstall ---- */
/* Removes every PLUGIN_LINE from plugins.ini; other lines stay exactly as they were. */
static int unregister_plugin(const char *path, char *msg, size_t n) {
    static char ini[65536], out[65536];
    if (!exists(path)) return 0;
    long len = read_text(path, ini, sizeof ini);
    if (len < 0 || (long)strlen(ini) != len) return fail(msg, n, "Cannot read plugins.ini. Nothing was changed.");
    long w = 0; int removed = 0;
    for (long at = 0; at < len; ) {
        long end = at; while (end < len && ini[end] != '\n') end++;
        long next = end < len ? end + 1 : end;
        long a = at, b = end;
        while (a < b && strchr(" \t\r", ini[a])) a++;
        while (b > a && strchr(" \t\r", ini[b - 1])) b--;
        if (b - a == (long)strlen(PLUGIN_LINE) && !memcmp(ini + a, PLUGIN_LINE, (size_t)(b - a))) removed = 1;
        else { memcpy(out + w, ini + at, (size_t)(next - at)); w += next - at; }
        at = next;
    }
    if (!removed) return 0;
    return write_atomic(path, out, (size_t)w) ? fail(msg, n, "Could not write plugins.ini.") : 0;
}
/* Deletes a directory tree (at most 8 levels deep, never follows links). */
static void rm_tree(const char *path, int depth) {
    DIR *d = opendir(path); if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char sub[P]; struct stat st;
        snprintf(sub, P, "%.900s/%s", path, e->d_name);
        if (lstat(sub, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (depth < 8) rm_tree(sub, depth + 1); }
        else { unlink(sub); prog_add(1); }
    }
    closedir(d);
    rmdir(path);
}
static long count_tree(const char *path, int depth) {
    DIR *d = opendir(path); if (!d) return 0;
    struct dirent *e; long n = 0;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char sub[P]; struct stat st;
        snprintf(sub, P, "%.900s/%s", path, e->d_name);
        if (lstat(sub, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (depth < 8) n += count_tree(sub, depth + 1); }
        else n++;
    }
    closedir(d);
    return n;
}
void mb_clean_leftovers(const Cfg *c) {
    static const char *const where[2] = {AFR "/modbeats-online", ADD}, *const what[2][2] = {{".zip", ".part"}, {".new", ".new"}};
    char path[P], sub[P]; struct dirent *e;
    renew_finish(c);
    for (int i = 0; i < 2; i++) {
        data_path(c, path, where[i]); DIR *d = opendir(path); if (!d) continue;
        while ((e = readdir(d))) {
            const char *dot = strrchr(e->d_name, '.');
            if (dot && (!strcmp(dot, what[i][0]) || !strcmp(dot, what[i][1]))) { snprintf(sub, P, "%.700s/%s", path, e->d_name); unlink(sub); }
        }
        closedir(d);
    }
}
/* full = 0: reinstall (plugin, plugins.ini line and settings are redone, songs stay)
   full = 1: remove the mod and every song it added. */
int mb_uninstall(const Cfg *c, int full, char *msg, size_t n) {
    char path[P];
    if (game_closed(c, msg, n)) return -1;
    data_path(c, path, "GoldHEN/plugins.ini");
    if (unregister_plugin(path, msg, n)) return -1;
    data_path(c, path, PLUGIN);
    if (exists(path) && unlink(path)) return fail(msg, n, "Cannot remove the mod file.");
    if (full) {
        data_path(c, path, AFR);
        prog_begin(c, count_tree(path, 0) + 1);
        rm_tree(path, 0);
        if (exists(path)) return fail(msg, n, "Could not remove all mod files.");
    } else {
        data_path(c, path, AFR "/features.json"); unlink(path);
    }
    prog_end();
    sync();
    snprintf(msg, n, full ? "The mod and all its songs were removed." : "The mod was removed. It will be installed again.");
    return 0;
}

/* ---- song art and preview (display only, so contents are not hashed) ---- */
static long read_part(const char *file, long long offset, long long size, uint8_t *out, size_t cap) {
    if (size <= 0 || (unsigned long long)size > cap) return -1;
    FILE *f = fopen(file, "rb"); if (!f) return -1;
    long got = (!fseek(f, (long)offset, SEEK_SET) && fread(out, 1, (size_t)size, f) == (size_t)size) ? (long)size : -1;
    fclose(f);
    return got;
}
long mb_media(const Cfg *c, int installed, const char *key, int preview, uint8_t *out, size_t cap) {
    static Pack k; static Lib one;
    char path[P], rel[P];
    const char *name = preview ? "preview.wav" : "song-cover.png";
    if (installed) {
        if (strlen(key) != 37 || strncmp(key, "bsd_additive_", 13)) return -1;
        data_path(c, path, ADD); snprintf(rel, P, "%.900s/%s-media/%s", path, key, name);
        FILE *f = fopen(rel, "rb"); if (!f) return -1;
        fseek(f, 0, SEEK_END); long size = ftell(f); fclose(f);
        return read_part(rel, 0, size, out, cap);
    }
    if (!c->usb[0] || strchr(key, '/')) return -1;
    snprintf(path, P, "%s/songs/%s", c->usb, key);
    if (pack_read(path, &k) || pack_library(path, &k, &one)) return -1;
    snprintf(rel, P, "%s-media/%s", one.id[0], name);
    const Entry *e = pack_find(&k, rel);
    return e ? read_part(path, e->offset, e->size, out, cap) : -1;
}
