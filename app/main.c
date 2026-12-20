#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <orbis/Pad.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <orbis/VideoOut.h>
#include <orbis/libkernel.h>
#include <orbis/CommonDialog.h>
#include <orbis/MsgDialog.h>
#include <orbis/Sysmodule.h>
#include <GoldHEN.h>
#include "core.h"
#include "ui.h"
#include "media.h"
#include "audio.h"
#include "plugin_blob.h"
#ifdef MB_ALPHA
#include <strings.h>
#include "web.h"
#include "update.h"
#include "queue.h"
#endif

static int video, current, pad = -1, user_id = -1;
static int64_t frame;
static uint32_t *buffers[2];
static OrbisKernelEqueue queue;
static Song usb_songs[MAX_SONG_FILES], game_songs[64];
static char usb[64], status[256];
static void on_progress(void *user, int percent);
static Cfg cfg = {"/data", "/mnt/sandbox", usb, kPlugin, sizeof kPlugin, on_progress, NULL};
static View view = {SETUP_ERROR, TAB_USB, 0, 0, 0, 0, usb_songs, 0, status, POP_NONE, "", "", "OK", NULL, NULL};

static int video_init(void) {
    static OrbisVideoOutBufferAttribute attr;
    off_t offset; void *memory = NULL;
    size_t size = 0x2000000; /* two 1080p buffers */
    video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, 0);
    if (video < 0 || sceKernelCreateEqueue(&queue, "flip") < 0) return -1;
    sceVideoOutAddFlipEvent(queue, video, 0);
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), size, 0x200000, 3, &offset) < 0) return -1;
    if (sceKernelMapDirectMemory(&memory, size, 0x33, 0, offset, 0x200000) < 0) return -1;
    buffers[0] = memory;
    buffers[1] = (uint32_t *)((char *)memory + 0x1000000);
    sceVideoOutSetBufferAttribute(&attr, 0x80000000, 1, 0, SCREEN_W, SCREEN_H, SCREEN_W);
    if (sceVideoOutRegisterBuffers(video, 0, (void **)buffers, 2, &attr) != 0) return -1;
    sceVideoOutSetFlipRate(video, 0);
    return 0;
}
#ifdef MB_ALPHA
static Song web_songs[WEB_PAGE];
static WebSong web_res[WEB_PAGE];
static struct WebBadge web_badges[WEB_PAGE], game_badges[64];
static char web_query[64], web_status[200], web_detail[1000], queue_line[200];
static int web_sort = WEB_SORT_RATING, web_page, web_pages = 1, web_n, web_loaded;
static const char *const sort_names[WEB_SORTS] = {"Best match", "Top rated", "Newest"};
/* Covers of the current result page, fetched by a background thread so the list never waits for them. */
#include "cover.h"
static uint32_t cover_px[WEB_PAGE][COVER_SIZE * COVER_SIZE];
static const uint32_t *cover_ptr[WEB_PAGE];
static char cover_url[WEB_PAGE][160];
static OrbisPthreadMutex cover_mtx; static OrbisPthread cover_thread; static int cover_started;
static volatile int cover_epoch, cover_ready, cover_n, cover_first;
static void *cover_worker(void *arg) {
    (void)arg;
    static uint32_t tmp[COVER_SIZE * COVER_SIZE];
    int epoch = -1, next = 0, done = 0, fails = 0;
    for (;;) {
        if (epoch != cover_epoch) { epoch = cover_epoch; next = 0; done = 0; fails = 0; }
        if (done >= cover_n || fails >= 3) { sceKernelUsleep(60000); continue; }
        int i = (cover_first + next) % cover_n; next++; done++;
        char url[160]; WebSong w;
        scePthreadMutexLock(&cover_mtx);
        snprintf(url, sizeof url, "%s", epoch == cover_epoch ? cover_url[i] : "");
        scePthreadMutexUnlock(&cover_mtx);
        if (!url[0]) continue;
        memset(&w, 0, sizeof w); snprintf(w.cover, sizeof w.cover, "%s", url);
        char err[120] = "";
        if (mb_web_cover(&w, tmp, COVER_SIZE, err, sizeof err)) { if (strstr(err, "Cannot reach")) fails++; continue; }
        scePthreadMutexLock(&cover_mtx);
        if (epoch == cover_epoch) { memcpy(cover_px[i], tmp, sizeof tmp); cover_ptr[i] = cover_px[i]; cover_ready++; }
        scePthreadMutexUnlock(&cover_mtx);
    }
    return NULL;
}
static void covers_restart(int n, int first) { /* the result list changed: forget the old covers, fetch the new ones */
    if (!cover_started) {
        scePthreadMutexInit(&cover_mtx, NULL, "mbcover");
        OrbisPthreadAttr attr; scePthreadAttrInit(&attr); scePthreadAttrSetstacksize(&attr, 2u << 20);
        cover_started = scePthreadCreate(&cover_thread, &attr, cover_worker, NULL, "cover") == 0 ? 1 : -1;
        scePthreadAttrDestroy(&attr);
    }
    scePthreadMutexLock(&cover_mtx);
    memset(cover_ptr, 0, sizeof cover_ptr);
    for (int i = 0; i < WEB_PAGE; i++) snprintf(cover_url[i], sizeof cover_url[i], "%s", i < n ? web_res[i].cover : "");
    cover_n = n; cover_first = first;
    cover_epoch++;
    scePthreadMutexUnlock(&cover_mtx);
    view.covers = cover_ptr;
}

/* ---- installed songs: thumbnails for the list, and BeatSaver details (uploader, rating, tags) kept next to the song list ---- */
static uint32_t thumb_px[64][THUMB_SIZE * THUMB_SIZE];
static char thumb_id[64][84]; static signed char thumb_ok[64];
static const uint32_t *thumb_ptr[64];
static void thumbs_update(void) {
    static uint8_t png[2 << 20];
    if (view.state != SETUP_READY || view.tab != TAB_GAME || view.hub || view.loading) return;
    int first = view.selected >= ROWS ? view.selected - ROWS + 1 : 0, loaded = 0;
    for (int i = 0; i < 64; i++) thumb_ptr[i] = NULL;
    for (int pass = 0; pass < 2; pass++)
        for (int k = 0; k < view.game_count; k++) {
            int i = pass ? k : (first + k) % view.game_count;   /* the rows on screen first */
            int slot = -1;
            for (int t = 0; t < 64; t++) if (thumb_ok[t] && !strcmp(thumb_id[t], game_songs[i].file)) { slot = t; break; }
            if (slot >= 0) { if (thumb_ok[slot] == 1) thumb_ptr[i] = thumb_px[slot]; continue; }
            if (pass == 0 && k >= ROWS) break;
            if (loaded) continue;
            for (int t = 0; t < 64 && slot < 0; t++) {   /* a free slot, or one of a song that is gone */
                int used = 0;
                if (thumb_ok[t]) for (int q = 0; q < view.game_count; q++) if (!strcmp(thumb_id[t], game_songs[q].file)) used = 1;
                if (!used) slot = t;
            }
            if (slot < 0) continue;
            snprintf(thumb_id[slot], sizeof thumb_id[slot], "%s", game_songs[i].file);
            long n = mb_media(&cfg, 1, game_songs[i].file, 0, png, sizeof png);
            thumb_ok[slot] = n > 0 && !png_thumb(png, (size_t)n, thumb_px[slot], THUMB_SIZE) ? 1 : 2;
            if (thumb_ok[slot] == 1) thumb_ptr[i] = thumb_px[slot];
            loaded = 1; view.gen++;
        }
}

