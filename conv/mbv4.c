#include "mbv4.h"
#include "mbmap.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FAIL(...) do { snprintf(err, es, __VA_ARGS__); rc = -1; goto done; } while(0)
static double num(const JV *o, const char *k, double def){ const JV *v = o ? jget(o, k) : NULL; return v && jis_num(v) && isfinite(jnum(v)) ? jnum(v) : def; }
static int is_whole(const JV *v){ return v && (v->t == J_INT || (v->t == J_FLOAT && isfinite(v->f) && v->f == floor(v->f))); }
static const JV *arr(const JV *o, const char *k){ const JV *v = o ? jget(o, k) : NULL; return v && v->t == J_ARR ? v : NULL; }

int mb_v4_tempo(const JV *a, JV **events, char *err, size_t es){
    int rc = 0; JV *ev = jarr();
    const JV *ver = a ? jget(a, "version") : NULL;
    if(!a || a->t != J_OBJ || !ver || ver->t != J_STR || strncmp(ver->s, "4.", 2)) FAIL("The map's audio data file is not a v4 file.");
    double rate = num(a, "songFrequency", 0);
    const JV *r = arr(a, "bpmData");
    if(!(rate >= 1 && rate <= 192000) || !r || !r->n || r->n > 10000) FAIL("The map's tempo information is not valid.");
    double last = -1;
    for(size_t i = 0; i < r->n; i++){
        const JV *g = r->v[i]; if(g->t != J_OBJ) FAIL("The map's tempo information is not valid.");
        double si = num(g, "si", 0), ei = num(g, "ei", 0), sb = num(g, "sb", 0), eb = num(g, "eb", 0);
        if(!(ei > si) || !(eb > sb) || sb < 0) continue;      /* empty or reversed regions carry no tempo */
        double bpm = (eb - sb) * rate * 60 / (ei - si);
        if(!(bpm >= 1 && bpm <= 1000)) FAIL("The map's tempo is outside 1..1000 BPM.");
        double b = ev->n ? sb : 0;                               /* the first region sets the starting tempo */
        if(ev->n && b <= last) continue;
        JV *e = jobj(); jset(e, "b", jfloat(b)); jset(e, "m", jfloat(bpm)); jpush(ev, e); last = b;
    }
    if(!ev->n) FAIL("The map's tempo information is empty.");
done:
    if(rc){ jfree(ev); return -1; }
    *events = ev; return 0;
}

/* Row of a metadata table; a missing table or row 0 means all defaults. */
static const JV *row(const JV *chart, const char *table, double idx, int *ok){
    const JV *t = arr(chart, table); *ok = 1;
    if(!is_whole(&(JV){.t = J_FLOAT, .f = idx}) || idx < 0){ *ok = 0; return NULL; }
    if(!t || !t->n){ if(idx != 0) *ok = 0; return NULL; }
    if(idx >= t->n){ *ok = 0; return NULL; }
    return t->v[(size_t)idx];
}
static int plain_item(const JV *e, const char **ok_keys){
    if(!e || e->t != J_OBJ) return 0;
    for(size_t i = 0; i < e->n; i++){ int f = 0; for(int q = 0; ok_keys[q]; q++) if(!strcmp(ok_keys[q], e->k[i])) f = 1; if(!f) return 0; }
    return 1;
}
static JV *ifield(double v){ return jint((long)v); }

