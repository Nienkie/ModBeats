#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "queue.h"
#ifdef MB_HOST
#include <pthread.h>
typedef pthread_mutex_t Lock; typedef pthread_t Thread;
#define lock_init(l) pthread_mutex_init(l, NULL)
#define lock(l) pthread_mutex_lock(l)
#define unlock(l) pthread_mutex_unlock(l)
static void pause_ms(int ms) { usleep((unsigned)ms * 1000); }
static int spawn(Thread *t, void *(*f)(void *), const char *name, size_t stack) { (void)name; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, stack); return pthread_create(t, &a, f, NULL); }
#else
#include <orbis/libkernel.h>
typedef OrbisPthreadMutex Lock; typedef OrbisPthread Thread;
#define lock_init(l) scePthreadMutexInit(l, NULL, "mbqueue")
#define lock(l) scePthreadMutexLock(l)
#define unlock(l) scePthreadMutexUnlock(l)
static void pause_ms(int ms) { sceKernelUsleep((unsigned)ms * 1000); }
static int spawn(Thread *t, void *(*f)(void *), const char *name, size_t stack) {
    OrbisPthreadAttr a; scePthreadAttrInit(&a); scePthreadAttrSetstacksize(&a, stack);
    int r = scePthreadCreate(t, &a, f, NULL, name); scePthreadAttrDestroy(&a); return r;
}
#endif

typedef struct { int state, reported; unsigned seq; _Atomic int pct; volatile int stop; int only_key; WebSong w; char msg[200], renew[48]; } Slot;   /* renew = level id of the installed song, else "" */
static Slot slot[Q_MAX];
static unsigned next_seq = 1;
static Lock mtx, core; static int started;
static Cfg cfg; static void (*on_installed)(const WebSong *);
static char dir[300];

void q_core_lock(void) { if (started) lock(&core); }
void q_core_unlock(void) { if (started) unlock(&core); }
static int active(int s) { return s >= Q_WAITING && s <= Q_ADDING; }
static int find(const char *id) {   /* newest entry of this song */
    int at = -1;
    for (int i = 0; i < Q_MAX; i++) if (slot[i].state && !strcasecmp(slot[i].w.id, id) && (at < 0 || slot[i].seq > slot[at].seq)) at = i;
    return at;
}
static int oldest(int state) {
    int at = -1;
    for (int i = 0; i < Q_MAX; i++) if (slot[i].state == state && (at < 0 || slot[i].seq < slot[at].seq)) at = i;
    return at;
}
static int count(int state) { int n = 0; for (int i = 0; i < Q_MAX; i++) n += slot[i].state == state; return n; }
static void zip_path(const Slot *s, char *out, size_t n) { snprintf(out, n, "%s/%s-%u.zip", dir, s->w.id, s->seq); }