typedef struct { char hash[41], key[16], uploader[48], mapper[48], tags[96]; int score, up, down, chroma; } Meta;   /* chroma: -1 = not known (saved before Beta 1.4) */
#define META_MAX 256
static Meta meta[META_MAX]; static int meta_n;
static OrbisPthreadMutex meta_mtx; static int meta_ready;
static void meta_path(char *out, size_t n) { snprintf(out, n, "%s/GoldHEN/AFR/CUSA12878/modbeats-meta.tsv", cfg.data); }
static void meta_lock(int on) {
    if (!meta_ready) { scePthreadMutexInit(&meta_mtx, NULL, "mbmeta"); meta_ready = 1; }
    if (on) scePthreadMutexLock(&meta_mtx); else scePthreadMutexUnlock(&meta_mtx);
}
static void meta_load(void) {
    char path[300], line[512]; meta_path(path, sizeof path);
    FILE *f = fopen(path, "r"); meta_lock(1); meta_n = 0;
    while (f && meta_n < META_MAX && fgets(line, sizeof line, f)) {
        Meta *m = &meta[meta_n]; char *fld[9]; int nf = 0; char *p = line;
        line[strcspn(line, "\r\n")] = 0;
        while (nf < 9) { fld[nf++] = p; char *t = strchr(p, '\t'); if (!t) break; *t = 0; p = t + 1; }
        if (nf < 8 || strlen(fld[0]) != 40) continue;
        memset(m, 0, sizeof *m);
        snprintf(m->hash, sizeof m->hash, "%s", fld[0]); snprintf(m->key, sizeof m->key, "%s", fld[1]);
        snprintf(m->uploader, sizeof m->uploader, "%s", fld[2]); snprintf(m->mapper, sizeof m->mapper, "%s", fld[3]);
        m->score = atoi(fld[4]); m->up = atoi(fld[5]); m->down = atoi(fld[6]); snprintf(m->tags, sizeof m->tags, "%s", fld[7]);
        m->chroma = nf > 8 ? atoi(fld[8]) : -1;
        meta_n++;
    }
    meta_lock(0);
    if (f) fclose(f);
}
static void meta_add(const WebSong *w) {   /* from any thread */
    char path[300], tmp[310]; meta_path(path, sizeof path);
    meta_lock(1);
    int at = -1;
    for (int i = 0; i < meta_n; i++) if (!strcmp(meta[i].hash, w->hash)) at = i;
    if (at < 0 && meta_n < META_MAX) at = meta_n++;
    if (at >= 0) {
        Meta *m = &meta[at]; memset(m, 0, sizeof *m);
        snprintf(m->hash, sizeof m->hash, "%s", w->hash); snprintf(m->key, sizeof m->key, "%s", w->id);
        snprintf(m->uploader, sizeof m->uploader, "%s", w->mapper); snprintf(m->mapper, sizeof m->mapper, "%s", w->level_author);
        snprintf(m->tags, sizeof m->tags, "%s", w->tags); m->score = w->score; m->up = w->up; m->down = w->down; m->chroma = strstr(w->blocked, "Chroma") != NULL;
        snprintf(tmp, sizeof tmp, "%s.new", path);
        FILE *f = fopen(tmp, "w");
        if (f) {
            for (int i = 0; i < meta_n; i++)
                fprintf(f, "%s\t%s\t%s\t%s\t%d\t%d\t%d\t%s\t%d\n", meta[i].hash, meta[i].key, meta[i].uploader, meta[i].mapper, meta[i].score, meta[i].up, meta[i].down, meta[i].tags, meta[i].chroma);
            if (fclose(f) == 0) rename(tmp, path); else remove(tmp);
        }
    }
    meta_lock(0);
}
static int meta_get(const char *hash, Meta *out) {
    int r = 0;
    if (!hash[0]) return 0;
    meta_lock(1);
    for (int i = 0; i < meta_n; i++) if (!strcmp(meta[i].hash, hash)) { *out = meta[i]; r = 1; break; }
    meta_lock(0);
    return r;
}
/* Songs that were not installed through this app: ask BeatSaver once, in the background. */
static OrbisPthread meta_thread; static int meta_started; static char meta_req[41]; static volatile int meta_busy, meta_offline, meta_done;
static char meta_tried[64][41]; static int meta_tried_n;
static void *meta_worker(void *arg) {
    (void)arg;
    for (;;) {
        if (!meta_req[0]) { sceKernelUsleep(100000); continue; }
        char h[41]; snprintf(h, sizeof h, "%s", meta_req);
        WebSong w; char err[160] = "";
        if (!mb_web_by_hash(h, &w, err, sizeof err)) { snprintf(w.hash, sizeof w.hash, "%s", h); meta_add(&w); }   /* the map may have a newer version by now */
        else if (strstr(err, "Cannot reach")) meta_offline = 1;
        meta_req[0] = 0; meta_busy = 0; meta_done++;
    }
    return NULL;
}
static void meta_fetch_if_missing(const char *hash) {
    Meta m;
    if (!hash[0] || meta_offline || meta_busy || (meta_get(hash, &m) && m.chroma >= 0)) return;
    for (int i = 0; i < meta_tried_n; i++) if (!strcmp(meta_tried[i], hash)) return;
    if (meta_tried_n >= 64) return;
    snprintf(meta_tried[meta_tried_n++], 41, "%s", hash);
    if (!meta_started) {
        meta_lock(1); meta_lock(0);
        OrbisPthreadAttr attr; scePthreadAttrInit(&attr); scePthreadAttrSetstacksize(&attr, 1u << 20);
        meta_started = scePthreadCreate(&meta_thread, &attr, meta_worker, NULL, "meta") == 0 ? 1 : -1;
        scePthreadAttrDestroy(&attr);
    }
    if (meta_started < 0) return;
    meta_busy = 1; snprintf(meta_req, sizeof meta_req, "%s", hash);
}
#endif
static void sync_view(void) {
#ifdef MB_ALPHA
    view.songs = view.tab == TAB_USB ? usb_songs : view.tab == TAB_GAME ? game_songs : web_songs;
    view.count = view.tab == TAB_USB ? view.usb_count : view.tab == TAB_GAME ? view.game_count : web_n;
    view.web_count = web_n; view.sort_label = sort_names[web_sort]; view.thumbs = thumb_ptr;
    view.status = view.tab == TAB_WEB && view.state == SETUP_READY ? web_status : status;
#else
    view.songs = view.tab == TAB_USB ? usb_songs : game_songs;
    view.count = view.tab == TAB_USB ? view.usb_count : view.game_count;
#endif
    if (view.selected >= view.count) view.selected = view.count ? view.count - 1 : 0;
}
/* In ModBeats, X always confirms and O always goes back. The PlayStation's own message dialogs opened from an app
   like this one confirm with O on some consoles, whatever the console setting says, so they are not used for
   questions and messages. Our own screens are used instead. Only the progress bar (no buttons) stays native. */
static const uint32_t BTN_YES = ORBIS_PAD_BUTTON_CROSS, BTN_NO = ORBIS_PAD_BUTTON_CIRCLE;
static const int system_dialogs_ok = 0;
static void buttons_init(void) {}
static uint32_t frame_buf[SCREEN_W * SCREEN_H];
static void show(void) {
    sync_view();
    view.tick++;
    if (view.toast_left > 0) view.toast_left--;
    if (!ui_draw(frame_buf, &view)) { sceKernelUsleep(16000); return; }
    memcpy(buffers[current], frame_buf, sizeof frame_buf);
    sceVideoOutSubmitFlip(video, current, ORBIS_VIDEO_OUT_FLIP_VSYNC, frame);
    for (;;) {
        OrbisVideoOutFlipStatus s; OrbisKernelEvent ev; int got;
        sceVideoOutGetFlipStatus(video, &s);
#ifdef MB_ALPHA
        OrbisKernelUseconds wait_us = 100000;   /* never wait forever for a flip that a system dialog swallowed */
        if (s.flipArg == frame || sceKernelWaitEqueue(queue, &ev, 1, &got, &wait_us) != 0) break;
#else
        if (s.flipArg == frame || sceKernelWaitEqueue(queue, &ev, 1, &got, 0) != 0) break;
#endif
    }
    frame++; current ^= 1;
}
static void pad_init(void) {
    int user = -1;
    OrbisUserServiceInitializeParams params;
    memset(&params, 0, sizeof params);
    params.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
    sceUserServiceInitialize(&params);
    sceUserServiceGetInitialUser(&user);
    scePadInit();
    user_id = user;
    pad = scePadOpen(user, 0, 0, NULL);
}
/* Buttons that went down since the previous call. */
static uint32_t pressed(void) {
    static uint32_t before;
    OrbisPadData d;
    memset(&d, 0, sizeof d);
    if (pad < 0 || scePadReadState(pad, &d) != 0) return 0;
    uint32_t now = d.buttons, fresh = now & ~before;
    before = now;
#ifdef MB_ALPHA
    /* holding Up or Down keeps scrolling */
    static uint64_t next; const uint32_t held = now & (ORBIS_PAD_BUTTON_UP | ORBIS_PAD_BUTTON_DOWN); uint64_t t = sceKernelGetProcessTime();
    if (!held || (fresh & held)) next = t + 400000;
    else if (t >= next) { next = t + 70000; fresh |= held; }
#endif
    return fresh;
}

/* First real USB drive; one that already has a modbeats folder wins. */
static int find_usb(char *out, size_t n) {
    struct stat root, s; char path[64];
    for (int i = 0; i < 8; i++) {
        snprintf(path, sizeof path, "/mnt/usb%d/modbeats", i);
        if (!stat(path, &s)) { snprintf(out, n, "%s", path); return 1; }
    }
    if (stat("/mnt", &root)) return 0;
    for (int i = 0; i < 8; i++) {
        snprintf(path, sizeof path, "/mnt/usb%d", i);
        if (stat(path, &s) || s.st_dev == root.st_dev) continue;
        snprintf(path, sizeof path, "/mnt/usb%d/.modbeats-write-test", i);
        if (!mkdir(path, 0777)) { rmdir(path); snprintf(out, n, "/mnt/usb%d/modbeats", i); return 1; }
    }
    return 0;
}


/* ---- background work: the console operations run on a thread so the screen keeps moving ---- */
enum { OP_SETUP, OP_IMPORT, OP_IMPORT_ALL, OP_REMOVE, OP_UNINSTALL, OP_REINSTALL, OP_EXPORT, OP_WEB_SEARCH, OP_UPDATE, OP_BACKUP, OP_BACKUP_ALL };
static struct {
    int op, arg;
    int state, has_usb, usb_ready;     /* results of a setup */
    int rc, added, failed;             /* results of the other operations */
    char msg[200], note[200];
    volatile int done, pct, base, span;
} job;

