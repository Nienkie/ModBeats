#include "mbbundle.h"
#include "mbutil.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t *mb_fsb5_pcm16(const int16_t *pcm, long frames, size_t *outlen){
    size_t data = (size_t)frames * 4; uint8_t *o = calloc(125 + data, 1);
    memcpy(o, "FSB5", 4);
    #define W32(off, v) do { uint32_t x = (v); o[off] = x; o[off + 1] = x >> 8; o[off + 2] = x >> 16; o[off + 3] = x >> 24; } while(0)
    W32(4, 1); W32(8, 1); W32(12, 65); W32(16, 0); W32(20, (uint32_t)data); W32(24, 2); W32(28, 1); W32(32, 0);
    uint64_t sd = 1 | (uint64_t)(8 & 0xF) << 1 | (uint64_t)(1 & 1) << 5 | (uint64_t)((uint64_t)frames & 0x3FFFFFFF) << 34;
    for(int i = 0; i < 8; i++) o[60 + i] = (uint8_t)(sd >> (8 * i));
    W32(68, 1 | (1 << 1) | (1u << 25)); o[72] = 2; W32(73, 0 | (4 << 1) | (2u << 25)); W32(77, 44100);
    for(long i = 0; i < frames * 2; i++){ o[125 + 2 * i] = (uint8_t)pcm[i]; o[125 + 2 * i + 1] = (uint8_t)((uint16_t)pcm[i] >> 8); }
    *outlen = 125 + data; return o;
}

