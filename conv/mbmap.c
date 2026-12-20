#include "mbmap.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FAIL(...) do { snprintf(err, es, __VA_ARGS__); return -1; } while(0)
MbWarn mb_warn;
static int is_int(const JV *v){ return v && v->t == J_INT; }
static int is_num(const JV *v){ return jis_num(v) && (v->t == J_INT || isfinite(v->f)); }
static int in_range(const JV *v, double lo, double hi){ return is_num(v) && jnum(v) >= lo && jnum(v) <= hi; }
static int int_in(const JV *v, long lo, long hi){ return is_int(v) && v->i >= lo && v->i <= hi; }

static const char *NATIVE[] = {"BTSEnvironment","BigMirrorEnvironment","BillieEnvironment","BritneyEnvironment","ColliderEnvironment","CrabRaveEnvironment","DaftPunkEnvironment","DefaultEnvironment","Dragons2Environment","DragonsEnvironment","EDMEnvironment","FitBeatEnvironment","GagaEnvironment","GreenDayEnvironment","GreenDayGrenadeEnvironment","HalloweenEnvironment","HipHopEnvironment","InterscopeEnvironment","KDAEnvironment","KaleidoscopeEnvironment","LatticeEnvironment","LinkinPark2Environment","LinkinParkEnvironment","LizzoEnvironment","MetallicaEnvironment","Monstercat2Environment","MonstercatEnvironment","NiceEnvironment","OriginsEnvironment","Panic2Environment","PanicEnvironment","PyroEnvironment","QueenEnvironment","RockMixtapeEnvironment","RocketEnvironment","SkrillexEnvironment","TheRollingStonesEnvironment","TheSecondEnvironment","TheWeekndEnvironment","TimbalandEnvironment","TriangleEnvironment","WeaveEnvironment", NULL};
int mb_is_native_environment(const char *n){ for(int i = 0; NATIVE[i]; i++) if(!strcmp(NATIVE[i], n)) return 1; return 0; }

double mb_njs(const char *diff, double v, char *err, size_t es, int *bad){
    const char *s = strrchr(diff, '/'); s = s ? s + 1 : diff; *bad = 0;
    if(!isfinite(v)){ snprintf(err, es, "Invalid note jump speed."); *bad = 1; return 0; }
    if(v <= 0) return !strcmp(s, "Expert") ? 12 : !strcmp(s, "ExpertPlus") ? 16 : 10;
    if(v < .1 || v > 100){ snprintf(err, es, "Note jump speed out of range."); *bad = 1; return 0; }
    return v;
}

static int validate_bookmarks(const JV *v, int legacy){
    if(!v || v->t != J_ARR || v->n > 10000) return 0;
    for(size_t i = 0; i < v->n; i++) if(v->v[i]->t != J_OBJ) return 0;
    (void)legacy; return 1;
}
/* validate_editor_metadata on a customData object */
static int editor_meta(const JV *c, char *err, size_t es){
    if(!c) return 0;
    if(c->t != J_OBJ) FAIL("V2 chart custom metadata must be an object");
    for(size_t i = 0; i < c->n; i++){
        const char *k = c->k[i]; const JV *v = c->v[i];
        if(!strcmp(k, "_bookmarks")){ if(!validate_bookmarks(v, 1)) FAIL("invalid editor bookmark list"); continue; }
        if(!strcmp(k, "_bookmarksUseOfficialBpmEvents") && v->t == J_BOOL) continue;
        if(!strcmp(k, "_atlasBeatsMap") && is_int(v) && v->i >= 0 && v->i <= 0xffffffffLL) continue;
        if(!strcmp(k, "_time") && is_num(v)) continue;
        if(!strcmp(k, "_BPMChanges") || !strcmp(k, "_bpmChanges")){
            if(v->t != J_ARR) FAIL("invalid V2 editor BPM marker list");
            for(size_t j = 0; j < v->n; j++){
                const JV *m = v->v[j];
                if(m->t != J_OBJ || !jget(m, "_time") || !jget(m, "_BPM")) FAIL("unsupported V2 editor BPM marker fields");
                for(size_t q = 0; q < m->n; q++){
                    if(strcmp(m->k[q], "_time") && strcmp(m->k[q], "_BPM") && strcmp(m->k[q], "_beatsPerBar") && strcmp(m->k[q], "_metronomeOffset")) FAIL("unsupported V2 editor BPM marker fields");
                    if(!is_num(m->v[q])) FAIL("invalid V2 editor BPM marker values");
                }
                if(jnum(jget(m, "_BPM")) <= 0) FAIL("invalid V2 editor BPM marker values");
            }
            continue;
        }
        if((!strcmp(k, "_requirements") || !strcmp(k, "_suggestions")) && v->t == J_ARR && v->n == 0) continue;
        FAIL("unsupported V2 chart custom metadata: %s", k);
    }
    return 0;
}
static int only_keys(const JV *o, const char *const *allowed){
    for(size_t i = 0; i < o->n; i++){ int ok = 0; for(int a = 0; allowed[a]; a++) if(!strcmp(o->k[i], allowed[a])) ok = 1; if(!ok) return 0; }
    return 1;
}