static void on_progress(void *user, int percent) {
    (void)user;
    job.pct = job.base + percent * job.span / 100;
}
static void reload_lists(void) {
    view.usb_count = mb_scan_usb(&cfg, usb_songs, MAX_SONG_FILES);
    view.game_count = mb_installed(&cfg, game_songs, 64);
    view.gen++;
}
static void do_setup(void) {
    usb[0] = 0;
    job.has_usb = find_usb(usb, sizeof usb);
    job.state = mb_setup(&cfg, job.msg, sizeof job.msg);
    job.usb_ready = 0; job.note[0] = 0;
    if (job.state == SETUP_READY) {
        job.usb_ready = job.has_usb && mb_usb_ready(&cfg);
        reload_lists();
    }
}
#ifdef MB_ALPHA
/* ---- update from GitHub: checked at startup, skipped without internet ---- */
static void up_progress(void *user, long got, long total) { (void)user; job.pct = total > 0 ? (int)(got * 100 / total) : -1; }
/* The repository ("owner/name") comes from update-repo.txt on the USB drive (in the modbeats folder), or in the mod's data folder, or else from the build. */
static void update_repo(char *out, size_t n) {
    char path[200]; out[0] = 0;
    for (int k = 0; k < 2 && !out[0]; k++) {
        if (k) { if (!usb[0]) continue; snprintf(path, sizeof path, "%s/update-repo.txt", usb); }
        else snprintf(path, sizeof path, "%s/GoldHEN/AFR/CUSA12878/update-repo.txt", cfg.data);
        FILE *f = fopen(path, "rb");
        if (!f) continue;
        if (fgets(out, (int)n, f)) { size_t l = strlen(out); while (l && (out[l - 1] == '\n' || out[l - 1] == '\r' || out[l - 1] == ' ')) out[--l] = 0; }
        fclose(f);
    }
    if (!out[0]) snprintf(out, n, "%s", MB_UPDATE_REPO);
}
/* Anonymous open counter: fetches a 1-byte file from the GitHub release "stats"; GitHub counts that as one download.
   Nothing about the console or the person is sent. Off when a file no-stats.txt exists on the USB drive (modbeats folder) or in the mod's data folder. */
static int stats_sink(void *user, const uint8_t *p, size_t n) { (void)user; (void)p; (void)n; return 0; }
static void stats_ping(const char *repo) {
    char path[300], url[300], err[120]; struct stat st;
    if (usb[0]) { snprintf(path, sizeof path, "%s/no-stats.txt", usb); if (!stat(path, &st)) return; }
    snprintf(path, sizeof path, "%s/GoldHEN/AFR/CUSA12878/no-stats.txt", cfg.data); if (!stat(path, &st)) return;
    snprintf(url, sizeof url, "https://github.com/%s/releases/download/stats/open.txt", repo);
    mb_net_get(url, stats_sink, NULL, NULL, NULL, err, sizeof err);
}
/* rc: 0 nothing to do (up to date, no repo, no internet), 1 downloaded, 2 already downloaded, -1 download failed. msg = file, note = version. */
static void update_work(void) {
    char repo[120], err[200] = "", dst[260]; UpdateInfo u; struct stat st;
    job.rc = 0;
    update_repo(repo, sizeof repo);
    if (!repo[0]) return;
    mb_net_fast = 1;
    int found = mb_update_check(repo, APP_VERSION, "Beta", &u, err, sizeof err);
    if (found >= 0) stats_ping(repo);
    mb_net_fast = 0;
    if (found != 1) return;
    if (strchr(u.name, '/') || strstr(u.name, "..")) return;
    mkdir("/data/pkg", 0777);
    snprintf(dst, sizeof dst, "/data/pkg/%s", u.name);
    snprintf(job.note, sizeof job.note, "%s", u.tag); snprintf(job.msg, sizeof job.msg, "%s", u.name);
    if (!stat(dst, &st) && st.st_size > 0 && (u.size <= 0 || st.st_size == u.size)) { job.rc = 2; return; }
    job.pct = 0;
    job.rc = mb_update_download(&u, dst, up_progress, NULL, err, sizeof err) ? -1 : 1;
}
/* "Add by key": the PC app's paste-a-link, with several keys at once. */
static char key_list[12][16]; static int key_count;
#endif
static void *worker(void *arg) {
    (void)arg;
#ifdef MB_ALPHA
    const int alone = job.op != OP_WEB_SEARCH && job.op != OP_UPDATE, all = 1;   /* everything else waits until the queue is between two songs */
    if (alone) q_core_lock();
#else
    const int all = 0;
#endif
    switch (job.op) {
#ifdef MB_ALPHA
    case OP_WEB_SEARCH:
        job.rc = mb_web_search(web_query, web_sort, web_page, web_res, WEB_PAGE, &web_pages, job.msg, sizeof job.msg);
        break;
    case OP_UPDATE: update_work(); break;
#endif
    case OP_SETUP: do_setup(); break;
    case OP_IMPORT:
        job.rc = mb_import(&cfg, usb_songs[job.arg].file, job.msg, sizeof job.msg);
        if (!job.rc) reload_lists();
        break;
    case OP_IMPORT_ALL: {
        int todo = 0;
        for (int i = 0; i < view.usb_count; i++) todo += usb_songs[i].state == SONG_NEW;
        job.added = job.failed = job.rc = 0;
        for (int i = 0, k = 0; i < view.usb_count && (all || !job.failed); i++) {
            if (usb_songs[i].state != SONG_NEW) continue;
            job.base = k * 100 / todo; job.span = (k + 1) * 100 / todo - job.base; k++;
            char why[sizeof job.msg];
            if (mb_import(&cfg, usb_songs[i].file, why, sizeof why)) { if (!job.failed++) snprintf(job.msg, sizeof job.msg, "%s", why); } else job.added++;
        }
        job.rc = job.failed;
        reload_lists();
        break;
    }
    case OP_REMOVE:
        job.rc = mb_remove(&cfg, game_songs[job.arg].file, job.msg, sizeof job.msg);
        reload_lists();
        break;
    case OP_BACKUP:
        job.rc = mb_backup_song(&cfg, game_songs[job.arg].file, job.msg, sizeof job.msg);
        reload_lists();
        break;
    case OP_BACKUP_ALL: {
        int total = view.game_count;
        job.added = job.failed = job.rc = 0;
        for (int i = 0; i < total && !job.failed; i++) {
            job.base = i * 100 / total; job.span = (i + 1) * 100 / total - job.base;
            if (mb_backup_song(&cfg, game_songs[i].file, job.msg, sizeof job.msg)) job.failed = 1; else job.added++;
        }
        job.rc = job.failed;
        reload_lists();
        break;
    }
    case OP_UNINSTALL:
        job.rc = mb_uninstall(&cfg, 1, job.msg, sizeof job.msg);
        break;
    case OP_EXPORT:
        job.rc = mb_export_template(&cfg, job.msg, sizeof job.msg);
        reload_lists();
        break;
    case OP_REINSTALL:
        job.rc = mb_uninstall(&cfg, 0, job.msg, sizeof job.msg);
        if (!job.rc) { job.pct = -1; job.base = 0; job.span = 100; do_setup(); }
        break;
    }
#ifdef MB_ALPHA
    if (alone) q_core_unlock();
#endif
    job.done = 1;
    return NULL;
}
/* ---- native PlayStation system dialogs (fall back to our own screens when they cannot be opened) ---- */
static int native_ok;
static void native_init(void) {
    if (sceSysmoduleLoadModule(ORBIS_SYSMODULE_MESSAGE_DIALOG) < 0 || sceCommonDialogInitialize() < 0) return;
    native_ok = 1;
}
static void dialog_base(OrbisMsgDialogParam *p, int mode) {
    memset(p, 0, sizeof *p);
    p->baseParam.size = sizeof p->baseParam;
    p->baseParam.magic = (uint32_t)(ORBIS_COMMON_DIALOG_MAGIC_NUMBER + (uint64_t)&p->baseParam);
    p->size = sizeof *p;
    p->mode = mode;
}
/* Waits until the dialog is really finished. It starts as INITIALIZED, so waiting for "not running" would end too early. */
static void wait_native_closed(void) {
    int idle = 0;
    for (;;) {
        int st = sceMsgDialogUpdateStatus();
        if (st == ORBIS_COMMON_DIALOG_STATUS_FINISHED) break;
        if (st == ORBIS_COMMON_DIALOG_STATUS_NONE && ++idle > 120) break; /* never opened */
        pressed(); show(); sceKernelUsleep(8000);
    }
}
/* One native message. Returns 1 (first button), 0 (second button or Circle), or -1 when it could not be shown. */
static int native_dialog(const char *title, const char *body, const char *ok, const char *cancel, int second) {
    static char text[1200];
    if (!native_ok || !system_dialogs_ok) return -1;
    /* Button hints such as "Press {X} ..." only make sense on our own screens. */
    const char *tail = strstr(body, "\n\nPress {");
    int len = snprintf(text, sizeof text, "%s\n\n%.*s", title, tail ? (int)(tail - body) : (int)strlen(body), body);
    if (!cancel && strstr(ok, "Close ModBeats") && len < (int)sizeof text - 60) snprintf(text + len, sizeof text - (size_t)len, "\n\nModBeats closes after you confirm.");
    OrbisMsgDialogParam p; OrbisMsgDialogUserMessageParam um; OrbisMsgDialogButtonsParam bp; OrbisMsgDialogResult res;
    dialog_base(&p, ORBIS_MSG_DIALOG_MODE_USER_MSG);
    memset(&um, 0, sizeof um); memset(&bp, 0, sizeof bp);
    um.msg = text;
    if (cancel) { um.buttonType = ORBIS_MSG_DIALOG_BUTTON_TYPE_2BUTTONS; bp.msg1 = ok; bp.msg2 = cancel; um.buttonsParam = &bp; }
    else um.buttonType = ORBIS_MSG_DIALOG_BUTTON_TYPE_OK;
    p.userMsgParam = &um;
    sceMsgDialogInitialize();
    if (sceMsgDialogOpen(&p) < 0) { sceMsgDialogTerminate(); return -1; }
    wait_native_closed();
    sceMsgDialogClose();
    memset(&res, 0, sizeof res);
    sceMsgDialogGetResult(&res);
    sceMsgDialogTerminate();
    pressed();
    if (!cancel) return 1;
    if (res.buttonId == ORBIS_MSG_DIALOG_BUTTON_ID_BUTTON1) return 1;
    if (res.buttonId == ORBIS_MSG_DIALOG_BUTTON_ID_BUTTON2 && res.result != ORBIS_COMMON_DIALOG_RESULT_USER_CANCELED) return second;
    return 0;
}
/* Native progress bar while the worker thread runs. Returns 0 when it could not be shown. */

