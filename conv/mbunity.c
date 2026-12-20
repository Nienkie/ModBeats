#include "mbunity.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "third_party/LzmaDec.h"

void b_put(Buf *b, const void *d, size_t n){
    if(b->n + n > b->cap){ size_t c = b->cap ? b->cap : 256; while(c < b->n + n) c *= 2; b->p = realloc(b->p, c); b->cap = c; }
    if(d) memcpy(b->p + b->n, d, n); else memset(b->p + b->n, 0, n);
    b->n += n;
}
void b_u8(Buf *b, int v){ uint8_t c = (uint8_t)v; b_put(b, &c, 1); }
void b_u16(Buf *b, unsigned v){ uint8_t c[2] = {v, v >> 8}; b_put(b, c, 2); }
void b_u32(Buf *b, uint32_t v){ uint8_t c[4] = {v, v >> 8, v >> 16, v >> 24}; b_put(b, c, 4); }
void b_u64(Buf *b, uint64_t v){ b_u32(b, (uint32_t)v); b_u32(b, (uint32_t)(v >> 32)); }
void b_be32(Buf *b, uint32_t v){ uint8_t c[4] = {v >> 24, v >> 16, v >> 8, v}; b_put(b, c, 4); }
void b_be64(Buf *b, uint64_t v){ b_be32(b, (uint32_t)(v >> 32)); b_be32(b, (uint32_t)v); }
void b_align(Buf *b, size_t a){ while(b->n % a) b_u8(b, 0); }
void b_str(Buf *b, const void *s, size_t n){ b_u32(b, (uint32_t)n); b_put(b, s, n); b_align(b, 4); }
void b_free(Buf *b){ free(b->p); b->p = NULL; b->n = b->cap = 0; }