int mb_allow_rotations;
int mb_v2_to_v3(const JV *d, double base_bpm, JV **outp, char *err, size_t es){
    const JV *ver = jget(d, "_version");
    if(!ver || ver->t != J_STR || strncmp(ver->s, "2.", 2)) FAIL("requires V2 beatmap version 2.x");
    const JV *markers = jget(d, "_BPMChanges");
    if(markers){ JV *tmp = jobj(); jset(tmp, "_BPMChanges", jdup(markers)); int r = editor_meta(tmp, err, es); jfree(tmp); if(r) return -1;
        if(markers->n && (!(base_bpm > 0))) FAIL("unsupported top-level V2 BPM changes; runtime timing cannot be dropped");
        for(size_t i = 0; i < markers->n; i++) if(jnum(jget(markers->v[i], "_BPM")) != base_bpm) FAIL("unsupported top-level V2 BPM changes; runtime timing cannot be dropped"); }
    if(jget(d, "_customData") && editor_meta(jget(d, "_customData"), err, es)) return -1;
    const JV *w = jget(d, "_waypoints"); if(w && !(w->t == J_ARR && w->n == 0)) FAIL("nonempty V2 waypoints are unsupported");
    w = jget(d, "_specialEventsKeywordFilters"); if(w && !(w->t == J_OBJ && w->n == 0)) FAIL("unsupported nonempty V2 _specialEventsKeywordFilters");
    static const char *top[] = {"_version","_notes","_obstacles","_events","_BPMChanges","_bookmarks","_customData","_waypoints","_sliders","_specialEventsKeywordFilters", NULL};
    if(!only_keys(d, top)) FAIL("unsupported V2 fields");
    JV *out = jobj(); JV *cn = jarr(), *bn = jarr(), *ob = jarr(), *ev = jarr(), *rot = jarr(), *bpm = jarr(), *boost = jarr();
    jset(out, "version", jstr("3.3.0")); jset(out, "bpmEvents", bpm); jset(out, "colorBoostBeatmapEvents", boost);
    const JV *notes = jget(d, "_notes");
    static const char *nk[] = {"_time","_lineIndex","_lineLayer","_type","_cutDirection", NULL};
    for(size_t i = 0; notes && notes->t == J_ARR && i < notes->n; i++){
        const JV *n = notes->v[i]; const JV *ty = jget(n, "_type");
        if(n->t != J_OBJ || !only_keys(n, nk) || !is_int(ty) || !(ty->i == 0 || ty->i == 1 || ty->i == 3)) { jfree(out); jfree(cn); jfree(bn); jfree(ob); jfree(ev); FAIL("unsupported V2 note/mod data"); }
        const JV *t = jget(n, "_time"), *x = jget(n, "_lineIndex"), *y = jget(n, "_lineLayer"), *cd = jget(n, "_cutDirection");
        if(!t || !x || !y || (ty->i != 3 && !cd)){ jfree(out); jfree(cn); jfree(bn); jfree(ob); jfree(ev); FAIL("incomplete V2 note"); }
        JV *e = jobj(); jset(e, "b", jdup(t)); jset(e, "x", jdup(x)); jset(e, "y", jdup(y));
        if(ty->i == 3) jpush(bn, e); else { jset(e, "c", jint(ty->i)); jset(e, "d", jdup(cd)); jset(e, "a", jint(0)); jpush(cn, e); }
    }
    const JV *obs = jget(d, "_obstacles");
    static const char *ok_[] = {"_time","_lineIndex","_type","_duration","_width", NULL};
    for(size_t i = 0; obs && obs->t == J_ARR && i < obs->n; i++){
        const JV *o = obs->v[i]; const JV *ty = jget(o, "_type");
        int bad = o->t != J_OBJ || !only_keys(o, ok_) || !is_int(ty) || !(ty->i == 0 || ty->i == 1);
        const JV *t = jget(o, "_time"), *x = jget(o, "_lineIndex"), *du = jget(o, "_duration"), *wi = jget(o, "_width");
        if(!bad && (!t || !x || !du || !wi)) bad = 1;
        if(bad){ jfree(out); jfree(cn); jfree(bn); jfree(ob); jfree(ev); FAIL("unsupported V2 wall/mod data"); }
        /* the all-zero legacy placeholder is ignored */
        if(o->n == 5 && is_int(x) && x->i == 0 && ty->i == 0 && is_int(wi) && wi->i == 0 && is_num(t) && jnum(t) == 0 && is_num(du) && jnum(du) == 0) continue;
        int crouch = ty->i == 1; JV *e = jobj();
        jset(e, "b", jdup(t)); jset(e, "x", jdup(x)); jset(e, "y", jint(crouch ? 2 : 0)); jset(e, "d", jdup(du)); jset(e, "w", jdup(wi)); jset(e, "h", jint(crouch ? 3 : 5));
        jpush(ob, e);
    }
    const JV *evs = jget(d, "_events");
    static const char *ek[] = {"_time","_type","_value","_floatValue", NULL};
    for(size_t i = 0; evs && evs->t == J_ARR && i < evs->n; i++){
        const JV *e = evs->v[i]; const JV *ty = jget(e, "_type");
        if(e->t != J_OBJ || !only_keys(e, ek) || !is_int(ty)){ jfree(out); jfree(cn); jfree(bn); jfree(ob); jfree(ev); FAIL("unsupported V2 event/rotation/mod data"); }
        const JV *t = jget(e, "_time"), *v = jget(e, "_value");
        if((ty->i == 14 || ty->i == 15) && mb_allow_rotations){
            static const int deg[8] = {-60, -45, -30, -15, 15, 30, 45, 60};
            if(!t || !is_int(v) || v->i < 0 || v->i > 7){ jfree(out); jfree(cn); jfree(bn); jfree(ob); jfree(ev); jfree(rot); FAIL("invalid V2 rotation event"); }
            JV *r = jobj(); jset(r, "b", jdup(t)); jset(r, "e", jint(ty->i - 14)); jset(r, "r", jint(deg[v->i])); jpush(rot, r);
            continue;
        }
        if(ty->i == 100){   /* official BPM change (2.5 and later) */
            const JV *m = jget(e, "_floatValue"); if(!t || !m) continue;
            JV *r = jobj(); jset(r, "b", jdup(t)); jset(r, "m", jdup(m)); jpush(bpm, r); continue;
        }
        if(ty->i < 0 || ty->i > 13){ jfree(out); jfree(cn); jfree(bn); jfree(ob); jfree(ev); jfree(rot); FAIL("unsupported V2 event/rotation/mod data"); }
        if(!t || !v){ jfree(out); jfree(cn); jfree(bn); jfree(ob); jfree(ev); jfree(rot); FAIL("incomplete V2 event"); }
        if(ty->i == 5){   /* V3 keeps the second set of light colours in a list of its own */
            JV *r = jobj(); jset(r, "b", jdup(t)); jset(r, "o", jbool(is_num(v) && jnum(v) == 1)); jpush(boost, r); continue;
        }
        JV *o = jobj(); jset(o, "b", jdup(t)); jset(o, "et", jint(ty->i)); jset(o, "i", jdup(v));
        const JV *f = jget(e, "_floatValue"); jset(o, "f", f ? jdup(f) : jfloat(1.0));
        jpush(ev, o);
    }
    jset(out, "colorNotes", cn); jset(out, "bombNotes", bn); jset(out, "obstacles", ob); jset(out, "basicBeatmapEvents", ev);
    if(rot->n) jset(out, "rotationEvents", rot); else jfree(rot);
    {   /* arcs (2.6) */
        static const char *const from[] = {"_headTime","_colorType","_headLineIndex","_headLineLayer","_headCutDirection","_headControlPointLengthMultiplier","_headControlPointlengthMultiplier",
            "_tailTime","_tailLineIndex","_tailLineLayer","_tailCutDirection","_tailControlPointLengthMultiplier","_sliderMidAnchorMode"};
        static const char *const to[] = {"b","c","x","y","d","mu","mu","tb","tx","ty","tc","tmu","m"};
        const JV *sl = jget(d, "_sliders"); JV *res = jarr();
        for(size_t i = 0; sl && sl->t == J_ARR && i < sl->n; i++){
            if(sl->v[i]->t != J_OBJ) continue;
            JV *a = jobj(); for(int q = 0; q < 13; q++){ const JV *x = jget(sl->v[i], from[q]); if(x) jset(a, to[q], jdup(x)); }
            jpush(res, a);
        }
        if(res->n) jset(out, "sliders", res); else jfree(res);
    }
    *outp = out; return 0;
}