static void run_job(int op, int arg, const char *title, const char *text) {
    OrbisPthread thread;
    job.op = op; job.arg = arg; job.done = 0; job.pct = -1; job.base = 0; job.span = 100;
    job.rc = job.added = job.failed = 0; job.msg[0] = job.note[0] = 0;
    view.percent = -1; view.busy_title = title; view.busy_text = text;
    view.loading = 1;
    pressed();
    OrbisPthreadAttr attr; scePthreadAttrInit(&attr); scePthreadAttrSetstacksize(&attr, 16u << 20);   /* the converter needs room */
    int started = scePthreadCreate(&thread, &attr, worker, NULL, "work") == 0;
    scePthreadAttrDestroy(&attr);
    if (!started) { view.busy = 1; show(); worker(NULL); view.busy = 0; pressed(); return; }
    int native = 0;
    if (native_ok) {
        static char line[400];
        snprintf(line, sizeof line, "%s\n\n%s", title, text);
        OrbisMsgDialogParam p; OrbisMsgDialogProgressBarParam pb;
        dialog_base(&p, ORBIS_MSG_DIALOG_MODE_PROGRESS_BAR);
        memset(&pb, 0, sizeof pb);
        pb.barType = ORBIS_MSG_DIALOG_PROGRESSBAR_TYPE_PERCENTAGE;
        pb.msg = line;
        p.progBarParam = &pb;
        sceMsgDialogInitialize();
        if (sceMsgDialogOpen(&p) >= 0) native = 1; else sceMsgDialogTerminate();
    }
    if (!native) view.busy = 1;
    float crawl = 0; int shown = -1;
    while (!job.done) {
        int pct = job.pct;
        if (pct < 0) { crawl += (92.f - crawl) / 120.f; pct = (int)crawl; }
        view.percent = job.pct;
        pressed();
        if (native) {
            if (pct != shown) { sceMsgDialogProgressBarSetValue(0, (uint32_t)pct); shown = pct; }
            sceMsgDialogUpdateStatus();
            show();
            sceKernelUsleep(16000);
        } else show();
    }
    scePthreadJoin(thread, NULL);
    if (native) {
        sceMsgDialogProgressBarSetValue(0, 100);
        for (int i = 0; i < 20; i++) { sceMsgDialogUpdateStatus(); show(); sceKernelUsleep(16000); } /* let the 100% be seen */
        sceMsgDialogClose();
        wait_native_closed();
        sceMsgDialogTerminate();
    }
    view.busy = 0;
    view.loading = 0;
    view.gen++; /* the worker changed the lists: draw them again */
    pressed();
}

static char toast_text[200];
static void toast(int kind, const char *fmt, ...) {
    va_list a; va_start(a, fmt); vsnprintf(toast_text, sizeof toast_text, fmt, a); va_end(a);
    view.toast = toast_text; view.toast_kind = kind; view.toast_left = 200;
}
/* ---- notifications in the PlayStation's own notification area (top right of the screen, also in the XMB) ---- */
static void notify_send(const char *text) {
    static OrbisNotificationRequest r;
    memset(&r, 0, sizeof r);
    r.type = NotificationRequest; r.targetId = -1; r.useIconImageUri = 1;
    snprintf(r.message, sizeof r.message, "%s", text);
    snprintf(r.iconUri, sizeof r.iconUri, "cxml://psnotification/tex_icon_system");
    sceKernelSendNotificationRequest(0, &r, sizeof r, 0);
}
/* Button hints written for our own screens ("Press {X} to continue.", "{T}") make no sense in a notification. */
static void notify_text(const char *title, const char *body) {
    static char text[700], plain[600];
    size_t k = 0;
    const char *tail = strstr(body, "\n\nPress {");
    size_t len = tail ? (size_t)(tail - body) : strlen(body);
    for (size_t i = 0; i < len && k + 12 < sizeof plain; i++) {
        if (body[i] == '{' && i + 2 < len && body[i + 2] == '}') {
            const char *n = body[i + 1] == 'X' ? "Cross" : body[i + 1] == 'T' ? "Triangle" : body[i + 1] == 'S' ? "Square" : body[i + 1] == 'O' ? "Circle" : "";
            k += (size_t)snprintf(plain + k, sizeof plain - k, "%s", n); i += 2;
        } else plain[k++] = body[i];
    }
    plain[k] = 0;
    snprintf(text, sizeof text, "ModBeats\n%s%s%s", title, plain[0] ? "\n" : "", plain);
    notify_send(text);
}
#ifdef MB_ALPHA
/* A message that needs no answer: a notification plus a short line in the app. kind: POP_* */
static void note(int kind, const char *title, const char *body) {
    notify_text(title, body ? body : "");
    toast(kind == POP_ERROR ? 4 : kind == POP_WARN ? 3 : kind == POP_OK ? 2 : 1, "%.58s", title);
}
#else
/* The stable app keeps its own screens. */
#define note(kind, title, body) dialog3((kind), (title), (body), "OK", NULL, NULL)
#define notify_text(title, body) ((void)0)
#endif

/* Modal dialog. Returns 1 for Cross, 0 for Circle, 2 for Square. */
static int dialog3(int kind, const char *title, const char *body, const char *ok, const char *cancel, const char *extra) {
    if (!extra) { int r = native_dialog(title, body, ok, cancel, 0); if (r >= 0) return r; }
    view.popup = kind; view.popup_title = title; view.popup_body = body;
    view.popup_ok = ok; view.popup_cancel = cancel; view.popup_extra = extra;
    pressed();
    int result = 1;
    for (;;) {
        uint32_t b = pressed();
        if (b & BTN_YES) { result = 1; break; }
        if ((b & BTN_NO) && cancel) { result = 0; break; }
        if ((b & ORBIS_PAD_BUTTON_SQUARE) && extra) { result = 2; break; }
        show();
    }
    view.popup = POP_NONE; view.popup_extra = NULL;
    pressed();
    return result;
}
#define dialog(k, t, b, ok, cancel) dialog3(k, t, b, ok, cancel, NULL)
static void quit_app(int jailbroken, struct jailbreak_backup *backup) {
    if (jailbroken) sys_sdk_unjailbreak(backup);
    sceSystemServiceLoadExec("exit", NULL);
}

static const char *const kNoGoldHen =
    "GoldHEN is not running, and ModBeats needs it.\n\n"
    "Run GoldHEN first, then open ModBeats again.\n\n"
    "Press {X} to close ModBeats.";
static const char *const kFirstRun =
    "ModBeats is installed. Now Beat Saber has to run once so ModBeats can copy its song template.\n\n"
    "1. Open the GoldHEN settings and turn on Plugins Loader.\n"
    "2. Start Beat Saber and wait in the main menu until \"game template ready\" appears.\n"
    "3. Close Beat Saber completely, then open ModBeats again.\n\n"
    "Press {X} to close ModBeats.";
static const char *const kFailed =
    "The song template could not be copied from Beat Saber.\n\n"
    "1. Open the GoldHEN settings and make sure Plugins Loader is on.\n"
    "2. Start Beat Saber and wait in the main menu until \"game template ready\" appears.\n"
    "3. Close Beat Saber completely, then open ModBeats again.\n\n"
    "Press {X} to close ModBeats.";