static void finish(Slot *s, int ok, const char *msg) {
    char p[400]; zip_path(s, p, sizeof p); remove(p);
    lock(&mtx);
    snprintf(s->msg, sizeof s->msg, "%s", msg);
    if (s->stop && !ok) s->state = Q_NONE; else { s->state = ok ? Q_DONE : Q_FAILED; s->reported = 0; }
    unlock(&mtx);
}
static void dl_progress(void *user, long got, long total) { Slot *s = user; if (total > 0) s->pct = (int)(got * 100 / total); }
static void *downloader(void *arg) {
    (void)arg; mb_net_background();
    for (;;) {
        lock(&mtx);
        /* at most two downloads wait for the converter, so the storage does not fill up with zips */
        int i = count(Q_READY) >= 2 ? -1 : oldest(Q_WAITING);
        if (i >= 0) { slot[i].state = Q_DOWNLOADING; slot[i].pct = 0; }
        unlock(&mtx);
        if (i < 0) { pause_ms(100); continue; }
        Slot *s = &slot[i]; char err[200] = "", p[400]; WebSong w;
        if (s->only_key) {
            if (s->renew[0] ? mb_web_by_hash(s->w.hash, &w, err, sizeof err) : mb_web_by_key(s->w.id, &w, err, sizeof err)) { finish(s, 0, err); continue; }
            if (s->renew[0]) {   /* exactly the version that is installed, also when BeatSaver has a newer one */
                if (strcasecmp(w.hash, s->w.hash)) { snprintf(w.hash, sizeof w.hash, "%s", s->w.hash); snprintf(w.url, sizeof w.url, "https://r2cdn.beatsaver.com/%s.zip", s->w.hash); }
                if (on_installed) on_installed(&w);      /* its details, under the real key */
                snprintf(w.id, sizeof w.id, "%s", s->w.id); snprintf(w.name, sizeof w.name, "%s", s->w.name);
            }
            lock(&mtx); s->w = w; s->only_key = 0; unlock(&mtx);
        }
        zip_path(s, p, sizeof p);
        int bad = mb_web_download_stop(&s->w, p, dl_progress, s, &s->stop, err, sizeof err);
        if (bad && s->renew[0] && !s->stop && strstr(err, "404")) {   /* BeatSaver keeps its zips at two addresses; a replaced version can be at either */
            w = s->w; snprintf(w.url, sizeof w.url, "https://%s.beatsaver.com/%s.zip", strstr(w.url, "//r2cdn.") ? "cdn" : "r2cdn", w.hash);
            bad = mb_web_download_stop(&w, p, dl_progress, s, &s->stop, err, sizeof err);
        }
        if (bad) { finish(s, 0, err); continue; }
        lock(&mtx); s->pct = 0; s->state = Q_READY; unlock(&mtx);
    }
    return NULL;
}
static Slot *adding;
static void add_progress(void *user, int pct) { (void)user; if (adding) adding->pct = pct; }
static void *installer(void *arg) {
    (void)arg;
    for (;;) {
        lock(&mtx); int i = oldest(Q_READY); if (i >= 0) { slot[i].state = Q_ADDING; slot[i].pct = 0; } unlock(&mtx);
        if (i < 0) { pause_ms(100); continue; }
        Slot *s = &slot[i]; char msg[200] = "", p[400]; zip_path(s, p, sizeof p);
        int rc = -1;
        if (!__atomic_load_n(&s->stop, __ATOMIC_RELAXED)) {
            lock(&core); adding = s;
            if (!__atomic_load_n(&s->stop, __ATOMIC_RELAXED)) rc = s->renew[0] ? mb_renew_zip(&cfg, s->renew, p, s->w.hash, msg, sizeof msg) : mb_install_zip(&cfg, p, s->w.hash, msg, sizeof msg);   /* may have been cancelled while waiting */
            adding = NULL; unlock(&core);
            if (!rc && !s->renew[0] && on_installed) on_installed(&s->w);
        }
        finish(s, rc == 0, msg);
    }
    return NULL;
}