/* ---------- tempo ---------- */
typedef struct { double base; double beats[10002], secs[10002], bpms[10002]; size_t n; } Tempo;
static double tempo_time(const Tempo *t, double beat){
    size_t i = 0; for(size_t k = 0; k < t->n; k++) if(t->beats[k] <= beat) i = k;
    return t->secs[i] + (beat - t->beats[i]) * 60 / t->bpms[i];
}
static double baked(const Tempo *t, double beat){ return tempo_time(t, beat) * t->base / 60; }

static int validate_arcs(const JV *e, double maxbeat, char *err, size_t es){
    if(!e || e->t != J_ARR || e->n > 100000) FAIL("invalid sliders (arcs) list");
    static const char *shape[] = {"b","c","x","y","d","mu","tb","tx","ty","tc","tmu","m", NULL};
    for(size_t i = 0; i < e->n; i++){
        const JV *a = e->v[i];
        if(a->t != J_OBJ || a->n != 12 || !only_keys(a, shape)) FAIL("sliders (arc %zu): unsupported fields; vanilla V3 SliderData required", i);
        if(!in_range(jget(a, "b"), 0, maxbeat) || !in_range(jget(a, "tb"), 0, maxbeat)) FAIL("sliders (arc %zu): invalid beat", i);
        if(jnum(jget(a, "tb")) <= jnum(jget(a, "b"))) FAIL("sliders (arc %zu): tail beat must be after head beat", i);
        static const struct { const char *k; int m; } lim[] = {{"c",1},{"x",3},{"tx",3},{"y",2},{"ty",2},{"d",8},{"tc",8},{"m",2}};
        for(int q = 0; q < 8; q++) if(!int_in(jget(a, lim[q].k), 0, lim[q].m)) FAIL("sliders (arc %zu): invalid %s", i, lim[q].k);
        if(!in_range(jget(a, "mu"), -100, 100) || !in_range(jget(a, "tmu"), -100, 100)) FAIL("sliders (arc %zu): invalid multiplier", i);
    }
    return 0;
}

static const char *BOX_KEYS[] = {"lightColorEventBoxGroups", "lightRotationEventBoxGroups"};
static int has_boxes_(const JV *d){ for(int k = 0; k < 2; k++){ const JV *g = jget(d, BOX_KEYS[k]); if(g && g->t == J_ARR && g->n) return 1; } return 0; }
static int ease_ok(long v){ return (v >= -1 && v <= 30) || v == 100 || v == 101 || v == 102; }

