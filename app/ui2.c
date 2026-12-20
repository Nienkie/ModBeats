/* ModBeats Beta user interface: PlayStation-app look, anti-aliased (Poppins, SIL OFL). Same API as ui.c. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"
#include "font2.h"

#define RGB(r, g, b) (0x80000000u | (uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (b))
#define CH(c, k) (((c) >> (k)) & 255)
#define WHITE RGB(255, 255, 255)
#define INK RGB(255, 255, 255)
#define SUB RGB(150, 178, 218)
#define TXT2 RGB(208, 224, 246)
#define PSBLUE RGB(0, 112, 224)
#define PSBLUE2 RGB(0, 82, 178)
#define PANELC RGB(10, 36, 84)
#define MINT RGB(70, 210, 160)
#define AMBER RGB(255, 184, 64)
#define YELLOW RGB(255, 226, 60)
#define RED RGB(255, 96, 116)
#define SKY RGB(70, 180, 255)

enum { M20, M26, M30, B20, B26, B30, B38 };

static uint32_t mix(uint32_t a, uint32_t b, int t) { /* t 0..255: a -> b */
    return RGB((CH(a, 16) * (255 - t) + CH(b, 16) * t) / 255, (CH(a, 8) * (255 - t) + CH(b, 8) * t) / 255,
               (CH(a, 0) * (255 - t) + CH(b, 0) * t) / 255);
}
static void bl(uint32_t *d, uint32_t c, int a) {
    if (a <= 0) return;
    if (a >= 255) { *d = c; return; }
    *d = mix(*d, c, a);
}

/* ---- shapes ---- */
static int cov(int i, int j, int w, int h, int r) { /* 0..255 coverage of pixel i,j in a rounded rectangle */
    float dx = i < r ? r - i - 0.5f : (i >= w - r ? i - (w - r) + 0.5f : 0.f);
    float dy = j < r ? r - j - 0.5f : (j >= h - r ? j - (h - r) + 0.5f : 0.f);
    if (dx <= 0.f || dy <= 0.f) return 255;
    float c = (r - __builtin_sqrtf(dx * dx + dy * dy) + 0.5f) * 255.f;
    return c <= 0.f ? 0 : c >= 255.f ? 255 : (int)c;
}
/* Rounded rectangle, horizontal gradient c1 -> c2, translucency alpha (255 = solid). */
static void rr(uint32_t *fb, int x, int y, int w, int h, int r, uint32_t c1, uint32_t c2, int alpha) {
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    for (int j = 0; j < h; j++) {
        int yy = y + j;
        if (yy < 0 || yy >= SCREEN_H) continue;
        int corner = j < r || j >= h - r;
        for (int i = 0; i < w; i++) {
            int xx = x + i;
            if (xx < 0 || xx >= SCREEN_W) continue;
            int a = alpha;
            if (corner && (i < r || i >= w - r)) a = a * cov(i, j, w, h, r) / 255;
            if (a <= 0) continue;
            uint32_t c = c1 == c2 ? c1 : mix(c1, c2, w > 1 ? i * 255 / (w - 1) : 0);
            bl(&fb[yy * SCREEN_W + xx], c, a);
        }
    }
}
static void box(uint32_t *fb, int x, int y, int w, int h, int r, uint32_t c) { rr(fb, x, y, w, h, r, c, c, 255); }
static void panel(uint32_t *fb, int x, int y, int w, int h, int r, int alpha) { rr(fb, x, y, w, h, r, WHITE, WHITE, alpha); }
static void disc(uint32_t *fb, float cx, float cy, float rad, uint32_t c, int alpha) {
    int r = (int)rad + 2;
    for (int y = (int)cy - r; y <= (int)cy + r; y++)
        for (int x = (int)cx - r; x <= (int)cx + r; x++) {
            if (x < 0 || y < 0 || x >= SCREEN_W || y >= SCREEN_H) continue;
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy, a = (rad - __builtin_sqrtf(dx * dx + dy * dy) + 0.5f) * alpha;
            float cv = (rad - __builtin_sqrtf(dx * dx + dy * dy) + 0.5f); a = cv >= 1.f ? alpha : cv * alpha;
            if (a > 0) bl(&fb[y * SCREEN_W + x], c, a >= 255.f ? 255 : (int)a);
        }
}
static float segd(float px, float py, float ax, float ay, float bx, float by) {
    float vx = bx - ax, vy = by - ay, wx = px - ax, wy = py - ay, t = (wx * vx + wy * vy) / (vx * vx + vy * vy);
    t = t < 0.f ? 0.f : t > 1.f ? 1.f : t;
    float dx = wx - t * vx, dy = wy - t * vy;
    return __builtin_sqrtf(dx * dx + dy * dy);
}
/* Anti-aliased stroke; coordinates are pixel units relative to the frame buffer. */
static void line(uint32_t *fb, float ax, float ay, float bx, float by, float thick, uint32_t c) {
    int x0 = (int)(fminf(ax, bx) - thick) - 1, x1 = (int)(fmaxf(ax, bx) + thick) + 2, y0 = (int)(fminf(ay, by) - thick) - 1, y1 = (int)(fmaxf(ay, by) + thick) + 2;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            if (x < 0 || y < 0 || x >= SCREEN_W || y >= SCREEN_H) continue;
            float d = segd(x + 0.5f, y + 0.5f, ax, ay, bx, by), a = (thick / 2 + 0.5f - d) * 255.f;
            if (a > 0) bl(&fb[y * SCREEN_W + x], c, a >= 255.f ? 255 : (int)a);
        }
}
static void ring(uint32_t *fb, float cx, float cy, float rad, float thick, uint32_t c) {
    int r = (int)(rad + thick) + 2;
    for (int y = (int)cy - r; y <= (int)cy + r; y++)
        for (int x = (int)cx - r; x <= (int)cx + r; x++) {
            if (x < 0 || y < 0 || x >= SCREEN_W || y >= SCREEN_H) continue;
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy, d = __builtin_sqrtf(dx * dx + dy * dy) - rad;
            d = d < 0 ? -d : d;
            float a = (thick / 2 + 0.5f - d) * 255.f;
            if (a > 0) bl(&fb[y * SCREEN_W + x], c, a >= 255.f ? 255 : (int)a);
        }
}
static void dim(uint32_t *fb, int amount) { /* darkens: keeps (255 - amount) / 255 of every channel */
    int k = 255 - amount;
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint32_t p = fb[i];
        fb[i] = RGB((CH(p, 16) * k) >> 8, (CH(p, 8) * k) >> 8, (CH(p, 0) * k) >> 8);
    }
}
static int ctr(int y, int h, int face) { static const int px[] = {20, 26, 30, 20, 26, 30, 38}; return y + (h - px[face]) / 2 - 2; }

