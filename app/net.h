#pragma once
#include <stddef.h>
#include <stdint.h>
/* Minimal HTTPS GET. The sink receives the body piece by piece and returns 0 to continue, nonzero to stop. */
typedef int (*NetSink)(void *user, const uint8_t *data, size_t n);
typedef void (*NetProgress)(void *user, long got, long total); /* total < 0 = unknown */
/* Returns 0 on success; otherwise err holds a short user-facing reason. */
int mb_net_get(const char *url, NetSink sink, void *user, NetProgress prog, void *puser, char *err, size_t es);
/* Call once, before a second thread uses the network. */
void mb_net_lock_init(void);
extern int mb_net_fast; /* set around quick checks */
/* The calling thread gets its own connection, so a long download does not hold up searches and covers. One thread only. */
void mb_net_background(void);