typedef struct { const char *k; double lo, hi; int integer; } Fld;
static int record(const JV *v, const Fld *f, int nf, char *err, size_t es){
    if(!v || v->t != J_OBJ) FAIL("unsupported lighting fields");
    for(size_t i = 0; i < v->n; i++){ int ok = 0; for(int q = 0; q < nf; q++) if(!strcmp(f[q].k, v->k[i])) ok = 1; if(!ok) FAIL("unsupported lighting fields"); }
    for(int q = 0; q < nf; q++){
        const JV *x = jget(v, f[q].k); if(!x) continue;
        if(f[q].integer ? !is_int(x) : !is_num(x)) FAIL("invalid lighting %s", f[q].k);
        double n = jnum(x); if(!(n >= f[q].lo && n <= f[q].hi)) FAIL("invalid lighting %s", f[q].k);
        if(f[q].integer && f[q].lo == -1 && f[q].hi == 102 && !ease_ok(x->i)) FAIL("invalid lighting ease enum");
    }
    return 0;
}
static int validate_boxes(const JV *d, double maxbeat, char *err, size_t es){
    long total = 0;
    for(int kk = 0; kk < 2; kk++){
        const JV *groups = jget(d, BOX_KEYS[kk]); if(!groups) continue;
        if(groups->t != J_ARR || groups->n > 20000) FAIL("invalid lighting group list");
        int color = kk == 0;
        for(size_t gi = 0; gi < groups->n; gi++){
            const JV *g = groups->v[gi];
            static const Fld gf[] = {{"b", 0, 1e18, 0}, {"g", 0, 1023, 1}};
            if(g->t != J_OBJ) FAIL("unsupported lighting group fields");
            for(size_t i = 0; i < g->n; i++) if(strcmp(g->k[i], "b") && strcmp(g->k[i], "g") && strcmp(g->k[i], "e")) FAIL("unsupported lighting group fields");
            const JV *gb = jget(g, "b"); double start = 0;
            if(gb){ if(!in_range(gb, 0, maxbeat)) FAIL("invalid lighting group beat"); start = jnum(gb); }
            if(jget(g, "g") && !int_in(jget(g, "g"), 0, 1023)) FAIL("invalid lighting group ID");
            (void)gf;
            const JV *boxes = jget(g, "e"); if(!boxes) continue;
            if(boxes->t != J_ARR || boxes->n > 1024) FAIL("invalid lighting box list");
            for(size_t bi = 0; bi < boxes->n; bi++){
                const JV *box = boxes->v[bi]; total++;
                if(box->t != J_OBJ) FAIL("invalid lighting box object");
                Fld bf[12]; int nb = 0;
                bf[nb++] = (Fld){"w", 0, maxbeat, 0}; bf[nb++] = (Fld){"d", 0, 2, 1}; bf[nb++] = (Fld){"t", 0, 2, 1}; bf[nb++] = (Fld){"b", 0, 1, 1}; bf[nb++] = (Fld){"i", -1, 102, 1};
                if(color) bf[nb++] = (Fld){"r", -10000, 10000, 0}; else { bf[nb++] = (Fld){"s", -10000, 10000, 0}; bf[nb++] = (Fld){"a", 0, 2, 1}; bf[nb++] = (Fld){"r", 0, 1, 1}; }
                const char *ek = color ? "e" : "l";
                JV *flat = jobj(); for(size_t i = 0; i < box->n; i++) if(strcmp(box->k[i], "f") && strcmp(box->k[i], ek)) jset(flat, box->k[i], jdup(box->v[i]));
                int r = record(flat, bf, nb, err, es); jfree(flat); if(r) return -1;
                const JV *fl = jget(box, "f");
                if(fl){
                    static const Fld ff[] = {{"f",0,2,1},{"p",0,100000,1},{"t",0,100000,1},{"r",0,1,1},{"c",0,100000,1},{"n",0,3,1},{"s",-2147483648.0,2147483647.0,1},{"l",0,1,0},{"d",0,3,1}};
                    if(record(fl, ff, 9, err, es)) return -1;
                }
                const JV *evs = jget(box, ek); if(!evs) continue;
                if(evs->t != J_ARR || evs->n > 20000) FAIL("invalid lighting base-event list");
                for(size_t ei = 0; ei < evs->n; ei++){
                    const JV *e = evs->v[ei]; total++;
                    Fld ef[10]; int ne = 0; ef[ne++] = (Fld){"b", 0, maxbeat, 0};
                    if(color){ ef[ne++] = (Fld){"i",0,2,1}; ef[ne++] = (Fld){"c",-1,2,1}; ef[ne++] = (Fld){"s",0,100,0}; ef[ne++] = (Fld){"f",0,10000,1}; ef[ne++] = (Fld){"sb",0,100,0}; ef[ne++] = (Fld){"sf",0,10000,1}; }
                    else { ef[ne++] = (Fld){"p",0,1,1}; ef[ne++] = (Fld){"e",-1,102,1}; ef[ne++] = (Fld){"l",0,10000,1}; ef[ne++] = (Fld){"r",-100000,100000,0}; ef[ne++] = (Fld){"o",0,2,1}; }
                    if(record(e, ef, ne, err, es)) return -1;
                    const JV *eb = jget(e, "b");
                    if(start + (eb ? jnum(eb) : 0) > maxbeat + 1e-5) FAIL("lighting base event exceeds song");
                }
                if(total > 400000) FAIL("lighting event budget exceeded");
            }
        }
    }
    return 0;
}