/* ---- text ---- */
static unsigned cp(const char **sp) {
    const unsigned char *p = (const unsigned char *)*sp;
    unsigned c = *p++;
    if (c >= 0xC0) {
        int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
        c &= 0x3F >> n;
        while (n-- && (*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 63);
    } else if (c >= 0x80) c = '?';
    *sp = (const char *)p;
    return c;
}
static const FGlyph *gl(int face, unsigned c) {
    const FFace *f = &F_FACES[face];
    int lo = 0, hi = f->n - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (f->g[m].ch == c) return &f->g[m];
        if (f->g[m].ch < c) lo = m + 1; else hi = m - 1;
    }
    return c == '?' ? NULL : gl(face, '?');
}
static int tw(const char *s, int face) {
    int w = 0;
    while (*s) { const FGlyph *g = gl(face, cp(&s)); if (g) w += g->adv; }
    return w;
}
static int tx(uint32_t *fb, int x, int y, const char *s, int face, uint32_t color, int maxw) {
    int x0 = x;
    while (*s) {
        const FGlyph *g = gl(face, cp(&s));
        if (!g) continue;
        if (x - x0 + g->adv > maxw) break;
        const uint8_t *d = F_DATA + g->off;
        for (int j = 0; j < g->h; j++) {
            int yy = y + g->y + j;
            if (yy < 0 || yy >= SCREEN_H) continue;
            for (int i = 0; i < g->w; i++) {
                int a = d[j * g->w + i], xx = x + g->x + i;
                if (a && xx >= 0 && xx < SCREEN_W) bl(&fb[yy * SCREEN_W + xx], color, a);
            }
        }
        x += g->adv;
    }
    return x - x0;
}
static void fit(const char *s, int face, int maxw, char *out, int os) {
    if (tw(s, face) <= maxw) { snprintf(out, os, "%s", s); return; }
    int ew = tw("\xE2\x80\xA6", face), w = 0;
    const char *p = s;
    while (*p) {
        const char *q = p;
        const FGlyph *g = gl(face, cp(&p));
        int a = g ? g->adv : 0;
        if (w + a + ew > maxw) { p = q; break; }
        w += a;
    }
    int len = (int)(p - s);
    if (len > os - 4) len = os - 4;
    memcpy(out, s, len);
    strcpy(out + len, "\xE2\x80\xA6");
}

/* ---- PlayStation button glyphs: every face button is a round badge ---- */
enum { K_CROSS, K_CIRCLE, K_SQUARE, K_TRIANGLE, K_OPTIONS, K_L1, K_R1, K_L2, K_R2, K_DPAD };
#define GLYPH 38
static int swap_confirm;
void ui_invalidate(void);
void ui_swap_confirm(int on) { swap_confirm = on; ui_invalidate(); }
static uint32_t glyph_color(int kind) {
    switch (kind) {
    case K_CROSS: return RGB(120, 176, 255);
    case K_CIRCLE: return RGB(255, 112, 128);
    case K_SQUARE: return RGB(244, 140, 212);
    case K_TRIANGLE: return RGB(80, 222, 176);
    default: return TXT2;
    }
}
static int glyph(uint32_t *fb, int x, int y, int kind) { /* top-left at x,y; returns the width */
    if (swap_confirm && kind == K_CROSS) kind = K_CIRCLE; else if (swap_confirm && kind == K_CIRCLE) kind = K_CROSS;
    uint32_t c = glyph_color(kind);
    if (kind == K_L1 || kind == K_R1 || kind == K_L2 || kind == K_R2 || kind == K_OPTIONS) {
        const char *s = kind == K_L1 ? "L1" : kind == K_L2 ? "L2" : kind == K_R2 ? "R2" : "R1";
        int w = kind == K_OPTIONS ? 56 : 54;
        panel(fb, x, y + 3, w, GLYPH - 6, (GLYPH - 6) / 2, 46);
        if (kind == K_OPTIONS) for (int i = -1; i <= 1; i++) line(fb, x + 17, y + GLYPH / 2.f + i * 6, x + 39, y + GLYPH / 2.f + i * 6, 2.6f, TXT2);
        else tx(fb, x + (w - tw(s, B20)) / 2, ctr(y + 3, GLYPH - 6, B20), s, B20, TXT2, 99);
        return w;
    }
    float cx = x + GLYPH / 2.f, cy = y + GLYPH / 2.f;
    disc(fb, cx, cy, GLYPH / 2.f, RGB(8, 24, 56), 255);
    ring(fb, cx, cy, GLYPH / 2.f - 1.5f, 2.f, mix(RGB(8, 24, 56), c, 110));
    switch (kind) {
    case K_CROSS: line(fb, cx - 7, cy - 7, cx + 7, cy + 7, 3.2f, c); line(fb, cx + 7, cy - 7, cx - 7, cy + 7, 3.2f, c); break;
    case K_CIRCLE: ring(fb, cx, cy, 7.5f, 3.2f, c); break;
    case K_SQUARE:
        line(fb, cx - 7, cy - 7, cx + 7, cy - 7, 3.2f, c); line(fb, cx + 7, cy - 7, cx + 7, cy + 7, 3.2f, c);
        line(fb, cx + 7, cy + 7, cx - 7, cy + 7, 3.2f, c); line(fb, cx - 7, cy + 7, cx - 7, cy - 7, 3.2f, c); break;
    case K_TRIANGLE:
        line(fb, cx, cy - 8, cx + 8, cy + 6, 3.2f, c); line(fb, cx + 8, cy + 6, cx - 8, cy + 6, 3.2f, c); line(fb, cx - 8, cy + 6, cx, cy - 8, 3.2f, c); break;
    case K_DPAD:
        line(fb, cx - 9, cy, cx + 9, cy, 5.f, TXT2); line(fb, cx, cy - 9, cx, cy + 9, 5.f, TXT2);
        disc(fb, cx, cy, 2.5f, RGB(8, 24, 56), 255); break;
    }
    return GLYPH;
}
static int token(const char *s, int *kind) {
    static const struct { const char *t; int kind; } map[] = {
        {"{X}", K_CROSS}, {"{O}", K_CIRCLE}, {"{S}", K_SQUARE}, {"{T}", K_TRIANGLE}, {"{P}", K_OPTIONS}, {"{L1}", K_L1}, {"{R1}", K_R1}};
    for (unsigned i = 0; i < sizeof map / sizeof *map; i++) {
        size_t n = strlen(map[i].t);
        if (!strncmp(s, map[i].t, n)) { *kind = map[i].kind; return (int)n; }
    }
    return 0;
}
static int gw(int kind) { return kind == K_OPTIONS ? 56 : kind >= K_L1 && kind != K_DPAD ? 54 : GLYPH; }
static int rw(const char *s, int face) { /* width of text that may contain button tokens */
    int w = 0, kind; char run[160]; int n = 0;
    for (;; ) {
        int t = token(s, &kind);
        if ((t || !*s) && n) { run[n] = 0; w += tw(run, face); n = 0; }
        if (!*s) break;
        if (t) { w += gw(kind) + 10; s += t; } else if (n < 159) run[n++] = *s++; else s++;
    }
    return w;
}
static int rich(uint32_t *fb, int x, int y, const char *s, int face, uint32_t color) {
    char run[160]; int n = 0, kind;
    for (;; ) {
        int t = token(s, &kind);
        if ((t || !*s) && n) { run[n] = 0; x += tx(fb, x, y, run, face, color, 9999); n = 0; }
        if (!*s) break;
        if (t) { x += 5 + glyph(fb, x, y - 5, kind) + 5; s += t; } else if (n < 159) run[n++] = *s++; else s++;
    }
    return x;
}
static int hint(uint32_t *fb, int x, int y, int kind, const char *label) { /* y = top of the glyph */
    int w = glyph(fb, x, y, kind);
    tx(fb, x + w + 10, ctr(y, GLYPH, M26), label, M26, INK, 400);
    return x + w + 10 + tw(label, M26) + 36;
}
static void pill(uint32_t *fb, int x, int y, const char *s, uint32_t c) {
    int w = tw(s, B20) + 28;
    box(fb, x, y, w, 34, 17, mix(PANELC, c, 90));
    tx(fb, x + 14, ctr(y, 34, B20), s, B20, c, 999);
}
static int pill_w(const char *s) { return tw(s, B20) + 28; }

