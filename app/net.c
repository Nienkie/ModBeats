/* PS4 HTTPS download on top of libSceNet / libSceSsl / libSceHttp. */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <orbis/Http.h>
#include <orbis/Ssl.h>
#include <orbis/Net.h>
#include <orbis/Sysmodule.h>
#include <orbis/libkernel.h>
#include "net.h"

int mb_net_fast;   /* 1 = short time-outs (the startup update check must not hold the app up) */
static int net_pool = -1, ssl_ctx = -1, http_ctx = -1, net_failed;

static int32_t accept_any(int32_t ssl, uint32_t verify_err, void *const certs[], int32_t n, void *arg) {
    (void)ssl; (void)verify_err; (void)certs; (void)n; (void)arg;
    return 0; /* SCE_OK: carry on */
}
static int net_start(char *err, size_t es) {
    if (http_ctx >= 0) return 0;
    if (net_failed) { snprintf(err, es, "The network could not be started."); return -1; }
    if (sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_NET) < 0 ||
        sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_HTTP) < 0 ||
        sceSysmoduleLoadModuleInternal(ORBIS_SYSMODULE_INTERNAL_SSL) < 0) goto fail;
    sceNetInit();
    net_pool = sceNetPoolCreate("modbeats", 128 * 1024, 0);
    if (net_pool < 0) goto fail;
    ssl_ctx = sceSslInit(1024 * 1024);
    if (ssl_ctx < 0) goto fail;
    http_ctx = sceHttpInit(net_pool, ssl_ctx, 1024 * 1024);
    if (http_ctx < 0) goto fail;
    return 0;
fail:
    net_failed = 1;
    snprintf(err, es, "The network could not be started on this console.");
    return -1;
}

/* *sent = 1 once any body bytes reached the sink (so a retry is not safe). */
static int get_once(int lane, const char *url, int verify, NetSink sink, void *user, NetProgress prog, void *puser,
                    int *status_out, int *code_out, int *sent) {
    int tpl = -1, conn = -1, req = -1, ret, result = -1;
    *code_out = 0; *status_out = 0;
    tpl = sceHttpCreateTemplate(http_ctx, "ModBeats/1 (PlayStation 4)", ORBIS_HTTP_VERSION_1_1, 1);
    if (tpl < 0) { *code_out = tpl; return -1; }
    ((int (*)(int, int))sceHttpSetAutoRedirect)(tpl, 1);
    sceHttpSetConnectTimeOut(tpl, (mb_net_fast ? 5u : 15u) * 1000000u);
    sceHttpSetResolveTimeOut(tpl, (mb_net_fast ? 4u : 10u) * 1000000u);
    sceHttpSetSendTimeOut(tpl, 20u * 1000000u);
    ((int (*)(int, unsigned))sceHttpSetRecvTimeOut)(tpl, 30u * 1000000u);
    if (!verify) {
        sceHttpsDisableOption(tpl, 0x01 | 0x04 | 0x08 | 0x10 | 0x20); /* server / name / dates / known CA checks */
        sceHttpsSetSslCallback(tpl, accept_any, NULL);
    }
    conn = sceHttpCreateConnectionWithURL(tpl, url, 1);
    if (conn < 0) { *code_out = conn; goto done; }
    req = sceHttpCreateRequestWithURL(conn, ORBIS_METHOD_GET, url, 0);
    if (req < 0) { *code_out = req; goto done; }
    ret = sceHttpSendRequest(req, NULL, 0);
    if (ret < 0) { *code_out = ret; goto done; }
    int32_t status = 0;
    ret = sceHttpGetStatusCode(req, &status);
    if (ret < 0) { *code_out = ret; goto done; }
    *status_out = status;
    if (status != 200) goto done;
    int32_t ctype = 0; size_t clen = 0; long total = -1;
    if (sceHttpGetResponseContentLength(req, &ctype, &clen) >= 0 && ctype == ORBIS_HTTP_CONTENTLEN_EXIST) total = (long)clen;
    static uint8_t bufs[2][64 * 1024]; uint8_t *buf = bufs[lane];
    long got = 0;
    for (;;) {
        int32_t k = sceHttpReadData(req, buf, sizeof bufs[0]);
        if (k < 0) { *code_out = k; goto done; }
        if (k == 0) { result = 0; break; }
        *sent = 1;
        if (sink(user, buf, (size_t)k)) { *code_out = 0x7fffffff; break; }
        got += k;
        if (prog) prog(puser, got, total);
    }
done:
    if (req >= 0) sceHttpDeleteRequest(req);
    if (conn >= 0) sceHttpDeleteConnection(conn);
    if (tpl >= 0) sceHttpDeleteTemplate(tpl);
    return result;
}

/* One request at a time per connection: 0 = searches, covers and details, 1 = the download queue. */
static OrbisPthreadMutex net_lock[2], start_lock; static int net_lock_ready; static OrbisPthread back; static int have_back;
void mb_net_lock_init(void) {
    if (net_lock_ready) return;
    for (int i = 0; i < 2; i++) scePthreadMutexInit(&net_lock[i], NULL, "mbnet");
    scePthreadMutexInit(&start_lock, NULL, "mbnetup"); net_lock_ready = 1;
}
/* the SDK header declares scePthreadSelf without its return value */
extern OrbisPthread self_(void) __asm__("scePthreadSelf");
void mb_net_background(void) { back = self_(); have_back = 1; }
static int net_get_locked(int lane, const char *url, NetSink sink, void *user, NetProgress prog, void *puser, char *err, size_t es);
int mb_net_get(const char *url, NetSink sink, void *user, NetProgress prog, void *puser, char *err, size_t es) {
    int lane = have_back && self_() == back;
    if (net_lock_ready) scePthreadMutexLock(&net_lock[lane]);
    int r = net_get_locked(lane, url, sink, user, prog, puser, err, es);
    if (net_lock_ready) scePthreadMutexUnlock(&net_lock[lane]);
    return r;
}
static int net_get_locked(int lane, const char *url, NetSink sink, void *user, NetProgress prog, void *puser, char *err, size_t es) {
    if (net_lock_ready) scePthreadMutexLock(&start_lock);
    int up = net_start(err, es);
    if (net_lock_ready) scePthreadMutexUnlock(&start_lock);
    if (up) return -1;
    int status = 0, code = 0, sent = 0;
    if (get_once(lane, url, 1, sink, user, prog, puser, &status, &code, &sent) == 0) return 0;
    if (!status && !sent && code != 0x7fffffff) {
        /* No answer at all: possibly the certificate check. The data is public and checked afterwards, so try once without it. */
        if (get_once(lane, url, 0, sink, user, prog, puser, &status, &code, &sent) == 0) return 0;
    }
    if (code == 0x7fffffff) snprintf(err, es, "The download was stopped.");
    else if (status == 404) snprintf(err, es, "BeatSaver does not have this file (404).");
    else if (status == 429) snprintf(err, es, "BeatSaver says: too many requests. Wait a moment and try again.");
    else if (status) snprintf(err, es, "BeatSaver answered with status %d.", status);
    else snprintf(err, es, "Cannot reach BeatSaver (error 0x%08X). Check that the console is online.", (unsigned)code);
    return -1;
}