/* Removes entries of an array that satisfy the predicate; returns how many were removed. */
static size_t compact(JV *arr, int (*drop)(const JV *e, double lim), double lim){
    if(!arr || arr->t != J_ARR) return 0;
    size_t w = 0;
    for(size_t i = 0; i < arr->n; i++){ if(drop(arr->v[i], lim)) jfree(arr->v[i]); else arr->v[w++] = arr->v[i]; }
    size_t gone = arr->n - w; arr->n = w; return gone;
}
static int late_b(const JV *e, double lim){ const JV *b = jget(e, "b"); return !b || !is_num(b) || jnum(b) > lim || jnum(b) < 0; }
static int late_tb(const JV *e, double lim){ const JV *b = jget(e, "b"), *t = jget(e, "tb"); return late_b(e, lim) || !t || !is_num(t) || jnum(t) > lim || jnum(t) <= jnum(b); }
static int bad_event(const JV *e, double lim){ const JV *t = jget(e, "et"); return late_b(e, lim) || !is_int(t) || (!(t->i >= 0 && t->i < 14) && !(t->i >= 16 && t->i < 20)) || !is_int(jget(e, "i")) || !in_range(jget(e, "f"), -100000, 100000); }
static void strip_boxes(JV *m){ for(int k = 0; k < 2; k++) if(jget(m, BOX_KEYS[k])) jset(m, BOX_KEYS[k], jarr()); }
void mb_strip_boxes(JV *m){ if(has_boxes_(m)) mb_warn.light_dropped = 1; strip_boxes(m); }
/* Walls the game cannot place as they are: shortened, split, or left out. */
static int fix_walls(JV *m, double maxbeat, char *err, size_t es){
    JV *src = jget(m, "obstacles"); if(!src) return 0;
    JV *out = jarr();
    for(size_t i = 0; i < src->n; i++){
        const JV *e = src->v[i];
        if(e->t != J_OBJ || !only_keys(e, (const char *[]){"b","x","y","d","w","h", NULL}) || e->n != 6){ jfree(out); FAIL("invalid wall"); }
        const JV *b = jget(e, "b"), *d = jget(e, "d");
        if(!is_num(b) || !is_num(d) || !is_int(jget(e, "x")) || !is_int(jget(e, "y")) || !is_int(jget(e, "w")) || !is_int(jget(e, "h"))){ jfree(out); FAIL("invalid wall"); }
        double bb = jnum(b), dd = jnum(d);
        long x = jget(e, "x")->i, y = jget(e, "y")->i, w = jget(e, "w")->i, h = jget(e, "h")->i;
        if(bb < 0 || bb > maxbeat || dd < 0 || w < 1 || h < 1 || y < 0 || y > 2){ mb_warn.walls_dropped++; continue; }
        int changed = 0;
        if(bb + dd > maxbeat){ dd = maxbeat - bb; changed = 1; }
        if(h > 5){ h = 5; changed = 1; }
        long x0 = x < -4 ? -4 : x, x1 = x + w > 8 ? 8 : x + w;
        if(x0 != x || x1 != x + w) changed = 1;
        if(x1 <= x0){ mb_warn.walls_dropped++; continue; }
        if(x1 - x0 > 4) changed = 1;
        if(changed) mb_warn.walls_fixed++;
        for(long px = x0; px < x1; px += 4){
            long pw = x1 - px > 4 ? 4 : x1 - px;
            JV *o = jobj(); jset(o, "b", jfloat(bb)); jset(o, "x", jint(px)); jset(o, "y", jint(y)); jset(o, "d", jfloat(dd)); jset(o, "w", jint(pw)); jset(o, "h", jint(h));
            jpush(out, o);
        }
    }
    jset(m, "obstacles", out);
    return 0;
}

static int basic_type_ok(long t){ return (t >= 0 && t < 14) || (t >= 16 && t < 20); }