static uint32_t rd32be(const uint8_t *p){ return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint64_t rd64be(const uint8_t *p){ return (uint64_t)rd32be(p) << 32 | rd32be(p + 4); }
static uint32_t rd32(const uint8_t *p){ return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p){ return (uint64_t)rd32(p + 4) << 32 | rd32(p); }
static int err_(char *e, size_t n, const char *m){ if(e && n) snprintf(e, n, "%s", m); return -1; }

static int lz4_block(const uint8_t *in, size_t il, uint8_t *out, size_t ol){
    size_t i = 0, o = 0;
    while(i < il){
        unsigned t = in[i++]; size_t lit = t >> 4;
        if(lit == 15){ unsigned s; do { if(i >= il) return -1; s = in[i++]; lit += s; } while(s == 255); }
        if(i + lit > il || o + lit > ol) return -1;
        memcpy(out + o, in + i, lit); i += lit; o += lit;
        if(i >= il) break;
        if(i + 2 > il) return -1;
        size_t off = in[i] | in[i + 1] << 8; i += 2;
        size_t ml = t & 15;
        if(ml == 15){ unsigned s; do { if(i >= il) return -1; s = in[i++]; ml += s; } while(s == 255); }
        ml += 4;
        if(!off || off > o || o + ml > ol) return -1;
        for(size_t k = 0; k < ml; k++, o++) out[o] = out[o - off];
    }
    return o == ol ? 0 : -1;
}
static void *SzAlloc_(ISzAllocPtr p, size_t s){ (void)p; return malloc(s); }
static void SzFree_(ISzAllocPtr p, void *a){ (void)p; free(a); }
static int decompress(int kind, const uint8_t *in, size_t il, uint8_t *out, size_t ol){
    if(kind == 0){ if(il != ol) return -1; memcpy(out, in, il); return 0; }
    if(kind == 2 || kind == 3) return lz4_block(in, il, out, ol);
    if(kind == 1){
        if(il < 5) return -1;
        ISzAlloc a = { SzAlloc_, SzFree_ };
        SizeT dl = ol, sl = il - 5; ELzmaStatus st;
        SRes r = LzmaDecode(out, &dl, in + 5, &sl, in, 5, LZMA_FINISH_ANY, &st, &a);
        return (r == SZ_OK && dl == ol) ? 0 : -1;
    }
    return -1;
}

int unity_load(const uint8_t *d, size_t n, Unity *u, char *err, size_t es){
    memset(u, 0, sizeof *u);
    if(n < 64 || memcmp(d, "UnityFS", 8)) return err_(err, es, "Not a UnityFS bundle.");
    size_t p = 12;
    for(int k = 0; k < 2; k++){ while(p < n && d[p]) p++; p++; }   /* version strings; second is the engine */
    {   const uint8_t *q = d + 12; q += strlen((const char *)q) + 1; snprintf(u->unity_engine, sizeof u->unity_engine, "%s", (const char *)q); }
    if(p + 20 > n) return err_(err, es, "Truncated bundle.");
    uint64_t total = rd64be(d + p); uint32_t csz = rd32be(d + p + 8), usz = rd32be(d + p + 12), flags = rd32be(d + p + 16);
    (void)total; p += 20;
    if(flags & 0x80) return err_(err, es, "Unsupported bundle layout.");
    p = (p + 15) & ~15u;
    if(p + csz > n || usz > (1u << 20)) return err_(err, es, "Bad bundle header.");
    uint8_t *bi = malloc(usz);
    if(decompress(flags & 63, d + p, csz, bi, usz)){ free(bi); return err_(err, es, "Cannot read the bundle table."); }
    p += csz;
    if(flags & 0x200) p = (p + 15) & ~15u;
    size_t o = 16; uint32_t nb = rd32be(bi + o); o += 4;
    typedef struct { uint32_t u, c; uint16_t f; } Blk;
    Blk *blk = calloc(nb ? nb : 1, sizeof *blk); uint64_t all = 0;
    for(uint32_t i = 0; i < nb; i++){ blk[i].u = rd32be(bi + o); blk[i].c = rd32be(bi + o + 4); blk[i].f = bi[o + 8] << 8 | bi[o + 9]; o += 10; all += blk[i].u; }
    uint32_t nn = rd32be(bi + o); o += 4;
    uint64_t noff[8], nsz[8]; char nname[8][96]; uint32_t nfl[8];
    if(nn > 8){ free(bi); free(blk); return err_(err, es, "Unexpected bundle layout."); }
    for(uint32_t i = 0; i < nn; i++){
        noff[i] = rd64be(bi + o); nsz[i] = rd64be(bi + o + 8); nfl[i] = rd32be(bi + o + 16); o += 20;
        snprintf(nname[i], 96, "%s", (const char *)bi + o); o += strlen((const char *)bi + o) + 1;
    }
    free(bi);
    if(all > 400u * 1024 * 1024){ free(blk); return err_(err, es, "Bundle is too large."); }
    uint8_t *data = malloc(all ? all : 1); size_t w = 0;
    if(!data){ free(blk); return err_(err, es, "Out of memory."); }
    for(uint32_t i = 0; i < nb; i++){
        if(p + blk[i].c > n || decompress(blk[i].f & 63, d + p, blk[i].c, data + w, blk[i].u)){ free(data); free(blk); return err_(err, es, "Cannot unpack the bundle."); }
        p += blk[i].c; w += blk[i].u;
    }
    free(blk);
    int si = -1, ri = -1;
    for(uint32_t i = 0; i < nn; i++){ if(nfl[i] & 4) si = (int)i; else if(strstr(nname[i], ".resource")) ri = (int)i; }
    if(si < 0 || ri < 0 || noff[si] + nsz[si] > all || noff[ri] + nsz[ri] > all){ free(data); return err_(err, es, "Template layout not supported."); }
    snprintf(u->cab, sizeof u->cab, "%s", nname[si]);
    u->raw = data;
    u->res = data + noff[ri]; u->reslen = nsz[ri];
    const uint8_t *sf = data + noff[si]; size_t sl = nsz[si];
    if(sl < 64 || rd32be(sf + 8) != 22) return err_(err, es, "Unsupported serialized file version.");
    memcpy(u->hdr_endian, sf + 16, 4);
    if(sf[16] != 0) return err_(err, es, "Unsupported byte order.");
    uint32_t msz = rd32be(sf + 20); uint64_t doff = rd64be(sf + 32);
    if(48 + (uint64_t)msz > sl || doff > sl) return err_(err, es, "Bad serialized file.");
    const uint8_t *m = sf + 48; size_t mp = 0;
    #define NEED(k) do { if(mp + (k) > msz) return err_(err, es, "Truncated serialized file."); } while(0)
    while(mp < msz && m[mp]) mp++; mp++;                 /* unity version */
    NEED(4 + 1); mp += 4; if(!m[mp]) return err_(err, es, "Template has no type tree."); mp += 1;
    NEED(4); int nt = (int)rd32(m + mp); mp += 4;
    if(nt < 0 || nt > 4096) return err_(err, es, "Bad type table.");
    u->ntypes = nt; u->type_class = calloc(nt ? nt : 1, 4);
    for(int i = 0; i < nt; i++){
        NEED(4 + 1 + 2); int cls = (int)rd32(m + mp); mp += 4 + 1 + 2; u->type_class[i] = cls;
        if(cls == 114){ NEED(16); mp += 16; }
        NEED(16); mp += 16;
        NEED(8); uint32_t nc = rd32(m + mp), ss = rd32(m + mp + 4); mp += 8;
        if(nc > 100000 || ss > 4000000) return err_(err, es, "Bad type tree.");
        NEED((size_t)nc * 32 + ss); mp += (size_t)nc * 32 + ss;
        NEED(4); uint32_t dc = rd32(m + mp); mp += 4; if(dc > 100000) return err_(err, es, "Bad type tree."); NEED((size_t)dc * 4); mp += (size_t)dc * 4;
    }
    u->head = malloc(mp); memcpy(u->head, m, mp); u->head_len = mp;
    NEED(4); int no = (int)rd32(m + mp); mp += 4;
    if(no < 0 || no > 100000) return err_(err, es, "Bad object table.");
    u->nobj = no; u->obj = calloc(no ? no : 1, sizeof *u->obj);
    for(int i = 0; i < no; i++){
        while(mp % 4) mp++;
        NEED(8 + 8 + 4 + 4);
        u->obj[i].pid = (int64_t)rd64(m + mp); uint64_t bs = rd64(m + mp + 8); uint32_t bz = rd32(m + mp + 16); u->obj[i].type_id = (int)rd32(m + mp + 20); mp += 24;
        if(doff + bs + bz > sl) return err_(err, es, "Object outside the file.");
        u->obj[i].len = bz; u->obj[i].data = malloc(bz ? bz : 1); memcpy(u->obj[i].data, sf + doff + bs, bz);
    }
    u->tail = malloc(msz - mp + 1); memcpy(u->tail, m + mp, msz - mp); u->tail_len = msz - mp;
    return 0;
}
int unity_find_class(const Unity *u, int cls){
    int f = -1;
    for(int i = 0; i < u->nobj; i++) if(u->obj[i].type_id >= 0 && u->obj[i].type_id < u->ntypes && u->type_class[u->obj[i].type_id] == cls){ if(f >= 0) return -1; f = i; }
    return f;
}
UObj *unity_by_pid(Unity *u, int64_t pid){ for(int i = 0; i < u->nobj; i++) if(u->obj[i].pid == pid) return &u->obj[i]; return NULL; }
UObj *unity_add_clone(Unity *u, const UObj *src, int64_t pid){
    int ty = src->type_id; size_t len = src->len; uint8_t *copy = malloc(len ? len : 1); memcpy(copy, src->data, len);
    u->obj = realloc(u->obj, (u->nobj + 1) * sizeof *u->obj);
    UObj *o = &u->obj[u->nobj++]; o->pid = pid; o->type_id = ty; o->len = len; o->data = copy; return o;
}
static int cmpobj(const void *a, const void *b){ int64_t x = ((const UObj *)a)->pid, y = ((const UObj *)b)->pid; return x < y ? -1 : x > y; }

uint8_t *unity_save(Unity *u, const char *cab, const uint8_t *res, size_t reslen, size_t *outlen){
    qsort(u->obj, u->nobj, sizeof *u->obj, cmpobj);
    Buf meta = {0}, data = {0};
    b_put(&meta, u->head, u->head_len);
    b_u32(&meta, (uint32_t)u->nobj);
    for(int i = 0; i < u->nobj; i++){
        b_align(&meta, 4);
        b_u64(&meta, (uint64_t)u->obj[i].pid); b_u64(&meta, data.n); b_u32(&meta, (uint32_t)u->obj[i].len); b_u32(&meta, (uint32_t)u->obj[i].type_id);
        b_put(&data, u->obj[i].data, u->obj[i].len); b_align(&data, 8);
    }
    b_put(&meta, u->tail, u->tail_len);
    size_t doff = 48 + meta.n; doff = (doff + 15) & ~(size_t)15;
    Buf sf = {0};
    b_be32(&sf, 0); b_be32(&sf, 0); b_be32(&sf, 22); b_be32(&sf, 0);
    b_put(&sf, u->hdr_endian, 4);
    b_be32(&sf, (uint32_t)meta.n); b_be64(&sf, doff + data.n); b_be64(&sf, doff); b_be64(&sf, 0);
    b_put(&sf, meta.p, meta.n); while(sf.n < doff) b_u8(&sf, 0);
    b_put(&sf, data.p, data.n);
    b_free(&meta); b_free(&data);
    char rname[128]; snprintf(rname, sizeof rname, "%s.resource", cab);
    size_t nl = strlen(cab) + 1, rl = strlen(rname) + 1;
    Buf bi = {0};
    b_put(&bi, NULL, 16);
    b_be32(&bi, 1); b_be32(&bi, (uint32_t)(sf.n + reslen)); b_be32(&bi, (uint32_t)(sf.n + reslen)); b_u8(&bi, 0); b_u8(&bi, 0x40);
    b_be32(&bi, 2);
    b_be64(&bi, 0); b_be64(&bi, sf.n); b_be32(&bi, 4); b_put(&bi, cab, nl);
    b_be64(&bi, sf.n); b_be64(&bi, reslen); b_be32(&bi, 0); b_put(&bi, rname, rl);
    (void)nl; (void)rl;
    Buf out = {0};
    out.cap = 256 + bi.n + sf.n + reslen; out.p = malloc(out.cap);   /* exact: growing by doubling needs three times the memory */
    if(!out.p){ b_free(&bi); b_free(&sf); return NULL; }
    b_put(&out, "UnityFS", 8); b_be32(&out, 8); b_put(&out, "5.x.x", 6); b_put(&out, u->unity_engine, strlen(u->unity_engine) + 1);
    size_t hdr_after = out.n + 20, bstart = (hdr_after + 15) & ~(size_t)15;
    b_be64(&out, bstart + bi.n + sf.n + reslen); b_be32(&out, (uint32_t)bi.n); b_be32(&out, (uint32_t)bi.n); b_be32(&out, 0x40);
    while(out.n < bstart) b_u8(&out, 0);
    b_put(&out, bi.p, bi.n); b_put(&out, sf.p, sf.n); b_put(&out, res, reslen);
    b_free(&bi); b_free(&sf);
    *outlen = out.n; return out.p;
}
void unity_free(Unity *u){
    for(int i = 0; i < u->nobj; i++) free(u->obj[i].data);
    free(u->obj); free(u->head); free(u->tail); free(u->type_class); free(u->raw); memset(u, 0, sizeof *u);
}
