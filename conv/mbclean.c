/* Makes real-world BeatSaver charts fit the strict checks in mbmap.c: mod data is taken off, odd values are repaired and
   single broken objects are left out, instead of refusing the whole level. Clean charts pass through unchanged. */
#include "mbmap.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void jdel(JV *o, const char *key){
    for(size_t i = 0; i < o->n; i++) if(!strcmp(o->k[i], key)){
        jfree(o->v[i]); jrelease(o->k[i]);
        for(size_t z = i + 1; z < o->n; z++){ o->k[z - 1] = o->k[z]; o->v[z - 1] = o->v[z]; }
        o->n--; return;
    }
}
static void keep_only(JV *o, const char *const *keys){
    for(size_t i = 0; i < o->n; ){
        int ok = 0; for(int a = 0; keys[a]; a++) if(!strcmp(o->k[i], keys[a])) ok = 1;
        if(ok) { i++; continue; }
        jfree(o->v[i]); jrelease(o->k[i]);
        for(size_t z = i + 1; z < o->n; z++){ o->k[z - 1] = o->k[z]; o->v[z - 1] = o->v[z]; }
        o->n--;
    }
}
static int finite_num(const JV *v){ return v && jis_num(v) && isfinite(jnum(v)); }
/* Missing = the default 0; returns 0 when the value is not a usable number. */
static int num(const JV *o, const char *k, double *out){ const JV *v = jget(o, k); if(!v){ *out = 0; return 1; } if(!finite_num(v)) return 0; *out = jnum(v); return 1; }
/* Turns a whole-valued or fractional number into an integer field. */
static int make_int(JV *o, const char *k, double lo, double hi){
    const JV *v = jget(o, k); double d;
    if(!v) return lo <= 0 && hi >= 0;
    if(!finite_num(v)) return 0;
    d = jnum(v); if(d < lo || d > hi) return 0;
    if(v->t != J_INT) jset(o, k, jint((int64_t)lround(d)));
    return 1;
}
static int truthy(const JV *v){ return v && ((v->t == J_BOOL && v->i) || (jis_num(v) && jnum(v) != 0)); }
static int is_false(const JV *v){ return v && ((v->t == J_BOOL && !v->i) || (jis_num(v) && jnum(v) == 0)); }

/* ---- Noodle Extensions / Mapping Extensions placement -> the normal 4 x 3 grid ---- */
typedef struct { int real, off, moved; } Grid;
static double me_cell(double v){ return v >= 1000 ? (v - 1000) / 1000 : v <= -1000 ? (v + 1000) / 1000 : v; }
/* Puts an object on the grid. 1 = it was (almost) on a grid cell, 0 = somewhere in between or outside. */
static int to_grid(JV *e, const char *kx, const char *ky, const JV *pos, int *moved){
    double x = 0, y = 0; if(!num(e, kx, &x) || !num(e, ky, &y)) { x = y = 0; *moved = 1; }
    double ox = x, oy = y;
    x = me_cell(x); y = me_cell(y);
    if(pos && pos->t == J_ARR){
        if(pos->n > 0 && finite_num(pos->v[0])) x = jnum(pos->v[0]) + 2;
        if(pos->n > 1 && finite_num(pos->v[1])) y = jnum(pos->v[1]);
    }
    double rx = floor(x + .5), ry = floor(y + .5);
    int on = fabs(x - rx) <= .26 && fabs(y - ry) <= .26 && rx >= 0 && rx <= 3 && ry >= 0 && ry <= 2;
    rx = rx < 0 ? 0 : rx > 3 ? 3 : rx; ry = ry < 0 ? 0 : ry > 2 ? 2 : ry;
    if(rx != ox){ jset(e, kx, jint((int64_t)rx)); *moved = 1; }
    if(ry != oy){ jset(e, ky, jint((int64_t)ry)); *moved = 1; }
    make_int(e, kx, 0, 3); make_int(e, ky, 0, 2);
    return on;
}
static void fix_cut(JV *e, const char *k){
    double d; if(!num(e, k, &d)) d = 8;
    if(d >= 0 && d <= 8){ make_int(e, k, 0, 8); return; }
    /* Mapping Extensions: 1000..1360 is an angle, 0 = down, clockwise */
    static const int dir[8] = {1, 6, 2, 4, 0, 5, 3, 7};
    jset(e, k, jint(d >= 1000 && d <= 1360 ? dir[(int)lround((d - 1000) / 45) % 8] : 8));
}
/* Two notes that ended up in the same cell at the same moment cannot both be hit: the first one stays. */
static void dedupe(JV *a, const char *kb, const char *kx, const char *ky){
    size_t w = 0;
    for(size_t i = 0; i < a->n; i++){
        double b, x, y, b2, x2, y2; int dup = 0;
        num(a->v[i], kb, &b); num(a->v[i], kx, &x); num(a->v[i], ky, &y);
        for(size_t j = w; j > 0 && w - j < 24 && !dup; j--){ num(a->v[j - 1], kb, &b2); num(a->v[j - 1], kx, &x2); num(a->v[j - 1], ky, &y2); dup = fabs(b - b2) < 1e-3 && x == x2 && y == y2; }
        if(dup){ jfree(a->v[i]); mb_warn.notes_dropped++; } else a->v[w++] = a->v[i];
    }
    a->n = w;
}
/* Walls with Noodle data are decoration: they would stand in the way on the normal grid. */
static int noodle_wall(const JV *cd){
    static const char *k[] = {"_position","_scale","_animation","_track","_fake","_interactable","_rotation","_localRotation",
        "coordinates","size","animation","track","uninteractable","worldRotation","localRotation", NULL};
    if(cd && cd->t == J_OBJ) for(int i = 0; k[i]; i++) if(jget(cd, k[i])) return 1;
    return 0;
}
#define EACH(arr_, ...) do { JV *a_ = (arr_); if(a_ && a_->t == J_ARR){ size_t w_ = 0; \
    for(size_t i_ = 0; i_ < a_->n; i_++){ JV *e = a_->v[i_]; int drop = e->t != J_OBJ; if(!drop) __VA_ARGS__ \
        if(drop) jfree(e); else a_->v[w_++] = e; } a_->n = w_; } } while(0)