int mb_v3_normalize(const JV *d, double bpm, JV **outp, char *err, size_t es){
    const JV *ver = jget(d, "version");
    if(!ver || ver->t != J_STR || strncmp(ver->s, "3.", 2)) FAIL("V3 beatmap required");
    static const char *known[] = {"version","colorNotes","bombNotes","obstacles","basicBeatmapEvents","bpmEvents","sliders","colorBoostBeatmapEvents","lightColorEventBoxGroups","lightRotationEventBoxGroups",
        "rotationEvents","burstSliders","waypoints","lightTranslationEventBoxGroups","vfxEventBoxGroups","customData","_customData","_fxEventsCollection","_beatmapColorSchemeIdx","_environmentNameIdx","basicEventTypesWithKeywords","useNormalEventsAsCompatibleEvents", NULL};
    for(int i = 0; i < 2; i++){ const char *k = i ? "_environmentNameIdx" : "_beatmapColorSchemeIdx"; const JV *x = jget(d, k); if(x && !(is_int(x) && x->i == 0)) FAIL("unsupported chart-level presentation index: %s", k); }
    for(size_t i = 0; i < d->n; i++){ int ok = 0; for(int a = 0; known[a]; a++) if(!strcmp(d->k[i], known[a])) ok = 1; if(!ok) mb_warn.light_dropped = 1; }   /* unknown top-level data is not gameplay */
    { static const char *aux[] = {"waypoints","lightTranslationEventBoxGroups","vfxEventBoxGroups", NULL};
      for(int a = 0; aux[a]; a++){ const JV *x = jget(d, aux[a]); if(x && x->n && (x->t == J_ARR || x->t == J_OBJ) && strcmp(aux[a], "waypoints")) mb_warn.light_dropped = 1; } }
    JV *w = jdup(d);
    { const JV *x = jget(w, "rotationEvents"); if(x && x->t != J_ARR) jset(w, "rotationEvents", jarr()); }
    static const struct { const char *k; const char *f[13]; } defs[] = {
        {"colorNotes", {"b","x","y","c","d","a", NULL}}, {"bombNotes", {"b","x","y", NULL}}, {"obstacles", {"b","x","y","d","w","h", NULL}},
        {"basicBeatmapEvents", {"b","et","i","f", NULL}}, {"sliders", {"b","c","x","y","d","mu","tb","tx","ty","tc","tmu","m", NULL}},
        {"burstSliders", {"b","x","y","c","d","tb","tx","ty","sc","s", NULL}}, {"rotationEvents", {"b","e","r", NULL}} };
    for(int k = 0; k < 7; k++){
        JV *arr = jget(w, defs[k].k); if(!arr) continue;
        if(arr->t != J_ARR || arr->n > 200000){ jfree(w); FAIL("invalid bounded V3 %s", defs[k].k); }
        for(size_t i = 0; i < arr->n; i++){
            JV *e = arr->v[i];
            { const JV *cdx = e->t == J_OBJ ? jget(e, "customData") : NULL;
              if(cdx && !(cdx->t == J_NULL || ((cdx->t == J_OBJ || cdx->t == J_ARR) && cdx->n == 0))){ jfree(w); FAIL("This map needs mods (custom object data). Mod-dependent maps cannot be installed."); }
              if(cdx){ for(size_t q = 0; q < e->n; q++) if(!strcmp(e->k[q], "customData")){ jfree(e->v[q]); jrelease(e->k[q]); for(size_t z = q + 1; z < e->n; z++){ e->k[z - 1] = e->k[z]; e->v[z - 1] = e->v[z]; } e->n--; break; } } }
            if(e->t != J_OBJ || !only_keys(e, defs[k].f)){ jfree(w); FAIL("unsupported V3 %s fields", defs[k].k); }
            for(int q = 0; defs[k].f[q]; q++) if(!jget(e, defs[k].f[q])) jset(e, defs[k].f[q], jint(0));
        }
    }
    JV *sl = jget(w, "sliders"); if(sl && validate_arcs(sl, 1000000, err, es)){ jfree(w); return -1; }
    { const JV *cd = jget(w, "_customData"); if(cd && ((cd->t == J_OBJ || cd->t == J_ARR) ? cd->n : 1)){ jfree(w); FAIL("unsupported legacy custom data"); } }
    { const JV *c = jget(w, "customData");
      if(c && c->t != J_OBJ){ jfree(w); FAIL("unsupported V3 custom/mod data"); }
      static const char *modkeys[] = {"customEvents","pointDefinitions","environment","materials","fakeColorNotes","fakeBombNotes","fakeObstacles","fakeBurstSliders", NULL};
      for(size_t i = 0; c && i < c->n; i++) for(int q = 0; modkeys[q]; q++) if(!strcmp(c->k[i], modkeys[q]) && c->v[i] && ((c->v[i]->t == J_ARR || c->v[i]->t == J_OBJ) ? c->v[i]->n : 1)){ jfree(w); FAIL("This map needs mods (custom effects). Mod-dependent maps cannot be installed."); } }
    { const JV *fx = jget(w, "_fxEventsCollection");
      if(fx){ /* FX events are light effects only: left out when present */
        for(size_t i = 0; fx->t == J_OBJ && i < fx->n; i++) if((fx->v[i]->t == J_ARR || fx->v[i]->t == J_OBJ) && fx->v[i]->n) mb_warn.light_dropped = 1; } }
    { const JV *kw = jget(w, "basicEventTypesWithKeywords");
      if(kw){ int ok = kw->t == J_OBJ && (kw->n == 0 || (kw->n == 1 && jget(kw, "d") && jget(kw, "d")->t == J_ARR && jget(kw, "d")->n == 0)); if(!ok) mb_warn.light_dropped = 1; } }
    { const JV *u = jget(w, "useNormalEventsAsCompatibleEvents"); if(u && u->t != J_BOOL) jset(w, "useNormalEventsAsCompatibleEvents", jbool(0)); }
    /* tempo */
    /* static: one conversion runs at a time */
    static Tempo T; memset(&T, 0, sizeof T); T.base = bpm; T.n = 1; T.beats[0] = 0; T.secs[0] = 0; T.bpms[0] = bpm;
    { const JV *be = jget(w, "bpmEvents");
      if(be && (be->t != J_ARR || be->n > 10000)){ jfree(w); FAIL("invalid BPM event list"); }
      double last = -1;
      for(size_t i = 0; be && i < be->n; i++){
        const JV *e = be->v[i];
        if(e->t != J_OBJ || !jget(e, "m") || !only_keys(e, (const char *[]){"b", "m", NULL})){ jfree(w); FAIL("invalid BPM event shape"); }
        const JV *bb = jget(e, "b"); double b = bb ? jnum(bb) : 0, m = jnum(jget(e, "m"));
        if((bb && !in_range(bb, 0, 1000000)) || !in_range(jget(e, "m"), 1, 1000000)){ jfree(w); FAIL("invalid BPM event value"); }
        if(b <= last){ jfree(w); FAIL("BPM events must be strictly increasing"); }
        last = b;
        if(b == 0) T.bpms[0] = m;
        else { double t = tempo_time(&T, b); T.beats[T.n] = b; T.secs[T.n] = t; T.bpms[T.n] = m; T.n++; }
      } }
    char berr[160];
    if(validate_boxes(w, 1000000, berr, sizeof berr)){ mb_warn.light_dropped = 1; strip_boxes(w); }
    int boxes = has_boxes_(w);
    if(boxes) for(size_t i = 0; i < T.n; i++) if(fabs(T.bpms[i] - T.bpms[0]) > 1e-6 + 1e-8 * fabs(T.bpms[0])){ mb_warn.light_dropped = 1; strip_boxes(w); boxes = 0; break; }
    JV *out = jobj(); jset(out, "version", jstr("3.3.0"));
    { const JV *u = jget(w, "useNormalEventsAsCompatibleEvents"); if(u) jset(out, "useNormalEventsAsCompatibleEvents", jdup(u)); }
    { const JV *bo = jget(w, "colorBoostBeatmapEvents");
      if(bo){
        if(bo->t != J_ARR || bo->n > 200000){ jfree(w); jfree(out); FAIL("invalid colorBoostBeatmapEvents list"); }
        JV *res = jarr();
        for(size_t i = 0; i < bo->n; i++){
            const JV *it = bo->v[i];
            if(it->t != J_OBJ || !only_keys(it, (const char *[]){"b", "o", NULL})){ jfree(w); jfree(out); jfree(res); FAIL("invalid colorBoostBeatmapEvents shape"); }
            const JV *bb = jget(it, "b"), *oo = jget(it, "o");
            if((bb && !in_range(bb, 0, 1000000)) || (oo && oo->t != J_BOOL)){ jfree(w); jfree(out); jfree(res); FAIL("invalid colorBoostBeatmapEvents value"); }
            JV *e = jobj(); jset(e, "b", jfloat(baked(&T, bb ? jnum(bb) : 0))); jset(e, "o", jbool(oo ? (int)oo->i : 0)); jpush(res, e);
        }
        if(res->n) jset(out, "colorBoostBeatmapEvents", res); else jfree(res);
      } }
    if(boxes){
        double factor = T.base / T.bpms[0];
        for(int k = 0; k < 2; k++){
            const JV *g = jget(w, BOX_KEYS[k]); JV *cp = g ? jdup(g) : jarr();
            for(size_t gi = 0; gi < cp->n; gi++){
                JV *gr = cp->v[gi]; const JV *b = jget(gr, "b"); jset(gr, "b", jfloat((b ? jnum(b) : 0) * factor));
                JV *bx = jget(gr, "e");
                for(size_t bi = 0; bx && bi < bx->n; bi++){
                    JV *box = bx->v[bi]; const JV *ww = jget(box, "w"); if(ww) jset(box, "w", jfloat(jnum(ww) * factor));
                    JV *ev = jget(box, k == 0 ? "e" : "l");
                    for(size_t ei = 0; ev && ei < ev->n; ei++){ const JV *eb = jget(ev->v[ei], "b"); jset(ev->v[ei], "b", jfloat((eb ? jnum(eb) : 0) * factor)); }
                }
            }
            jset(out, BOX_KEYS[k], cp);
        }
    }
    static const char *plain[] = {"colorNotes","bombNotes","obstacles","basicBeatmapEvents","sliders","burstSliders","rotationEvents", NULL};
    for(int k = 0; plain[k]; k++){
        const JV *src = jget(w, plain[k]); JV *cp = src ? jdup(src) : jarr();
        if(cp->t != J_ARR || cp->n > 200000){ jfree(w); jfree(out); jfree(cp); FAIL("invalid bounded V3 entries"); }
        for(size_t i = 0; i < cp->n; i++){
            JV *e = cp->v[i]; const JV *bb = jget(e, "b");
            if(!bb || !in_range(bb, 0, 1000000)){ jfree(w); jfree(out); jfree(cp); FAIL("invalid beat position; supported range is 0..1000000"); }
            double old = jnum(bb);
            if(!strcmp(plain[k], "sliders") || !strcmp(plain[k], "burstSliders")){ const JV *tb = jget(e, "tb"); if(!in_range(tb, 0, 1000000)){ jfree(w); jfree(out); jfree(cp); FAIL("invalid beat position"); } jset(e, "tb", jfloat(baked(&T, jnum(tb)))); }
            if(!strcmp(plain[k], "obstacles")){
                const JV *du = jget(e, "d"); if(!in_range(du, 0, 1000000)){ jfree(w); jfree(out); jfree(cp); FAIL("invalid wall duration"); }
                jset(e, "d", jfloat(baked(&T, old + jnum(du)) - baked(&T, old)));
            }
            jset(e, "b", jfloat(baked(&T, old)));
        }
        jset(out, plain[k], cp);
    }
    jfree(w); *outp = out; return 0;
}

