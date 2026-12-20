#include "mbjson.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <errno.h>

/* ---- memory for JSON values ----
   A chart is hundreds of thousands of small blocks. The console's malloc asks the system for ever larger pieces for those and never
   gives them back: after about ten songs 200 MB was gone for good. Here they come from 1 MB chunks that are all returned
   as soon as the last value is freed. Any thread may use this. */
#define CHUNK_ (1u << 20)
typedef struct Chunk_ { struct Chunk_ *next; } Chunk_;
static struct { Chunk_ *chunks; char *at, *end; void *idle[64]; size_t live; char busy; } pool;
static void pool_lock(void){ while(__atomic_test_and_set(&pool.busy, __ATOMIC_ACQUIRE)) { } }
static void pool_unlock(void){ __atomic_clear(&pool.busy, __ATOMIC_RELEASE); }
/* 16-byte steps up to 512, then doubling up to 128 KB; -1 = straight from malloc, which returns blocks that large by itself */
static int class_of(size_t n, size_t *size){
    if(n <= 512){ int c = n ? (int)((n - 1) / 16) : 0; *size = 16 * (size_t)(c + 1); return c; }
    size_t z = 1024; for(int c = 32; z <= 131072; c++, z *= 2) if(n <= z){ *size = z; return c; }
    *size = n; return -1;
}
typedef union { struct { int cls; unsigned magic; } h; uint64_t align; } Head;
void *jalloc(size_t n){
    size_t size; int c = class_of(n, &size); Head *h;
    if(c < 0){ h = malloc(sizeof *h + (size < 262144 ? 262144 : size)); if(!h) return NULL; h->h.cls = -1; return h + 1; }
    pool_lock();
    if(pool.idle[c]){ h = pool.idle[c]; pool.idle[c] = *(void **)(h + 1); }
    else {
        size_t need = sizeof *h + size;
        if((size_t)(pool.end - pool.at) < need){
            Chunk_ *k = malloc(CHUNK_); if(!k){ pool_unlock(); return NULL; }
            k->next = pool.chunks; pool.chunks = k; pool.at = (char *)(k + 1); pool.end = (char *)k + CHUNK_;
        }
        h = (Head *)pool.at; pool.at += need;
    }
    pool.live++; pool_unlock();
    h->h.cls = c; return h + 1;
}
void jrelease(void *p){
    if(!p) return;
    Head *h = (Head *)p - 1; int c = h->h.cls;
    if(c < 0){ free(h); return; }
    Chunk_ *gone = NULL;
    pool_lock();
    *(void **)p = pool.idle[c]; pool.idle[c] = h;
    if(!--pool.live){ gone = pool.chunks; pool.chunks = NULL; pool.at = pool.end = NULL; memset(pool.idle, 0, sizeof pool.idle); }
    pool_unlock();
    while(gone){ Chunk_ *k = gone->next; free(gone); gone = k; }
}
static void *jgrow(void *p, size_t was, size_t n){
    size_t size; if(p && ((Head *)p - 1)->h.cls >= 0 && class_of(n, &size) == ((Head *)p - 1)->h.cls) return p;
    void *q = jalloc(n); if(q && p) memcpy(q, p, was < n ? was : n);
    if(q) jrelease(p);
    return q;
}
static char *jcopy(const char *s, size_t n){ char *d = jalloc(n + 1); memcpy(d, s, n); d[n] = 0; return d; }
JV *jnew(JType t){ JV *v = jalloc(sizeof *v); if(v) memset(v, 0, sizeof *v); if(v) v->t = t; return v; }
JV *jint(int64_t i){ JV *v = jnew(J_INT); v->i = i; return v; }
JV *jfloat(double f){ JV *v = jnew(J_FLOAT); v->f = f; return v; }
JV *jbool(int b){ JV *v = jnew(J_BOOL); v->i = b ? 1 : 0; return v; }
JV *jstr(const char *s){ JV *v = jnew(J_STR); v->slen = strlen(s); v->s = jcopy(s, v->slen); return v; }
JV *jarr(void){ return jnew(J_ARR); }
JV *jobj(void){ return jnew(J_OBJ); }
static void grow(JV *a){
    if(a->n < a->cap) return;
    size_t was = a->cap; a->cap = was ? was * 2 : 8;
    a->v = jgrow(a->v, was * sizeof *a->v, a->cap * sizeof *a->v);
    if(a->t == J_OBJ) a->k = jgrow(a->k, was * sizeof *a->k, a->cap * sizeof *a->k);
}
void jpush(JV *a, JV *item){ grow(a); a->v[a->n++] = item; }
JV *jget(const JV *o, const char *key){
    if(!o || o->t != J_OBJ) return NULL;
    for(size_t i = 0; i < o->n; i++) if(!strcmp(o->k[i], key)) return o->v[i];
    return NULL;
}
void jset(JV *o, const char *key, JV *val){
    for(size_t i = 0; i < o->n; i++) if(!strcmp(o->k[i], key)){ jfree(o->v[i]); o->v[i] = val; return; }
    grow(o); o->k[o->n] = jcopy(key, strlen(key)); o->v[o->n++] = val;
}
void jfree(JV *v){
    if(!v) return;
    for(size_t i = 0; i < v->n; i++){ jfree(v->v[i]); if(v->t == J_OBJ) jrelease(v->k[i]); }
    jrelease(v->v); jrelease(v->k); jrelease(v->s); jrelease(v);
}
JV *jdup(const JV *s){
    JV *d = jnew(s->t); d->i = s->i; d->f = s->f;
    if(s->s){ d->slen = s->slen; d->s = jcopy(s->s, s->slen); }
    for(size_t i = 0; i < s->n; i++){
        JV *c = jdup(s->v[i]);
        if(s->t == J_OBJ) jset(d, s->k[i], c); else jpush(d, c);
    }
    return d;
}
int jis_num(const JV *v){ return v && (v->t == J_INT || v->t == J_FLOAT); }
double jnum(const JV *v){ return v->t == J_INT ? (double)v->i : v->f; }
int jequal(const JV *a, const JV *b){
    if(a->t != b->t){
        if(jis_num(a) && jis_num(b)) return jnum(a) == jnum(b);
        return 0;
    }
    switch(a->t){
    case J_NULL: return 1;
    case J_BOOL: case J_INT: return a->i == b->i;
    case J_FLOAT: return a->f == b->f;
    case J_STR: return a->slen == b->slen && !memcmp(a->s, b->s, a->slen);
    case J_ARR:
        if(a->n != b->n) return 0;
        for(size_t i = 0; i < a->n; i++) if(!jequal(a->v[i], b->v[i])) return 0;
        return 1;
    case J_OBJ:
        if(a->n != b->n) return 0;
        for(size_t i = 0; i < a->n; i++){ JV *o = jget(b, a->k[i]); if(!o || !jequal(a->v[i], o)) return 0; }
        return 1;
    }
    return 0;
}