void q_start(const Cfg *c, void (*installed)(const WebSong *)) {
    static Thread a, b;
    if (started) return;
    cfg = *c; cfg.usb = ""; cfg.progress = add_progress; cfg.user = NULL; on_installed = installed;
    snprintf(dir, sizeof dir, "%s/GoldHEN/AFR/CUSA12878/modbeats-online", c->data);
    lock_init(&mtx); lock_init(&core); started = 1;
    if (spawn(&a, downloader, "mbdown", 2u << 20) || spawn(&b, installer, "mbadd", 16u << 20)) started = -1;
}
static int put(const WebSong *w, int only_key, const char *renew) {
    int r = -1;
    if (started != 1) return -1;
    mkdir(dir, 0777);
    lock(&mtx);
    int i = find(w->id);
    if (i >= 0 && active(slot[i].state) && !slot[i].stop) r = 0;
    else {
        if (i < 0 || active(slot[i].state)) {
            i = oldest(Q_NONE);
            for (int k = 0; k < Q_MAX && i < 0; k++)   /* otherwise the place of a finished song that was already reported */
                if ((slot[k].state == Q_DONE || slot[k].state == Q_FAILED) && slot[k].reported) i = k;
        }
        if (i >= 0) { memset(&slot[i], 0, sizeof slot[i]); slot[i].w = *w; slot[i].only_key = only_key; snprintf(slot[i].renew, sizeof slot[i].renew, "%s", renew); slot[i].seq = next_seq++; slot[i].state = Q_WAITING; r = 1; }
    }
    unlock(&mtx);
    return r;
}
int q_add(const WebSong *w) { return put(w, 0, ""); }
int q_add_key(const char *key) {
    WebSong w; memset(&w, 0, sizeof w);
    snprintf(w.id, sizeof w.id, "%s", key); snprintf(w.name, sizeof w.name, "BeatSaver %s", key);
    return put(&w, 1, "");
}
static void renew_key(const Song *s, char *out, size_t n) { snprintf(out, n, "~%.14s", s->hash); }   /* no real key starts with ~ */
int q_renew(const Song *s) {
    WebSong w; memset(&w, 0, sizeof w);
    if (strlen(s->hash) != 40 || strlen(s->file) != 37) return -1;
    renew_key(s, w.id, sizeof w.id); snprintf(w.name, sizeof w.name, "%.90s", s->title); snprintf(w.hash, sizeof w.hash, "%s", s->hash);
    return put(&w, 1, s->file);
}
int q_renew_state(const Song *s, int *pct) { char id[16]; if (pct) *pct = 0; if (!s->hash[0]) return Q_NONE; renew_key(s, id, sizeof id); return q_state(id, pct); }
int q_renewing(void) {
    if (started != 1) return 0;
    lock(&mtx); int n = 0; for (int i = 0; i < Q_MAX; i++) n += active(slot[i].state) && !slot[i].stop && slot[i].renew[0]; unlock(&mtx);
    return n;
}
static int cancel_at(int i) {
    if (slot[i].state == Q_WAITING) { slot[i].state = Q_NONE; return 1; }
    if (slot[i].state == Q_DOWNLOADING || slot[i].state == Q_READY) { __atomic_store_n(&slot[i].stop, 1, __ATOMIC_RELAXED); return 1; }
    return 0;   /* adding takes a few seconds and is never cut off halfway */
}
int q_cancel(const char *id) { if (started != 1) return 0; lock(&mtx); int i = find(id), r = i >= 0 ? cancel_at(i) : 0; unlock(&mtx); return r; }
void q_cancel_renew(void) { if (started != 1) return; lock(&mtx); for (int i = 0; i < Q_MAX; i++) if (slot[i].renew[0]) cancel_at(i); unlock(&mtx); }
void q_cancel_all(void) { if (started != 1) return; lock(&mtx); for (int i = 0; i < Q_MAX; i++) cancel_at(i); unlock(&mtx); }
int q_state(const char *id, int *pct) {
    if (started != 1) return Q_NONE;
    lock(&mtx); int i = find(id), r = i >= 0 && !(slot[i].stop && active(slot[i].state)) ? slot[i].state : Q_NONE; if (pct) *pct = r ? slot[i].pct : 0; unlock(&mtx);
    return r;
}
void q_reason(const char *id, char *out, size_t n) {
    out[0] = 0; if (started != 1) return;
    lock(&mtx); int i = find(id); if (i >= 0 && slot[i].state == Q_FAILED) snprintf(out, n, "%s", slot[i].msg); unlock(&mtx);
}
int q_pending(void) {
    if (started != 1) return 0;
    lock(&mtx); int n = 0; for (int i = 0; i < Q_MAX; i++) n += active(slot[i].state) && !slot[i].stop; unlock(&mtx);
    return n;
}
int q_summary(char *out, size_t n) {
    int left = q_pending(); out[0] = 0;
    if (!left) return 0;
    lock(&mtx);
    int a = oldest(Q_ADDING), d = oldest(Q_DOWNLOADING); size_t k = 0;
    k += (size_t)snprintf(out, n, "Queue: %d song%s to go", left, left == 1 ? "" : "s");
    if (a >= 0 && k < n) k += (size_t)snprintf(out + k, n - k, "  -  %s %.40s %d%%", slot[a].renew[0] ? "Updating" : "Adding", slot[a].w.name, slot[a].pct);
    if (d >= 0 && k < n) snprintf(out + k, n - k, "  -  Downloading %.40s %d%%", slot[d].w.name, slot[d].pct);
    unlock(&mtx);
    return 1;
}
int q_take_finished(QItem *o) {
    if (started != 1) return 0;
    int r = 0;
    lock(&mtx);
    for (int i = 0; i < Q_MAX && !r; i++) if ((slot[i].state == Q_DONE || slot[i].state == Q_FAILED) && !slot[i].reported) {
        slot[i].reported = 1; r = 1; o->state = slot[i].state; o->pct = 100; o->renew = slot[i].renew[0] != 0;
        snprintf(o->id, sizeof o->id, "%s", slot[i].w.id); snprintf(o->name, sizeof o->name, "%s", slot[i].w.name); snprintf(o->msg, sizeof o->msg, "%s", slot[i].msg);
    }
    unlock(&mtx);
    return r;
}
