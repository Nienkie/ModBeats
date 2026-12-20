/* Colours of a map, done with what the game itself can do.
   1. The colours a mapper picked (sabers, walls, lights) go into the palette of the level.
   2. Chroma gives every single lamp its own colour. The game has six light colours per level (three, plus three while "boost"
      is on) and switches lamps per group. The lamps are played through here, the six colours that fit best become the palette,
      and each group gets the colour most of its lamps have. Without this, every signal for one lamp flashes its whole group. */
#include "mbmap.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static double numof(const JV *o, const char *k, double def){ const JV *v = o ? jget(o, k) : NULL; return v && jis_num(v) && isfinite(jnum(v)) ? jnum(v) : def; }
static int intof(const JV *o, const char *k, double def){ double v = numof(o, k, def); return v > -1e6 && v < 1e6 ? (int)v : -1; }
static float unit(double v){ return v < 0 ? 0 : v > 1 ? 1 : (float)v; }
static int hexval(char c){ return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* {r,g,b,a}, "RRGGBBAA" or [r,g,b,a] */
static int read_color(const JV *v, float out[4]){
    out[3] = 1;
    if(!v) return 0;
    if(v->t == J_STR){
        if(v->slen != 8 && v->slen != 6) return 0;
        for(size_t i = 0; i * 2 < v->slen; i++){ int a = hexval(v->s[2 * i]), b = hexval(v->s[2 * i + 1]); if(a < 0 || b < 0) return 0; out[i] = (float)(a * 16 + b) / 255; }
        return 1;
    }
    if(v->t == J_ARR){
        if(v->n < 3) return 0;
        for(size_t i = 0; i < 4 && i < v->n; i++){ if(!jis_num(v->v[i]) || !(fabs(jnum(v->v[i])) <= 1000)) return 0; out[i] = (float)jnum(v->v[i]); }
        return 1;
    }
    if(v->t != J_OBJ || !jget(v, "r") || !jget(v, "g") || !jget(v, "b")) return 0;
    out[0] = (float)numof(v, "r", 0); out[1] = (float)numof(v, "g", 0); out[2] = (float)numof(v, "b", 0); out[3] = (float)numof(v, "a", 1);
    for(int i = 0; i < 4; i++) if(!(fabsf(out[i]) <= 1000)) return 0;
    return 1;
}
static void put(MbPalette *p, int slot, const float c[4]){ for(int i = 0; i < 4; i++) p->c[slot][i] = unit(c[i]); p->c[slot][3] = 1; p->mask |= 1u << slot; }
static int flag(const JV *o, const char *k, int def){ const JV *v = jget(o, k); return v && v->t == J_BOOL ? (int)v->i : def; }

void mb_palette_info(const JV *info, const JV *level, MbPalette *p){
    static const char *const names[9] = {"saberAColor","saberBColor","environmentColor0","environmentColor1","environmentColorW",
        "environmentColor0Boost","environmentColor1Boost","environmentColorWBoost","obstaclesColor"};
    static const char *const custom[9] = {"_colorLeft","_colorRight","_envColorLeft","_envColorRight","_envColorWhite",
        "_envColorLeftBoost","_envColorRightBoost","_envColorWhiteBoost","_obstacleColor"};
    float c[4]; memset(p, 0, sizeof *p);
    const JV *schemes = jget(info, "_colorSchemes"), *idx = jget(level, "_beatmapColorSchemeIdx");
    if(schemes && schemes->t == J_ARR && idx && idx->t == J_INT && idx->i >= 0 && (size_t)idx->i < schemes->n && schemes->v[idx->i]->t == J_OBJ){
        const JV *s = schemes->v[idx->i], *body = jget(s, "colorScheme"); if(!body || body->t != J_OBJ) body = s;
        int all = flag(s, "useOverride", 0), notes = flag(s, "overrideNotes", all), lights = flag(s, "overrideLights", all);
        for(int i = 0; i < 9; i++) if((i < 2 || i == 8 ? notes : lights) && read_color(jget(body, names[i]), c) && c[3] > 0) put(p, i, c);
    }
    const JV *cd = jget(level, "_customData");
    if(cd && cd->t == J_OBJ){
        for(int i = 0; i < 9; i++) if(read_color(jget(cd, custom[i]), c)) put(p, i, c);
        /* as on PC: lights without their own colour follow the sabers */
        for(int i = 0; i < 2; i++) if(read_color(jget(cd, custom[i]), c) && !(p->mask & (4u << i))) put(p, 2 + i, c);
    }
    for(int i = 2; i < 5; i++) if((p->mask & (1u << i)) && !(p->mask & (8u << i))) put(p, i + 3, p->c[i]);   /* boost without its own colour looks the same */
}

/* ---- Chroma lights ---- */
typedef struct { double beat; int type, kind; float rgb[3], br; int lamp0, lamps; int own; size_t seq; } Ev;   /* kind: 0 off, 1 on, 2 flash, 3 fade, 4 glide */
typedef struct { Ev *e; size_t n, cap; int *lamp; size_t ln, lcap; int bad; } Evs;
#define MAXLAMP 600
static int is_light(int t){ return (t >= 0 && t <= 4) || t == 6 || t == 7 || t == 10 || t == 11; }
static Ev *ev_new(Evs *s){
    if(s->n == s->cap){ size_t c = s->cap ? s->cap * 2 : 4096; Ev *g = realloc(s->e, c * sizeof *g); if(!g){ s->bad = 1; return NULL; } s->e = g; s->cap = c; }
    Ev *e = &s->e[s->n]; memset(e, 0, sizeof *e); e->seq = s->n++; return e;
}
static void add_lamps(Evs *s, Ev *e, const JV *ids){
    e->lamp0 = (int)s->ln;
    for(size_t i = 0; ids && i < (ids->t == J_ARR ? ids->n : 1); i++){
        const JV *v = ids->t == J_ARR ? ids->v[i] : ids; if(!jis_num(v) || !(jnum(v) >= 0)) continue;
        if(s->ln == s->lcap){ size_t c = s->lcap ? s->lcap * 2 : 8192; int *g = realloc(s->lamp, c * sizeof *g); if(!g){ s->bad = 1; return; } s->lamp = g; s->lcap = c; }
        s->lamp[s->ln++] = (int)fmod(jnum(v), MAXLAMP); e->lamps++;
    }
}
/* Splits a colour into a hue at full strength and how bright it is. */
static void set_rgb(Ev *e, const float c[4], double power){
    float m = c[0] > c[1] ? c[0] : c[1]; if(c[2] > m) m = c[2];
    if(!(m > .004f)){ e->br = 0; e->rgb[0] = e->rgb[1] = e->rgb[2] = 1; return; }
    for(int i = 0; i < 3; i++) e->rgb[i] = c[i] < 0 ? 0 : c[i] / m;
    double b = m * (c[3] < 0 ? 0 : c[3]) * power; e->br = b > 1.5 ? 1.5f : (float)b;
}
static int ev_order(const void *a, const void *b){ const Ev *x = a, *y = b; return x->beat < y->beat ? -1 : x->beat > y->beat ? 1 : x->seq < y->seq ? -1 : x->seq > y->seq; }
static double cdist(const float *a, const float *b){ double d = 0, w[3] = {.9, 1.2, .9}; for(int i = 0; i < 3; i++) d += w[i] * (a[i] - b[i]) * (a[i] - b[i]); return d; }
static int nearest(const float *c, float k[][3], int from, int to){ int b = from; double bd = 1e9; for(int i = from; i < to; i++){ double d = cdist(c, k[i]); if(d < bd){ bd = d; b = i; } } return b; }

/* Colours that describe all events best (k-means, always the same result for the same map). */
static int cluster(const Ev *e, size_t n, float k[6][3]){
    int cnt = 0; double wsum = 0;
    for(size_t i = 0; i < n; i++) if(e[i].kind && e[i].br > 0) wsum += e[i].br;
    while(cnt < 6){
        /* next start: the direction with the largest total error, so rare colours do not win from common ones */
        double best = 0; float pick[3] = {0}; enum { G = 6 }; double err[G * G * G], sum[G * G * G][3]; memset(err, 0, sizeof err); memset(sum, 0, sizeof sum);
        for(size_t i = 0; i < n; i++) if(e[i].kind && e[i].br > 0){
            double d = cnt ? cdist(e[i].rgb, k[nearest(e[i].rgb, k, 0, cnt)]) : 1, w = e[i].br * d;
            int g = 0; for(int q = 0; q < 3; q++){ int z = (int)(e[i].rgb[q] * (G - .01f)); g = g * G + (z < 0 ? 0 : z >= G ? G - 1 : z); }
            err[g] += w; for(int q = 0; q < 3; q++) sum[g][q] += w * e[i].rgb[q];
        }
        for(int g = 0; g < G * G * G; g++) if(err[g] > best){ best = err[g]; for(int q = 0; q < 3; q++) pick[q] = (float)(sum[g][q] / err[g]); }
        if(!(best > (cnt ? .002 * wsum : 0))) break;
        memcpy(k[cnt++], pick, sizeof pick);
    }
    for(int it = 0; it < 12; it++){
        double s[6][4] = {{0}};
        for(size_t i = 0; i < n; i++) if(e[i].kind && e[i].br > 0){ int c = nearest(e[i].rgb, k, 0, cnt); for(int q = 0; q < 3; q++) s[c][q] += e[i].br * e[i].rgb[q]; s[c][3] += e[i].br; }
        for(int c = 0; c < cnt; c++) if(s[c][3] > 0) for(int q = 0; q < 3; q++) k[c][q] = (float)(s[c][q] / s[c][3]);
    }
    return cnt;
}

typedef struct { double until; float br; unsigned char col, lit, seen; } Lamp;
typedef struct { Lamp l[MAXLAMP + 1]; int top, known, lastcol, fresh, kinds[5]; float lastbr; double lastbeat; int dirty, single; } Group;   /* l[MAXLAMP] = the whole group at once */

static void emit(JV *out, int v3, double beat, int type, int value, double power){
    JV *o = jobj();
    if(v3){ jset(o, "b", jfloat(beat)); jset(o, "et", jint(type)); jset(o, "i", jint(value)); jset(o, "f", jfloat(power)); }
    else { jset(o, "_time", jfloat(beat)); jset(o, "_type", jint(type)); jset(o, "_value", jint(value)); jset(o, "_floatValue", jfloat(power)); }
    jpush(out, o);
}

int mb_chroma_lights(JV *raw, double bpm, MbPalette *p){
    const JV *list = raw && raw->t == J_OBJ ? jget(raw, "_events") : NULL; int v3 = 0;
    if(!list){ list = raw && raw->t == J_OBJ ? jget(raw, "basicBeatmapEvents") : NULL; v3 = 1; }
    if(!list || list->t != J_ARR || list->n > 400000 || !(bpm > 0)) return 0;
    const char *kt = v3 ? "et" : "_type", *kv = v3 ? "i" : "_value", *kf = v3 ? "f" : "_floatValue", *kb = v3 ? "b" : "_time", *kc = v3 ? "customData" : "_customData";
    size_t colored = 0, single = 0;
    for(size_t i = 0; i < list->n; i++){
        const JV *e = list->v[i]; if(e->t != J_OBJ || !is_light(intof(e, kt, -1))) continue;
        const JV *cd = jget(e, kc); if(numof(e, kv, 0) >= 2000000000.0) colored++;
        if(!cd || cd->t != J_OBJ) continue;
        float c[4]; if(jget(cd, "_lightGradient") || (read_color(jget(cd, v3 ? "color" : "_color"), c) && (c[0] > .02f || c[1] > .02f || c[2] > .02f) && c[3] > .02f)) colored++;   /* black = only switching off */
        if(jget(cd, v3 ? "lightID" : "_lightID") || jget(cd, "_propID")) single++;
    }
    if(!colored && !single) return 0;

    /* what uncoloured events look like in this level */
    static const float stock[6][3] = {{1, .1f, .1f}, {.2f, .6f, 1}, {1, 1, 1}, {1, .1f, .1f}, {.2f, .6f, 1}, {1, 1, 1}};
    float env[6][4]; for(int i = 0; i < 6; i++){ for(int q = 0; q < 3; q++) env[i][q] = (p->mask & (4u << i)) ? p->c[2 + i][q] : stock[i][q]; env[i][3] = 1; }
    Evs s = {0}; int boost = 0; float over[16][4]; char has_over[16] = {0}; JV *out = jarr();
    const JV *bl = v3 ? jget(raw, "colorBoostBeatmapEvents") : NULL; size_t bi = 0;
    for(size_t i = 0; i < list->n; i++){
        const JV *e = list->v[i]; if(e->t != J_OBJ) continue;
        int t = intof(e, kt, -1); double val = numof(e, kv, 0), beat = numof(e, kb, 0);
        if(v3 && bl && bl->t == J_ARR) while(bi < bl->n && numof(bl->v[bi], "b", 0) <= beat){ boost = flag(bl->v[bi], "o", 0); bi++; }
        if(!is_light(t)){
            if(t == 5 && !v3) boost = val == 1;
            if(t == 5 && colored) continue;                        /* boost is used for the extra colours */
            if((t == 8 || t == 9) && out->n){                      /* several ring signals at once (one per ring on PC) = one */
                const JV *l = NULL; for(size_t q = out->n; q > 0 && out->n - q < 8; q--) if(intof(out->v[q - 1], kt, -1) == t){ l = out->v[q - 1]; break; }
                if(l && fabs(numof(l, kb, 0) - beat) < .03) continue;
            }
            jpush(out, jdup(e)); continue;
        }
        if(val >= 2100000000.0) continue;
        if(val >= 1900000000.0){                                   /* the first Chroma: a colour as a number, until further notice */
            int rgb = (int)(val - 2000000000.0); has_over[t] = val >= 2000000000.0;
            if(has_over[t]){ over[t][0] = (float)(rgb >> 16 & 255) / 255; over[t][1] = (float)(rgb >> 8 & 255) / 255; over[t][2] = (float)(rgb & 255) / 255; over[t][3] = 1; }
            continue;
        }
        if(!(val >= 0 && val <= 12) || !(beat >= 0 && beat < 50000)) continue;   /* broken signal */
        const JV *cd = jget(e, kc); if(cd && cd->t != J_OBJ) cd = NULL;
        Ev *x = ev_new(&s); if(!x) break;
        int iv = (int)val; float c[4]; const float *base = env[(boost ? 3 : 0) + (iv >= 9 ? 2 : iv >= 5 ? 0 : 1)];
        x->beat = beat; x->type = t; x->kind = iv ? (iv - 1) % 4 + 1 : 0; x->own = iv >= 9 ? 2 : iv >= 5 ? 0 : 1;
        const JV *gr = cd ? jget(cd, "_lightGradient") : NULL; double power = numof(e, kf, 1); if(!(power >= 0)) power = 0; else if(power > 10) power = 10;
        if(gr && gr->t == J_OBJ && read_color(jget(gr, "_startColor"), c)){
            if(!x->kind) x->kind = 1;
            set_rgb(x, c, power); double len = numof(gr, "_duration", 0); Ev first = *x;
            if(len > 0 && len < 10000 && read_color(jget(gr, "_endColor"), c)){ Ev *y = ev_new(&s); if(!y) break; size_t q = y->seq; *y = first; y->seq = q; y->beat = beat + len; y->kind = 4; set_rgb(y, c, power); if(!(y->br > 0)) y->kind = 0; }
            x = &s.e[first.seq];
        } else if(cd && read_color(jget(cd, v3 ? "color" : "_color"), c)) set_rgb(x, c, power);
        else set_rgb(x, has_over[t] ? over[t] : base, power);
        if(!(x->br > .02f)) x->kind = 0;
        const JV *ids = cd ? jget(cd, v3 ? "lightID" : "_lightID") : NULL; if(!ids && cd) ids = jget(cd, "_propID");
        if(ids){ add_lamps(&s, x, ids); if(x->lamps) for(size_t q = x->seq + 1; q < s.n; q++){ s.e[q].lamp0 = x->lamp0; s.e[q].lamps = x->lamps; } }
    }
    if(s.bad || !s.n){ free(s.e); free(s.lamp); jfree(out); return 0; }
    qsort(s.e, s.n, sizeof *s.e, ev_order);

    /* the palette: best split of up to six colours in a normal and a boost set */
    float k[6][3]; int nk = 3; double last = s.e[s.n - 1].beat, span = 2 * bpm / 60; int nw = (int)(last / span) + 1; if(nw > 4000){ nw = 4000; span = last / 3999; }
    if(span <= 0) span = 1;
    unsigned char *mode = calloc((size_t)nw, 1); int two = 0;
    if(!mode){ free(s.e); free(s.lamp); jfree(out); return 0; }
    if(colored){
        float f[6][3]; nk = cluster(s.e, s.n, f); if(!nk) nk = 1, memcpy(f[0], stock[2], sizeof f[0]);
        int order[6] = {0, 1, 2, 3, 4, 5};
        if(nk > 3){
            double *w = calloc((size_t)nw * 6, sizeof *w); double bestc = 1e300; int bests = 0; unsigned char *way = w ? malloc((size_t)nw * 2) : NULL;
            if(!w || !way){ free(w); free(way); free(mode); free(s.e); free(s.lamp); jfree(out); return 0; }
            for(size_t i = 0; i < s.n; i++) if(s.e[i].kind){ int z = (int)(s.e[i].beat / span); w[(z < 0 ? 0 : z >= nw ? nw - 1 : z) * 6 + nearest(s.e[i].rgb, f, 0, nk)] += s.e[i].br; }
            double total = 0; for(int i = 0; i < nw * 6; i++) total += w[i];
            for(int pass = 0; pass < 2; pass++) for(int set = pass ? bests : 0; set < (pass ? bests + 1 : 1 << nk); set++){
                if(!(set & 1) || __builtin_popcount((unsigned)set) != 3) continue;
                double miss[6][2]; for(int c = 0; c < nk; c++) for(int m = 0; m < 2; m++){ double b = 1e9; for(int o = 0; o < nk; o++) if(((set >> o) & 1) == !m){ double d = cdist(f[c], f[o]); if(d < b) b = d; } miss[c][m] = b; }
                double cost[2] = {0, 0}, change = .004 * total;
                for(int z = 0; z < nw; z++){
                    double here[2] = {0, 0}, nx[2]; for(int c = 0; c < nk; c++) for(int m = 0; m < 2; m++) here[m] += w[z * 6 + c] * miss[c][m];
                    for(int m = 0; m < 2; m++){ int sw = cost[!m] + change < cost[m]; nx[m] = here[m] + (sw ? cost[!m] + change : cost[m]); way[z * 2 + m] = (unsigned char)(sw ? !m : m); }
                    cost[0] = nx[0]; cost[1] = nx[1];
                }
                double c = cost[0] < cost[1] ? cost[0] : cost[1];
                if(!pass){ if(c < bestc){ bestc = c; bests = set; } }
                else { int m = cost[1] < cost[0]; for(int z = nw - 1; z >= 0; z--){ mode[z] = (unsigned char)m; m = way[z * 2 + m]; } }
            }
            int a = 0, b = 3; for(int o = 0; o < nk; o++) if(bests >> o & 1) order[a++] = o; else order[b++] = o;
            while(b < 6) order[b++] = order[0];
            free(w); free(way); two = 1;
        }
        for(int i = 0; i < 6; i++) memcpy(k[i], f[nk > 3 ? order[i] : i % 3 < nk ? i % 3 : 0], sizeof k[0]);
        for(int i = 0; i < 6; i++){ float c[4] = {k[i][0], k[i][1], k[i][2], 1}; put(p, 2 + i, c); }
    }

    /* play the lamps, write down what each group looks like */
    Group *g = calloc(12, sizeof *g); if(!g){ free(mode); free(s.e); free(s.lamp); jfree(out); return 0; }
    for(int t = 0; t < 12; t++){ g[t].lastcol = -1; g[t].lastbeat = -1000; }
    for(size_t i = 0; i < s.n; i++) if(s.e[i].lamps) g[s.e[i].type].single = 1;
    double step = .05 * bpm / 60, gap = .1 * bpm / 60, fade = .7 * bpm / 60; int now = 0; JV *boosts = v3 ? jarr() : NULL;
    for(size_t i = 0; i < s.n; ){
        double at = s.e[i].beat; int z = (int)(at / span), m = two ? mode[z < 0 ? 0 : z >= nw ? nw - 1 : z] : 0, swap = m != now;
        if(swap){
            now = m;
            if(v3){ JV *o = jobj(); jset(o, "b", jfloat(at)); jset(o, "o", jbool(m)); jpush(boosts, o); } else emit(out, 0, at, 5, m, 1);
        }
        for(; i < s.n && s.e[i].beat <= at + step; i++){
            const Ev *e = &s.e[i]; Group *q = &g[e->type]; int col = colored ? (now ? 3 : 0) + nearest(e->rgb, k + (now ? 3 : 0), 0, 3) : e->own;
            if(!q->single){                                        /* the group is always used as a whole: keep every signal as it is */
                static const int first[3] = {5, 1, 9};
                emit(out, v3, e->beat, e->type, e->kind ? first[col % 3] + e->kind - 1 : 0, e->br > 0 ? e->br : 1);
                q->lastcol = e->kind ? col : -1; q->lastbr = e->br; q->lastbeat = e->beat; q->kinds[0] = -1;
            } else { q->dirty = 1; q->kinds[e->kind]++; }
            for(int l = 0; l < (e->lamps ? e->lamps : 1); l++){
                int id = e->lamps ? s.lamp[e->lamp0 + l] : MAXLAMP;
                if(id == MAXLAMP) for(int o = 0; o < q->top; o++) q->l[o].lit = 0; else { if(id >= q->top) q->top = id + 1; if(!q->l[id].seen){ q->l[id].seen = 1; q->known++; } }
                Lamp *a = &q->l[id]; a->lit = e->kind != 0; a->col = (unsigned char)col; a->br = e->br; a->until = e->kind == 3 ? e->beat + fade : 1e12;
                if(e->lamps && !e->kind && q->l[MAXLAMP].lit && e->lamps * 2 >= q->known) q->l[MAXLAMP].lit = 0;
            }
        }
        for(int t = 0; t < 12; t++){
            Group *q = &g[t]; if(!is_light(t)) continue;
            if(q->kinds[0] < 0){ q->kinds[0] = 0; continue; }      /* already written just now */
            if((!q->dirty && !(swap && q->lastcol >= 0))) continue;
            if(!swap && at - q->lastbeat < gap) continue;            /* stays dirty, so the next moment picks it up */
            double sum[6] = {0}, cnt[6] = {0}; int lit = 0;
            for(int o = 0; o <= q->top; o++){
                Lamp *a = &q->l[o == q->top ? MAXLAMP : o]; if(!a->lit || a->until < at) continue;
                double weight = o == q->top ? (q->known ? q->known * .5 : 1) : 1; int c = a->col;
                if(colored && (c >= 3) != now) c = (now ? 3 : 0) + nearest(k[c], k + (now ? 3 : 0), 0, 3);
                sum[c] += a->br * weight; cnt[c] += weight; if(o < q->top) lit++; else lit = q->known ? q->known : 1;
            }
            int c = 0; for(int o = 1; o < 6; o++) if(sum[o] > sum[c]) c = o;
            int kind = 1; for(int o = 2; o < 5; o++) if(q->kinds[o] > q->kinds[kind]) kind = o;
            int pulses = kind == 2 || kind == 3;
            if(sum[c] <= 0){ if(q->lastcol >= 0){ emit(out, v3, at, t, 0, 1); q->lastbeat = at; } q->lastcol = -1; }
            else {
                double share = q->known > 1 ? (double)lit / q->known : 1, br = sum[c] / cnt[c] * (.4 + .6 * (share > 1 ? 1 : share)); br = floor(br * 5 + .5) / 5; if(br < .2) br = .2;
                if(c != q->lastcol || fabs(br - q->lastbr) > .25 || (pulses && q->dirty) || swap){
                    static const int first[3] = {5, 1, 9};
                    if(swap && !q->dirty) kind = 1;
                    emit(out, v3, at, t, first[c % 3] + kind - 1, br); q->lastbeat = at; q->lastcol = c; q->lastbr = (float)br;
                }
            }
            q->dirty = 0; memset(q->kinds, 0, sizeof q->kinds);
        }
    }
    free(g); free(mode); free(s.e); free(s.lamp);
    /* back in order of time */
    Ev *ord = malloc((out->n ? out->n : 1) * sizeof *ord); JV **tmp = malloc((out->n ? out->n : 1) * sizeof *tmp);
    if(!ord || !tmp){ free(ord); free(tmp); jfree(out); jfree(boosts); return 0; }
    for(size_t i = 0; i < out->n; i++){ memset(&ord[i], 0, sizeof *ord); ord[i].beat = numof(out->v[i], kb, 0); ord[i].seq = i; tmp[i] = out->v[i]; }
    qsort(ord, out->n, sizeof *ord, ev_order);
    for(size_t i = 0; i < out->n; i++) out->v[i] = tmp[ord[i].seq];
    free(ord); free(tmp);
    jset(raw, v3 ? "basicBeatmapEvents" : "_events", out);
    if(v3 && colored) jset(raw, "colorBoostBeatmapEvents", boosts); else jfree(boosts);
    return 1;
}

/* Chroma can colour each note. When most notes of a hand have a colour, that becomes the colour of the hand. */
void mb_chroma_notes(const JV *raw, MbPalette *p){
    const JV *l = raw && raw->t == J_OBJ ? jget(raw, "_notes") : NULL; int v3 = 0; if(!l){ l = raw && raw->t == J_OBJ ? jget(raw, "colorNotes") : NULL; v3 = 1; }
    double s[2][3] = {{0}}; int n[2] = {0}, all[2] = {0}; float c[4];
    if(!l || l->t != J_ARR) return;
    for(size_t i = 0; i < l->n; i++){
        const JV *e = l->v[i]; if(e->t != J_OBJ) continue;
        int h = intof(e, v3 ? "c" : "_type", 0); if(h != 0 && h != 1) continue;
        const JV *cd = jget(e, v3 ? "customData" : "_customData"); all[h]++;
        if(cd && cd->t == J_OBJ && read_color(jget(cd, v3 ? "color" : "_color"), c)){ n[h]++; for(int q = 0; q < 3; q++) s[h][q] += unit(c[q]); }
    }
    for(int h = 0; h < 2; h++) if(!(p->mask & (1u << h)) && all[h] && n[h] * 10 >= all[h] * 6){ for(int q = 0; q < 3; q++) c[q] = (float)(s[h][q] / n[h]); c[3] = 1; if(c[0] + c[1] + c[2] > .3f) put(p, h, c); }
}