/* ---------- parser ---------- */
typedef struct { const char *p, *e; char *err; size_t errsz; int depth, chart; } P;
static void fail(P *p, const char *m){ if(p->err && !p->err[0]) snprintf(p->err, p->errsz, "%s", m); }
static void ws(P *p){ while(p->p < p->e && (*p->p == ' ' || *p->p == '\t' || *p->p == '\n' || *p->p == '\r')) p->p++; }
static int hex4(const char *s){
    int v = 0;
    for(int i = 0; i < 4; i++){
        char c = s[i]; v <<= 4;
        if(c >= '0' && c <= '9') v |= c - '0'; else if(c >= 'a' && c <= 'f') v |= c - 'a' + 10; else if(c >= 'A' && c <= 'F') v |= c - 'A' + 10; else return -1;
    }
    return v;
}
static void put8(char **b, size_t *n, size_t *c, int ch){
    if(*n + 1 >= *c){ size_t was = *c; *c = was ? was * 2 : 32; *b = jgrow(*b, was, *c); }
    (*b)[(*n)++] = (char)ch;
}
static void putu(char **b, size_t *n, size_t *c, uint32_t u){
    if(u < 0x80) put8(b, n, c, u);
    else if(u < 0x800){ put8(b, n, c, 0xC0 | (u >> 6)); put8(b, n, c, 0x80 | (u & 63)); }
    else if(u < 0x10000){ put8(b, n, c, 0xE0 | (u >> 12)); put8(b, n, c, 0x80 | ((u >> 6) & 63)); put8(b, n, c, 0x80 | (u & 63)); }
    else { put8(b, n, c, 0xF0 | (u >> 18)); put8(b, n, c, 0x80 | ((u >> 12) & 63)); put8(b, n, c, 0x80 | ((u >> 6) & 63)); put8(b, n, c, 0x80 | (u & 63)); }
}
static char *pstring(P *p, size_t *outlen){
    p->p++; /* opening quote */
    char *b = NULL; size_t n = 0, c = 0;
    for(;;){
        if(p->p >= p->e){ fail(p, "unterminated string"); jrelease(b); return NULL; }
        unsigned char ch = (unsigned char)*p->p++;
        if(ch == '"') break;
        if(ch < 0x20){ fail(p, "control character in string"); jrelease(b); return NULL; }
        if(ch != '\\'){ put8(&b, &n, &c, ch); continue; }
        if(p->p >= p->e){ fail(p, "bad escape"); jrelease(b); return NULL; }
        ch = (unsigned char)*p->p++;
        switch(ch){
        case '"': case '\\': case '/': put8(&b, &n, &c, ch); break;
        case 'b': put8(&b, &n, &c, 8); break; case 'f': put8(&b, &n, &c, 12); break;
        case 'n': put8(&b, &n, &c, 10); break; case 'r': put8(&b, &n, &c, 13); break; case 't': put8(&b, &n, &c, 9); break;
        case 'u': {
            if(p->e - p->p < 4){ fail(p, "bad unicode escape"); jrelease(b); return NULL; }
            int u = hex4(p->p); p->p += 4;
            if(u < 0){ fail(p, "bad unicode escape"); jrelease(b); return NULL; }
            if(u >= 0xD800 && u < 0xDC00 && p->e - p->p >= 6 && p->p[0] == '\\' && p->p[1] == 'u'){
                int lo = hex4(p->p + 2);
                if(lo >= 0xDC00 && lo < 0xE000){ u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00); p->p += 6; }
            }
            putu(&b, &n, &c, (uint32_t)u); break; }
        default: fail(p, "bad escape"); jrelease(b); return NULL;
        }
    }
    if(!b){ b = jalloc(1); }
    b[n] = 0; if(outlen) *outlen = n; return b;
}
static JV *pvalue(P *p);
/* Mod data that is only looked at for "is it there": scripted maps hold hundreds of megabytes of it once parsed. */
static int bulky(const char *k){
    static const char *const no[] = {"customEvents","_customEvents","pointDefinitions","_pointDefinitions","environment","_environment","materials","_materials",
        "fakeColorNotes","fakeBombNotes","fakeObstacles","fakeBurstSliders","animation","_animation","bookmarks","_bookmarks", NULL};
    for(int i = 0; no[i]; i++) if(!strcmp(no[i], k)) return 1;
    return 0;
}
static JV *pskip(P *p){
    ws(p);
    if(p->p >= p->e || (*p->p != '{' && *p->p != '[')) return pvalue(p);
    for(int depth = 0; p->p < p->e; ){
        char c = *p->p++;
        if(c == '"'){ while(p->p < p->e && *p->p != '"') p->p += *p->p == '\\' && p->p + 1 < p->e ? 2 : 1; if(p->p < p->e) p->p++; }
        else if(c == '{' || c == '[') depth++;
        else if((c == '}' || c == ']') && --depth == 0) return jnew(J_NULL);
    }
    fail(p, "unexpected end"); return NULL;
}
static JV *pnumber(P *p){
    const char *s = p->p; int isf = 0;
    if(p->p < p->e && *p->p == '-') p->p++;
    if(p->p >= p->e || !(*p->p >= '0' && *p->p <= '9')){ fail(p, "bad number"); return NULL; }
    if(*p->p == '0' && p->p + 1 < p->e && p->p[1] >= '0' && p->p[1] <= '9'){ fail(p, "bad number"); return NULL; }
    while(p->p < p->e && *p->p >= '0' && *p->p <= '9') p->p++;
    if(p->p < p->e && *p->p == '.'){ isf = 1; p->p++; if(p->p >= p->e || !(*p->p >= '0' && *p->p <= '9')){ fail(p, "bad number"); return NULL; } while(p->p < p->e && *p->p >= '0' && *p->p <= '9') p->p++; }
    if(p->p < p->e && (*p->p == 'e' || *p->p == 'E')){ isf = 1; p->p++; if(p->p < p->e && (*p->p == '+' || *p->p == '-')) p->p++; if(p->p >= p->e || !(*p->p >= '0' && *p->p <= '9')){ fail(p, "bad number"); return NULL; } while(p->p < p->e && *p->p >= '0' && *p->p <= '9') p->p++; }
    char tmp[64]; size_t l = (size_t)(p->p - s);
    if(l >= sizeof tmp){ fail(p, "number too long"); return NULL; }
    memcpy(tmp, s, l); tmp[l] = 0;
    if(!isf){
        errno = 0; char *end; long long v = strtoll(tmp, &end, 10);
        if(errno == 0) return jint(v);
        return jfloat(strtod(tmp, NULL)); /* out of int64 range */
    }
    return jfloat(strtod(tmp, NULL));
}
static int kw(P *p, const char *w){ size_t l = strlen(w); if((size_t)(p->e - p->p) >= l && !memcmp(p->p, w, l)){ p->p += l; return 1; } return 0; }
static JV *pvalue(P *p){
    ws(p);
    if(p->p >= p->e){ fail(p, "unexpected end"); return NULL; }
    if(++p->depth > 64){ fail(p, "nesting too deep"); return NULL; }
    JV *r = NULL; char c = *p->p;
    if(c == '{'){
        p->p++; r = jobj(); ws(p);
        if(p->p < p->e && *p->p == '}'){ p->p++; }
        else for(;;){
            ws(p);
            if(p->p >= p->e || *p->p != '"'){ fail(p, "expected key"); jfree(r); r = NULL; break; }
            char *k = pstring(p, NULL); if(!k){ jfree(r); r = NULL; break; }
            ws(p);
            if(p->p >= p->e || *p->p != ':'){ fail(p, "expected ':'"); jrelease(k); jfree(r); r = NULL; break; }
            p->p++;
            JV *v = p->chart && bulky(k) ? pskip(p) : pvalue(p); if(!v){ jrelease(k); jfree(r); r = NULL; break; }
            jset(r, k, v); jrelease(k); ws(p);
            if(p->p < p->e && *p->p == ','){ p->p++; continue; }
            if(p->p < p->e && *p->p == '}'){ p->p++; break; }
            fail(p, "expected ',' or '}'"); jfree(r); r = NULL; break;
        }
    } else if(c == '['){
        p->p++; r = jarr(); ws(p);
        if(p->p < p->e && *p->p == ']'){ p->p++; }
        else for(;;){
            JV *v = pvalue(p); if(!v){ jfree(r); r = NULL; break; }
            jpush(r, v); ws(p);
            if(p->p < p->e && *p->p == ','){ p->p++; continue; }
            if(p->p < p->e && *p->p == ']'){ p->p++; break; }
            fail(p, "expected ',' or ']'"); jfree(r); r = NULL; break;
        }
    } else if(c == '"'){
        size_t l; char *s = pstring(p, &l); if(s){ r = jnew(J_STR); r->s = s; r->slen = l; }
    } else if(c == '-' || (c >= '0' && c <= '9')) r = pnumber(p);
    else if(kw(p, "true")) r = jbool(1);
    else if(kw(p, "false")) r = jbool(0);
    else if(kw(p, "null")) r = jnew(J_NULL);
    else fail(p, "unexpected character");
    p->depth--;
    return r;
}
static JV *parse_(const char *text, size_t len, char *err, size_t errsz, int chart);
JV *jparse(const char *text, size_t len, char *err, size_t errsz){ return parse_(text, len, err, errsz, 0); }
JV *jparse_chart(const char *text, size_t len, char *err, size_t errsz){ return parse_(text, len, err, errsz, 1); }
static JV *parse_(const char *text, size_t len, char *err, size_t errsz, int chart){
    if(err && errsz) err[0] = 0;
    if(len >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)){ text += 3; len -= 3; }
    P p = { text, text + len, err, errsz, 0, chart };
    JV *v = pvalue(&p);
    if(!v) return NULL;
    ws(&p);
    if(p.p != p.e){ fail(&p, "trailing data"); jfree(v); return NULL; }
    return v;
}