static const char *const kNeedUsb =
    "ModBeats keeps your custom songs on a USB drive, so you need one.\n\n"
    "Plug in a USB drive (exFAT or FAT32), wait a few seconds and refresh. ModBeats then creates a \"modbeats\" folder on it "
    "and copies the game template there, which the ModBeats app on your PC needs to make song files.";
static const char *const kPrepareUsb =
    "Your USB drive needs a one-time preparation.\n\n"
    "ModBeats will create a \"modbeats\" folder on it with a \"songs\" folder for your song files, and copy the game template "
    "into it. The ModBeats app on your PC needs that template to convert BeatSaver songs.\n\n"
    "Next time this is skipped, because the drive is already prepared.";

/* A flag file remembers that the USB explanation was shown, so it only appears once. */
static int usb_info_seen(int mark) {
    char path[200]; snprintf(path, sizeof path, "%s/GoldHEN/AFR/CUSA12878/usb-info-shown", cfg.data);
    FILE *f = fopen(path, mark ? "wb" : "rb");
    if (f) fclose(f);
    return f != NULL;
}

/* Takes the result of a setup job. Returns 1 when the app must close. */
static int after_setup(void) {
    view.state = job.state;
    view.selected = 0; view.gen++;
    snprintf(status, sizeof status, "%s", job.msg);
    if (view.state != SETUP_READY) view.usb_count = view.game_count = 0;
    view.usb = job.has_usb;
    if (view.state == SETUP_NEEDS_GAME_RUN) { notify_text("One more step", "Start Beat Saber once and wait in its main menu, then close it and open ModBeats again."); dialog(POP_INFO, "One more step", kFirstRun, "Close ModBeats", NULL); return 1; }
    if (view.state == SETUP_EXTRACT_FAILED) { notify_text("Template not found", "Turn on Plugins Loader in GoldHEN, start Beat Saber, wait in its main menu, close it and open ModBeats again."); dialog(POP_WARN, "Template not found", kFailed, "Close ModBeats", NULL); return 1; }
    if (view.state != SETUP_READY) { note(POP_ERROR, "Something went wrong", job.msg); return 0; }
#ifdef MB_ALPHA
    if (!view.usb) snprintf(status, sizeof status, "Ready. No USB drive: songs from BeatSaver are saved on the console.");
    else if (!job.usb_ready) {
#else
    if (!view.usb) {
        snprintf(status, sizeof status, "Ready. Plug in your USB drive and press {T}.");
        if (!usb_info_seen(0)) { note(POP_INFO, "USB drive needed", kNeedUsb); usb_info_seen(1); }
        else toast(3, "No USB drive found");
    } else if (!job.usb_ready) {
#endif
        notify_text("Preparing your USB drive", "Creating the modbeats folder and copying the game template. This happens once.");
        run_job(OP_EXPORT, 0, "Preparing your USB drive", "Creating the modbeats folder and copying the game template");
        view.gen++;
        if (job.rc) { snprintf(status, sizeof status, "%s", job.msg); note(POP_WARN, "USB drive problem", job.msg); }
        else { usb_info_seen(1); snprintf(status, sizeof status, "Ready. Your USB drive is prepared."); toast(2, "USB drive is ready"); }
    } else snprintf(status, sizeof status, "Ready. Your USB drive is up to date.");
    return 0;
}
static int refresh(const char *title, const char *text) {
    run_job(OP_SETUP, 0, title, text);
    return after_setup();
}

#ifdef MB_ALPHA
static void update_startup(void) {
    char repo[120]; update_repo(repo, sizeof repo);
    if (!repo[0]) return;
    run_job(OP_UPDATE, 0, "Checking for updates", "Looking for a newer ModBeats on GitHub");
    if (job.rc == 1 || job.rc == 2) {
        static char body[400];
        snprintf(body, sizeof body, "Version %s is ready: %s\nInstall it with the GoldHEN Package Installer (it is in /data/pkg), then open ModBeats again.", job.note, job.msg);
        note(POP_INFO, "Update available", body);
    } else if (job.rc < 0) note(POP_WARN, "Update failed", "The new version could not be downloaded. It will be tried again next time.");
}
/* ---- BeatSaver tab ---- */
static void web_rebuild(void) {
    for (int i = 0; i < web_n; i++) {
        const WebSong *w = &web_res[i]; Song *o = &web_songs[i];
        snprintf(o->file, sizeof o->file, "%s", w->id);
        snprintf(o->title, sizeof o->title, "%.140s", w->name);
        o->state = SONG_NEW;
        for (int k = 0; k < view.game_count; k++) if (w->hash[0] && !strcasecmp(game_songs[k].hash, w->hash)) o->state = SONG_INSTALLED;
        size_t il = strlen(w->id);
        for (int k = 0; k < view.usb_count; k++)
            if (!strncasecmp(usb_songs[k].file, w->id, il) && usb_songs[k].file[il] == ' ' && usb_songs[k].state == SONG_INSTALLED) o->state = SONG_INSTALLED;
    }
    snprintf(web_status, sizeof web_status, "%s%s%s  -  page %d of %d  -  Left / Right: other page",
             web_query[0] ? "Search: \"" : "Browsing: ", web_query[0] ? web_query : sort_names[web_sort], web_query[0] ? "\"" : "", web_page + 1, web_pages);
    view.gen++;
}
static int can_renew(const Song *s) { return s->old && s->hash[0]; }
/* Badges and the queue line; cheap enough to call every few frames. */
static void queue_labels(void) {
    view.old_songs = 0;
    for (int i = 0; i < view.game_count; i++) {
        struct WebBadge b = {"", 0}; int pct = 0, st = q_renew_state(&game_songs[i], &pct);
        if (st == Q_WAITING || st == Q_READY) { b.kind = 1; snprintf(b.text, sizeof b.text, "QUEUED"); }
        else if (st == Q_DOWNLOADING || st == Q_ADDING) { b.kind = 1; snprintf(b.text, sizeof b.text, "%s %d%%", st == Q_ADDING ? "ADD" : "GET", pct); }
        else if (game_songs[i].chroma) { b.kind = 2; snprintf(b.text, sizeof b.text, "CHROMA"); }   /* green: its Chroma lights play */
        else if (can_renew(&game_songs[i])) {
            Meta m; int known = meta_get(game_songs[i].hash, &m) && m.chroma >= 0;
            if (!known) meta_fetch_if_missing(game_songs[i].hash);   /* one at a time, in the background */
            if (known && m.chroma) { b.kind = 5; snprintf(b.text, sizeof b.text, "CHROMA"); }           /* yellow: has Chroma, not converted with it yet */
            else { b.kind = 1; snprintf(b.text, sizeof b.text, "OLD"); }
        }
        view.old_songs += can_renew(&game_songs[i]);
        if (strcmp(b.text, game_badges[i].text) || b.kind != game_badges[i].kind) { game_badges[i] = b; view.gen++; }
    }
    view.game_badges = game_badges;
    for (int i = 0; i < web_n; i++) {
        struct WebBadge b = {"", 0}; int pct = 0, st = q_state(web_res[i].id, &pct);
        if (st == Q_WAITING || st == Q_READY) { b.kind = 1; snprintf(b.text, sizeof b.text, "QUEUED"); }
        else if (st == Q_DOWNLOADING || st == Q_ADDING) { b.kind = 1; snprintf(b.text, sizeof b.text, "%s %d%%", st == Q_ADDING ? "ADD" : "GET", pct); }
        else if (st == Q_FAILED) { b.kind = 4; snprintf(b.text, sizeof b.text, "FAILED"); }
        else if (web_res[i].blocked[0]) { b.kind = 3; snprintf(b.text, sizeof b.text, "SIMPLIFIED"); }
        if (strcmp(b.text, web_badges[i].text) || b.kind != web_badges[i].kind) { web_badges[i] = b; view.gen++; }
    }
    q_summary(queue_line, sizeof queue_line);
    view.badges = web_badges; view.queue = queue_line;
}
/* Takes in what the queue finished since the last frame. */
static void queue_poll(void) {
    static int tick, added, failed, renewed, kept; static char why[300]; QItem it; int got = 0;
    while (q_take_finished(&it)) {
        got = 1;
        if (it.renew) {   /* no pop-up per song: one summary at the end */
            if (it.state == Q_DONE) { renewed++; toast(2, "Updated: %.50s", it.name); }
            else if (!kept++) snprintf(why, sizeof why, "%.60s: %.200s", it.name, it.msg);
        }
        else if (it.state == Q_DONE) { added++; toast(2, "Added: %.50s", it.name); }
        else { failed++; static char t[330]; snprintf(t, sizeof t, "%.90s\n%s", it.name, it.msg); note(POP_ERROR, "Song not added", t); }
    }
    if (got) {
        char keep[sizeof game_songs[0].file] = "";
        if (view.tab == TAB_GAME && view.selected < view.game_count) snprintf(keep, sizeof keep, "%s", game_songs[view.selected].file);
        view.game_count = mb_installed(&cfg, game_songs, 64);
        for (int i = 0; keep[0] && i < view.game_count; i++) if (!strcmp(game_songs[i].file, keep)) view.selected = i;
        web_rebuild();
        if (!q_renewing() && (renewed || kept)) {
            static char t[420];
            if (kept) { snprintf(t, sizeof t, "Updated %d, kept %d as %s.\nFirst problem: %s", renewed, kept, kept == 1 ? "it was" : "they were", why); queue_labels(); renewed = kept = 0; note(POP_WARN, "Some songs were not updated", t); }
            else { snprintf(t, sizeof t, "Updated %d song%s", renewed, renewed == 1 ? "" : "s"); notify_text("Songs updated", t); renewed = 0; }
        }
        if (!q_pending()) {
            char t[100]; snprintf(t, sizeof t, "Added %d song%s%s", added, added == 1 ? "" : "s", failed ? ", some were not added" : "");
            if (added) notify_text("Queue finished", t);
            added = failed = 0;
        }
    }
    if (got || tick++ % 20 == 0) queue_labels();
}
/* Closing the app ends the queue. 1 = go ahead. */
static int leave_ok(void) {
    int left = q_pending(); char t[200];
    if (!left) return 1;
    snprintf(t, sizeof t, "%d song%s still in the queue. If you close ModBeats now, %s will not be finished.", left, left == 1 ? " is" : "s are", left == 1 ? "it" : "they");
    if (!dialog(POP_WARN, "Close ModBeats?", t, "Close", "Keep going")) return 0;
    q_cancel_all();
    view.busy_title = "Closing ModBeats"; view.busy_text = "Finishing the song that is being added"; view.percent = -1; view.busy = 1;
    while (q_pending()) show();
    view.busy = 0;
    return 1;
}
static void detail_votes(char *buf, size_t cap, int score, int up, int down) {
    if (score < 0) { buf[0] = 0; return; }
    if (up + down > 0) snprintf(buf, cap, "Rating: %d%%  (%d up, %d down)\n", score, up, down); else snprintf(buf, cap, "Rating: %d%%\n", score);
}
static void web_detail_update(void) {
    static const char *const LVL[5] = {"Easy", "Normal", "Hard", "Expert", "Expert+"};
    if (view.tab == TAB_GAME && view.selected < view.game_count && view.state == SETUP_READY && !view.hub) {
        const Song *g = &game_songs[view.selected]; Meta m; int has = meta_get(g->hash, &m);
        int n = 0, top = -1; char v[100];
        for (int d = 0; d < 5; d++) if (g->mask & (1 << d)) top = d;
        n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Artist: %s\n", g->author[0] ? g->author : "unknown");
        if (has) {
            n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Uploader: %s\n", m.uploader[0] ? m.uploader : "unknown");
            if (m.mapper[0] && strcmp(m.mapper, m.uploader)) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Mapper: %s\n", m.mapper);
            detail_votes(v, sizeof v, m.score, m.up, m.down); n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "%s", v);
        } else if (meta_busy) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Uploader: loading...\n");
        if (g->seconds) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Length: %d:%02d   BPM: %d\n", g->seconds / 60, g->seconds % 60, g->bpm);
        n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Levels: ");
        for (int d = 0, k = 0; d < 5; d++) if (g->mask & (1 << d)) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "%s%s", k++ ? ", " : "", LVL[d]);
        n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "\n");
        if (top >= 0) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "%s: %d notes, %d bombs, NJS %d\n", LVL[top], g->notes[top], g->bombs[top], (g->njs10[top] + 5) / 10);
        if (g->modes) {
            static const char *const MN[4] = {"One Saber", "No Arrows", "90 Degree", "360 Degree"};
            n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Also: ");
            for (int d = 0, k = 0; d < 4; d++) if (g->modes & (1 << d)) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "%s%s", k++ ? ", " : "", MN[d]);
            n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "\n");
        }
        if (has && m.tags[0]) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Tags: %s\n", m.tags);
        if (has && m.key[0]) snprintf(web_detail + n, sizeof web_detail - (size_t)n, "BeatSaver key: %s", m.key);
        view.detail = web_detail;
        meta_fetch_if_missing(g->hash);
        return;
    }
    if (view.tab != TAB_WEB || view.selected >= web_n) { view.detail = ""; return; }
    const WebSong *w = &web_res[view.selected];
    int n = 0; char v[100];
    n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Uploader: %s\n", w->mapper[0] ? w->mapper : "unknown");
    if (w->level_author[0] && strcmp(w->level_author, w->mapper)) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Mapper: %s\n", w->level_author);
    if (w->artist[0]) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Artist: %s\n", w->artist);
    detail_votes(v, sizeof v, w->score, w->up, w->down); n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "%s", v);
    if (w->seconds) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Length: %d:%02d   BPM: %d\n", w->seconds / 60, w->seconds % 60, w->bpm);
    if (w->diffs[0]) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Levels: %s\n", w->diffs);
    if (w->tags[0]) n += snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Tags: %s\n", w->tags);
    char why[200]; q_reason(w->id, why, sizeof why);
    if (why[0]) snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Not added: %s", why);
    else if (w->blocked[0]) snprintf(web_detail + n, sizeof web_detail - (size_t)n, "Made for %s: plays without those effects.", w->blocked);
    else snprintf(web_detail + n, sizeof web_detail - (size_t)n, "BeatSaver key: %s", w->id);
    view.detail = web_detail;
}
static void added_notice(const char *title) {
    const char *n = strstr(job.msg, "Note: ");
    static char body[400];
    if (n) snprintf(body, sizeof body, "\"%.60s\" was added to Beat Saber.\n%s", title, n + 6);
    else snprintf(body, sizeof body, "\"%.60s\" was added to Beat Saber.", title);
    notify_text("Song added", body);
    toast(2, "Added: %.50s", title);
}
/* Our own on-screen keyboard. The system keyboard follows the console's button setting (Circle = enter on many consoles),
   which does not match the rest of the app (Cross = confirm, Circle = back). 1 = text entered, 0 = cancelled. */