static int verdict(const Grid *g){ return g->real && g->off * 100 > g->real * 35 ? -1 : 0; }

int mb_clean_v2(JV *d, int rotations){
    if(!d || d->t != J_OBJ) return 0;
    const JV *ver = jget(d, "_version");
    if(!ver || ver->t != J_STR || !strncmp(ver->s, "1.", 2)) jset(d, "_version", jstr("2.0.0"));   /* the first BeatSaver maps: same layout */
    keep_only(d, (const char *[]){"_version","_notes","_obstacles","_events","_sliders", NULL});
    Grid g = {0};
    EACH(jget(d, "_notes"), {
        const JV *cd = jget(e, "_customData"), *pos = cd && cd->t == J_OBJ ? jget(cd, "_position") : NULL; double t, b; int moved = 0;
        if(cd && cd->t == J_OBJ && (truthy(jget(cd, "_fake")) || is_false(jget(cd, "_interactable")))) drop = 1;
        else if(!num(e, "_type", &t) || !(t == 0 || t == 1 || t == 3) || !num(e, "_time", &b) || b < 0) drop = 1;
        else {
            int on = to_grid(e, "_lineIndex", "_lineLayer", pos, &moved);
            if(moved) g.moved = 1;
            make_int(e, "_type", 0, 3);
            static const char *const k0[] = {"_time","_lineIndex","_lineLayer","_type"};
            for(int q = 0; q < 4; q++) if(!jget(e, k0[q])) jset(e, k0[q], jint(0));
            if(t == 3){ if(!on) drop = 1; } else { g.real++; if(!on) g.off++; fix_cut(e, "_cutDirection"); if(!jget(e, "_cutDirection")) jset(e, "_cutDirection", jint(0)); }
            keep_only(e, (const char *[]){"_time","_lineIndex","_lineLayer","_type","_cutDirection", NULL});
        }
    });
    if(g.moved && jget(d, "_notes") && jget(d, "_notes")->t == J_ARR) dedupe(jget(d, "_notes"), "_time", "_lineIndex", "_lineLayer");
    EACH(jget(d, "_obstacles"), {
        double b; double du; double ty;
        if(noodle_wall(jget(e, "_customData"))) { drop = 1; mb_warn.walls_dropped++; }
        else if(!num(e, "_type", &ty) || !(ty == 0 || ty == 1) || !num(e, "_time", &b) || b < 0 || !num(e, "_duration", &du) || du < 0 ||
                !make_int(e, "_type", 0, 1) || !make_int(e, "_lineIndex", -900, 900) || !make_int(e, "_width", -900, 900)) { drop = 1; mb_warn.walls_dropped++; }
        else {
            keep_only(e, (const char *[]){"_time","_lineIndex","_type","_duration","_width", NULL});
            static const char *const k0[] = {"_time","_lineIndex","_type","_duration","_width"};
            for(int q = 0; q < 5; q++) if(!jget(e, k0[q])) jset(e, k0[q], jint(0));
        }
    });
    EACH(jget(d, "_events"), {
        double b = 0; double t = 0; double v = 0;
        if(!num(e, "_type", &t) || t != floor(t) || !num(e, "_time", &b) || !num(e, "_value", &v) || b < 0) drop = 1;
        else if(t == 100){ double m; if(!num(e, "_floatValue", &m) || m < 1) drop = 1; }                 /* official BPM change */
        else if(t == 14 || t == 15) drop = !rotations || v < 0 || v > 7;
        else if(t < 0 || t > 13 || fabs(v) >= 2000000000.0){ drop = 1; }                                  /* mod-only lights, old Chroma colours */
        if(!drop){
            make_int(e, "_type", 0, 100); make_int(e, "_value", -2e9, 2e9);
            if(jget(e, "_floatValue") && !finite_num(jget(e, "_floatValue"))) jdel(e, "_floatValue");
            keep_only(e, (const char *[]){"_time","_type","_value","_floatValue", NULL});
            if(!jget(e, "_time")) jset(e, "_time", jint(0));
            if(!jget(e, "_value")) jset(e, "_value", jint(0));
            if(!jget(e, "_type")) jset(e, "_type", jint(0));
        } else if(t != 14 && t != 15) mb_warn.light_dropped++;
    });
    return verdict(&g);
}