/* ---------- canonical writer ---------- */
typedef struct { char *b; size_t n, c; } B;
static void bput(B *b, const char *s, size_t l){ if(b->n + l + 1 > b->c){ b->c = (b->n + l + 1) * 2; b->b = realloc(b->b, b->c); } memcpy(b->b + b->n, s, l); b->n += l; b->b[b->n] = 0; }
static void bc(B *b, char c){ bput(b, &c, 1); }
static void dump_str(B *b, const char *s, size_t l){
    bc(b, '"');
    for(size_t i = 0; i < l;){
        unsigned char c = (unsigned char)s[i];
        if(c == '"') { bput(b, "\\\"", 2); i++; }
        else if(c == '\\'){ bput(b, "\\\\", 2); i++; }
        else if(c == '\n'){ bput(b, "\\n", 2); i++; }
        else if(c == '\r'){ bput(b, "\\r", 2); i++; }
        else if(c == '\t'){ bput(b, "\\t", 2); i++; }
        else if(c == '\b'){ bput(b, "\\b", 2); i++; }
        else if(c == '\f'){ bput(b, "\\f", 2); i++; }
        else if(c < 0x20 || c == 0x7f && 0){ char t[8]; snprintf(t, sizeof t, "\\u%04x", c); bput(b, t, 6); i++; }
        else if(c < 0x80){ bc(b, (char)c); i++; }
        else {
            uint32_t u; int n;
            if((c & 0xE0) == 0xC0){ u = c & 0x1F; n = 1; } else if((c & 0xF0) == 0xE0){ u = c & 0x0F; n = 2; } else if((c & 0xF8) == 0xF0){ u = c & 7; n = 3; } else { u = 0xFFFD; n = 0; }
            for(int k = 0; k < n && i + 1 + k < l; k++) u = (u << 6) | ((unsigned char)s[i + 1 + k] & 63);
            i += 1 + n;
            char t[16];
            if(u >= 0x10000){ u -= 0x10000; snprintf(t, sizeof t, "\\u%04x\\u%04x", 0xD800 + (u >> 10), 0xDC00 + (u & 0x3FF)); bput(b, t, 12); }
            else { snprintf(t, sizeof t, "\\u%04x", u); bput(b, t, 6); }
        }
    }
    bc(b, '"');
}
/* Python repr(float) */
static void dump_float(B *b, double f){
    char buf[40]; int prec;
    if(f == 0){ bput(b, signbit(f) ? "-0.0" : "0.0", signbit(f) ? 4 : 3); return; }
    for(prec = 0; prec < 17; prec++){ snprintf(buf, sizeof buf, "%.*e", prec, f); if(strtod(buf, NULL) == f) break; }
    /* buf: [-]d.ddde[+-]XX */
    char digits[24]; int nd = 0, neg = 0; char *p = buf;
    if(*p == '-'){ neg = 1; p++; }
    for(; *p && *p != 'e'; p++) if(*p >= '0' && *p <= '9') digits[nd++] = *p;
    int exp10 = atoi(p + 1);
    while(nd > 1 && digits[nd - 1] == '0') nd--;
    char out[64]; int o = 0;
    if(neg) out[o++] = '-';
    if(exp10 >= -4 && exp10 < 16){
        if(exp10 >= 0){
            for(int i = 0; i <= exp10; i++) out[o++] = i < nd ? digits[i] : '0';
            out[o++] = '.';
            if(nd > exp10 + 1) for(int i = exp10 + 1; i < nd; i++) out[o++] = digits[i]; else out[o++] = '0';
        } else {
            out[o++] = '0'; out[o++] = '.';
            for(int i = 0; i < -exp10 - 1; i++) out[o++] = '0';
            for(int i = 0; i < nd; i++) out[o++] = digits[i];
        }
    } else {
        out[o++] = digits[0];
        if(nd > 1){ out[o++] = '.'; for(int i = 1; i < nd; i++) out[o++] = digits[i]; }
        o += snprintf(out + o, 16, "e%c%02d", exp10 < 0 ? '-' : '+', abs(exp10));
    }
    bput(b, out, o);
}
static int keycmp(const void *a, const void *b){ return strcmp(*(char *const *)a, *(char *const *)b); }
static void dump(B *b, const JV *v){
    switch(v->t){
    case J_NULL: bput(b, "null", 4); break;
    case J_BOOL: if(v->i) bput(b, "true", 4); else bput(b, "false", 5); break;
    case J_INT: { char t[32]; int l = snprintf(t, sizeof t, "%lld", (long long)v->i); bput(b, t, l); break; }
    case J_FLOAT: dump_float(b, v->f); break;
    case J_STR: dump_str(b, v->s, v->slen); break;
    case J_ARR: bc(b, '['); for(size_t i = 0; i < v->n; i++){ if(i) bc(b, ','); dump(b, v->v[i]); } bc(b, ']'); break;
    case J_OBJ: {
        char **keys = malloc((v->n ? v->n : 1) * sizeof *keys);
        for(size_t i = 0; i < v->n; i++) keys[i] = v->k[i];
        qsort(keys, v->n, sizeof *keys, keycmp);
        bc(b, '{');
        for(size_t i = 0; i < v->n; i++){ if(i) bc(b, ','); dump_str(b, keys[i], strlen(keys[i])); bc(b, ':'); dump(b, jget(v, keys[i])); }
        bc(b, '}'); free(keys); break; }
    }
}
char *jdump(const JV *v, size_t *len){ B b = {0}; bput(&b, "", 0); dump(&b, v); if(len) *len = b.n; return b.b; }
