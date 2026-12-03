#include <stdlib.h>
#include <string.h>
#include "media.h"

/* ---- inflate (RFC 1951) ---- */
typedef struct { const uint8_t *in; size_t len, pos; uint32_t bits; int nbits; int err; } Bits;
typedef struct { uint16_t count[16], symbol[288]; } Huff;
static int getbits(Bits *b, int n) {
    while (b->nbits < n) {
        if (b->pos >= b->len) { b->err = 1; return 0; }
        b->bits |= (uint32_t)b->in[b->pos++] << b->nbits; b->nbits += 8;
    }
    int v = (int)(b->bits & ((1u << n) - 1));
    b->bits >>= n; b->nbits -= n;
    return v;
}
static void huff_build(Huff *h, const uint8_t *lens, int n) {
    uint16_t offs[16];
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[lens[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = offs[i] + h->count[i];
    for (int i = 0; i < n; i++) if (lens[i]) h->symbol[offs[lens[i]]++] = (uint16_t)i;
}
static int huff_decode(Bits *b, const Huff *h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) {
        code |= getbits(b, 1);
        int count = h->count[len];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count; first += count; first <<= 1; code <<= 1;
        if (b->err) return -1;
    }
    return -1;
}
static const uint16_t LBASE[] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
static const uint8_t LEXT[] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
static const uint16_t DBASE[] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
static const uint8_t DEXT[] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
static int codes(Bits *b, uint8_t *out, size_t cap, size_t *o, const Huff *lit, const Huff *dist) {
    for (;;) {
        int s = huff_decode(b, lit);
        if (s < 0 || b->err) return -1;
        if (s < 256) { if (*o >= cap) return -1; out[(*o)++] = (uint8_t)s; }
        else if (s == 256) return 0;
        else {
            s -= 257; if (s >= 29) return -1;
            int len = LBASE[s] + getbits(b, LEXT[s]);
            int d = huff_decode(b, dist); if (d < 0 || d >= 30) return -1;
            size_t back = (size_t)DBASE[d] + (size_t)getbits(b, DEXT[d]);
            if (back > *o || *o + (size_t)len > cap) return -1;
            for (int i = 0; i < len; i++, (*o)++) out[*o] = out[*o - back];
        }
    }
}
/* zlib stream -> out; returns the size, or -1. */
static long inflate_z(const uint8_t *in, size_t len, uint8_t *out, size_t cap) {
    if (len < 2) return -1;
    Bits b = {in + 2, len - 2, 0, 0, 0, 0};
    size_t o = 0; int last;
    do {
        last = getbits(&b, 1);
        int type = getbits(&b, 2);
        if (b.err) return -1;
        if (type == 0) {
            b.bits = 0; b.nbits = 0;
            if (b.pos + 4 > b.len) return -1;
            unsigned n = b.in[b.pos] | b.in[b.pos + 1] << 8;
            b.pos += 4;
            if (b.pos + n > b.len || o + n > cap) return -1;
            memcpy(out + o, b.in + b.pos, n); b.pos += n; o += n;
        } else if (type == 1 || type == 2) {
            static Huff lit, dist; uint8_t lens[320];
            if (type == 1) {
                int i = 0;
                for (; i < 144; i++) lens[i] = 8;
                for (; i < 256; i++) lens[i] = 9;
                for (; i < 280; i++) lens[i] = 7;
                for (; i < 288; i++) lens[i] = 8;
                huff_build(&lit, lens, 288);
                for (i = 0; i < 30; i++) lens[i] = 5;
                huff_build(&dist, lens, 30);
            } else {
                static const uint8_t order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
                int nlen = getbits(&b, 5) + 257, ndist = getbits(&b, 5) + 1, ncode = getbits(&b, 4) + 4;
                if (nlen > 286 || ndist > 30) return -1;
                memset(lens, 0, sizeof lens);
                for (int i = 0; i < ncode; i++) lens[order[i]] = (uint8_t)getbits(&b, 3);
                Huff cl; huff_build(&cl, lens, 19);
                uint8_t all[320]; int i = 0;
                while (i < nlen + ndist) {
                    int s = huff_decode(&b, &cl);
                    if (s < 0 || b.err) return -1;
                    if (s < 16) all[i++] = (uint8_t)s;
                    else {
                        int rep, val = 0;
                        if (s == 16) { if (!i) return -1; val = all[i - 1]; rep = 3 + getbits(&b, 2); }
                        else if (s == 17) rep = 3 + getbits(&b, 3);
                        else rep = 11 + getbits(&b, 7);
                        if (i + rep > nlen + ndist) return -1;
                        while (rep--) all[i++] = (uint8_t)val;
                    }
                }
                huff_build(&lit, all, nlen);
                huff_build(&dist, all + nlen, ndist);
            }
            if (codes(&b, out, cap, &o, &lit, &dist)) return -1;
        } else return -1;
    } while (!last);
    return (long)o;
}

/* ---- PNG ---- */
#define MAX_DIM 1024
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
int png_thumb(const uint8_t *png, size_t len, uint32_t *out, int size) {
    static uint8_t idat[2 << 20], raw[MAX_DIM * (MAX_DIM * 4 + 1)], pal[768];
    static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (len < 33 || memcmp(png, sig, 8)) return -1;
    uint32_t w = 0, h = 0; int depth = 0, type = -1, il = 1;
    size_t n = 0;
    for (size_t p = 8; p + 12 <= len; ) {
        uint32_t cl = be32(png + p); const uint8_t *t = png + p + 4, *d = png + p + 8;
        if (cl > len - p - 12) return -1;
        if (!memcmp(t, "IHDR", 4) && cl == 13) { w = be32(d); h = be32(d + 4); depth = d[8]; type = d[9]; il = d[12]; }
        else if (!memcmp(t, "PLTE", 4) && cl <= 768) memcpy(pal, d, cl);
        else if (!memcmp(t, "IDAT", 4)) { if (n + cl > sizeof idat) return -1; memcpy(idat + n, d, cl); n += cl; }
        else if (!memcmp(t, "IEND", 4)) break;
        p += 12 + cl;
    }
    int bpp = type == 0 ? 1 : type == 2 ? 3 : type == 3 ? 1 : type == 4 ? 2 : type == 6 ? 4 : 0;
    if (!bpp || depth != 8 || il || !w || !h || w > MAX_DIM || h > MAX_DIM) return -1;
    size_t stride = (size_t)w * bpp, need = (stride + 1) * h;
    if (inflate_z(idat, n, raw, sizeof raw) != (long)need) return -1;
    for (uint32_t y = 0; y < h; y++) { /* undo the per-row filters */
        uint8_t *row = raw + y * (stride + 1) + 1, *up = y ? row - (stride + 1) : NULL, f = row[-1];
        for (size_t x = 0; x < stride; x++) {
            int a = x >= (size_t)bpp ? row[x - bpp] : 0, b = up ? up[x] : 0, c = (up && x >= (size_t)bpp) ? up[x - bpp] : 0, v = row[x];
            switch (f) {
            case 1: v += a; break;
            case 2: v += b; break;
            case 3: v += (a + b) / 2; break;
            case 4: { int pa = abs(b - c), pb = abs(a - c), pc = abs(a + b - 2 * c); v += (pa <= pb && pa <= pc) ? a : pb <= pc ? b : c; break; }
            case 0: break;
            default: return -1;
            }
            row[x] = (uint8_t)v;
        }
    }
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++) {
            const uint8_t *s = raw + (size_t)((uint32_t)y * h / (uint32_t)size) * (stride + 1) + 1 + (size_t)((uint32_t)x * w / (uint32_t)size) * bpp;
            unsigned r, g, b;
            if (type == 3) { r = pal[s[0] * 3]; g = pal[s[0] * 3 + 1]; b = pal[s[0] * 3 + 2]; }
            else if (bpp < 3) r = g = b = s[0];
            else { r = s[0]; g = s[1]; b = s[2]; }
            if (type == 6) { unsigned a = s[3]; r = r * a / 255; g = g * a / 255; b = b * a / 255; }
            out[y * size + x] = 0x80000000u | r << 16 | g << 8 | b;
        }
    return 0;
}

