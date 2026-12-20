/* SHA-256 used to verify copied files; the work is done by the converter's version. */
#pragma once
#include "mbutil.h"
typedef MbSha256 Sha;
static inline void sha_init(Sha *s) { mb_sha256_init(s); }
static inline void sha_add(Sha *s, const uint8_t *p, size_t n) { mb_sha256_add(s, p, n); }
static inline void sha_end(Sha *s, char out[65]) { uint8_t h[32]; mb_sha256_end(s, h); mb_hex(h, 32, out); }