/* ---- images ---- */
static uint32_t sample(const uint32_t *s, int ssz, long fx, long fy) { /* 8.8 fixed point */
    if (fx < 0) fx = 0;
    if (fy < 0) fy = 0;
    long mx = (long)(ssz - 1) << 8;
    if (fx > mx) fx = mx;
    if (fy > mx) fy = mx;
    int x0 = (int)(fx >> 8), y0 = (int)(fy >> 8), ax = (int)(fx & 255), ay = (int)(fy & 255);
    int x1 = x0 + 1 < ssz ? x0 + 1 : x0, y1 = y0 + 1 < ssz ? y0 + 1 : y0;
    uint32_t p00 = s[y0 * ssz + x0], p10 = s[y0 * ssz + x1], p01 = s[y1 * ssz + x0], p11 = s[y1 * ssz + x1];
    int ch[3];
    for (int k = 0; k < 3; k++) {
        int sh = 16 - 8 * k;
        int t = CH(p00, sh) * (256 - ax) + CH(p10, sh) * ax, b = CH(p01, sh) * (256 - ax) + CH(p11, sh) * ax;
        ch[k] = (t * (256 - ay) + b * ay) >> 16;
    }
    return RGB(ch[0], ch[1], ch[2]);
}
/* Square picture, scaled to size x size with rounded corners. */
static void pic(uint32_t *fb, int x, int y, int size, int r, const uint32_t *src, int ssz) {
    int n = ssz / size; if (n < 1) n = 1; if (n > 4) n = 4;
    for (int j = 0; j < size; j++)
        for (int i = 0; i < size; i++) {
            int a = cov(i, j, size, size, r);
            if (a <= 0 || x + i < 0 || x + i >= SCREEN_W || y + j < 0 || y + j >= SCREEN_H) continue;
            int sr = 0, sg = 0, sb = 0;
            for (int v = 0; v < n; v++)
                for (int u = 0; u < n; u++) {
                    long fx = (((long)(i * n + u) * 2 + 1) * ssz * 128) / ((long)n * size) - 128;
                    long fy = (((long)(j * n + v) * 2 + 1) * ssz * 128) / ((long)n * size) - 128;
                    uint32_t p = sample(src, ssz, fx, fy);
                    sr += CH(p, 16); sg += CH(p, 8); sb += CH(p, 0);
                }
            bl(&fb[(y + j) * SCREEN_W + x + i], RGB(sr / (n * n), sg / (n * n), sb / (n * n)), a);
        }
}