static int ime_text(const char *title, const char *hint_text, char *out, size_t n) {
    static char buf[64];
    (void)hint_text;
    snprintf(buf, sizeof buf, "%.60s", out);
    int row = 1, col = 0, shift = 0, result = -1;
    view.kb = 1; view.kb_title = title; view.kb_text = buf;
    pressed();
    while (result < 0) {
        uint32_t b = pressed();
        int cols = ui_kb_cols(row);
        if (b & ORBIS_PAD_BUTTON_LEFT) col = (col + cols - 1) % cols;
        if (b & ORBIS_PAD_BUTTON_RIGHT) col = (col + 1) % cols;
        if ((b & ORBIS_PAD_BUTTON_UP) || (b & ORBIS_PAD_BUTTON_DOWN)) {
            int nr = row + ((b & ORBIS_PAD_BUTTON_DOWN) ? 1 : KB_ROWS - 1); nr %= KB_ROWS;
            int nc = ui_kb_cols(nr);
            col = nc < cols ? col * nc / cols : col * nc / cols;
            if (col >= nc) col = nc - 1;
            row = nr;
        }
        size_t len = strlen(buf);
        if (b & ORBIS_PAD_BUTTON_R1) shift ^= 1;
        if (b & ORBIS_PAD_BUTTON_SQUARE) { if (len) buf[len - 1] = 0; }
        if (b & ORBIS_PAD_BUTTON_TRIANGLE) { if (len < 60) { buf[len] = ' '; buf[len + 1] = 0; } }
        if (b & ORBIS_PAD_BUTTON_OPTIONS) result = 1;
        if (b & BTN_NO) result = 0;
        if (b & BTN_YES) {
            const char *k = ui_kb_key(row, col, shift);
            if (row < KB_ROWS - 1) { if (len < 60) { buf[len] = k[0]; buf[len + 1] = 0; } }
            else if (col == 0) shift ^= 1;
            else if (col == 1) { if (len < 60) { buf[len] = ' '; buf[len + 1] = 0; } }
            else if (col == 2) { if (len) buf[len - 1] = 0; }
            else if (col == 3) buf[0] = 0;
            else result = 1;
        }
        view.kb_row = row; view.kb_col = col; view.kb_shift = shift;
        show();
    }
    view.kb = 0; pressed();
    if (result == 1) { size_t l = strlen(buf); while (l && buf[l - 1] == ' ') buf[--l] = 0; snprintf(out, n, "%s", buf); }
    return result;
}
static void web_search_run(void) {
    run_job(OP_WEB_SEARCH, 0, "Searching BeatSaver", web_query[0] ? web_query : "Looking up songs");
    static char ok_query[64]; static int ok_sort = WEB_SORT_RATING, ok_page;
    if (job.rc < 0) {   /* the old results stay on screen, so their page and search do too */
        if (web_loaded) { snprintf(web_query, sizeof web_query, "%s", ok_query); web_sort = ok_sort; web_page = ok_page; }
        note(POP_ERROR, "Could not reach BeatSaver", job.msg); return;
    }
    web_n = job.rc; web_loaded = 1; view.selected = 0;
    if (web_page >= web_pages) web_page = web_pages ? web_pages - 1 : 0;
    snprintf(ok_query, sizeof ok_query, "%s", web_query); ok_sort = web_sort; ok_page = web_page;
    web_rebuild(); queue_labels();
    if (cover_started >= 0) covers_restart(web_n, 0);
    if (!web_n) toast(3, "Nothing found");
}
static int room_left(void) { int n = MAX_INSTALLED - view.game_count - (q_pending() - q_renewing()); return n > 0 ? n : 0; }
/* X on a result: into the queue, or out of it again. */
static void web_install(int i) {
    const WebSong *w = &web_res[i]; int st = q_state(w->id, NULL);
    if (web_songs[i].state == SONG_INSTALLED) { toast(1, "This song is already added"); return; }
    if (st >= Q_WAITING && st <= Q_ADDING) { if (q_cancel(w->id)) toast(1, "Removed from the queue"); else toast(1, "This song is being added right now"); }
    else if (!room_left()) note(POP_WARN, "The list is full", "Beat Saber can hold 64 custom songs. Remove a song first.");
    else if (q_add(w) < 0) toast(4, "The queue is not available");
    else toast(2, "In the queue: %.50s", w->name);
    queue_labels();
}
/* R2 in the list of installed songs: make old songs again with the converter of this version. */
static void renew_ask(void) {
    int busy = q_renewing(), old = 0; static char t[420];
    if (busy) {
        snprintf(t, sizeof t, "%d song%s still waiting. Songs that were not updated yet stay as they are.", busy, busy == 1 ? " is" : "s are");
        if (dialog(POP_WARN, "Stop updating?", t, "Stop", "Keep going")) { q_cancel_renew(); toast(1, "Updating stopped"); }
        queue_labels(); return;
    }
    for (int i = 0; i < view.game_count; i++) old += can_renew(&game_songs[i]);
    if (!old) { toast(1, "All songs are up to date"); return; }
    const Song one = game_songs[view.selected]; int only = can_renew(&one);
    snprintf(t, sizeof t, "%d song%s made by an older ModBeats. They are downloaded from BeatSaver again and replaced one by one, with colours and Chroma lights if the map has them.\n\nA song is only replaced when its new version is ready.", old, old == 1 ? " was" : "s were");
    int r = dialog3(POP_INFO, "Update old songs?", t, old == 1 ? "Update" : "Update all", "Cancel", only && old > 1 ? "Only the selected song" : NULL), queued = 0;
    if (!r) return;
    if (r == 2) queued = q_renew(&one) == 1;
    else for (int i = 0; i < view.game_count; i++) if (can_renew(&game_songs[i])) queued += q_renew(&game_songs[i]) == 1;
    if (queued) toast(2, "Updating %d song%s", queued, queued == 1 ? "" : "s"); else toast(4, "The queue is not available");
    queue_labels();
}
static void web_keys_ask(void) {
    char q[100] = "";
    int r = ime_text("Add by BeatSaver key", "Keys or links, separated by spaces", q, sizeof q);
    if (r < 0) { note(POP_ERROR, "Keyboard unavailable", "The on-screen keyboard could not be opened."); return; }
    if (r == 0) return;
    int unknown = 0;
    key_count = mb_web_parse_keys(q, key_list, 12, &unknown);
    if (!key_count) { note(POP_WARN, "No valid keys", "Type BeatSaver keys such as 2a4f1, or links like beatsaver.com/maps/2a4f1."); return; }
    int queued = 0, full = 0;
    for (int k = 0; k < key_count; k++) { if (!room_left()) { full = 1; break; } queued += q_add_key(key_list[k]) == 1; }
    queue_labels();
    if (full) note(POP_WARN, "The list is full", "Beat Saber can hold 64 custom songs. Remove a song first.");
    else if (unknown) toast(3, "%d in the queue, %d not recognised", queued, unknown);
    else toast(queued ? 2 : 1, queued ? "%d song%s in the queue" : "Already in the queue", queued, queued == 1 ? "" : "s");
}
static void web_input(uint32_t b) {
    if (b & ORBIS_PAD_BUTTON_L2) { web_keys_ask(); return; }
    if (!web_loaded && (b & BTN_YES)) { web_search_run(); return; }
    if (b & BTN_YES) { if (web_n) web_install(view.selected); }
    else if (b & ORBIS_PAD_BUTTON_SQUARE) {
        char q[100]; snprintf(q, sizeof q, "%s", web_query);
        int r = ime_text("Search BeatSaver", "Song, artist or mapper", q, sizeof q);
        if (r < 0) { note(POP_ERROR, "Keyboard unavailable", "The on-screen keyboard could not be opened. You can still browse with Triangle and Left / Right."); return; }
        if (r == 0) return;
        snprintf(web_query, sizeof web_query, "%s", q);
        web_page = 0; web_sort = web_query[0] ? WEB_SORT_RELEVANCE : WEB_SORT_RATING;
        web_search_run();
    } else if (b & ORBIS_PAD_BUTTON_TRIANGLE) {
        web_sort = web_query[0] ? (web_sort + 1) % WEB_SORTS : (web_sort == WEB_SORT_RATING ? WEB_SORT_LATEST : WEB_SORT_RATING);
        web_page = 0; web_search_run();
    } else if ((b & ORBIS_PAD_BUTTON_RIGHT) && web_page + 1 < web_pages) { web_page++; web_search_run(); }
    else if ((b & ORBIS_PAD_BUTTON_LEFT) && web_page > 0) { web_page--; web_search_run(); }
}
#endif

