#pragma once
#include "core.h"
#include "web.h"
/* Background queue (Beta): one thread downloads, a second one converts and installs, so the next song is already coming in
   while the previous one is being added. The app stays usable meanwhile. */
#define Q_MAX 64
enum { Q_NONE, Q_WAITING, Q_DOWNLOADING, Q_READY, Q_ADDING, Q_DONE, Q_FAILED };
typedef struct { int state, pct, renew; char id[16], name[96], msg[200]; } QItem;
/* installed is called from the install thread for every song that was added. */
void q_start(const Cfg *cfg, void (*installed)(const WebSong *));
int q_add(const WebSong *w);             /* 1 = queued, 0 = already in the queue, -1 = queue is full */
int q_add_key(const char *key);          /* same, for a BeatSaver key whose details still have to be looked up */
int q_renew(const Song *s);              /* makes an installed song again from BeatSaver; same results as q_add */
int q_renew_state(const Song *s, int *pct);
int q_renewing(void);                    /* how many of those still have to be finished; q_pending counts them too */
void q_cancel_renew(void);
int q_cancel(const char *id);            /* 1 = taken out; 0 = too late or not in the queue */
void q_cancel_all(void);
int q_state(const char *id, int *pct);   /* Q_* of the newest entry of this song; pct may be NULL */
void q_reason(const char *id, char *out, size_t n);   /* why this song failed, "" when it did not */
int q_pending(void);                     /* songs that still have to be finished */
int q_summary(char *out, size_t n);      /* one line about what is going on; 0 = nothing */
int q_take_finished(QItem *out);         /* every finished song is handed out once; 1 = out is filled */
/* Held around everything else that changes songs or uses the converter, so it never runs at the same time as the queue. */
void q_core_lock(void);
void q_core_unlock(void);