/* ---- screen parts ---- */
static uint32_t *backdrop(void) { /* PlayStation-blue background, cached */
    static uint32_t store[SCREEN_W * SCREEN_H]; static int made;
    if (made) return store;
    static const struct { int x, y, r; uint32_t c; int s; } glow[] = {{300, 120, 900, RGB(40, 140, 255), 60}, {1750, 1000, 900, RGB(0, 100, 220), 46}};
    for (int y = 0; y < SCREEN_H; y++) {
        uint32_t base = mix(RGB(4, 30, 78), RGB(2, 10, 32), y * 255 / SCREEN_H);
        for (int x = 0; x < SCREEN_W; x++) {
            uint32_t p = base;
            for (int g = 0; g < 2; g++) {
                long dx = x - glow[g].x, dy = y - glow[g].y, d2 = dx * dx + dy * dy, r2 = (long)glow[g].r * glow[g].r;
                if (d2 < r2) { long t = (r2 - d2) * glow[g].s / r2; p = mix(p, glow[g].c, (int)(t * t / 70 + t / 5)); }
            }
            store[y * SCREEN_W + x] = p;
        }
    }
    made = 1;
    return store;
}
static void topbar(uint32_t *fb, const View *v) {
    disc(fb, 90 + 30, 36 + 30, 30, PSBLUE, 255);
    tx(fb, 166, ctr(36, 60, B30), APP_NAME, B30, INK, 600);
    const char *u = v->usb ? "USB connected" : "No USB drive";
    uint32_t c = v->usb ? MINT : AMBER;
    int w = tw(u, M20), x = SCREEN_W - 90 - w;
    tx(fb, x, ctr(36, 60, M20), u, M20, TXT2, 400);
    disc(fb, x - 20, 36 + 30, 6, c, 255);
    char ver[24]; snprintf(ver, sizeof ver, "v%s", APP_VERSION);
    tx(fb, x - 20 - 24 - tw(ver, M20), ctr(36, 60, M20), ver, M20, SUB, 400);
}
static void centered(uint32_t *fb, int cx, int y, const char *s, int face, uint32_t c) { rich(fb, cx - rw(s, face) / 2, y, s, face, c); }
static int wrap(const char *body, int face, int maxw, char lines[][128], int max) {
    int n = 0;
    while (*body && n < max) {
        char cur[128] = ""; int curw = 0, cl = 0;
        for (;;) {
            if (*body == '\n') { body++; break; }
            if (!*body) break;
            const char *e = body; char word[128]; int wl = 0;
            while (*e && *e != ' ' && *e != '\n' && wl < 100) word[wl++] = *e++;
            word[wl] = 0;
            int ww = rw(word, face), sp = cl ? tw(" ", face) : 0;
            if (cl && curw + sp + ww > maxw) break;
            if (!cl && ww > maxw) {
                int k = wl; while (k > 1) { word[k] = 0; if (rw(word, face) <= maxw) break; k--; }
                word[k] = 0; wl = k; ww = rw(word, face); e = body + k;
            }
            if (cl) cur[cl++] = ' ';
            memcpy(cur + cl, word, wl); cl += wl; cur[cl] = 0; curw += sp + ww;
            body = e;
            if (*body == ' ') body++;
            if (cl > 100) break;
        }
        snprintf(lines[n++], 128, "%s", cur);
    }
    return n;
}
static uint32_t tint_of(const char *s) {
    static const uint32_t pal[6] = {RGB(0, 112, 224), RGB(214, 70, 150), RGB(30, 160, 120), RGB(220, 140, 30), RGB(120, 90, 220), RGB(30, 150, 200)};
    unsigned h = 5381;
    while (*s) h = h * 33 + (unsigned char)*s++;
    return pal[h % 6];
}
static void avatar(uint32_t *fb, int x, int y, int size, const char *title) {
    uint32_t c = tint_of(title);
    rr(fb, x, y, size, size, size > 100 ? 28 : 14, c, mix(c, RGB(0, 20, 60), 120), 255);
    const char *p = title;
    while (*p && !((*p >= '0' && *p <= '9') || (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (unsigned char)*p >= 0x80)) p++;
    char s[8] = "?";
    if (*p) {
        const char *q = p; cp(&q);
        int len = (int)(q - p); if (len > 6) len = 6;
        memcpy(s, p, len); s[len] = 0;
        if (s[0] >= 'a' && s[0] <= 'z') s[0] -= 32;
    }
    int face = size >= 100 ? B38 : B26;
    tx(fb, x + (size - tw(s, face)) / 2, ctr(y, size, face), s, face, WHITE, 99);
}

/* ---- start screen: big tiles, chosen with the D-pad ---- */
static void tile_icon(uint32_t *fb, int kind, float cx, float cy) {
    if (kind == 0) { ring(fb, cx - 8, cy - 8, 30, 8.f, WHITE); line(fb, cx + 14, cy + 14, cx + 42, cy + 42, 10.f, WHITE); }
    else if (kind == 1) {
        box(fb, (int)cx - 30, (int)cy - 16, 60, 80, 12, WHITE);
        box(fb, (int)cx - 16, (int)cy - 50, 32, 38, 5, WHITE);
        box(fb, (int)cx - 11, (int)cy - 42, 8, 10, 2, RGB(0, 70, 150)); box(fb, (int)cx + 3, (int)cy - 42, 8, 10, 2, RGB(0, 70, 150));
    } else {
        line(fb, cx - 44, cy + 44, cx + 44, cy - 44, 11.f, RGB(255, 96, 116));
        line(fb, cx + 44, cy + 44, cx - 44, cy - 44, 11.f, RGB(90, 190, 255));
        line(fb, cx - 44, cy + 44, cx - 28, cy + 28, 15.f, WHITE); line(fb, cx + 44, cy + 44, cx + 28, cy + 28, 15.f, WHITE);
    }
}
static void hub(uint32_t *fb, const View *v) {
    tx(fb, 90, 150, "Add custom songs", B38, INK, 1000);
    tx(fb, 92, 208, "Pick where your songs come from", M26, SUB, 1000);
    static const char *const name[3] = {"Browse BeatSaver", "From your USB drive", "In Beat Saber"};
    char sub[3][96];
    snprintf(sub[0], 96, "Search and install songs right here. Needs internet, no USB drive needed.");
    if (v->loading) { snprintf(sub[1], 96, "Reading the drive..."); snprintf(sub[2], 96, "Reading your songs..."); }
    else {
        if (!v->usb) snprintf(sub[1], 96, "Plug in a USB drive to add song files from it.");
        else snprintf(sub[1], 96, "%d song file%s on your drive.", v->usb_count, v->usb_count == 1 ? "" : "s");
        if (!v->game_count) snprintf(sub[2], 96, "No custom songs installed yet.");
        else snprintf(sub[2], 96, "%d custom song%s installed. Back them up to USB or remove them.", v->game_count, v->game_count == 1 ? "" : "s");
    }
    for (int i = 0; i < 3; i++) {
        int on = i == v->hub_sel, x = 90 + i * 590, y = 290, w = 560, h = 600;
        if (on) { x -= 14; y -= 14; w += 28; h += 28; rr(fb, x - 4, y - 4, w + 8, h + 8, 36, WHITE, WHITE, 255); rr(fb, x, y, w, h, 32, PSBLUE, PSBLUE2, 255); }
        else panel(fb, x, y, w, h, 32, 22);
        float cx = x + w / 2.f, cy = y + 190;
        disc(fb, cx, cy, 96, on ? RGB(255, 255, 255) : RGB(60, 140, 255), on ? 46 : 60);
        tile_icon(fb, i, cx, cy);
        centered(fb, (int)cx, y + 330, name[i], B30, INK);
        char lines[4][128];
        int n = wrap(sub[i], M26, w - 80, lines, 4);
        for (int k = 0; k < n; k++) centered(fb, (int)cx, y + 394 + k * 36, lines[k], M26, on ? INK : SUB);
    }
}

/* ---- song screens ---- */
static const char *section_name(int tab) { return tab == TAB_WEB ? "BeatSaver" : tab == TAB_USB ? "USB drive" : "In Beat Saber"; }
static const char *web_badge(const View *v, int i, uint32_t *col) {
    static const uint32_t c[] = {SKY, SKY, MINT, AMBER, RED, YELLOW};
    const struct WebBadge *b = v->tab == TAB_WEB ? v->badges : v->tab == TAB_GAME ? v->game_badges : NULL;
    if (!b || !b[i].text[0]) return NULL;
    *col = c[b[i].kind]; return b[i].text;
}
static void left_panel(uint32_t *fb, const View *v) {
    const int x = 90, w = 520, cs = 320, cx = x + (w - cs) / 2, cy = 232;
    panel(fb, x, 210, w, 700, 28, 20);
    if (v->loading || !v->count) { panel(fb, cx, cy, cs, cs, 28, 18); return; }
    const Song *s = &v->songs[v->selected];
    const uint32_t *img = NULL; int isz = 0;
    if (v->tab == TAB_WEB) { if (v->covers && v->covers[v->selected]) { img = v->covers[v->selected]; isz = COVER_SIZE; } }
    else if (v->art) { img = v->art; isz = ART_SIZE; }
    if (img) pic(fb, cx, cy, cs, 28, img, isz); else avatar(fb, cx, cy, cs, s->title);
    const char *badge = NULL; uint32_t bc = MINT;
    if (s->state == SONG_INSTALLED && v->tab != TAB_GAME) badge = "ADDED";
    else if (s->state == SONG_BAD) { badge = "DAMAGED"; bc = RED; }
    else badge = web_badge(v, v->selected, &bc);
    if (badge) { box(fb, cx + 16, cy + cs - 16 - 40, pill_w(badge) + 8, 40, 20, RGB(4, 20, 50)); pill(fb, cx + 20, cy + cs - 16 - 37, badge, bc); }
    char lines[2][128];
    int n = wrap(s->title, B26, w - 60, lines, 2), y = cy + cs + 16;
    for (int i = 0; i < n; i++) {
        char t[160];
        if (i == 1) fit(lines[i], B26, w - 60, t, sizeof t); else snprintf(t, sizeof t, "%s", lines[i]);
        tx(fb, x + 30, y + i * 34, t, B26, INK, w - 60);
    }
    if (v->tab != TAB_USB && v->detail && v->detail[0]) {
        char dl[9][128];
        int dn = wrap(v->detail, M20, w - 60, dl, 9), dy = y + n * 34 + 4;
        for (int i = 0; i < dn && dy + i * 27 < 892; i++) tx(fb, x + 30, dy + i * 27, dl[i], M20, SUB, w - 60);
    }
}
static void list(uint32_t *fb, const View *v) {
    const int px = 650, pw = 1180, rx = px + 16, rw_ = pw - 48, RH = 84;
    panel(fb, px, 210, pw, 700, 28, 14);
    int first = v->selected >= ROWS ? v->selected - ROWS + 1 : 0;
    for (int i = first; i < v->count && i < first + ROWS; i++) {
        int y = 226 + (i - first) * RH, sel = i == v->selected;
        const char *t = v->songs[i].title;
        if (sel) { rr(fb, rx - 2, y - 2, rw_ + 4, RH - 6, 22, WHITE, WHITE, 255); rr(fb, rx, y, rw_, RH - 10, 20, PSBLUE, PSBLUE2, 255); }
        const uint32_t *img = v->tab == TAB_WEB && v->covers ? v->covers[i] : NULL; int isz = COVER_SIZE;
        if (v->tab == TAB_GAME && v->thumbs && v->thumbs[i]) { img = v->thumbs[i]; isz = THUMB_SIZE; }
        if (img) pic(fb, rx + 12, y + 7, 60, 14, img, isz); else avatar(fb, rx + 12, y + 7, 60, t);
        int right = rx + rw_ - 18;
        const char *b1 = NULL, *b2 = NULL;
        if (v->tab != TAB_GAME && v->songs[i].state == SONG_INSTALLED) b1 = "ADDED";
        uint32_t c2 = RED;
        if (v->songs[i].state == SONG_BAD) b2 = "DAMAGED"; else if (!b1) b2 = web_badge(v, i, &c2);
        if (b1) { right -= pill_w(b1); pill(fb, right, y + 16, b1, MINT); right -= 12; }
        if (b2) { right -= pill_w(b2); pill(fb, right, y + 16, b2, c2); right -= 12; }
        char shown[200];
        fit(t, M26, right - (rx + 92), shown, sizeof shown);
        tx(fb, rx + 92, ctr(y, RH - 10, M26), shown, M26, sel ? INK : TXT2, right - (rx + 92));
    }
    if (v->count > ROWS) {
        int track = 8 * RH - 20, h = track * ROWS / v->count, ty = 230 + (track - h) * first / (v->count - ROWS);
        box(fb, px + pw - 16, 230, 6, track, 3, RGB(40, 80, 140)); box(fb, px + pw - 16, ty, 6, h, 3, RGB(170, 200, 240));
    }
}
static void loading_list(uint32_t *fb) {
    const int px = 650, pw = 1180, rx = px + 16, rw_ = pw - 48, RH = 84;
    panel(fb, px, 210, pw, 700, 28, 14);
    for (int i = 0; i < ROWS; i++) {
        int y = 226 + i * RH;
        panel(fb, rx + 12, y + 7, 60, 60, 14, 22);
        panel(fb, rx + 92, y + 20, (rw_ - 160) * (70 - (i * 17) % 30) / 100, 20, 10, 22);
        panel(fb, rx + 92, y + 48, (rw_ - 160) * (35 - (i * 11) % 15) / 100, 12, 6, 14);
    }
    centered(fb, px + pw / 2, 520, "Loading...", B30, INK);
}
static void single_panel(uint32_t *fb) { panel(fb, 90, 210, SCREEN_W - 180, 700, 28, 16); }
static void empty(uint32_t *fb, const char *a, const char *b, const char *c) {
    const int cx = SCREEN_W / 2;
    single_panel(fb);
    disc(fb, cx, 400, 76, WHITE, 28);
    static const int hgt[5] = {34, 62, 84, 52, 28};
    for (int i = 0; i < 5; i++) box(fb, cx - 50 + i * 22, 400 - hgt[i] / 2, 12, hgt[i], 6, WHITE);
    centered(fb, cx, 520, a, B30, INK);
    if (b) centered(fb, cx, 590, b, M26, SUB);
    if (c) centered(fb, cx, 636, c, M26, SUB);
}
static void setup_card(uint32_t *fb) {
    static const char *const step[4] = {
        "Open the GoldHEN settings and turn on Plugins Loader",
        "Start Beat Saber and wait for \"game template ready\"",
        "Close Beat Saber completely",
        "Open ModBeats again"};
    single_panel(fb);
    tx(fb, 150, 250, "First-time setup", B30, INK, 900);
    for (int i = 0; i < 4; i++) {
        char n[4]; snprintf(n, sizeof n, "%d", i + 1);
        int y = 340 + i * 128;
        disc(fb, 186, y + 36, 36, PSBLUE, 255);
        tx(fb, 186 - tw(n, B30) / 2, ctr(y, 72, B30), n, B30, WHITE, 99);
        tx(fb, 250, ctr(y, 72, M30), step[i], M30, INK, 1450);
    }
}
static void section_head(uint32_t *fb, const View *v) {
    tx(fb, 90, 128, section_name(v->tab), B38, INK, 900);
    if (!v->loading && v->count) {
        char s[48]; snprintf(s, sizeof s, "%d / %d", v->selected + 1, v->count);
        tx(fb, SCREEN_W - 90 - tw(s, M26), ctr(128, 60, M26), s, M26, SUB, 300);
    }
}
static void toast(uint32_t *fb, const View *v) {
    static const uint32_t col[] = {0, SKY, MINT, AMBER, RED};
    uint32_t c = col[v->toast_kind];
    char t[200]; fit(v->toast, M26, 1000, t, sizeof t);
    int w = tw(t, M26) + 96, x = SCREEN_W - 90 - w, y = 112;
    rr(fb, x - 1, y - 1, w + 2, 62, 31, WHITE, WHITE, 90);
    box(fb, x, y, w, 60, 30, RGB(8, 28, 66));
    disc(fb, x + 30, y + 30, 11, c, 255);
    tx(fb, x + 56, ctr(y, 60, M26), t, M26, INK, w);
}
static void footer(uint32_t *fb, const View *v) {
    if (v->toast_left > 0 && v->toast) toast(fb, v);
    if (!(v->toast_left > 0 && v->toast) || 1) {
        int room = 1740;
        if (v->queue && v->queue[0]) { char q[260]; fit(v->queue, M20, 1060, q, sizeof q); int w = tw(q, M20); tx(fb, SCREEN_W - 90 - w, 932, q, M20, SKY, w + 4); room -= w + 30; }
        if (v->status && !v->hub && !v->loading) { char t[200]; fit(v->status, M20, room, t, sizeof t); rich(fb, 90, 932, t, M20, SUB); }
    }
    int x = 90, y = 984;
    if (v->hub) {
        x = hint(fb, x, y, K_DPAD, "Choose");
        x = hint(fb, x, y, K_CROSS, "Open");
        x = hint(fb, x, y, K_TRIANGLE, "Refresh");
        x = hint(fb, x, y, K_OPTIONS, "Options");
        hint(fb, x, y, K_CIRCLE, "Exit");
    } else if (v->loading) {
        hint(fb, x, y, K_CIRCLE, "Back");
    } else if (v->state != SETUP_READY) {
        x = hint(fb, x, y, K_TRIANGLE, "Check again");
        x = hint(fb, x, y, K_OPTIONS, "Options");
        hint(fb, x, y, K_CIRCLE, "Exit");
    } else if (v->tab == TAB_WEB) {
        char sl[48]; snprintf(sl, sizeof sl, "Sort: %s", v->sort_label ? v->sort_label : "");
        x = hint(fb, x, y, K_CROSS, "Install");
        x = hint(fb, x, y, K_SQUARE, "Search");
        x = hint(fb, x, y, K_L2, "Add by key");
        x = hint(fb, x, y, K_TRIANGLE, sl);
        x = hint(fb, x, y, K_OPTIONS, "Options");
        hint(fb, x, y, K_CIRCLE, "Back");
    } else if (v->tab == TAB_USB) {
        x = hint(fb, x, y, K_CROSS, "Import");
        x = hint(fb, x, y, K_SQUARE, "Import all");
        x = hint(fb, x, y, K_TRIANGLE, "Refresh");
        x = hint(fb, x, y, K_OPTIONS, "Options");
        hint(fb, x, y, K_CIRCLE, "Back");
    } else {
        x = hint(fb, x, y, K_CROSS, "Back up to USB");
        x = hint(fb, x, y, K_L2, "Back up all");
        if (v->old_songs) x = hint(fb, x, y, K_R2, "Update old songs");
        x = hint(fb, x, y, K_SQUARE, "Remove");
        x = hint(fb, x, y, K_TRIANGLE, "Refresh");
        x = hint(fb, x, y, K_OPTIONS, "Options");
        hint(fb, x, y, K_CIRCLE, "Back");
    }
}

/* ---- popups, keyboard, progress ---- */
static void overlay_card(uint32_t *fb, int x, int y, int w, int h) {
    rr(fb, x - 2, y - 2, w + 4, h + 4, 34, WHITE, WHITE, 70);
    rr(fb, x, y, w, h, 32, RGB(10, 40, 96), RGB(6, 26, 66), 255);
}
static void popup(uint32_t *fb, const View *v) {
    static const uint32_t col[] = {0, SKY, MINT, AMBER, RED};
    uint32_t c = col[v->popup];
    char lines[14][128];
    int w = 1000, n = wrap(v->popup_body, M26, w - 120, lines, 14);
    int h = 60 + 76 + 28 + n * 38 + 36 + 56 + 40, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
    overlay_card(fb, x, y, w, h);
    int ix = x + 60, iy = y + 56;
    disc(fb, ix + 38.f, iy + 38.f, 38, mix(RGB(10, 40, 96), c, 70), 255);
    float mx = ix + 38.f, my = iy + 38.f;
    switch (v->popup) {
    case POP_OK: line(fb, mx - 14, my + 1, mx - 4, my + 11, 6.f, c); line(fb, mx - 4, my + 11, mx + 15, my - 11, 6.f, c); break;
    case POP_WARN: line(fb, mx, my - 16, mx, my + 4, 6.f, c); line(fb, mx, my + 14, mx, my + 14.2f, 7.f, c); break;
    case POP_ERROR: line(fb, mx - 12, my - 12, mx + 12, my + 12, 6.f, c); line(fb, mx + 12, my - 12, mx - 12, my + 12, 6.f, c); break;
    default: line(fb, mx, my - 2, mx, my + 16, 6.f, c); line(fb, mx, my - 15, mx, my - 14.8f, 7.f, c); break;
    }
    tx(fb, ix + 76 + 28, ctr(iy, 76, B30), v->popup_title ? v->popup_title : "", B30, INK, w - 260);
    for (int i = 0; i < n; i++) rich(fb, x + 60, y + 60 + 76 + 28 + i * 38, lines[i], M26, TXT2);
    int bx = x + 60, by = y + h - 40 - GLYPH;
    bx = hint(fb, bx, by, K_CROSS, v->popup_ok);
    if (v->popup_extra) bx = hint(fb, bx, by, K_SQUARE, v->popup_extra);
    if (v->popup_cancel) hint(fb, bx, by, K_CIRCLE, v->popup_cancel);
}
static const char *const KB_LOWER[4] = {"1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm,.'"};
static const char *const KB_UPPER[4] = {"!@#$%&*()+", "QWERTYUIOP", "ASDFGHJKL_", "ZXCVBNM;:\""};
static const char *const KB_ACTIONS[5] = {"Shift", "Space", "Delete", "Clear", "Done"};
int ui_kb_cols(int row) { return row >= KB_ROWS - 1 ? 5 : 10; }
const char *ui_kb_key(int row, int col, int shift) {
    static char one[2][2];
    if (row >= KB_ROWS - 1) return KB_ACTIONS[col % 5];
    const char *s = (shift ? KB_UPPER : KB_LOWER)[row]; static int flip; flip ^= 1;
    one[flip][0] = s[col % 10]; one[flip][1] = 0; return one[flip];
}
#define KB_W 1180
#define KB_H 720
#define KB_X ((SCREEN_W - KB_W) / 2)
#define KB_Y ((SCREEN_H - KB_H) / 2)
static void keyboard_static(uint32_t *fb, const View *v) { /* everything that does not change while typing */
    const int x = KB_X, y = KB_Y, w = KB_W, h = KB_H;
    overlay_card(fb, x, y, w, h);
    tx(fb, x + 60, y + 34, v->kb_title ? v->kb_title : "", B30, INK, w - 120);
    rr(fb, x + 60, y + 100, w - 120, 64, 18, RGB(2, 14, 40), RGB(2, 14, 40), 255);
    int hx = x + 60, hy = y + h - 64;
    hx = hint(fb, hx, hy, K_CROSS, "Select"); hx = hint(fb, hx, hy, K_SQUARE, "Delete"); hx = hint(fb, hx, hy, K_TRIANGLE, "Space");
    hx = hint(fb, hx, hy, K_R1, "Shift"); hx = hint(fb, hx, hy, K_OPTIONS, "Done"); hint(fb, hx, hy, K_CIRCLE, "Cancel");
}
static void keyboard_dynamic(uint32_t *fb, const View *v) { /* text and keys: the only thing redrawn per key press */
    const int x = KB_X, y = KB_Y, w = KB_W;
    char shown[96], t[96]; snprintf(shown, sizeof shown, "%s", v->kb_text ? v->kb_text : "");
    fit(shown, M30, w - 120 - 70, t, sizeof t);
    int tx_ = tx(fb, x + 84, ctr(y + 100, 64, M30), t, M30, INK, w - 150);
    box(fb, x + 84 + tx_ + 3, y + 114, 3, 36, 1, SKY);
    const int kw = 98, kh = 66, gap = 10, gx = x + (w - (10 * kw + 9 * gap)) / 2, gy = y + 190;
    for (int r = 0; r < KB_ROWS; r++) {
        int cols = ui_kb_cols(r), cw = cols == 10 ? kw : (10 * kw + 9 * gap - 4 * gap) / 5;
        for (int c = 0; c < cols; c++) {
            int kx = gx + c * (cw + gap), ky = gy + r * (kh + gap), sel = r == v->kb_row && c == v->kb_col;
            const char *k = ui_kb_key(r, c, v->kb_shift);
            if (sel) { rr(fb, kx - 2, ky - 2, cw + 4, kh + 4, 20, WHITE, WHITE, 255); rr(fb, kx, ky, cw, kh, 18, PSBLUE, PSBLUE2, 255); }
            else box(fb, kx, ky, cw, kh, 18, r == KB_ROWS - 1 ? RGB(18, 62, 130) : RGB(14, 50, 108));
            uint32_t col_ = sel ? WHITE : (r == KB_ROWS - 1 && c == 0 && v->kb_shift ? SKY : INK);
            tx(fb, kx + (cw - tw(k, M26)) / 2, ctr(ky, kh, M26), k, M26, col_, cw);
        }
    }
}
#define BUSY_W 900
#define BUSY_H 290
static void busy_static(uint32_t *fb, const View *v) {
    const int w = BUSY_W, h = BUSY_H, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
    overlay_card(fb, x, y, w, h);
    tx(fb, x + 56, y + 36, v->busy_title ? v->busy_title : "", B30, INK, w - 112);
    char t[200]; fit(v->busy_text ? v->busy_text : "", M26, w - 112, t, sizeof t);
    tx(fb, x + 56, y + 94, t, M26, SUB, w - 112);
    box(fb, x + 56, y + 160, w - 112, 22, 11, RGB(4, 24, 60));
    tx(fb, x + 56, y + 208, "Please wait. Do not turn off your PS4.", M20, SUB, w - 112);
}
static void busy_dynamic(uint32_t *fb, const View *v) {
    const int w = BUSY_W, x = (SCREEN_W - w) / 2, y = (SCREEN_H - BUSY_H) / 2, bw = w - 112;
    if (v->percent >= 0) {
        int fw = bw * (v->percent > 100 ? 100 : v->percent) / 100;
        if (fw < 22) fw = 22;
        rr(fb, x + 56, y + 160, fw, 22, 11, SKY, PSBLUE, 255);
        char s[8]; snprintf(s, sizeof s, "%d%%", v->percent);
        tx(fb, x + w - 56 - tw(s, B26), y + 198, s, B26, INK, 99);
    } else {
        int seg = 200, pos = (v->tick * 9) % (bw + seg) - seg, a = pos < 0 ? 0 : pos, b = pos + seg > bw ? bw : pos + seg;
        if (b - a > 22) rr(fb, x + 56 + a, y + 160, b - a, 22, 11, SKY, PSBLUE, 255);
    }
}
/* Things that move: the logo bars and the equalizer. Drawn over the cached scene. */
static void moving(uint32_t *fb, const View *v, int animated) {
    static const int bar[5] = {22, 36, 28, 40, 24};
    int t = animated ? v->tick : 0;
    for (int i = 0; i < 5; i++) {
        int phase = animated && v->playing ? (int)((t * (3 + i) + i * 31) % 20) - 10 : 0;
        int hh = bar[i] + (phase < 0 ? -phase : phase) / 2;
        box(fb, 90 + 10 + i * 9, 36 + (60 - hh) / 2, 5, hh, 2, WHITE);
    }
    if (v->playing && v->state == SETUP_READY && v->count > 0 && !v->hub && !v->loading) {
        const int cx = 90 + 100, cy = 232, ex = cx + 320 - 16 - 92, ey = cy + 320 - 16 - 44;
        rr(fb, ex, ey, 92, 44, 22, RGB(2, 14, 40), RGB(2, 14, 40), 220);
        for (int i = 0; i < 5; i++) {
            int hh = 8 + (int)(((t * (3 + i) + i * 37) % 60) * 20 / 60) + (i % 2) * 3;
            box(fb, ex + 16 + i * 14, ey + 22 - hh / 2, 6, hh, 3, WHITE);
        }
    }
}

static uint32_t hash_add(uint32_t h, const void *p, size_t n) {
    const unsigned char *b = p;
    while (n--) h = (h ^ *b++) * 16777619u;
    return h;
}
static uint32_t hash_str(uint32_t h, const char *s) { return s ? hash_add(h, s, strlen(s) + 1) : hash_add(h, "", 1); }

static void draw_scene(uint32_t *fb, const View *v) {
    memcpy(fb, backdrop(), sizeof(uint32_t) * SCREEN_W * SCREEN_H);
    topbar(fb, v);
    if (v->hub) hub(fb, v);
    else {
        section_head(fb, v);
        if (v->loading) { left_panel(fb, v); loading_list(fb); }
        else if (v->state == SETUP_NEEDS_GAME_RUN || v->state == SETUP_EXTRACT_FAILED) setup_card(fb);
        else if (v->state == SETUP_ERROR) empty(fb, "ModBeats cannot continue right now.", "Read the message below, then press {T} to try again.", NULL);
        else if (!v->count) {
            if (v->tab == TAB_WEB) empty(fb, "No songs found.", "Press {S} to search BeatSaver by name, artist or mapper.", "Left / Right switches page when there are more results.");
            else if (v->tab == TAB_GAME) empty(fb, "No custom songs in Beat Saber yet.", "Go back and open BeatSaver or your USB drive to add some.", NULL);
            else if (!v->usb) empty(fb, "No USB drive found.", "Plug it in, wait a few seconds, then press {T}.", NULL);
            else empty(fb, "No songs on the USB drive yet.", "Put BeatSaver .zip files in the songs folder on your USB drive,", "plug it back in and press {T}. The PS4 converts them for you.");
        } else { left_panel(fb, v); list(fb, v); }
    }
    footer(fb, v);
}

static int force_redraw;
void ui_invalidate(void) { force_redraw = 1; }
/* Draws one frame into fb (system memory) and returns 1, or returns 0 when nothing on screen changed. */
int ui_draw(uint32_t *fb, const View *v) {
    static uint32_t scene[SCREEN_W * SCREEN_H], layer[SCREEN_W * SCREEN_H];
    static uint32_t scene_sig, over_sig, shown_dyn; static int have_scene, over_kind, shown_tick = -1, shown_animated, shown_over;
    uint32_t sig = 2166136261u;
    int scalars[] = {v->state, v->tab, v->usb, v->selected, v->usb_count, v->game_count, v->count, v->gen, v->toast_left > 0, v->toast_kind, v->hub, v->hub_sel, v->loading};
    sig = hash_add(sig, scalars, sizeof scalars);
    sig = hash_add(sig, &v->art, sizeof v->art);
    sig = hash_str(sig, v->status);
    sig = hash_str(sig, v->queue); sig = hash_str(sig, v->detail); sig = hash_str(sig, v->sort_label);
    sig = hash_add(sig, &v->web_count, sizeof v->web_count);
    if (v->toast_left > 0) sig = hash_str(sig, v->toast);
    int rebuilt = 0;
    if (force_redraw) { have_scene = 0; over_kind = 0; shown_animated = 1; force_redraw = 0; }
    if (!have_scene || sig != scene_sig) { draw_scene(scene, v); scene_sig = sig; have_scene = 1; over_kind = 0; rebuilt = 1; }
    int over = v->popup ? 1 : v->busy ? 2 : v->kb ? 3 : 0;
    uint32_t dyn = 0;
    if (over) {
        uint32_t o = 2166136261u;
        o = hash_add(o, &over, sizeof over); o = hash_add(o, &v->popup, sizeof v->popup);
        o = hash_str(o, v->popup_title); o = hash_str(o, v->popup_body); o = hash_str(o, v->popup_ok);
        o = hash_str(o, v->popup_cancel); o = hash_str(o, v->popup_extra);
        o = hash_str(o, v->busy_title); o = hash_str(o, v->busy_text);
        o = hash_str(o, v->kb_title);
        if (over == 3) { dyn = hash_str(2166136261u, v->kb_text); dyn = hash_add(dyn, &v->kb_row, sizeof v->kb_row); dyn = hash_add(dyn, &v->kb_col, sizeof v->kb_col); dyn = hash_add(dyn, &v->kb_shift, sizeof v->kb_shift); }
        if (over_kind != over || o != over_sig) {
            memcpy(layer, scene, sizeof layer);
            moving(layer, v, 0);
            dim(layer, 150);
            if (v->popup) popup(layer, v); else if (v->kb) keyboard_static(layer, v); else busy_static(layer, v);
            over_sig = o; over_kind = over; rebuilt = 1;
        }
        if (over == 3 && dyn != shown_dyn) rebuilt = 1;   /* only the keys changed: copy the cached layer and redraw the keys */
    } else over_kind = 0;
    if (over != shown_over) rebuilt = 1;
    int animated = over ? over == 2 : v->playing;
    if (!rebuilt && !animated && !shown_animated) return 0;
    if (!rebuilt && animated && v->tick == shown_tick) return 0;
    memcpy(fb, over ? layer : scene, sizeof scene);
    if (over == 2) busy_dynamic(fb, v);
    else if (over == 3) keyboard_dynamic(fb, v);
    else if (!over) moving(fb, v, 1);
    shown_dyn = dyn;
    shown_tick = v->tick; shown_animated = animated; shown_over = over;
    return 1;
}
