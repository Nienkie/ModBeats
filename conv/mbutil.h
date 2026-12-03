#pragma once
#include <stddef.h>
#include <stdint.h>
uint32_t mb_crc32(uint32_t crc, const uint8_t *p, size_t n);
void mb_sha1(const uint8_t *p, size_t n, uint8_t out[20]);
typedef struct { uint32_t h[5]; uint64_t len; uint8_t b[64]; size_t n; } MbSha1;
void mb_sha1_init(MbSha1 *s); void mb_sha1_add(MbSha1 *s, const void *p, size_t n); void mb_sha1_end(MbSha1 *s, uint8_t out[20]);
typedef struct { uint32_t h[8]; uint64_t len; uint8_t b[64]; size_t n; } MbSha256;
void mb_sha256_init(MbSha256 *s); void mb_sha256_add(MbSha256 *s, const void *p, size_t n); void mb_sha256_end(MbSha256 *s, uint8_t out[32]);
void mb_sha256(const uint8_t *p, size_t n, uint8_t out[32]);
void mb_hex(const uint8_t *p, size_t n, char *out); /* out gets 2n+1 bytes */
uint64_t mb_fnv(const uint8_t *p, size_t n);
/* gzip with stored deflate blocks (always valid, mtime 0) */
uint8_t *mb_gzip(const uint8_t *p, size_t n, size_t *outlen);
/* Inflate raw deflate (zip) data to exactly 'cap' bytes. Returns 0 on success. */
int mb_inflate_raw(const uint8_t *in, size_t len, uint8_t *out, size_t cap);