/* Cover art and preview of the selected song, loaded once the selection has rested for a moment. */
static void media_update(void) {
    static uint8_t cover[2 << 20], wav[12 << 20];
    static char want[260], have[260];
    static int stable;
    char key[260];
    if (view.state == SETUP_READY && !view.hub && view.tab != TAB_WEB && view.count > 0 && view.selected < view.count)
        snprintf(key, sizeof key, "%d:%s", view.tab, view.songs[view.selected].file);
    else key[0] = 0;
    if (strcmp(key, want)) {
        snprintf(want, sizeof want, "%s", key); stable = 0; have[0] = 0;
        view.art = NULL; view.playing = 0; audio_stop();
        return;
    }
    if (!want[0] || !strcmp(have, want)) return;
    if (++stable < 20) return;
    snprintf(have, sizeof have, "%s", want);
    const char *file = view.songs[view.selected].file;
    int installed = view.tab == TAB_GAME;
    long n = mb_media(&cfg, installed, file, 0, cover, sizeof cover);
    static uint32_t art[ART_SIZE * ART_SIZE];
    if (n > 0 && !png_thumb(cover, (size_t)n, art, ART_SIZE)) { view.art = art; view.gen++; }
    n = mb_media(&cfg, installed, file, 1, wav, sizeof wav);
    size_t cap; int16_t *out = audio_buffer(&cap);
    if (n > 0 && out) {
        long frames = wav_to_48k(wav, (size_t)n, out, cap);
        if (frames > 0) { audio_play((size_t)frames); view.playing = 1; }
    }
}

/* Options menu. Returns 1 when the app must close afterwards. */
static int options(void) {
    static const char *const text =
        "Reinstall mod: puts the mod back in place and keeps your songs. Use this if songs do not show up in Beat Saber.\n\n"
        "Uninstall everything: removes the mod and every song ModBeats added, so Beat Saber is back to normal.";
    int r = native_dialog("Options", text, "Reinstall mod", "Uninstall everything", 2);
    if (r < 0) r = dialog3(POP_INFO, "Options", "Reinstall mod: puts the mod back in place and keeps your songs. Use this if songs do not show up in Beat Saber.\n\n"
        "Uninstall everything: removes the mod and every song ModBeats added, so Beat Saber is back to normal.", "Reinstall mod", "Back", "Uninstall everything");
    if (r == 1) {
        if (!dialog(POP_WARN, "Reinstall the mod?", "The mod files are replaced and installed again. Your songs stay in Beat Saber.", "Reinstall", "Cancel")) return 0;
        run_job(OP_REINSTALL, 0, "Reinstalling the mod", "Putting the mod files back in place");
        if (job.rc) { note(POP_ERROR, "Reinstall failed", job.msg); return 0; }
        int close = after_setup();
        if (!close && view.state == SETUP_READY) toast(2, "Mod reinstalled");
        return close;
    }
    if (r == 2) {
        if (!dialog(POP_WARN, "Uninstall everything?",
                    "This removes the mod and ALL songs ModBeats added to Beat Saber. Your USB drive is not touched. "
                    "To use ModBeats again, open it and do the first-time setup once more.", "Uninstall", "Cancel")) return 0;
#ifdef MB_ALPHA
        q_cancel_all();
#endif
        run_job(OP_UNINSTALL, 0, "Uninstalling", "Removing the mod and its songs");
        if (job.rc) { note(POP_ERROR, "Uninstall failed", job.msg); return 0; }
        dialog(POP_OK, "Everything removed",
               "The mod and all its songs are gone. Beat Saber is back to normal.\n\n"
               "Open ModBeats again whenever you want to install the mod again.\n\nPress {X} to close ModBeats.", "Close ModBeats", NULL);
        return 1;
    }
    return 0;
}

