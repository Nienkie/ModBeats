#pragma once
#include <stddef.h>
#include "net.h"
typedef struct { char tag[40], name[100], url[300]; long size; } UpdateInfo;
/* "0.08" > "0.07 alpha"; compares the dotted numbers only. Returns 1 when a is newer than b. */
int mb_version_newer(const char *a, const char *b);
/* repo is "owner/name". Looks through the latest releases (pre-releases too) for the newest one that is newer than `current` and has a .pkg whose name contains `needle`.
   Returns 1 = found (u filled), 0 = up to date, -1 = could not check (err filled). */
int mb_update_check(const char *repo, const char *current, const char *needle, UpdateInfo *u, char *err, size_t es);
/* Downloads the .pkg to dst (dst.part first). 0 or -1 with err. */
int mb_update_download(const UpdateInfo *u, const char *dst, NetProgress prog, void *puser, char *err, size_t es);
extern const char *mb_update_api;   /* overridable for tests */