int mb_v4_to_v3(const JV *chart, const JV *light, const JV *events, JV **out, char *err, size_t es){
    int rc = 0; JV *o = jobj(); int ok;
    const JV *ver = chart ? jget(chart, "version") : NULL;
    if(!chart || chart->t != J_OBJ || !ver || ver->t != J_STR || strncmp(ver->s, "4.", 2)) FAIL("This is not a v4 beatmap file.");
    { const JV *nj = arr(chart, "njsEvents"); if(nj && nj->n) FAIL("This map changes the note jump speed during the song, which is not supported yet."); }
    /* 90/360 maps: the spawn rotations become V3 rotation events; the per-object rotations are recomputed by the game from them. */
    const JV *spawn = arr(chart, "spawnRotations"); int rotating = spawn && spawn->n > 0;
    { const JV *cd = jget(chart, "customData");
      if(cd && cd->t == J_OBJ) for(size_t i = 0; i < cd->n; i++){
        static const char *mods[] = {"customEvents","pointDefinitions","environment","fakeColorNotes","fakeBombNotes","fakeObstacles","fakeBurstSliders", NULL};
        for(int q = 0; mods[q]; q++) if(!strcmp(cd->k[i], mods[q]) && cd->v[i] && ((cd->v[i]->t == J_ARR || cd->v[i]->t == J_OBJ) ? cd->v[i]->n : 1)) FAIL("This map needs mods (custom effects). Mod-dependent maps cannot be installed."); } }
    jset(o, "version", jstr("3.3.0")); jset(o, "bpmEvents", jdup(events));
    static const char *itemkeys[] = {"b", "r", "i", NULL};
    /* ---- notes, bombs, walls ---- */
    static const struct { const char *list, *data, *out; } cat[] = {{"colorNotes", "colorNotesData", "colorNotes"}, {"bombNotes", "bombNotesData", "bombNotes"}, {"obstacles", "obstaclesData", "obstacles"}};
    for(int c = 0; c < 3; c++){
        const JV *items = arr(chart, cat[c].list); JV *res = jarr(); jset(o, cat[c].out, res);
        for(size_t i = 0; items && i < items->n; i++){
            const JV *e = items->v[i];
            if(!plain_item(e, itemkeys)) FAIL("This map needs mods (custom object data). Mod-dependent maps cannot be installed.");
            if(!rotating && num(e, "r", 0) != 0) FAIL("This map rotates objects without spawn rotations, which is not supported.");
            const JV *m = row(chart, cat[c].data, num(e, "i", 0), &ok); if(!ok) FAIL("The map refers to a missing %s entry.", cat[c].data);
            JV *n = jobj(); jset(n, "b", jfloat(num(e, "b", 0)));
            jset(n, "x", ifield(num(m, "x", 0))); jset(n, "y", ifield(num(m, "y", 0)));
            if(c == 0){ jset(n, "c", ifield(num(m, "c", 0))); jset(n, "d", ifield(num(m, "d", 0))); jset(n, "a", ifield(num(m, "a", 0))); }
            if(c == 2){ jset(n, "d", jfloat(num(m, "d", 0))); jset(n, "w", ifield(num(m, "w", 0))); jset(n, "h", ifield(num(m, "h", 0))); }
            jpush(res, n);
        }
    }
    /* ---- spawn rotations (90/360) ---- */
    { JV *res = jarr(); jset(o, "rotationEvents", res);
      for(size_t i = 0; rotating && i < spawn->n; i++){
        const JV *e = spawn->v[i];
        if(!plain_item(e, (const char *[]){"b", "i", NULL})) FAIL("This map needs mods (custom rotation data).");
        const JV *d = row(chart, "spawnRotationsData", num(e, "i", 0), &ok); if(!ok) FAIL("A rotation refers to missing rotation data.");
        if(!plain_item(d, (const char *[]){"t", "r", NULL})) FAIL("This map needs mods (custom rotation data).");
        double t = num(d, "t", 0); if(t != 0 && t != 1) FAIL("A rotation has an invalid execution time.");
        JV *r = jobj(); jset(r, "b", jfloat(num(e, "b", 0))); jset(r, "e", jint((long)t)); jset(r, "r", jfloat(num(d, "r", 0))); jpush(res, r);
      } }
    /* ---- arcs and chains ---- */
    { const JV *items = arr(chart, "arcs"); JV *res = jarr(); jset(o, "sliders", res);
      static const char *ak[] = {"hb", "tb", "hr", "tr", "hi", "ti", "ai", NULL};
      for(size_t i = 0; items && i < items->n; i++){
        const JV *e = items->v[i];
        if(!plain_item(e, ak)) FAIL("This map needs mods (custom arc data).");
        if(!rotating && (num(e, "hr", 0) != 0 || num(e, "tr", 0) != 0)) FAIL("This map rotates objects without spawn rotations, which is not supported.");
        const JV *h = row(chart, "colorNotesData", num(e, "hi", 0), &ok); if(!ok) FAIL("An arc refers to a missing note.");
        const JV *t = row(chart, "colorNotesData", num(e, "ti", 0), &ok); if(!ok) FAIL("An arc refers to a missing note.");
        const JV *a = row(chart, "arcsData", num(e, "ai", 0), &ok); if(!ok) FAIL("An arc refers to missing arc data.");
        JV *s = jobj(); jset(s, "b", jfloat(num(e, "hb", 0))); jset(s, "c", ifield(num(h, "c", 0))); jset(s, "x", ifield(num(h, "x", 0))); jset(s, "y", ifield(num(h, "y", 0)));
        jset(s, "d", ifield(num(h, "d", 0))); jset(s, "mu", jfloat(num(a, "m", 0))); jset(s, "tb", jfloat(num(e, "tb", 0)));
        jset(s, "tx", ifield(num(t, "x", 0))); jset(s, "ty", ifield(num(t, "y", 0))); jset(s, "tc", ifield(num(t, "d", 0)));
        jset(s, "tmu", jfloat(num(a, "tm", 0))); jset(s, "m", ifield(num(a, "a", 0))); jpush(res, s);
      } }
    { const JV *items = arr(chart, "chains"); JV *res = jarr(); jset(o, "burstSliders", res);
      static const char *ck[] = {"hb", "tb", "hr", "tr", "i", "ci", NULL};
      for(size_t i = 0; items && i < items->n; i++){
        const JV *e = items->v[i];
        if(!plain_item(e, ck)) FAIL("This map needs mods (custom chain data).");
        if(!rotating && (num(e, "hr", 0) != 0 || num(e, "tr", 0) != 0)) FAIL("This map rotates objects without spawn rotations, which is not supported.");
        const JV *h = row(chart, "colorNotesData", num(e, "i", 0), &ok); if(!ok) FAIL("A chain refers to a missing note.");
        const JV *cd = row(chart, "chainsData", num(e, "ci", 0), &ok); if(!ok) FAIL("A chain refers to missing chain data.");
        JV *s = jobj(); jset(s, "b", jfloat(num(e, "hb", 0))); jset(s, "x", ifield(num(h, "x", 0))); jset(s, "y", ifield(num(h, "y", 0)));
        jset(s, "c", ifield(num(h, "c", 0))); jset(s, "d", ifield(num(h, "d", 0))); jset(s, "tb", jfloat(num(e, "tb", 0)));
        jset(s, "tx", ifield(num(cd, "tx", 0))); jset(s, "ty", ifield(num(cd, "ty", 0))); jset(s, "sc", ifield(num(cd, "c", 2))); jset(s, "s", jfloat(num(cd, "s", 1)));
        jpush(res, s);
      } }
    /* ---- lighting: basic events and colour boosts are kept, event boxes are left out ---- */
    { JV *res = jarr(), *boost = jarr(); jset(o, "basicBeatmapEvents", res); jset(o, "colorBoostBeatmapEvents", boost);
      if(light && light->t == J_OBJ){
        const JV *items = arr(light, "basicEvents");
        for(size_t i = 0; items && i < items->n; i++){
            const JV *e = items->v[i]; const JV *m = row(light, "basicEventsData", num(e, "i", 0), &ok); if(!ok){ mb_warn.light_dropped++; continue; }
            JV *n = jobj(); jset(n, "b", jfloat(num(e, "b", 0))); jset(n, "et", ifield(num(m, "t", 0))); jset(n, "i", ifield(num(m, "i", 0))); jset(n, "f", jfloat(num(m, "f", 0))); jpush(res, n);
        }
        items = arr(light, "colorBoostEvents");
        for(size_t i = 0; items && i < items->n; i++){
            const JV *e = items->v[i]; const JV *m = row(light, "colorBoostEventsData", num(e, "i", 0), &ok); if(!ok){ mb_warn.light_dropped++; continue; }
            JV *n = jobj(); jset(n, "b", jfloat(num(e, "b", 0))); jset(n, "o", jbool(num(m, "b", 0) != 0)); jpush(boost, n);
        }
        const JV *groups = arr(light, "eventBoxGroups"); if(groups && groups->n) mb_warn.light_dropped = 1;
      } }
done:
    if(rc){ jfree(o); return -1; }
    *out = o; return 0;
}