typedef struct { const uint8_t *p; size_t n, o; int bad; } Rd;
static uint32_t r32(Rd *r){ if(r->o + 4 > r->n){ r->bad = 1; return 0; } const uint8_t *p = r->p + r->o; r->o += 4; return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t r64(Rd *r){ uint64_t a = r32(r); return a | (uint64_t)r32(r) << 32; }
static void ralign(Rd *r){ r->o = (r->o + 3) & ~(size_t)3; }
static void rstr(Rd *r, const uint8_t **s, uint32_t *l){ *l = r32(r); if(r->bad || r->o + *l > r->n){ r->bad = 1; *l = 0; *s = r->p; return; } *s = r->p + r->o; r->o += *l; ralign(r); }
static void wpptr(Buf *b, int64_t pid){ b_u32(b, 0); b_u64(b, (uint64_t)pid); }
static int fail(char *e, size_t n, const char *m){ if(e && n) snprintf(e, n, "%s", m); return -1; }

static void write_text(UObj *o, const char *name, const JV *json){
    size_t jl; char *js = jdump(json, &jl); size_t gl; uint8_t *gz = mb_gzip((uint8_t *)js, jl, &gl); free(js);
    Buf b = {0}; b_str(&b, name, strlen(name)); b_str(&b, gz, gl); free(gz);
    free(o->data); o->data = b.p; o->len = b.n;
}

#define MAXD 5
typedef struct { int diff; int64_t beat, light; } DEnt;
typedef struct { char name[40]; int n; DEnt d[MAXD + 4]; } Set;

uint8_t *mb_build_bundle(Unity *u, const char *L, const char *cab, const uint8_t *fsb, size_t fsblen, long frames,
                         const JV *audio_json, MbMap *maps, int nmaps, size_t *outlen, char *err, size_t es){
    int li = unity_find_class(u, 114), ci = unity_find_class(u, 83), ai = unity_find_class(u, 142);
    if(li < 0 || ci < 0 || ai < 0){ fail(err, es, "The game template has an unexpected layout."); return NULL; }
    UObj *level = &u->obj[li];
    /* ---- read the template level ---- */
    Rd r = {level->data, level->len, 0, 0};
    r.o = 12; r.o += 4;                       /* m_GameObject, m_Enabled+pad */
    r.o += 12;                                /* m_Script */
    const uint8_t *nm; uint32_t nl; rstr(&r, &nm, &nl);
    size_t after_name = r.o;
    r32(&r); r.o += 12; r.o += 12;           /* _version, _audioClip, _audioDataAsset */
    uint64_t clip_pid = 0, audio_pid = 0;
    { Rd q = {level->data, level->len, after_name + 4 + 4, 0}; clip_pid = r64(&q); (void)clip_pid; q.o = after_name + 4 + 12 + 4; audio_pid = r64(&q); }
    { Rd q = {level->data, level->len, after_name + 4 + 4, 0}; clip_pid = r64(&q); }
    /* pptr layout: fileid(4) pathid(8): clip pptr at after_name+4, pathid at +8 */
    { Rd q = {level->data, level->len, after_name + 4 + 4, 0}; clip_pid = r64(&q); q.o = after_name + 4 + 12 + 4; audio_pid = r64(&q); }
    uint32_t nsets = r32(&r);
    if(r.bad || nsets > 64){ fail(err, es, "The game template has an unexpected layout."); return NULL; }
    Set *sets = calloc(nsets ? nsets : 1, sizeof *sets); int std = -1;
    for(uint32_t s = 0; s < nsets; s++){
        const uint8_t *sn; uint32_t sl; rstr(&r, &sn, &sl);
        snprintf(sets[s].name, sizeof sets[s].name, "%.*s", (int)(sl < 39 ? sl : 39), (const char *)sn);
        uint32_t nd = r32(&r);
        if(r.bad || nd > MAXD + 4){ free(sets); fail(err, es, "The game template has an unexpected layout."); return NULL; }
        sets[s].n = (int)nd;
        for(uint32_t d = 0; d < nd; d++){ sets[s].d[d].diff = (int)r32(&r); r32(&r); sets[s].d[d].beat = (int64_t)r64(&r); r32(&r); sets[s].d[d].light = (int64_t)r64(&r); }
        if(!strcmp(sets[s].name, "Standard")){ if(std >= 0){ free(sets); fail(err, es, "The game template has an unexpected layout."); return NULL; } std = (int)s; }
    }
    if(r.bad || std < 0 || !sets[std].n){ free(sets); fail(err, es, "The game template has an unexpected layout."); return NULL; }
    /* ---- audio clip ---- */
    {
        UObj *c = &u->obj[ci]; char src[160];
        snprintf(src, sizeof src, "archive:/%s/%s.resource", cab, cab);
        Buf b = {0};
        b_str(&b, L, strlen(L)); b_u32(&b, 0); b_u32(&b, 2); b_u32(&b, 44100); b_u32(&b, 16);
        float len = (float)((double)frames / 44100.0); uint32_t bits; memcpy(&bits, &len, 4); b_u32(&b, bits);
        b_u8(&b, 0); b_u8(&b, 0); b_align(&b, 4); b_u32(&b, 0); b_u8(&b, 1); b_u8(&b, 0); b_u8(&b, 1); b_align(&b, 4);
        b_str(&b, src, strlen(src)); b_u64(&b, 0); b_u64(&b, fsblen); b_u32(&b, 0);
        free(c->data); c->data = b.p; c->len = b.n;
    }
    /* ---- audio data asset ---- */
    UObj *au = unity_by_pid(u, (int64_t)audio_pid);
    if(!au){ free(sets); fail(err, es, "The game template has an unexpected layout."); return NULL; }
    { char nmx[120]; snprintf(nmx, sizeof nmx, "%s.audio.gz", L); write_text(au, nmx, audio_json); }
    /* ---- maps ---- */
    int64_t maxpid = 0; for(int i = 0; i < u->nobj; i++) if(u->obj[i].pid > maxpid) maxpid = u->obj[i].pid;
    int64_t *extra = malloc(sizeof *extra * (size_t)(nmaps * 2 + 1)); int nextra = 0;
    typedef struct { char name[40]; int n; DEnt d[MAXD * 2]; } Out;
    Out *outs = calloc(nmaps ? nmaps : 1, sizeof *outs); int nouts = 0;
    char nmx[160];
    for(int m = 0; m < nmaps; m++){
        DEnt *tplent = NULL;
        for(int d = 0; d < sets[std].n; d++) if(sets[std].d[d].diff == maps[m].diff) tplent = &sets[std].d[d];
        if(!tplent) tplent = &sets[std].d[0];
        DEnt e; e.diff = maps[m].diff;
        for(int f = 0; f < 2; f++){
            int64_t src = f ? tplent->light : tplent->beat; UObj *so = unity_by_pid(u, src);
            if(!so){ free(sets); free(extra); free(outs); fail(err, es, "The game template has an unexpected layout."); return NULL; }
            int64_t pid = ++maxpid; UObj *c = unity_add_clone(u, so, pid); extra[nextra++] = pid;
            char k2[48]; snprintf(k2, sizeof k2, "%s", maps[m].key); for(char *q = k2; *q; q++) if(*q == '/') *q = '-';
            snprintf(nmx, sizeof nmx, "%s%s.%s.gz", L, k2, f ? "lightshow" : "beatmap");
            write_text(c, nmx, f ? maps[m].lightshow : maps[m].beatmap);
            if(f) e.light = pid; else e.beat = pid;
            /* unity_add_clone may have moved the array; re-fetch cached pointers below */
        }
        int o = -1; for(int i = 0; i < nouts; i++) if(!strcmp(outs[i].name, maps[m].mode)) o = i;
        if(o < 0){ o = nouts++; snprintf(outs[o].name, sizeof outs[o].name, "%s", maps[m].mode); }
        outs[o].d[outs[o].n++] = e;
    }
    /* unused template beatmaps of the Standard set become empty maps */
    { static const char *DN[] = {"Easy", "Normal", "Hard", "Expert", "ExpertPlus"};
      for(int k = 0; k < 5; k++) for(int d = 0; d < sets[std].n; d++) if(sets[std].d[d].diff == k){
          UObj *so = unity_by_pid(u, sets[std].d[d].beat);
          JV *e = jobj(); jset(e, "version", jstr("3.3.0")); jset(e, "colorNotes", jarr());
          snprintf(nmx, sizeof nmx, "%s%s.unused.gz", L, DN[k]); write_text(so, nmx, e); jfree(e);
      } }
    /* ---- level (arrays may have moved; refetch) ---- */
    level = &u->obj[unity_find_class(u, 114)];
    {
        Buf b = {0};
        b_put(&b, level->data, 12 + 4 + 12);      /* m_GameObject .. m_Script (unchanged) */
        char lname[120]; snprintf(lname, sizeof lname, "%sBeatmapLevelData", L); b_str(&b, lname, strlen(lname));
        b_put(&b, level->data + after_name, 4 + 12 + 12);
        b_u32(&b, (uint32_t)nouts);
        for(int s = 0; s < nouts; s++){
            b_str(&b, outs[s].name, strlen(outs[s].name)); b_u32(&b, (uint32_t)outs[s].n);
            for(int d = 0; d < outs[s].n; d++){ b_u32(&b, (uint32_t)outs[s].d[d].diff); wpptr(&b, outs[s].d[d].beat); wpptr(&b, outs[s].d[d].light); }
        }
        free(level->data); level->data = b.p; level->len = b.n;
    }
    /* ---- asset bundle container ---- */
    {
        UObj *a = &u->obj[unity_find_class(u, 142)];
        Rd q = {a->data, a->len, 0, 0}; const uint8_t *s; uint32_t sl;
        rstr(&q, &s, &sl);
        uint32_t np = r32(&q); size_t pt = q.o; q.o += (size_t)np * 12;
        uint32_t nc = r32(&q);
        if(q.bad || nc != 1){ free(sets); free(extra); free(outs); fail(err, es, "Template container is not supported."); return NULL; }
        const uint8_t *fs; uint32_t fl; rstr(&q, &fs, &fl);
        uint32_t pidx = r32(&q), psz = r32(&q); q.o += 4; uint64_t apid = r64(&q);
        size_t rest = q.o;                        /* m_MainAsset .. onwards */
        if(q.bad || pidx != 0 || psz != np){ free(sets); free(extra); free(outs); fail(err, es, "Template container is not supported."); return NULL; }
        Rd t = {a->data, a->len, rest + 20 + 4, 0}; const uint8_t *abn; uint32_t abl; rstr(&t, &abn, &abl);
        size_t tailpos = t.o;
        Buf b = {0};
        b_str(&b, L, strlen(L));
        b_u32(&b, np + (uint32_t)nextra); b_put(&b, a->data + pt, (size_t)np * 12);
        for(int i = 0; i < nextra; i++) wpptr(&b, extra[i]);
        b_u32(&b, 1);
        char path[160]; snprintf(path, sizeof path, "assets/bsd_additive/%sbeatmapleveldata.asset", L);
        for(char *c = path; *c; c++) if(*c >= 'A' && *c <= 'Z') *c += 32;
        b_str(&b, path, strlen(path)); b_u32(&b, 0); b_u32(&b, np + (uint32_t)nextra); b_u32(&b, 0); b_u64(&b, apid);
        b_put(&b, a->data + rest, 20 + 4);        /* m_MainAsset, m_RuntimeCompatibility */
        b_str(&b, L, strlen(L));
        b_put(&b, a->data + tailpos, a->len - tailpos);
        free(a->data); a->data = b.p; a->len = b.n;
    }
    free(sets); free(extra); free(outs);
    return unity_save(u, cab, fsb, fsblen, outlen);
}