int main(void) {
    if (video_init()) { sceSystemServiceLoadExec("exit", NULL); return 1; }
    pad_init();
    buttons_init();
    audio_init();
#ifdef MB_ALPHA
    mb_net_lock_init();
    meta_load();
#endif
    native_init();
    sceSystemServiceHideSplashScreen();
    struct jailbreak_backup backup;
    int access = sys_sdk_jailbreak(&backup) == 0;
    if (!access) {
        snprintf(status, sizeof status, "GoldHEN is not running.");
        notify_text("GoldHEN is not running", "Run GoldHEN first, then open ModBeats again.");
        dialog(POP_ERROR, "GoldHEN is not running", kNoGoldHen, "Close ModBeats", NULL);
        quit_app(0, &backup);
        return 0;
    }
#ifdef MB_ALPHA
    view.loading = 1; view.hub = 1;
    mb_clean_leftovers(&cfg);
    q_start(&cfg, meta_add);
#endif
    if (refresh("Getting ready", "Checking the mod and your USB drive")) { quit_app(1, &backup); return 0; }
#ifdef MB_ALPHA
    update_startup();
    view.hub = view.state == SETUP_READY; view.hub_sel = 0;
#endif
    for (;;) {
        uint32_t b = pressed();
#ifdef MB_ALPHA
        queue_poll();
        if (view.hub) {   /* start screen: D-pad picks, X opens */
            if (b & BTN_NO) { if (leave_ok()) break; continue; }
            if (b & ORBIS_PAD_BUTTON_LEFT) view.hub_sel = (view.hub_sel + 2) % 3;
            if (b & ORBIS_PAD_BUTTON_RIGHT) view.hub_sel = (view.hub_sel + 1) % 3;
            if (b & BTN_YES) {
                view.hub = 0; view.selected = 0;
                view.tab = view.hub_sel == 0 ? TAB_WEB : view.hub_sel == 1 ? TAB_USB : TAB_GAME;
                sync_view();
                if (view.tab == TAB_WEB && !web_loaded) web_search_run();
            } else if (b & ORBIS_PAD_BUTTON_OPTIONS) { if (options()) break; }
            else if (b & ORBIS_PAD_BUTTON_TRIANGLE) { if (refresh("Refreshing", "Reading your USB drive and Beat Saber")) break; view.hub = view.state == SETUP_READY; }
            sync_view(); media_update(); show();
            continue;
        }
        if (b & BTN_NO) {
            if (view.state == SETUP_READY) { view.hub = 1; view.hub_sel = view.tab == TAB_WEB ? 0 : view.tab == TAB_USB ? 1 : 2; view.gen++; continue; }
            break;
        }
#else
        if (b & BTN_NO) break;
#endif
        if (b) {
            int ready = view.state == SETUP_READY;
#ifdef MB_ALPHA
            int was_tab = view.tab;
            if (b & ORBIS_PAD_BUTTON_L1) { view.tab = (view.tab + 2) % 3; view.selected = 0; }
            if (b & ORBIS_PAD_BUTTON_R1) { view.tab = (view.tab + 1) % 3; view.selected = 0; }
            if (view.tab == TAB_WEB && was_tab != TAB_WEB && ready && !web_loaded) { sync_view(); web_search_run(); }
#else
            if (b & ORBIS_PAD_BUTTON_L1) { view.tab = TAB_USB; view.selected = 0; }
            if (b & ORBIS_PAD_BUTTON_R1) { view.tab = TAB_GAME; view.selected = 0; }
#endif
            sync_view();
            if ((b & ORBIS_PAD_BUTTON_UP) && view.selected > 0) view.selected--;
            if ((b & ORBIS_PAD_BUTTON_DOWN) && view.selected < view.count - 1) view.selected++;
#ifdef MB_ALPHA
            if (view.tab != TAB_WEB) {
#endif
            if ((b & ORBIS_PAD_BUTTON_LEFT) && view.selected > 0) view.selected = view.selected > 8 ? view.selected - 8 : 0;
            if ((b & ORBIS_PAD_BUTTON_RIGHT) && view.selected < view.count - 1) view.selected = view.selected + 8 < view.count ? view.selected + 8 : view.count - 1;
#ifdef MB_ALPHA
            }
#endif
            if (b & ORBIS_PAD_BUTTON_OPTIONS) { if (options()) break; }
#ifdef MB_ALPHA
            else if (ready && view.tab == TAB_WEB) web_input(b);
            else if (view.tab == TAB_WEB && (b & ORBIS_PAD_BUTTON_TRIANGLE)) { if (refresh("Refreshing", "Reading your USB drive and Beat Saber")) break; }
#endif
            else if (b & ORBIS_PAD_BUTTON_TRIANGLE) { if (refresh("Refreshing", "Reading your USB drive and Beat Saber")) break; }
            else if (ready && view.tab == TAB_USB && view.usb_count) {
                const Song *song = &usb_songs[view.selected];
                if (b & BTN_YES) {
                    if (song->state == SONG_NEW) {
                        char title[160]; snprintf(title, sizeof title, "%s", song->title);
                        run_job(OP_IMPORT, view.selected, "Adding song to Beat Saber", title);
                        if (job.rc) note(POP_ERROR, "Import failed", job.msg);
                        else {
#ifdef MB_ALPHA
                            added_notice(title);
#else
                            toast(2, "Added: %.60s", title);
#endif
                        }
                    } else if (song->state == SONG_INSTALLED) toast(1, "This song is already in Beat Saber");
                    else note(POP_ERROR, "Damaged song file", "This song file is damaged. Create it again with the ModBeats PC app.");
                } else if (b & ORBIS_PAD_BUTTON_SQUARE) {
                    int todo = 0;
                    for (int i = 0; i < view.usb_count; i++) todo += usb_songs[i].state == SONG_NEW;
                    if (!todo) toast(1, "Everything on the USB drive is already added");
                    else {
                        run_job(OP_IMPORT_ALL, 0, "Adding songs to Beat Saber", "Copying all new songs");
#ifdef MB_ALPHA
                        if (job.rc) {
                            static char t[400]; snprintf(t, sizeof t, "Added %d, failed %d.\nFirst problem: %.200s", job.added, job.failed, job.msg);
                            note(job.added ? POP_WARN : POP_ERROR, "Some songs were not added", t);
                        }
#else
                        if (job.rc) note(POP_ERROR, "Import failed", job.msg);
#endif
                        else { toast(2, "Added %d song%s to Beat Saber", job.added, job.added == 1 ? "" : "s"); char t[60]; snprintf(t, sizeof t, "Added %d song%s to Beat Saber", job.added, job.added == 1 ? "" : "s"); notify_text(t, ""); }
                    }
                }
            } else if (ready && view.tab == TAB_USB && !view.usb_count && (b & (BTN_YES | ORBIS_PAD_BUTTON_SQUARE))) {
                toast(1, view.usb ? "No songs on the USB drive yet" : "No USB drive found");
#ifdef MB_ALPHA
            } else if (ready && view.tab == TAB_GAME && view.game_count && (b & ORBIS_PAD_BUTTON_R2)) renew_ask();
            else if (ready && view.tab == TAB_GAME && view.game_count && (b & (BTN_YES | ORBIS_PAD_BUTTON_L2))) {
                if (!view.usb) toast(3, "Plug in a USB drive to back up songs");
                else if (b & ORBIS_PAD_BUTTON_L2) {
                    run_job(OP_BACKUP_ALL, 0, "Saving songs to your USB drive", "Making a backup of every song");
                    if (job.rc) note(POP_ERROR, "Backup failed", job.msg);
                    else { toast(2, "Saved %d song%s to your USB drive", job.added, job.added == 1 ? "" : "s"); char t[60]; snprintf(t, sizeof t, "Saved %d song%s to your USB drive", job.added, job.added == 1 ? "" : "s"); notify_text("Backup done", t); }
                } else {
                    char title[160]; snprintf(title, sizeof title, "%s", game_songs[view.selected].title);
                    run_job(OP_BACKUP, view.selected, "Saving song to your USB drive", title);
                    if (job.rc) note(POP_ERROR, "Backup failed", job.msg);
                    else { toast(2, "Saved to your USB drive: %.60s", title); notify_text("Song saved to USB", title); }
                }
#endif
            } else if (ready && view.tab == TAB_GAME && view.game_count && (b & ORBIS_PAD_BUTTON_SQUARE)) {
                char text[240], title[160];
                snprintf(title, sizeof title, "%s", game_songs[view.selected].title);
                snprintf(text, sizeof text, "Remove \"%.100s\" from Beat Saber?", title);
                if (dialog(POP_WARN, "Remove song", text, "Remove", "Cancel")) {
                    run_job(OP_REMOVE, view.selected, "Removing song", title);
                    if (job.rc) note(POP_ERROR, "Could not remove song", job.msg);
                    else { toast(2, "Removed from Beat Saber"); notify_text("Song removed", title); }
                }
            }
        }
        sync_view();
#ifdef MB_ALPHA
        web_detail_update();
        { static int seen, mseen; int r = cover_ready; if (r != seen) { seen = r; view.gen++; } r = meta_done; if (r != mseen) { mseen = r; view.gen++; } }
        thumbs_update();
#endif
        media_update();
        show();
    }
    quit_app(1, &backup);
    return 0;
}