/* ---- WAV ---- */
long wav_to_48k(const uint8_t *wav, size_t len, int16_t *out, size_t cap) {
    if (len < 12 || memcmp(wav, "RIFF", 4) || memcmp(wav + 8, "WAVE", 4)) return -1;
    unsigned ch = 0, rate = 0, bits = 0, fmt = 0; const uint8_t *data = NULL; size_t dlen = 0;
    for (size_t p = 12; p + 8 <= len; ) {
        size_t cl = wav[p + 4] | wav[p + 5] << 8 | wav[p + 6] << 16 | (size_t)wav[p + 7] << 24;
        const uint8_t *d = wav + p + 8;
        if (!memcmp(wav + p, "fmt ", 4) && cl >= 16 && p + 8 + 16 <= len) {
            fmt = d[0] | d[1] << 8; ch = d[2] | d[3] << 8; rate = d[4] | d[5] << 8 | d[6] << 16 | (unsigned)d[7] << 24; bits = d[14] | d[15] << 8;
        } else if (!memcmp(wav + p, "data", 4)) {
            data = d; dlen = cl > len - p - 8 ? len - p - 8 : cl; break;
        }
        p += 8 + cl + (cl & 1);
    }
    if (!data || fmt != 1 || bits != 16 || (ch != 1 && ch != 2) || rate < 8000 || rate > 192000) return -1;
    size_t frames = dlen / (2 * ch);
    if (frames < 2) return -1;
    size_t total = (size_t)((unsigned long long)frames * 48000 / rate);
    if (total > cap) total = cap;
    for (size_t i = 0; i < total; i++) {
        unsigned long long pos = (unsigned long long)i * rate * 256 / 48000; /* 8 fractional bits */
        size_t a = (size_t)(pos >> 8), b = a + 1 < frames ? a + 1 : a; int f = (int)(pos & 255);
        for (unsigned c = 0; c < 2; c++) {
            unsigned cc = ch == 2 ? c : 0;
            int s0 = (int16_t)(data[(a * ch + cc) * 2] | data[(a * ch + cc) * 2 + 1] << 8);
            int s1 = (int16_t)(data[(b * ch + cc) * 2] | data[(b * ch + cc) * 2 + 1] << 8);
            out[i * 2 + c] = (int16_t)((s0 * (256 - f) + s1 * f) >> 8);
        }
    }
    return (long)total;
}