int mb_map_finish(JV *m, double maxbeat, int *boxes_out, char *err, size_t es){
    static const char *allowed[] = {"version","colorNotes","bombNotes","obstacles","sliders","burstSliders","basicBeatmapEvents","colorBoostBeatmapEvents","bpmEvents","rotationEvents","waypoints","basicEventTypesWithKeywords","useNormalEventsAsCompatibleEvents","lightColorEventBoxGroups","lightRotationEventBoxGroups","lightTranslationEventBoxGroups", NULL};
    if(!only_keys(m, allowed)) FAIL("unknown V3 fields");
    const JV *u = jget(m, "useNormalEventsAsCompatibleEvents"); if(u && u->t != J_BOOL) jset(m, "useNormalEventsAsCompatibleEvents", jbool(0));
    /* Anything the game cannot place is shortened, split or left out, and counted in mb_warn. */
    mb_warn.notes_dropped += (int)compact(jget(m, "colorNotes"), late_b, maxbeat) + (int)compact(jget(m, "bombNotes"), late_b, maxbeat);
    mb_warn.slider_dropped += (int)compact(jget(m, "sliders"), late_tb, maxbeat) + (int)compact(jget(m, "burstSliders"), late_tb, maxbeat);
    mb_warn.light_dropped += (int)compact(jget(m, "basicBeatmapEvents"), bad_event, maxbeat) + (int)compact(jget(m, "colorBoostBeatmapEvents"), late_b, maxbeat);
    { char be[160]; if(validate_boxes(m, maxbeat, be, sizeof be)){ mb_warn.light_dropped++; strip_boxes(m); } }
    if(fix_walls(m, maxbeat, err, es)) return -1;
    const JV *notes = jget(m, "colorNotes");
    if(!notes || notes->t != J_ARR || notes->n < 1 || notes->n > 100000) FAIL("This difficulty has no color notes the game can play.");
    static const char *nk[] = {"b","x","y","c","d","a", NULL};
    for(size_t i = 0; i < notes->n; i++){
        const JV *n = notes->v[i];
        if(n->t != J_OBJ || n->n != 6 || !only_keys(n, nk)) FAIL("invalid V3 color-note shape");
        if(!in_range(jget(n, "b"), 0, maxbeat)) FAIL("A note has an invalid beat.");
        if(!in_range(jget(n, "a"), -180, 180)) FAIL("invalid note angle");
        static const struct { const char *k; int m; } lim[] = {{"x",3},{"y",2},{"c",1},{"d",8}};
        for(int q = 0; q < 4; q++) if(!int_in(jget(n, lim[q].k), 0, lim[q].m)) FAIL("invalid color-note %s", lim[q].k);
    }
    { const JV *sl = jget(m, "sliders"); if(sl && validate_arcs(sl, maxbeat, err, es)) return -1; }
    { const JV *ch = jget(m, "burstSliders");
      if(ch && (ch->t != J_ARR || ch->n > 100000)) FAIL("invalid chain list");
      for(size_t i = 0; ch && i < ch->n; i++){
        const JV *a = ch->v[i];
        if(a->t != J_OBJ || a->n != 10 || !only_keys(a, (const char *[]){"b","x","y","c","d","tb","tx","ty","sc","s", NULL})) FAIL("chain %zu: unsupported fields", i);
        if(!in_range(jget(a, "b"), 0, maxbeat) || !in_range(jget(a, "tb"), 0, maxbeat) || jnum(jget(a, "tb")) < jnum(jget(a, "b"))) FAIL("chain %zu: invalid beat", i);
        static const struct { const char *k; int lo, hi; } cl[] = {{"x",0,3},{"y",0,2},{"c",0,1},{"d",0,8},{"tx",0,3},{"ty",0,2},{"sc",2,128}};
        for(int q = 0; q < 7; q++) if(!int_in(jget(a, cl[q].k), cl[q].lo, cl[q].hi)) FAIL("chain %zu: invalid %s", i, cl[q].k);
        if(!in_range(jget(a, "s"), 0.001, 100)) FAIL("chain %zu: invalid squish", i);
      } }
    { const JV *bo = jget(m, "colorBoostBeatmapEvents");
      if(bo){ for(size_t i = 0; i < bo->n; i++) if(!in_range(jget(bo->v[i], "b"), 0, maxbeat)) FAIL("invalid boost beat"); } }
    { JV *ro = jget(m, "rotationEvents");
      if(ro){
        compact(ro, late_b, maxbeat);   /* rotations after the end of the song change nothing */
        if(ro->t != J_ARR || ro->n > 20000) FAIL("invalid rotation list");
        for(size_t i = 0; i < ro->n; i++){
          const JV *e = ro->v[i];
          if(e->t != J_OBJ || e->n != 3 || !only_keys(e, (const char *[]){"b","e","r", NULL}) || !in_range(jget(e, "b"), 0, maxbeat)) FAIL("invalid rotation event");
          if(!int_in(jget(e, "e"), 0, 1) || !in_range(jget(e, "r"), -360, 360)) FAIL("invalid rotation event value");
        } } }
    *boxes_out = has_boxes_(m);
    const JV *b = jget(m, "bombNotes");
    for(size_t i = 0; b && i < b->n; i++){ const JV *e = b->v[i];
        if(e->t != J_OBJ || e->n != 3 || !only_keys(e, (const char *[]){"b","x","y", NULL}) || !in_range(jget(e, "b"), 0, maxbeat) || !int_in(jget(e, "x"), 0, 3) || !int_in(jget(e, "y"), 0, 2)) FAIL("invalid bomb"); }
    b = jget(m, "obstacles");
    for(size_t i = 0; b && i < b->n; i++){ const JV *e = b->v[i];
        if(e->t != J_OBJ || e->n != 6 || !only_keys(e, (const char *[]){"b","x","y","d","w","h", NULL}) || !in_range(jget(e, "b"), 0, maxbeat)) FAIL("invalid wall");
        if(!in_range(jget(e, "d"), 0, maxbeat - jnum(jget(e, "b")) + 1e-9)) FAIL("A wall has an invalid length.");
        if(!int_in(jget(e, "x"), -4, 7) || !int_in(jget(e, "y"), 0, 2) || !int_in(jget(e, "w"), 1, 4) || !int_in(jget(e, "h"), 1, 5)) FAIL("Unsupported wall geometry.");
        if(jget(e, "x")->i + jget(e, "w")->i > 8) FAIL("wall exceeds bounded vanilla extent"); }
    b = jget(m, "basicBeatmapEvents");
    for(size_t i = 0; b && i < b->n; i++){ const JV *e = b->v[i];
        if(e->t != J_OBJ || e->n != 4 || !only_keys(e, (const char *[]){"b","et","i","f", NULL}) || !in_range(jget(e, "b"), 0, maxbeat)) FAIL("invalid basic event");
        if(!is_int(jget(e, "et")) || !basic_type_ok(jget(e, "et")->i) || !is_int(jget(e, "i"))) FAIL("unsupported lighting event type/value");
        if(!in_range(jget(e, "f"), -100000, 100000)) FAIL("invalid basic event float"); }
    static const char *comp[] = {"bombNotes","obstacles","sliders","burstSliders","bpmEvents","rotationEvents","waypoints","basicBeatmapEvents","colorBoostBeatmapEvents","lightColorEventBoxGroups","lightRotationEventBoxGroups","lightTranslationEventBoxGroups", NULL};
    for(int k = 0; comp[k]; k++) if(!jget(m, comp[k])) jset(m, comp[k], jarr());
    { JV *kw = jobj(); JV *d = jarr(); jset(kw, "d", d); jset(m, "basicEventTypesWithKeywords", kw); }
    if(!jget(m, "useNormalEventsAsCompatibleEvents")) jset(m, "useNormalEventsAsCompatibleEvents", jbool(0));
    return 0;
}

JV *mb_lightshow(const JV *m){
    static const char *keys[] = {"basicBeatmapEvents","colorBoostBeatmapEvents","lightColorEventBoxGroups","lightRotationEventBoxGroups","lightTranslationEventBoxGroups", NULL};
    JV *o = jobj(); jset(o, "version", jstr("3.3.0"));
    for(int k = 0; keys[k]; k++){ const JV *x = jget(m, keys[k]); jset(o, keys[k], x ? jdup(x) : jarr()); }
    const JV *u = jget(m, "useNormalEventsAsCompatibleEvents"); if(u) jset(o, "useNormalEventsAsCompatibleEvents", jdup(u));
    return o;
}
