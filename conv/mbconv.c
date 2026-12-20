#include "mbconv.h"
#include "mbunity.h"
#include "mbaudio.h"
#include "mbbundle.h"
#include "mbjson.h"
#include "mbmap.h"
#include "mbv4.h"
#include "mbutil.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define FAIL(...) do { snprintf(err, es, __VA_ARGS__); rc = -1; goto done; } while(0)
static uint32_t le32(const uint8_t *p){ return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t le16(const uint8_t *p){ return p[0] | p[1] << 8; }

/* ---------------- zip ---------------- */
typedef struct { char name[256]; uint32_t method, csize, usize, off; } ZEnt;
static int zip_list(const uint8_t *d, size_t n, ZEnt **out, int *cnt){
    if(n < 22) return -1;
    size_t e = n - 22; int found = 0;
    for(;; e--){ if(!memcmp(d + e, "PK\5\6", 4)){ found = 1; break; } if(e == 0 || n - e > 70000) break; }
    if(!found) return -1;
    int total = le16(d + e + 10); size_t cd = le32(d + e + 16);
    if(total > 2000 || cd >= n) return -1;
    ZEnt *z = calloc(total ? total : 1, sizeof *z); size_t p = cd; int k = 0;
    for(int i = 0; i < total; i++){
        if(p + 46 > n || memcmp(d + p, "PK\1\2", 4)){ free(z); return -1; }
        uint32_t flags = le16(d + p + 8), method = le16(d + p + 10), cs = le32(d + p + 20), us = le32(d + p + 24), nl = le16(d + p + 28), xl = le16(d + p + 30), cl = le16(d + p + 32), off = le32(d + p + 42);
        if(p + 46 + nl > n || nl >= sizeof z[k].name){ free(z); return -1; }
        (void)flags;
        memcpy(z[k].name, d + p + 46, nl); z[k].name[nl] = 0;
        for(char *c = z[k].name; *c; c++) if(*c == '\\') *c = '/';
        z[k].method = method; z[k].csize = cs; z[k].usize = us; z[k].off = off;
        p += 46 + nl + xl + cl;
        if(nl && z[k].name[nl - 1] == '/') continue;      /* directory */
        k++;
    }
    *out = z; *cnt = k; return 0;
}
static uint8_t *zip_get(const uint8_t *d, size_t n, const ZEnt *z, size_t *len){
    if((size_t)z->off + 30 > n || memcmp(d + z->off, "PK\3\4", 4)) return NULL;
    size_t nl = le16(d + z->off + 26), xl = le16(d + z->off + 28), start = z->off + 30 + nl + xl;
    if(start + z->csize > n || z->usize > 300u * 1024 * 1024) return NULL;
    uint8_t *o = malloc((size_t)z->usize + 1); if(!o) return NULL;
    if(z->method == 0){ if(z->csize != z->usize){ free(o); return NULL; } memcpy(o, d + start, z->usize); }
    else if(z->method == 8){ if(mb_inflate_raw(d + start, z->csize, o, z->usize)){ free(o); return NULL; } }
    else { free(o); return NULL; }
    o[z->usize] = 0; *len = z->usize; return o;
}

/* ---------------- helpers ---------------- */
static const char *MODES[] = {"Standard", "OneSaber", "NoArrows", "90Degree", "360Degree"};
static const char *DIFFS[] = {"Easy", "Normal", "Hard", "Expert", "ExpertPlus"};
static int idx_of(const char **t, int n, const char *s){ for(int i = 0; i < n; i++) if(!strcmp(t[i], s)) return i; return -1; }

typedef struct { uint8_t *d; size_t n; } Blob;
typedef struct {
    ZEnt *z; int nz; const uint8_t *zip; size_t zlen; char prefix[256];
    char vname[26][40]; Blob vfile[26]; int nv; int v4_skipped;   /* files made by the Info v4 reader */
} Zip;
static int leaves_folder(const char *n){
    for(const char *p = n; p; p = strchr(p, '/') ? strchr(p, '/') + 1 : NULL) if(p[0] == '.' && p[1] == '.' && (!p[2] || p[2] == '/')) return 1;
    return 0;
}
/* What a map asks for; nothing is refused for it, the mod parts are taken off. */
static void note_mods(const JV *list){
    for(size_t i = 0; list && list->t == J_ARR && i < list->n; i++){
        const char *s = list->v[i]->t == J_STR ? list->v[i]->s : "";
        mb_warn.mods |= !strcmp(s, "Chroma") ? MB_MOD_CHROMA : !strcmp(s, "Noodle Extensions") ? MB_MOD_NOODLE : !strcmp(s, "Mapping Extensions") ? MB_MOD_MAPEXT : MB_MOD_OTHER;
    }
}
static Blob zfile(Zip *Z, const char *name){
    Blob b = {0};
    for(int i = 0; name && i < Z->nv; i++) if(!strcmp(Z->vname[i], name)){ b.d = malloc(Z->vfile[i].n + 1); if(b.d){ memcpy(b.d, Z->vfile[i].d, Z->vfile[i].n); b.d[Z->vfile[i].n] = 0; b.n = Z->vfile[i].n; } return b; }
    if(!name || !*name || strchr(name, '\\') || name[0] == '/' || leaves_folder(name)) return b;
    char full[600]; snprintf(full, sizeof full, "%s%s", Z->prefix, name);
    for(int pass = 0; pass < 2 && !b.d; pass++)
        for(int i = 0; i < Z->nz; i++) if(pass ? !strcasecmp(Z->z[i].name, full) : !strcmp(Z->z[i].name, full)){ b.d = zip_get(Z->zip, Z->zlen, &Z->z[i], &b.n); break; }
    return b;
}
static char *dup_clean(const char *s, size_t limit_bytes){
    size_t l = strlen(s); char *o = malloc(l + 1); size_t w = 0;
    for(size_t i = 0; i < l; i++) if((unsigned char)s[i] >= 32 && (unsigned char)s[i] != 127) o[w++] = s[i];
    o[w] = 0;
    while(w > 0 && (o[0] == ' ')) { memmove(o, o + 1, w); w--; }
    while(w > 0 && o[w - 1] == ' ') o[--w] = 0;
    if(w > limit_bytes){ w = limit_bytes; while(w > 0 && ((unsigned char)o[w] & 0xC0) == 0x80) w--; o[w] = 0; }
    return o;
}
static void put_u32(Buf *b, uint32_t v){ b_u32(b, v); }
static void put_f32(Buf *b, double v){ float f = (float)v; uint32_t x; memcpy(&x, &f, 4); b_u32(b, x); }
static void put_text(Buf *b, const char *s){ size_t l = strlen(s); b_u32(b, (uint32_t)l); b_put(b, s, l); }
typedef struct { uint32_t notes, bombs, walls; double njs, off; } Stat;
typedef struct {
    char key[40], mode[16]; int diff; int active; Stat st; JV *beat, *light;
    MbPalette pal;
} DiffRec;

static char skip_why[200];   /* why the first unusable level was left out */
static void level_skipped(const char *label, const char *why){
    if(!skip_why[0]) snprintf(skip_why, sizeof skip_why, "%s: %s", label, why);
    mb_warn.levels_skipped++;
}
static const JV *jstr_of(const JV *o, const char *k){ const JV *v = o ? jget(o, k) : NULL; return v && v->t == J_STR ? v : NULL; }
/* Info v4: reads the audio data and every chart, converts them to v3 and describes the result as an Info v2 so the common code can go on. */
static int v4_prepare(Zip *Z, const JV *i4, MbSha1 *sh, JV **out, char *err, size_t es){
    int rc = 0; JV *n = jobj(), *adata = NULL, *events = NULL, *sets = jarr(), *mappers = jarr();
    Blob ab = {0}, cb = {0}, lb = {0};
    const JV *song = jget(i4, "song"), *audio = jget(i4, "audio"), *diffs = jget(i4, "difficultyBeatmaps");
    if(!song || song->t != J_OBJ || !audio || audio->t != J_OBJ || !diffs || diffs->t != J_ARR || !diffs->n || diffs->n > 40) FAIL("This Info v4 file is incomplete.");
    { const JV *c = jget(i4, "customData"); const JV *rq = c ? jget(c, "requirements") : NULL; note_mods(rq); }
    const JV *af = jstr_of(audio, "audioDataFilename"); if(!af) FAIL("The map has no audio data file (needed for its tempo).");
    ab = zfile(Z, af->s); if(!ab.d) FAIL("The file %s is missing from the zip.", af->s);
    mb_sha1_add(sh, ab.d, ab.n);
    { char e2[120]; adata = jparse((char *)ab.d, ab.n, e2, sizeof e2); if(!adata) FAIL("The audio data file is damaged (%s).", e2); }
    if(mb_v4_tempo(adata, &events, err, es)){ rc = -1; goto done; }
    jset(n, "_version", jstr("2.1.0"));
    jset(n, "_songName", jstr(jstr_of(song, "title") ? jstr_of(song, "title")->s : ""));
    jset(n, "_songSubName", jstr(jstr_of(song, "subTitle") ? jstr_of(song, "subTitle")->s : ""));
    jset(n, "_songAuthorName", jstr(jstr_of(song, "author") ? jstr_of(song, "author")->s : ""));
    { const JV *b = jget(audio, "bpm"); if(!b || !jis_num(b)) FAIL("The BPM is not valid."); jset(n, "_beatsPerMinute", jfloat(jnum(b))); }
    jset(n, "_songTimeOffset", jint(0));
    { const JV *x = jget(i4, "colorSchemes"); if(x && x->t == J_ARR) jset(n, "_colorSchemes", jdup(x)); }
    { const JV *f = jstr_of(audio, "songFilename"); if(f) jset(n, "_songFilename", jstr(f->s)); }
    { const JV *f = jstr_of(i4, "coverImageFilename"); if(f) jset(n, "_coverImageFilename", jstr(f->s)); }
    { const JV *a = jget(audio, "previewStartTime"), *b = jget(audio, "previewDuration"); if(a && jis_num(a)) jset(n, "_previewStartTime", jfloat(jnum(a))); if(b && jis_num(b)) jset(n, "_previewDuration", jfloat(jnum(b))); }
    { const JV *e = jget(i4, "environmentNames"); if(e && e->t == J_ARR && e->n){ jset(n, "_environmentNames", jdup(e)); if(e->v[0]->t == J_STR) jset(n, "_environmentName", jstr(e->v[0]->s)); } }
    static const char *VMODES[] = {"Standard", "OneSaber", "NoArrows", "90Degree", "360Degree"}; static const char *VD[] = {"Easy", "Normal", "Hard", "Expert", "ExpertPlus"};
    for(size_t i = 0; i < diffs->n; i++){
        const JV *d = diffs->v[i]; const JV *ch = jstr_of(d, "characteristic"), *dn = jstr_of(d, "difficulty");
        const JV *bf = jstr_of(d, "beatmapDataFilename"), *lf = jstr_of(d, "lightshowDataFilename");
        if(!d || d->t != J_OBJ || !ch || !dn || !bf) FAIL("A difficulty entry in Info.dat is incomplete.");
        cb = zfile(Z, bf->s); if(!cb.d) FAIL("The map file %s is missing from the zip.", bf->s);
        mb_sha1_add(sh, cb.d, cb.n);
        if(lf){ lb = zfile(Z, lf->s); if(!lb.d) FAIL("The file %s is missing from the zip.", lf->s); mb_sha1_add(sh, lb.d, lb.n); }
        int mi = idx_of(VMODES, 5, ch->s), di = idx_of(VD, 5, dn->s);
        if(mi < 0 || di < 0){ Z->v4_skipped++; free(cb.d); free(lb.d); cb.d = lb.d = NULL; continue; }   /* lightshow-only and other special sets */
        if(Z->nv >= 25) FAIL("Too many difficulties.");
        { const JV *cd = jget(d, "customData"); const JV *rq = cd ? jget(cd, "requirements") : NULL; note_mods(rq); }
        char e2[160]; JV *chart = jparse_chart((char *)cb.d, cb.n, e2, sizeof e2);
        if(!chart){ level_skipped(dn->s, "the map file is damaged"); free(cb.d); free(lb.d); cb.d = lb.d = NULL; continue; }
        JV *light = lb.d ? jparse((char *)lb.d, lb.n, e2, sizeof e2) : NULL;
        JV *v3 = NULL; char me[200] = "";
        int r = mb_v4_to_v3(chart, light, events, &v3, me, sizeof me); jfree(chart); jfree(light);
        if(r){ level_skipped(dn->s, me); free(cb.d); free(lb.d); cb.d = lb.d = NULL; continue; }
        size_t tl; char *txt = jdump(v3, &tl); jfree(v3);
        snprintf(Z->vname[Z->nv], sizeof Z->vname[0], "v4-chart-%d.json", Z->nv); Z->vfile[Z->nv].d = (uint8_t *)txt; Z->vfile[Z->nv].n = tl; Z->nv++;
        free(cb.d); free(lb.d); cb.d = lb.d = NULL;
        JV *e = jobj(); jset(e, "_difficulty", jstr(dn->s)); jset(e, "_difficultyRank", jint(di * 2 + 1)); jset(e, "_beatmapFilename", jstr(Z->vname[Z->nv - 1]));
        { const JV *x = jget(d, "noteJumpMovementSpeed"); jset(e, "_noteJumpMovementSpeed", x && jis_num(x) ? jfloat(jnum(x)) : jint(0)); x = jget(d, "noteJumpStartBeatOffset"); jset(e, "_noteJumpStartBeatOffset", x && jis_num(x) ? jfloat(jnum(x)) : jint(0)); }
        { const JV *x = jget(d, "environmentNameIdx"); if(x && x->t == J_INT) jset(e, "_environmentNameIdx", jint(x->i)); x = jget(d, "beatmapColorSchemeIdx"); if(x && x->t == J_INT) jset(e, "_beatmapColorSchemeIdx", jint(x->i)); }
        { static const char *const nm[9] = {"_colorLeft","_colorRight","_envColorLeft","_envColorRight","_envColorWhite","_envColorLeftBoost","_envColorRightBoost","_envColorWhiteBoost","_obstacleColor"};
          const JV *x = jget(d, "customData"); JV *cd = jobj(); for(int q = 0; q < 9; q++){ const JV *y = jget(x, nm[q] + 1); if(y) jset(cd, nm[q], jdup(y)); } if(cd->n) jset(e, "_customData", cd); else jfree(cd); }
        { const JV *ba = jget(d, "beatmapAuthors"), *mp = ba ? jget(ba, "mappers") : NULL;
          for(size_t q = 0; mp && mp->t == J_ARR && q < mp->n; q++) if(mp->v[q]->t == J_STR){ int dup = 0; for(size_t z = 0; z < mappers->n; z++) if(!strcmp(mappers->v[z]->s, mp->v[q]->s)) dup = 1; if(!dup) jpush(mappers, jstr(mp->v[q]->s)); } }
        JV *grp = NULL; for(size_t g = 0; g < sets->n; g++){ const JV *nm = jget(sets->v[g], "_beatmapCharacteristicName"); if(nm && !strcmp(nm->s, ch->s)) grp = sets->v[g]; }
        if(!grp){ grp = jobj(); jset(grp, "_beatmapCharacteristicName", jstr(ch->s)); jset(grp, "_difficultyBeatmaps", jarr()); jpush(sets, grp); }
        jpush(jget(grp, "_difficultyBeatmaps"), e);
    }
    { char names[400] = ""; size_t k = 0; for(size_t q = 0; q < mappers->n && k < 380; q++) k += (size_t)snprintf(names + k, sizeof names - k, "%s%s", q ? ", " : "", mappers->v[q]->s); jset(n, "_levelAuthorName", jstr(names)); }
    jset(n, "_difficultyBeatmapSets", sets); sets = NULL;
done:
    free(ab.d); free(cb.d); free(lb.d); jfree(adata); jfree(events); jfree(sets); jfree(mappers);
    if(rc){ jfree(n); return -1; }
    *out = n; return 0;
}

/* One parsed chart (v2 or v3, freed here) -> the form the game loads. NULL with a reason in err; err empty = lights only, nothing to play. */
/* Old maps counted on the game showing every note at least one beat ahead. Today's game allows a quarter beat, which can leave
   a tenth of a second. Only those levels get more time: one beat, with 0.45 s as the most. The rest stays as the mapper made it. */
static double jump_floor(double njs, double off, double bpm){
    double beat = 60 / bpm, half = 4; while(njs * beat * half > 17.999) half /= 2;
    double now = half + off < .25 ? .25 : half + off, want = beat < .45 ? 1 : .45 / beat;
    if(now >= 1 || now * beat >= .4 || want <= now) return off;
    mb_warn.jump_fixed = 1; return want - half;
}
static JV *level_convert(JV *raw, double bpm, double maxbeat, int rotations, int *boxes, char *err, size_t es){
    const char *grid = "its notes are placed with Noodle or Mapping Extensions";
    JV *norm = NULL, *mid = NULL; const JV *v3 = jget(raw, "version");
    err[0] = 0;
    if(jget(raw, "_notes") || (jget(raw, "_version") && !v3)){
        if(mb_clean_v2(raw, rotations)){ snprintf(err, es, "%s", grid); jfree(raw); return NULL; }
        mb_allow_rotations = rotations; int rc = mb_v2_to_v3(raw, bpm, &mid, err, es); mb_allow_rotations = 0; jfree(raw);
        if(rc) return NULL;
    } else if(v3 && v3->t == J_STR && !strncmp(v3->s, "3.", 2)) mid = raw;
    else { jfree(raw); snprintf(err, es, "it uses a map format this app does not know"); return NULL; }
    if(mb_clean_v3(mid)) snprintf(err, es, "%s", grid);
    else if(!mb_v3_normalize(mid, bpm, &norm, err, es)){
        static const char *ak[] = {"colorNotes","bombNotes","obstacles","sliders", NULL}; int any = 0;
        for(int q = 0; ak[q]; q++){ const JV *x = jget(norm, ak[q]); if(x && x->n) any = 1; }
        if(!any || mb_map_finish(norm, maxbeat, boxes, err, es)){ if(!any) err[0] = 0; jfree(norm); norm = NULL; }
    }
    jfree(mid);
    return norm;
}

const char *mb_keep_id;
int mb_convert_zip(const uint8_t *zip, size_t zlen, const uint8_t *tpl, size_t tlen, MbSong *out,
                   MbStep step, void *user, char *err, size_t es){
    int rc = 0; Zip Z = {0}; Blob infob = {0}; JV *info = NULL; DiffRec rec[26]; int nrec = 0;
    int16_t *pcm = NULL; long frames = 0; Blob oggb = {0}, coverb = {0}; Unity un; int un_ok = 0;
    uint8_t *bundle = NULL, *fsb = NULL, *png = NULL, *wavp = NULL; size_t bl = 0, fl = 0, pl = 0, wl = 0;
    JV *audio_json = NULL, *ident = NULL, *ninfo = NULL; MbMap *maps = NULL; int nmaps = 0;
    char *title = NULL, *author = NULL; memset(out, 0, sizeof *out); memset(rec, 0, sizeof rec); memset(&mb_warn, 0, sizeof mb_warn); skip_why[0] = 0;
    MbSha1 sh1; JV *info4 = NULL; int is_v4 = 0;
    #define STEP(w, p) do { if(step) step(w, p, user); } while(0)
    STEP("Reading the zip file", 2);
    Z.zip = zip; Z.zlen = zlen;
    if(zip_list(zip, zlen, &Z.z, &Z.nz)) FAIL("This is not a valid zip file.");
    { int found = -1;
      for(int i = 0; i < Z.nz; i++){ const char *s = strrchr(Z.z[i].name, '/'); s = s ? s + 1 : Z.z[i].name; if(!strcasecmp(s, "info.dat")){ if(found >= 0) FAIL("The zip contains more than one Info.dat."); found = i; } }
      if(found < 0) FAIL("No Info.dat in this zip. Is it a BeatSaver map?");
      const char *s = strrchr(Z.z[found].name, '/'); size_t pl_ = s ? (size_t)(s - Z.z[found].name + 1) : 0;
      memcpy(Z.prefix, Z.z[found].name, pl_); Z.prefix[pl_] = 0;
      infob.d = zip_get(zip, zlen, &Z.z[found], &infob.n); if(!infob.d) FAIL("Info.dat cannot be read."); }
    { char e2[120]; info = jparse((char *)infob.d, infob.n, e2, sizeof e2); if(!info) FAIL("Info.dat is damaged (%s).", e2); }
    mb_sha1_init(&sh1); mb_sha1_add(&sh1, infob.d, infob.n);
    { const JV *v = jget(info, "_version"), *v4 = jget(info, "version");
      is_v4 = v4 && v4->t == J_STR && !strncmp(v4->s, "4.", 2);
      if(is_v4){ JV *n2 = NULL; if(v4_prepare(&Z, info, &sh1, &n2, err, es)){ rc = -1; goto done; } info4 = info; info = n2; }
      else if(!v || v->t != J_STR || strncmp(v->s, "2.", 2)) FAIL("This map uses an Info format the console cannot read (it reads Info v2 and v4)."); }
    #define STR(k) (jget(info, k) && jget(info, k)->t == J_STR ? jget(info, k)->s : "")
    if(!STR("_songName")[0]) FAIL("The song has no name.");
    title = dup_clean(STR("_songName"), 150); if(!title[0]) FAIL("The song has no name.");
    author = dup_clean(STR("_songAuthorName"), 200); if(!author[0]){ free(author); author = strdup("Unknown artist"); }
    double bpm = 0; { const JV *b = jget(info, "_beatsPerMinute"); if(!b || !jis_num(b) || !isfinite(jnum(b)) || jnum(b) < 1 || jnum(b) > 1000) FAIL("The BPM is not valid."); bpm = jnum(b); }
    double offset = 0; { const JV *o = jget(info, "_songTimeOffset"); if(o){ if(!jis_num(o) || !isfinite(jnum(o)) || fabs(jnum(o)) > 10) FAIL("The song time offset is not supported."); offset = jnum(o); } }
    { const JV *cd = jget(info, "_customData"); const JV *rq = cd ? jget(cd, "_requirements") : NULL;
      note_mods(rq); }
    /* ---- audio ---- */
    STEP("Reading the music", 5);
    { const JV *f = jget(info, "_songFilename"); if(!f || f->t != J_STR) FAIL("The map has no song file.");
      oggb = zfile(&Z, f->s); if(!oggb.d) FAIL("The song file %s is missing from the zip.", f->s);
      if(oggb.n < 4 || memcmp(oggb.d, "OggS", 4)) FAIL("The music is not an Ogg file; only .ogg/.egg music is supported.");
      STEP("Decoding the music", 8);
      frames = mb_decode_ogg(oggb.d, oggb.n, &pcm); if(frames == -2) FAIL("Not enough memory for this song. Close ModBeats, open it again and retry."); if(frames < 0) FAIL("The music file cannot be decoded.");
      free(oggb.d); oggb.d = NULL;
      if(frames < 44100 || frames > 600L * 44100) FAIL("The song must be between 1 second and 10 minutes long."); }
    double duration = (double)frames / 44100.0, maxbeat = duration * bpm / 60;
    /* ---- peak limiter (same as the PC converter) ---- */
    { int peak = 0; for(long i = 0; i < frames * 2; i++){ int v = pcm[i] < 0 ? -pcm[i] : pcm[i]; if(v > peak) peak = v; } (void)peak; }
    /* ---- maps ---- */
    STEP("Converting the maps", 30);
    const char *env = STR("_environmentName"); int env_native = env[0] && mb_is_native_environment(env);
    const char *active_env = NULL; char envbuf[80] = "";
    ninfo = jobj(); ident = jobj();
    { static const char *cp[] = {"_songName","_songSubName","_songAuthorName","_levelAuthorName","_beatsPerMinute", NULL};
      for(int i = 0; cp[i]; i++) if(jget(info, cp[i])) jset(ninfo, cp[i], jdup(jget(info, cp[i])));
      jset(ninfo, "_version", jstr("2.1.0")); jset(ninfo, "_songTimeOffset", jdup(jget(info, "_songTimeOffset") ? jget(info, "_songTimeOffset") : jint(0))); jset(ninfo, "_songFilename", jstr("audio.wav")); }
    JV *nsets = jarr(); jset(ninfo, "_difficultyBeatmapSets", nsets);
    const JV *sets = jget(info, "_difficultyBeatmapSets");
    int skipped_modes = Z.v4_skipped, skipped_chart = 0;
    for(size_t si = 0; sets && sets->t == J_ARR && si < sets->n; si++){
        const JV *g = sets->v[si]; const JV *mn = jget(g, "_beatmapCharacteristicName");
        const JV *dl = jget(g, "_difficultyBeatmaps"); if(!mn || mn->t != J_STR || !dl || dl->t != J_ARR) continue;
        int mi = idx_of(MODES, 5, mn->s); JV *ds = jarr();
        for(size_t di = 0; di < dl->n; di++){
            const JV *d = dl->v[di]; const JV *dn = jget(d, "_difficulty"), *fn = jget(d, "_beatmapFilename");
            if(!dn || dn->t != J_STR || !fn || fn->t != J_STR) continue;
            int di_ = idx_of(DIFFS, 5, dn->s);
            Blob mb = zfile(&Z, fn->s); if(!mb.d){ level_skipped(dn->s, "the map file is missing from the zip"); continue; }
            if(!is_v4) mb_sha1_add(&sh1, mb.d, mb.n);   /* BeatSaver hash covers every listed map file */
            if(mi < 0 || di_ < 0){ skipped_modes++; free(mb.d); continue; }   /* lightshow-only and other special sets */
            if(nrec >= 25){ free(mb.d); FAIL("Too many difficulties."); }
            char label[64]; snprintf(label, sizeof label, "%s%s%s", mi ? MODES[mi] : "", mi ? "/" : "", DIFFS[di_]);
            { const JV *cd = jget(d, "_customData"); note_mods(cd ? jget(cd, "_requirements") : NULL); }
            { int twice = 0; for(int q = 0; q < nrec; q++) if(!strcmp(rec[q].key, label)) twice = 1; if(twice){ free(mb.d); level_skipped(label, "listed twice"); continue; } }
            /* From here a problem costs only this level, not the song. */
            char e2[160]; JV *raw = jparse_chart((char *)mb.d, mb.n, e2, sizeof e2); free(mb.d);
            if(!raw){ level_skipped(label, "the map file is damaged"); continue; }
            MbPalette pal; mb_palette_info(info, d, &pal); mb_chroma_notes(raw, &pal);
            if(mb_chroma_lights(raw, bpm, &pal)) mb_warn.chroma = 1;
            MbWarn before = mb_warn; char me[200] = ""; int boxes = 0;
            JV *norm = level_convert(raw, bpm, maxbeat, mi == 3 || mi == 4, &boxes, me, sizeof me);
            if(!norm){ before.levels_skipped = mb_warn.levels_skipped; mb_warn = before; if(!me[0]) skipped_chart++; else level_skipped(label, me); continue; }
            /* environment for this difficulty */
            const char *denv = env; const JV *eidx = jget(d, "_environmentNameIdx"), *names = jget(info, "_environmentNames");
            if(eidx && eidx->t == J_INT && eidx->i >= 0 && names && names->t == J_ARR && (size_t)eidx->i < names->n && names->v[eidx->i]->t == J_STR) denv = names->v[eidx->i]->s;
            if(boxes && strcmp(denv, "WeaveEnvironment")){ mb_strip_boxes(norm); boxes = 0; }   /* advanced light effects only work in the Weave environment */
            if(denv[0] && mb_is_native_environment(denv)){ if(!active_env) { snprintf(envbuf, sizeof envbuf, "%s", denv); active_env = envbuf; } }
            if(active_env && strcmp(active_env, denv[0] ? denv : "") && denv[0] && mb_is_native_environment(denv)) mb_warn.env_mixed = 1;   /* the first environment is used for all difficulties */
            DiffRec *r = &rec[nrec++]; snprintf(r->key, sizeof r->key, "%s", label); snprintf(r->mode, sizeof r->mode, "%s", MODES[mi]); r->diff = di_;
            r->pal = pal; r->beat = norm; r->light = mb_lightshow(norm);
            const JV *nj = jget(d, "_noteJumpMovementSpeed"); int bad = 0;
            { double nv = nj && jis_num(nj) && isfinite(jnum(nj)) ? jnum(nj) : 0; if(nv > 100) nv = 100; else if(nv > 0 && nv < .1) nv = 0; r->st.njs = mb_njs(label, nv, me, sizeof me, &bad); }
            const JV *jo = jget(d, "_noteJumpStartBeatOffset"); r->st.off = jo && jis_num(jo) ? jnum(jo) : 0;
            if(!isfinite(r->st.off)) r->st.off = 0; else if(r->st.off > 10) r->st.off = 10; else if(r->st.off < -10) r->st.off = -10;
            r->st.off = jump_floor(r->st.njs, r->st.off, bpm);
            r->st.notes = (uint32_t)jget(norm, "colorNotes")->n; { const JV *bs = jget(norm, "burstSliders"); for(size_t q = 0; bs && q < bs->n; q++) r->st.notes += (uint32_t)(jget(bs->v[q], "sc")->i - 1); } r->st.bombs = (uint32_t)jget(norm, "bombNotes")->n; r->st.walls = (uint32_t)jget(norm, "obstacles")->n;
            JV *nd = jobj(); jset(nd, "_difficulty", jstr(dn->s)); jset(nd, "_difficultyRank", jdup(jget(d, "_difficultyRank") ? jget(d, "_difficultyRank") : jint(0)));
            jset(nd, "_beatmapFilename", jstr(label)); jset(nd, "_noteJumpMovementSpeed", jfloat(r->st.njs)); jset(nd, "_noteJumpStartBeatOffset", jfloat(r->st.off)); jpush(ds, nd);
        }
        if(ds->n){ JV *ng = jobj(); jset(ng, "_beatmapCharacteristicName", jstr(mn->s)); jset(ng, "_difficultyBeatmaps", ds); jpush(nsets, ng); } else jfree(ds);
    }
    if(!nrec){
        if(skip_why[0]) FAIL("No level of this song can be played. %s", skip_why);
        if(skipped_modes) FAIL("This map only has special charts (such as lightshow-only sets), which the console cannot play.");
        FAIL("This map has no playable difficulty.");
    }
    /* sort records by (mode, difficulty) like the PC converter */
    for(int a = 0; a < nrec; a++) for(int b = a + 1; b < nrec; b++){
        int ma = idx_of(MODES, 5, rec[a].mode), mb2 = idx_of(MODES, 5, rec[b].mode);
        if(mb2 < ma || (mb2 == ma && rec[b].diff < rec[a].diff)){ DiffRec t = rec[a]; rec[a] = rec[b]; rec[b] = t; }
    }
    if(env_native || active_env) jset(ninfo, "_environmentName", jstr(active_env ? active_env : env));
    /* ---- identity ---- */
    STEP("Preparing the song", 45);
    { uint8_t h[32]; char hx[65]; mb_sha256((const uint8_t *)pcm, (size_t)frames * 4, h); mb_hex(h, 32, hx);
      JV *mp = jobj(); for(int i = 0; i < nrec; i++) jset(mp, rec[i].key, jdup(rec[i].beat));
      jset(ident, "info", jdup(ninfo)); jset(ident, "maps", mp); jset(ident, "audio_sha256", jstr(hx)); }
    char level_id[48], source_sha[65];
    { size_t il; char *js = jdump(ident, &il); uint8_t h[32]; mb_sha256((uint8_t *)js, il, h); free(js); mb_hex(h, 32, source_sha);
      snprintf(level_id, sizeof level_id, "bsd_additive_%.24s", source_sha);
      if(mb_keep_id && strlen(mb_keep_id) == 37) snprintf(level_id, sizeof level_id, "%s", mb_keep_id); }
    audio_json = jobj(); jset(audio_json, "version", jstr("4.0.0")); jset(audio_json, "songChecksum", jstr(source_sha));
    jset(audio_json, "songSampleCount", jint(frames)); jset(audio_json, "songFrequency", jint(44100));
    { JV *b = jarr(), *e = jobj(); jset(e, "si", jint(0)); jset(e, "ei", jint(frames)); jset(e, "sb", jfloat(0.0)); jset(e, "eb", jfloat((double)frames / 44100 * bpm / 60)); jpush(b, e); jset(audio_json, "bpmData", b); }
    /* ---- audio container ---- */
    { int peak = 0; for(long i = 0; i < frames * 2; i++){ int v = pcm[i] < 0 ? -pcm[i] : pcm[i]; if(v > peak) peak = v; }
      if(peak > 0.99 * 32768){ double sc = 0.99 * 32768 / peak; for(long i = 0; i < frames * 2; i++) pcm[i] = (int16_t)(pcm[i] * sc); } }
    STEP("Building the audio", 55);
    fsb = mb_fsb5_pcm16(pcm, frames, &fl);
    /* ---- Unity bundle ---- */
    STEP("Building the game file", 65);
    { char e2[160]; if(unity_load(tpl, tlen, &un, e2, sizeof e2)) FAIL("The game template is not usable: %s", e2); un_ok = 1; }
    { char cab[64]; uint8_t h[32]; char hx[65]; char cid[128]; snprintf(cid, sizeof cid, "%s%s", level_id, source_sha); mb_sha256((uint8_t *)cid, strlen(cid), h); mb_hex(h, 32, hx);
      snprintf(cab, sizeof cab, "CAB-%.32s", hx);
      maps = calloc(nrec, sizeof *maps); nmaps = nrec;
      for(int i = 0; i < nrec; i++){ snprintf(maps[i].key, sizeof maps[i].key, "%s", rec[i].key); snprintf(maps[i].mode, sizeof maps[i].mode, "%s", rec[i].mode); maps[i].diff = rec[i].diff; maps[i].beatmap = rec[i].beat; maps[i].lightshow = rec[i].light; }
      char e2[160] = ""; bundle = mb_build_bundle(&un, level_id, cab, fsb, fl, frames, audio_json, maps, nmaps, &bl, e2, sizeof e2);
      if(!bundle) FAIL("%s", e2[0] ? e2 : "Not enough memory for this song."); }
    /* ---- menu media ---- */
    STEP("Making the cover and preview", 85);
    { const JV *cf = jget(info, "_coverImageFilename"); if(cf && cf->t != J_STR) cf = NULL;
      if(cf) coverb = zfile(&Z, cf->s);
      png = mb_cover_png(coverb.d, coverb.n, 512, &pl); if(!png) FAIL("Out of memory."); }   /* a plain cover when there is none */
    double pstart = 0, pdur = duration < 10 ? duration : 10;
    { const JV *a = jget(info, "_previewStartTime"), *b = jget(info, "_previewDuration");
      if(a && jis_num(a) && isfinite(jnum(a)) && jnum(a) >= 0) pstart = jnum(a);
      if(b && jis_num(b) && isfinite(jnum(b)) && jnum(b) > 0) pdur = jnum(b); }
    { double d = pdur < 1 ? 1 : pdur; if(d > 30) d = 30; if(d > duration) d = duration; pdur = d;
      if(pstart + 1 > duration){ pstart = duration - pdur; if(pstart < 0) pstart = 0; }
      if(pdur > duration - pstart) pdur = duration - pstart; }
    long s0 = lrint(pstart * 44100), s1 = s0 + lrint(pdur * 44100); if(s1 > frames) s1 = frames; if(s0 > s1) s0 = s1;
    wavp = mb_make_wav(pcm, s0, s1 - s0, &wl);
    double prev_seconds = (double)(s1 - s0) / 44100.0;
    /* ---- library entry ---- */
    STEP("Writing the song entry", 92);
    uint8_t bh[32]; char bhex[65]; mb_sha256(bundle, bl, bh); mb_hex(bh, 32, bhex);
    int mask = 0; Stat std[5]; memset(std, 0, sizeof std);
    struct { int mask; Stat st[5]; int used; } modes[5]; memset(modes, 0, sizeof modes);
    for(int i = 0; i < nrec; i++){
        int mi = idx_of(MODES, 5, rec[i].mode);
        if(mi == 0){ mask |= 1 << rec[i].diff; std[rec[i].diff] = rec[i].st; }
        else { modes[mi].used = 1; modes[mi].mask |= 1 << rec[i].diff; modes[mi].st[rec[i].diff] = rec[i].st; }
    }
    int v4 = modes[1].used || modes[2].used || modes[3].used || modes[4].used;
    MbPalette pals[5]; memset(pals, 0, sizeof pals); int colors = 0;   /* one set per difficulty; the standard levels come first */
    for(int i = 0; i < nrec; i++) if(rec[i].pal.mask && !pals[rec[i].diff].mask){ pals[rec[i].diff] = rec[i].pal; colors = 1; }
    int has_env = active_env != NULL; int v3 = v4 || offset != 0 || colors; int v2 = v3 || has_env;
    Buf lib = {0}; put_u32(&lib, 1);
    put_text(&lib, level_id); put_text(&lib, title); put_text(&lib, author); put_text(&lib, bhex);
    put_u32(&lib, (uint32_t)bl); b_u64(&lib, mb_fnv(bundle, bl));
    put_f32(&lib, bpm); put_f32(&lib, duration); put_f32(&lib, prev_seconds); put_u32(&lib, (uint32_t)mask);
    for(int i = 0; i < 5; i++){ put_u32(&lib, std[i].notes); put_u32(&lib, std[i].bombs); put_u32(&lib, std[i].walls); put_f32(&lib, std[i].njs); put_f32(&lib, std[i].off); }
    put_u32(&lib, (uint32_t)pl); b_u64(&lib, mb_fnv(png, pl)); put_u32(&lib, (uint32_t)wl); b_u64(&lib, mb_fnv(wavp, wl));
    if(v2) put_text(&lib, active_env ? active_env : "stock");
    if(v3){ put_f32(&lib, -14); put_f32(&lib, offset); for(int i = 0; i < 5; i++){ put_u32(&lib, pals[i].mask); for(int q = 0; q < 9; q++) if(pals[i].mask & (1u << q)) for(int z = 0; z < 4; z++) put_f32(&lib, pals[i].c[q][z]); } }
    if(v4){
        uint32_t fl2 = (modes[1].used ? 1 : 0) | (modes[2].used ? 2 : 0) | (modes[3].used ? 4 : 0) | (modes[4].used ? 8 : 0); put_u32(&lib, fl2);
        for(int m = 1; m <= 4; m++) if(modes[m].used){ put_u32(&lib, (uint32_t)modes[m].mask); for(int i = 0; i < 5; i++){ Stat *s = &modes[m].st[i]; put_u32(&lib, s->notes); put_u32(&lib, s->bombs); put_u32(&lib, s->walls); put_f32(&lib, s->njs); put_f32(&lib, s->off); } }
    }
    Buf libf = {0};
    b_put(&libf, v4 ? "BSDALIB4" : v3 ? "BSDALIB3" : v2 ? "BSDALIB2" : "BSDALIB1", 8);
    b_u32(&libf, (uint32_t)lib.n); b_u64(&libf, mb_fnv(lib.p, lib.n)); b_put(&libf, lib.p, lib.n); b_free(&lib);
    if(libf.n > 131072) FAIL("The song entry is too large.");
    /* ---- score identity ---- */
    uint8_t s1h[20]; mb_sha1_end(&sh1, s1h); char sha1hex[48]; mb_hex(s1h, 20, sha1hex);
    Buf ss = {0}; b_put(&ss, "ORBSSRC1", 8); b_put(&ss, level_id, 37); b_put(&ss, bhex, 64); b_put(&ss, sha1hex, 40); b_u8(&ss, mask);
    { uint64_t h = 14695981039346656037ULL; for(size_t i = 0; i < ss.n; i++) h = (h ^ ss.p[i]) * 1099511628211ULL; b_u64(&ss, h); }
    /* ---- outputs ---- */
    snprintf(out->title, sizeof out->title, "%s", title); snprintf(out->level_id, sizeof out->level_id, "%s", level_id); snprintf(out->sha1, sizeof out->sha1, "%s", sha1hex);
    #define ADD(nm_fmt, buf_, len_) do { MbFile *f_ = &out->files[out->nfiles++]; snprintf(f_->name, sizeof f_->name, nm_fmt, level_id); f_->data = (buf_); f_->len = (len_); } while(0)
    ADD("%s-media/preview.wav", wavp, wl); wavp = NULL;
    ADD("%s-media/song-cover.png", png, pl); png = NULL;
    ADD("%s-score-source.bin", ss.p, ss.n); ss.p = NULL;
    { char t[60]; int l = snprintf(t, sizeof t, "{\"converter\":%d,\"chroma\":%d}\n", MB_CONVERTER, mb_warn.chroma != 0); uint8_t *d = malloc((size_t)l); if(d){ memcpy(d, t, (size_t)l); ADD("%s-media/map-info.json", d, (size_t)l); } }
    ADD("%s.bundle", bundle, bl); bundle = NULL;
    { MbFile *f = &out->files[out->nfiles++]; snprintf(f->name, sizeof f->name, "library.bin"); f->data = libf.p; f->len = libf.n; libf.p = NULL; }
    { char *np = out->note; size_t nc = sizeof out->note; int k = 0;
      if(mb_warn.chroma) k += snprintf(np + k, nc - k, "Chroma lights are shown with six colours. ");
      if(mb_warn.chroma) mb_warn.mods &= ~MB_MOD_CHROMA;
      if(mb_warn.mods) k += snprintf(np + k, nc - k, "Plays without its %s%s effects. ", mb_warn.mods & MB_MOD_NOODLE ? "Noodle" : mb_warn.mods & MB_MOD_MAPEXT ? "Mapping Extensions" : mb_warn.mods & MB_MOD_CHROMA ? "Chroma" : "mod",
                                    (mb_warn.mods & MB_MOD_CHROMA) && (mb_warn.mods & (MB_MOD_NOODLE | MB_MOD_MAPEXT)) ? " and Chroma" : "");
      if(mb_warn.levels_skipped) k += snprintf(np + k, nc - k, "%d level%s left out. ", mb_warn.levels_skipped, mb_warn.levels_skipped == 1 ? "" : "s");
      if(mb_warn.njs_fixed) k += snprintf(np + k, nc - k, "Notes keep one speed. ");
      if(mb_warn.jump_fixed) k += snprintf(np + k, nc - k, "Notes appear a bit earlier. ");
      if(mb_warn.walls_fixed) k += snprintf(np + k, nc - k, "%d wall%s reshaped. ", mb_warn.walls_fixed, mb_warn.walls_fixed == 1 ? "" : "s");
      if(mb_warn.walls_dropped) k += snprintf(np + k, nc - k, "%d wall%s left out. ", mb_warn.walls_dropped, mb_warn.walls_dropped == 1 ? "" : "s");
      if(mb_warn.notes_dropped) k += snprintf(np + k, nc - k, "%d note%s after the song end left out. ", mb_warn.notes_dropped, mb_warn.notes_dropped == 1 ? "" : "s");
      if(mb_warn.slider_dropped) k += snprintf(np + k, nc - k, "%d arc/chain%s left out. ", mb_warn.slider_dropped, mb_warn.slider_dropped == 1 ? "" : "s");
      if(mb_warn.light_dropped) k += snprintf(np + k, nc - k, "Some light effects were simplified. ");
      if(mb_warn.env_mixed) k += snprintf(np + k, nc - k, "One lighting environment is used for all levels. ");
      (void)k; }
    STEP("Done", 100);
done:
    if(rc) mb_song_free(out);
    for(int i = 0; i < Z.nv; i++) free(Z.vfile[i].d);
    jfree(info4); free(Z.z); free(infob.d); jfree(info); free(oggb.d); free(coverb.d); mb_pcm_free(pcm); free(bundle); free(png); free(wavp);
    for(int i = 0; i < nrec; i++){ jfree(rec[i].beat); jfree(rec[i].light); }
    free(maps); jfree(audio_json); jfree(ident); jfree(ninfo); free(title); free(author);
    if(un_ok) unity_free(&un);
    return rc;
}
void mb_song_free(MbSong *s){ for(int i = 0; i < s->nfiles; i++) free(s->files[i].data); memset(s, 0, sizeof *s); }

static int cmpname(const void *a, const void *b){ return strcmp(((const MbFile *)a)->name, ((const MbFile *)b)->name); }
uint8_t *mb_modsong_bytes(const MbSong *s, size_t *len){
    MbFile f[8]; memcpy(f, s->files, sizeof f); qsort(f, s->nfiles, sizeof *f, cmpname);
    Buf b = {0}; char line[512];
    b_put(&b, "MODSONG1\n", 9); int l = snprintf(line, sizeof line, "TITLE %s\n", s->title); b_put(&b, line, l);
    for(int i = 0; i < s->nfiles; i++){
        uint8_t h[32]; char hx[65]; mb_sha256(f[i].data, f[i].len, h); mb_hex(h, 32, hx);
        l = snprintf(line, sizeof line, "FILE %zu %s %s\n", f[i].len, hx, f[i].name); b_put(&b, line, l); b_put(&b, f[i].data, f[i].len);
    }
    b_put(&b, "END\n", 4); *len = b.n; return b.p;
}