static int by_beat(const void *a, const void *b){ double x, y; num(*(JV *const *)a, "b", &x); num(*(JV *const *)b, "b", &y); return x < y ? -1 : x > y; }

int mb_clean_v3(JV *d){
    if(!d || d->t != J_OBJ) return 0;
    static const char *gone[] = {"customData","_customData","_beatmapColorSchemeIdx","_environmentNameIdx", NULL};
    for(int i = 0; gone[i]; i++) jdel(d, gone[i]);
    static const char *lists[] = {"colorNotes","bombNotes","obstacles","basicBeatmapEvents","bpmEvents","sliders","burstSliders","rotationEvents","colorBoostBeatmapEvents", NULL};
    for(int i = 0; lists[i]; i++){ const JV *x = jget(d, lists[i]); if(x && x->t != J_ARR) jdel(d, lists[i]); }
    Grid g = {0};
    for(int bombs = 0; bombs < 2; bombs++){
        EACH(jget(d, bombs ? "bombNotes" : "colorNotes"), {
            const JV *cd = jget(e, "customData"), *pos = cd && cd->t == J_OBJ ? jget(cd, "coordinates") : NULL; double b; int moved = 0;
            if((cd && cd->t == J_OBJ && truthy(jget(cd, "uninteractable"))) || !num(e, "b", &b) || b < 0) drop = 1;
            else if(!bombs && !make_int(e, "c", 0, 1)) drop = 1;
            else {
                int on = to_grid(e, "x", "y", pos, &moved);
                if(moved && !bombs) g.moved = 1;
                if(bombs){ if(!on) drop = 1; }
                else {
                    g.real++; if(!on) g.off++;
                    fix_cut(e, "d");
                    double a; if(!num(e, "a", &a)) jset(e, "a", jint(0)); else if(a < -180 || a > 180) jset(e, "a", jfloat(remainder(a, 360)));
                }
                keep_only(e, bombs ? (const char *[]){"b","x","y", NULL} : (const char *[]){"b","x","y","c","d","a", NULL});
            }
        });
    }
    if(g.moved) dedupe(jget(d, "colorNotes"), "b", "x", "y");
    EACH(jget(d, "obstacles"), {
        double b; double du;
        if(noodle_wall(jget(e, "customData")) || !num(e, "b", &b) || b < 0 || !num(e, "d", &du) || du < 0 || !make_int(e, "x", -900, 900) ||
           !make_int(e, "y", -900, 900) || !make_int(e, "w", -900, 900) || !make_int(e, "h", -900, 900)){ drop = 1; mb_warn.walls_dropped++; }
        else keep_only(e, (const char *[]){"b","x","y","d","w","h", NULL});
    });
    EACH(jget(d, "basicBeatmapEvents"), {
        double b; double f;
        if(!num(e, "b", &b) || b < 0 || !num(e, "f", &f) || !make_int(e, "et", 0, 100) || !make_int(e, "i", -2e9, 2e9)){ drop = 1; mb_warn.light_dropped++; }
        else keep_only(e, (const char *[]){"b","et","i","f", NULL});
    });
    EACH(jget(d, "colorBoostBeatmapEvents"), {
        double b; const JV *o = jget(e, "o");
        if(!num(e, "b", &b) || b < 0) drop = 1;
        else { if(o && o->t != J_BOOL) jset(e, "o", jbool(truthy(o))); keep_only(e, (const char *[]){"b","o", NULL}); }
    });
    EACH(jget(d, "rotationEvents"), {
        double b; double r;
        if(!num(e, "b", &b) || b < 0 || !num(e, "r", &r) || fabs(r) > 360 || !make_int(e, "e", 0, 1)) drop = 1;
        else keep_only(e, (const char *[]){"b","e","r", NULL});
    });
    EACH(jget(d, "sliders"), {
        double b; double tb; int mv = 0;
        static const char *const mk[] = {"mu", "tmu"};
        if(!num(e, "b", &b) || !num(e, "tb", &tb) || b < 0 || tb <= b || !make_int(e, "c", 0, 1) || !make_int(e, "m", 0, 2)){ drop = 1; mb_warn.slider_dropped++; }
        else {
            to_grid(e, "x", "y", NULL, &mv); to_grid(e, "tx", "ty", NULL, &mv); fix_cut(e, "d"); fix_cut(e, "tc");
            for(int q = 0; q < 2; q++){ double m; if(!num(e, mk[q], &m)) jset(e, mk[q], jint(1)); else if(fabs(m) > 100) jset(e, mk[q], jint(m < 0 ? -100 : 100)); }
            keep_only(e, (const char *[]){"b","c","x","y","d","mu","tb","tx","ty","tc","tmu","m", NULL});
        }
    });
    EACH(jget(d, "burstSliders"), {
        double b; double tb; double s = 1; int mv = 0;
        if(!num(e, "b", &b) || !num(e, "tb", &tb) || b < 0 || tb <= b || !make_int(e, "c", 0, 1) || !jget(e, "sc") || !make_int(e, "sc", 2, 128) || (jget(e, "s") && (!num(e, "s", &s) || s <= 0))){ drop = 1; mb_warn.slider_dropped++; }
        else {
            to_grid(e, "x", "y", NULL, &mv); to_grid(e, "tx", "ty", NULL, &mv); fix_cut(e, "d");
            if(!jget(e, "s")) jset(e, "s", jint(1)); else if(s < .001) jset(e, "s", jfloat(.001)); else if(s > 100) jset(e, "s", jint(100));
            keep_only(e, (const char *[]){"b","x","y","c","d","tb","tx","ty","sc","s", NULL});
        }
    });
    JV *be = jget(d, "bpmEvents");
    if(be){
        EACH(be, { double b; double m; if(!num(e, "b", &b) || b < 0 || !num(e, "m", &m) || m < 1 || m > 1000000) drop = 1; else keep_only(e, (const char *[]){"b","m", NULL}); });
        int sorted = 1; for(size_t i = 1; i < be->n; i++) if(by_beat(&be->v[i - 1], &be->v[i]) >= 0) sorted = 0;
        if(!sorted){
            /* stable for equal beats is not needed: the game uses one tempo per moment */
            qsort(be->v, be->n, sizeof *be->v, by_beat);
            size_t w = 0; for(size_t i = 0; i < be->n; i++){ if(w && by_beat(&be->v[w - 1], &be->v[i]) == 0) jfree(be->v[i]); else be->v[w++] = be->v[i]; }
            be->n = w;
        }
    }
    return verdict(&g);
}
