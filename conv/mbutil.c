#include "mbutil.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t ct[256]; static int ctok;
uint32_t mb_crc32(uint32_t c, const uint8_t *p, size_t n){
    if(!ctok){ for(uint32_t i = 0; i < 256; i++){ uint32_t x = i; for(int k = 0; k < 8; k++) x = x & 1 ? 0xEDB88320u ^ (x >> 1) : x >> 1; ct[i] = x; } ctok = 1; }
    c = ~c; while(n--) c = ct[(c ^ *p++) & 255] ^ (c >> 8); return ~c;
}
#define ROL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
static void sha1_block(MbSha1 *s, const uint8_t *p){
    uint32_t w[80], a, b, c, d, e;
    for(int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
    for(int i = 16; i < 80; i++) w[i] = ROL(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4];
    for(int i = 0; i < 80; i++){
        uint32_t f, k;
        if(i < 20){ f = (b & c) | (~b & d); k = 0x5A827999; } else if(i < 40){ f = b ^ c ^ d; k = 0x6ED9EBA1; }
        else if(i < 60){ f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; } else { f = b ^ c ^ d; k = 0xCA62C1D6; }
        uint32_t t = ROL(a, 5) + f + e + k + w[i]; e = d; d = c; c = ROL(b, 30); b = a; a = t;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e;
}
void mb_sha1_init(MbSha1 *s){ s->h[0] = 0x67452301; s->h[1] = 0xEFCDAB89; s->h[2] = 0x98BADCFE; s->h[3] = 0x10325476; s->h[4] = 0xC3D2E1F0; s->len = 0; s->n = 0; }
void mb_sha1_add(MbSha1 *s, const void *v, size_t n){
    const uint8_t *p = v; s->len += n;
    while(n){ size_t t = 64 - s->n; if(t > n) t = n; memcpy(s->b + s->n, p, t); s->n += t; p += t; n -= t; if(s->n == 64){ sha1_block(s, s->b); s->n = 0; } }
}
void mb_sha1_end(MbSha1 *s, uint8_t out[20]){
    uint64_t bits = s->len * 8; uint8_t pad = 0x80; mb_sha1_add(s, &pad, 1); pad = 0;
    while(s->n != 56) mb_sha1_add(s, &pad, 1);
    uint8_t l[8]; for(int i = 0; i < 8; i++) l[i] = (uint8_t)(bits >> (56 - 8 * i));
    mb_sha1_add(s, l, 8);
    for(int i = 0; i < 5; i++){ out[4 * i] = s->h[i] >> 24; out[4 * i + 1] = s->h[i] >> 16; out[4 * i + 2] = s->h[i] >> 8; out[4 * i + 3] = s->h[i]; }
}
void mb_sha1(const uint8_t *p, size_t n, uint8_t out[20]){ MbSha1 s; mb_sha1_init(&s); mb_sha1_add(&s, p, n); mb_sha1_end(&s, out); }

static const uint32_t K[64] = {
0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
/* Rounds written out without moving the state around: about three times as fast as the textbook loop. */
#define SHR_(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
#define RND_(a, b, c, d, e, f, g, h, i) do { \
    uint32_t t = h + (SHR_(e, 6) ^ SHR_(e, 11) ^ SHR_(e, 25)) + (g ^ (e & (f ^ g))) + K[i] + w[(i) & 15]; \
    d += t; h = t + (SHR_(a, 2) ^ SHR_(a, 13) ^ SHR_(a, 22)) + ((a & b) | (c & (a | b))); } while(0)
#define MIX_(i) (w[(i) & 15] += (SHR_(w[((i) + 1) & 15], 7) ^ SHR_(w[((i) + 1) & 15], 18) ^ (w[((i) + 1) & 15] >> 3)) + w[((i) + 9) & 15] + \
    (SHR_(w[((i) + 14) & 15], 17) ^ SHR_(w[((i) + 14) & 15], 19) ^ (w[((i) + 14) & 15] >> 10)))
static void sha256_block(MbSha256 *s, const uint8_t *p){
    uint32_t w[16], a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4], f = s->h[5], g = s->h[6], h = s->h[7];
    for(int i = 0; i < 16; i++){ uint32_t x; memcpy(&x, p + 4 * i, 4); w[i] = __builtin_bswap32(x); }
    for(int i = 0; i < 64; i += 8){
        if(i >= 16) for(int q = 0; q < 8; q++) MIX_(i + q);
        RND_(a, b, c, d, e, f, g, h, i);     RND_(h, a, b, c, d, e, f, g, i + 1); RND_(g, h, a, b, c, d, e, f, i + 2); RND_(f, g, h, a, b, c, d, e, i + 3);
        RND_(e, f, g, h, a, b, c, d, i + 4); RND_(d, e, f, g, h, a, b, c, i + 5); RND_(c, d, e, f, g, h, a, b, i + 6); RND_(b, c, d, e, f, g, h, a, i + 7);
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}
void mb_sha256_init(MbSha256 *s){
    static const uint32_t i[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    memcpy(s->h, i, sizeof i); s->len = 0; s->n = 0;
}
void mb_sha256_add(MbSha256 *s, const void *v, size_t n){
    const uint8_t *p = v; s->len += n;
    while(n){
        if(!s->n && n >= 64){ sha256_block(s, p); p += 64; n -= 64; continue; }
        size_t t = 64 - s->n; if(t > n) t = n; memcpy(s->b + s->n, p, t); s->n += t; p += t; n -= t; if(s->n == 64){ sha256_block(s, s->b); s->n = 0; }
    }
}
void mb_sha256_end(MbSha256 *s, uint8_t out[32]){
    uint64_t bits = s->len * 8; uint8_t pad = 0x80; mb_sha256_add(s, &pad, 1); pad = 0;
    while(s->n != 56) mb_sha256_add(s, &pad, 1);
    uint8_t l[8]; for(int i = 0; i < 8; i++) l[i] = (uint8_t)(bits >> (56 - 8 * i));
    mb_sha256_add(s, l, 8);
    for(int i = 0; i < 8; i++){ out[4 * i] = s->h[i] >> 24; out[4 * i + 1] = s->h[i] >> 16; out[4 * i + 2] = s->h[i] >> 8; out[4 * i + 3] = s->h[i]; }
}
void mb_sha256(const uint8_t *p, size_t n, uint8_t out[32]){ MbSha256 s; mb_sha256_init(&s); mb_sha256_add(&s, p, n); mb_sha256_end(&s, out); }
void mb_hex(const uint8_t *p, size_t n, char *out){ static const char *h = "0123456789abcdef"; for(size_t i = 0; i < n; i++){ out[2 * i] = h[p[i] >> 4]; out[2 * i + 1] = h[p[i] & 15]; } out[2 * n] = 0; }
uint64_t mb_fnv(const uint8_t *p, size_t n){ uint64_t h = 14695981039346656037ULL; for(size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ULL; return h; }

uint8_t *mb_gzip(const uint8_t *p, size_t n, size_t *outlen){
    size_t blocks = n ? (n + 65534) / 65535 : 1;
    uint8_t *o = malloc(10 + n + blocks * 5 + 8), *w = o;
    static const uint8_t h[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 2, 0xff};
    memcpy(w, h, 10); w += 10;
    size_t off = 0;
    do {
        size_t k = n - off > 65535 ? 65535 : n - off; int last = off + k >= n;
        *w++ = last; *w++ = k & 255; *w++ = k >> 8; *w++ = ~k & 255; *w++ = (~k >> 8) & 255;
        memcpy(w, p + off, k); w += k; off += k;
    } while(off < n);
    uint32_t c = mb_crc32(0, p, n);
    for(int i = 0; i < 4; i++) *w++ = c >> (8 * i);
    for(int i = 0; i < 4; i++) *w++ = (uint32_t)n >> (8 * i);
    *outlen = (size_t)(w - o); return o;
}

/* ---- raw inflate ---- */
typedef struct { const uint8_t *in; size_t len, pos; uint32_t bits; int nbits; int err; } Bits;
typedef struct { uint16_t count[16], symbol[288]; } Huff;
static int getbits(Bits *b, int n){
    while(b->nbits < n){ if(b->pos >= b->len){ b->err = 1; return 0; } b->bits |= (uint32_t)b->in[b->pos++] << b->nbits; b->nbits += 8; }
    int v = (int)(b->bits & ((1u << n) - 1)); b->bits >>= n; b->nbits -= n; return v;
}
static void huff_build(Huff *h, const uint8_t *lens, int n){
    uint16_t offs[16]; memset(h->count, 0, sizeof h->count);
    for(int i = 0; i < n; i++) h->count[lens[i]]++;
    h->count[0] = 0; offs[1] = 0;
    for(int i = 1; i < 15; i++) offs[i + 1] = offs[i] + h->count[i];
    for(int i = 0; i < n; i++) if(lens[i]) h->symbol[offs[lens[i]]++] = (uint16_t)i;
}
static int huff_decode(Bits *b, const Huff *h){
    int code = 0, first = 0, index = 0;
    for(int len = 1; len <= 15; len++){
        code |= getbits(b, 1); int count = h->count[len];
        if(code - count < first) return h->symbol[index + (code - first)];
        index += count; first += count; first <<= 1; code <<= 1; if(b->err) return -1;
    }
    return -1;
}
static const uint16_t LBASE[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
static const uint8_t LEXT[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
static const uint16_t DBASE[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
static const uint8_t DEXT[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
static int codes(Bits *b, uint8_t *out, size_t cap, size_t *o, const Huff *lit, const Huff *dist){
    for(;;){
        int s = huff_decode(b, lit); if(s < 0 || b->err) return -1;
        if(s < 256){ if(*o >= cap) return -1; out[(*o)++] = (uint8_t)s; }
        else if(s == 256) return 0;
        else {
            s -= 257; if(s >= 29) return -1;
            int len = LBASE[s] + getbits(b, LEXT[s]); int d = huff_decode(b, dist); if(d < 0 || d >= 30) return -1;
            size_t back = (size_t)DBASE[d] + (size_t)getbits(b, DEXT[d]);
            if(back > *o || *o + (size_t)len > cap) return -1;
            for(int i = 0; i < len; i++, (*o)++) out[*o] = out[*o - back];
        }
    }
}
int mb_inflate_raw(const uint8_t *in, size_t len, uint8_t *out, size_t cap){
    Bits b = {in, len, 0, 0, 0, 0}; size_t o = 0; int last;
    do {
        last = getbits(&b, 1); int type = getbits(&b, 2); if(b.err) return -1;
        if(type == 0){
            b.bits = 0; b.nbits = 0; if(b.pos + 4 > b.len) return -1;
            unsigned n = b.in[b.pos] | b.in[b.pos + 1] << 8; b.pos += 4;
            if(b.pos + n > b.len || o + n > cap) return -1;
            memcpy(out + o, b.in + b.pos, n); b.pos += n; o += n;
        } else if(type == 1 || type == 2){
            static Huff lit, dist; uint8_t lens[320];
            if(type == 1){
                int i = 0; for(; i < 144; i++) lens[i] = 8; for(; i < 256; i++) lens[i] = 9; for(; i < 280; i++) lens[i] = 7; for(; i < 288; i++) lens[i] = 8;
                huff_build(&lit, lens, 288); for(i = 0; i < 30; i++) lens[i] = 5; huff_build(&dist, lens, 30);
            } else {
                static const uint8_t order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
                int nlen = getbits(&b, 5) + 257, ndist = getbits(&b, 5) + 1, ncode = getbits(&b, 4) + 4;
                if(nlen > 286 || ndist > 30) return -1;
                memset(lens, 0, sizeof lens);
                for(int i = 0; i < ncode; i++) lens[order[i]] = (uint8_t)getbits(&b, 3);
                Huff cl; huff_build(&cl, lens, 19); uint8_t all[320]; int i = 0;
                while(i < nlen + ndist){
                    int s = huff_decode(&b, &cl); if(s < 0 || b.err) return -1;
                    if(s < 16) all[i++] = (uint8_t)s;
                    else {
                        int rep, val = 0;
                        if(s == 16){ if(!i) return -1; val = all[i - 1]; rep = 3 + getbits(&b, 2); }
                        else if(s == 17) rep = 3 + getbits(&b, 3); else rep = 11 + getbits(&b, 7);
                        if(i + rep > nlen + ndist) return -1;
                        while(rep--) all[i++] = (uint8_t)val;
                    }
                }
                huff_build(&lit, all, nlen); huff_build(&dist, all + nlen, ndist);
            }
            if(codes(&b, out, cap, &o, &lit, &dist)) return -1;
        } else return -1;
    } while(!last);
    return o == cap ? 0 : -1;
}
