#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"
#include "font.h"

#define RGB(r, g, b) (0x80000000u | (uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (b))
#define CH(c, k) (((c) >> (k)) & 255)
#define WHITE RGB(255, 255, 255)
#define SOFT RGB(176, 180, 214)
#define DIM RGB(112, 110, 156)
#define CARD RGB(24, 21, 48)
#define CARD2 RGB(40, 35, 80)
#define EDGE RGB(52, 46, 100)
#define CYAN RGB(0, 214, 255)
#define VIOLET RGB(140, 90, 255)
#define PINK RGB(255, 80, 180)
#define GOLD RGB(255, 205, 90)
#define GREEN RGB(110, 230, 140)
#define RED RGB(255, 95, 120)

static uint32_t mix(uint32_t a, uint32_t b, int t) { /* t 0..255: a -> b */
    return RGB((CH(a, 16) * (255 - t) + CH(b, 16) * t) / 255, (CH(a, 8) * (255 - t) + CH(b, 8) * t) / 255,
               (CH(a, 0) * (255 - t) + CH(b, 0) * t) / 255);
}
static void rect(uint32_t *fb, int x, int y, int w, int h, uint32_t c) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCREEN_W) w = SCREEN_W - x;
    if (y + h > SCREEN_H) h = SCREEN_H - y;
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) fb[j * SCREEN_W + i] = c;
}
static void rrect(uint32_t *fb, int x, int y, int w, int h, int r, uint32_t c) {
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    rect(fb, x, y + r, w, h - 2 * r, c);
    rect(fb, x + r, y, w - 2 * r, r, c);
    rect(fb, x + r, y + h - r, w - 2 * r, r, c);
    for (int j = 0; j < r; j++)
        for (int i = 0; i < r; i++) {
            int dx = r - i - 1, dy = r - j - 1;
            if (dx * dx + dy * dy > r * r) continue;
            fb[(y + j) * SCREEN_W + x + i] = c;
            fb[(y + j) * SCREEN_W + x + w - 1 - i] = c;
            fb[(y + h - 1 - j) * SCREEN_W + x + i] = c;
            fb[(y + h - 1 - j) * SCREEN_W + x + w - 1 - i] = c;
        }
}
/* Horizontal gradient inside a rounded rectangle. */
static void grad(uint32_t *fb, int x, int y, int w, int h, int r, uint32_t a, uint32_t b) {
    if (r * 2 > h) r = h / 2;
    for (int i = 0; i < w; i++) {
        uint32_t c = mix(a, b, w > 1 ? i * 255 / (w - 1) : 0);
        int inset = 0;
        if (i < r) { int dx = r - i - 1; while (inset < r && dx * dx + (r - inset - 1) * (r - inset - 1) > r * r) inset++; }
        else if (i >= w - r) { int dx = i - (w - r); while (inset < r && dx * dx + (r - inset - 1) * (r - inset - 1) > r * r) inset++; }
        rect(fb, x + i, y + inset, 1, h - 2 * inset, c);
    }
}
static void card(uint32_t *fb, int x, int y, int w, int h) {
    rrect(fb, x - 2, y - 2, w + 4, h + 4, 30, EDGE);
    rrect(fb, x, y, w, h, 28, CARD);
}
static void dim(uint32_t *fb, int amount) {
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) {
        uint32_t p = fb[i];
        fb[i] = RGB(CH(p, 16) * amount / 255, CH(p, 8) * amount / 255, CH(p, 0) * amount / 255);
    }
}
static int text(uint32_t *fb, int x, int y, const char *s, int max, uint32_t color, int scale) {
    const unsigned char *p = (const unsigned char *)s;
    int n = 0;
    for (; *p && n < max && x + FONT_W * scale <= SCREEN_W; n++, x += FONT_W * scale) {
        unsigned c = *p++;
        if (c >= 0x80) {
            if ((c & 0xE0) == 0xC0 && (*p & 0xC0) == 0x80) c = (c & 31) << 6 | (*p++ & 63);
            else { while ((*p & 0xC0) == 0x80) p++; c = '?'; }
        }
        if (c < 32 || c > 255) c = '?';
        const unsigned char *g = font[c - 32];
        for (int j = 0; j < FONT_H * scale; j++) {
            if (y + j < 0 || y + j >= SCREEN_H) continue;
            for (int i = 0; i < FONT_W * scale; i++) {
                unsigned a = g[(j / scale) * FONT_W + i / scale];
                if (!a) continue;
                uint32_t *d = &fb[(y + j) * SCREEN_W + x + i];
                *d = mix(*d, color, (int)a);
            }
        }
    }
    return n;
}
static int width(const char *s) { int n = 0; for (; *s; s++) n += (*s & 0xC0) != 0x80; return n * FONT_W; }

void ui_invalidate(void);
/* ---- PlayStation button glyphs ---- */
enum { B_CROSS, B_CIRCLE, B_SQUARE, B_TRIANGLE, B_OPTIONS, B_L1, B_R1, B_L2 };
static uint32_t glyph_color(int kind) {
    switch (kind) {
    case B_CROSS: return RGB(120, 180, 255);
    case B_CIRCLE: return RGB(255, 108, 119);
    case B_SQUARE: return RGB(236, 140, 210);
    case B_TRIANGLE: return RGB(90, 220, 170);
    default: return RGB(220, 222, 245);
    }
}
/* Draws the glyph with its top-left corner at x,y; returns its width (the height is 40). */
static int swap_confirm;
void ui_swap_confirm(int on) { swap_confirm = on; ui_invalidate(); }
static int glyph(uint32_t *fb, int x, int y, int kind) {
    if (swap_confirm && kind == B_CROSS) kind = B_CIRCLE; else if (swap_confirm && kind == B_CIRCLE) kind = B_CROSS;
    const int S = 40, C = 20;
    uint32_t color = glyph_color(kind);
    if (kind == B_L1 || kind == B_R1 || kind == B_L2) {
        rrect(fb, x, y + 2, 64, 36, 14, mix(CARD2, color, 40));
        text(fb, x + 12, y - 2, kind == B_L1 ? "L1" : kind == B_L2 ? "L2" : "R1", 2, color, 1);
        return 64;
    }
    if (kind == B_OPTIONS) {
        rrect(fb, x, y + 4, 56, 32, 14, mix(CARD2, color, 40));
        for (int i = -1; i <= 1; i++) rrect(fb, x + 16, y + 20 + i * 7 - 1, 24, 3, 1, color);
        return 56;
    }
    rrect(fb, x, y, S, S, 20, mix(CARD2, color, 36));
    for (int j = 0; j < S; j++)
        for (int i = 0; i < S; i++) {
            int dx = i - C, dy = j - C, hit = 0, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
            switch (kind) {
            case B_CROSS: hit = (ax - ay >= -2 && ax - ay <= 2) && ax < 9; break;
            case B_CIRCLE: { int d = dx * dx + dy * dy; hit = d <= 110 && d >= 56; break; }
            case B_SQUARE: hit = ax <= 9 && ay <= 9 && (ax >= 6 || ay >= 6); break;
            case B_TRIANGLE: { int t = j - 9; hit = t >= 0 && t <= 20 && (ax * 20 <= t * 10 + 10) && (ax * 20 >= t * 10 - 18 || t >= 18); break; }
            }
            if (hit) fb[(y + j) * SCREEN_W + x + i] = color;
        }
    return S;
}
/* Text with inline button tokens: {X} {O} {S} {T} {P} {L1} {R1}. Every token occupies its own character count. */
static int token(const char *s, int *kind) {
    static const struct { const char *t; int kind; } map[] = {
        {"{X}", B_CROSS}, {"{O}", B_CIRCLE}, {"{S}", B_SQUARE}, {"{T}", B_TRIANGLE}, {"{P}", B_OPTIONS}, {"{L1}", B_L1}, {"{R1}", B_R1}};
    for (unsigned i = 0; i < sizeof map / sizeof *map; i++) {
        size_t n = strlen(map[i].t);
        if (!strncmp(s, map[i].t, n)) { *kind = map[i].kind; return (int)n; }
    }
    return 0;
}
static int rich(uint32_t *fb, int x, int y, const char *s, uint32_t color) {
    char run[160]; int n = 0;
    for (;;) {
        int kind, t = token(s, &kind);
        if ((t || !*s) && n) { run[n] = 0; x += text(fb, x, y, run, 160, color, 1) * FONT_W; n = 0; }
        if (!*s) break;
        if (t) {
            int w = t * FONT_W, gw = kind >= B_OPTIONS ? (kind == B_OPTIONS ? 56 : 64) : 40;
            glyph(fb, x + (w - gw) / 2, y, kind);
            x += w; s += t;
        } else if (n < 159) run[n++] = *s++;
        else s++;
    }
    return x;
}
static int hint(uint32_t *fb, int x, int y, int kind, const char *label) {
    int w = glyph(fb, x, y, kind);
    text(fb, x + w + 14, y, label, 40, WHITE, 1);
    return x + w + 14 + width(label) + 46;
}
static void pill(uint32_t *fb, int x, int y, const char *s, uint32_t fg, uint32_t bg) {
    int w = width(s) + 36;
    rrect(fb, x, y, w, 40, 20, bg);
    text(fb, x + 18, y, s, 40, fg, 1);
}

/* ---- screen parts ---- */
static void background(uint32_t *fb) {
    static uint32_t *cache; static uint32_t store[SCREEN_W * SCREEN_H];
    if (!cache) {
        static const struct { int x, y, r, strength; uint32_t color; } glow[] = {{260, 140, 760, 70, CYAN}, {1700, 980, 900, 60, PINK}, {1000, 500, 900, 22, VIOLET}};
        for (int y = 0; y < SCREEN_H; y++) {
            uint32_t base = mix(RGB(13, 10, 30), RGB(6, 5, 14), y * 255 / SCREEN_H);
            for (int x = 0; x < SCREEN_W; x++) {
                uint32_t p = base;
                for (int g = 0; g < 3; g++) {
                    long dx = x - glow[g].x, dy = y - glow[g].y, d2 = dx * dx + dy * dy, r2 = (long)glow[g].r * glow[g].r;
                    if (d2 < r2) { long t = (r2 - d2) * glow[g].strength / r2; p = mix(p, glow[g].color, (int)(t * t / 100 + t / 3)); }
                }
                store[y * SCREEN_W + x] = p;
            }
        }
        cache = store;
    }
    memcpy(fb, cache, sizeof store);
}
static void header(uint32_t *fb, const View *v) {
    text(fb, 275, 50, APP_NAME, 16, WHITE, 2);
    text(fb, 277, 136, "Custom songs for Beat Saber", 40, DIM, 1);
    const char *u = v->usb ? "USB connected" : "No USB drive";
    uint32_t c = v->usb ? GREEN : GOLD;
    int w = width(u) + 70, x = SCREEN_W - 100 - w;
    rrect(fb, x, 56, w, 48, 24, mix(CARD, c, 34));
    rrect(fb, x + 20, 74, 12, 12, 6, c);
    text(fb, x + 46, 58, u, 20, c, 1);
    char ver[16]; snprintf(ver, sizeof ver, "v%s", APP_VERSION);
    int vw = width(ver) + 36;
    rrect(fb, x - vw - 14, 56, vw, 48, 24, CARD);
    text(fb, x - vw - 14 + 18, 58, ver, 14, SOFT, 1);
}
static void tabs(uint32_t *fb, const View *v) {
    char s[64]; int x = 100;
    x += glyph(fb, x, 206, B_L1) + 14;
    snprintf(s, sizeof s, "On USB  %d", v->usb_count);
    int w = width(s) + 70;
    if (v->tab == TAB_USB) grad(fb, x, 196, w, 60, 30, VIOLET, PINK); else rrect(fb, x, 196, w, 60, 30, CARD);
    text(fb, x + 35, 206, s, 30, v->tab == TAB_USB ? WHITE : SOFT, 1);
    x += w + 14;
    snprintf(s, sizeof s, "In Beat Saber  %d", v->game_count);
    w = width(s) + 70;
    if (v->tab == TAB_GAME) grad(fb, x, 196, w, 60, 30, VIOLET, PINK); else rrect(fb, x, 196, w, 60, 30, CARD);
    text(fb, x + 35, 206, s, 30, v->tab == TAB_GAME ? WHITE : SOFT, 1);
    x += w + 14;
#ifdef MB_ALPHA
    snprintf(s, sizeof s, "BeatSaver  %d", v->web_count);
    w = width(s) + 70;
    if (v->tab == TAB_WEB) grad(fb, x, 196, w, 60, 30, VIOLET, PINK); else rrect(fb, x, 196, w, 60, 30, CARD);
    text(fb, x + 35, 206, s, 30, v->tab == TAB_WEB ? WHITE : SOFT, 1);
    x += w + 14;
#endif
    glyph(fb, x, 206, B_R1);
}
static void centered(uint32_t *fb, int y, const char *s, uint32_t c) {
    int n = 0, kind, i = 0;
    for (; s[i]; ) { int t = token(s + i, &kind); n += t ? t : 1; i += t ? t : 1; }
    rich(fb, (SCREEN_W - n * FONT_W) / 2, y, s, c);
}
static void empty(uint32_t *fb, const char *a, const char *b, const char *c) {
    card(fb, 100, 290, SCREEN_W - 200, 8 * 68 + 28);
    rrect(fb, SCREEN_W / 2 - 60, 400, 120, 120, 60, CARD2);
    for (int i = 0; i < 4; i++) rrect(fb, SCREEN_W / 2 - 34 + i * 20, 490 - (i % 2 ? 56 : 36) - i * 3, 12, (i % 2 ? 56 : 36) + i * 3, 6, mix(CYAN, PINK, i * 85));
    centered(fb, 560, a, WHITE);
    if (b) centered(fb, 626, b, SOFT);
    if (c) centered(fb, 680, c, SOFT);
}
static void setup_card(uint32_t *fb) {
    static const char *const step[4] = {
        "Open the GoldHEN settings and turn on Plugins Loader",
        "Start Beat Saber and wait for \"game template ready\"",
        "Close Beat Saber completely",
        "Open ModBeats again (with your USB drive plugged in)"};
    card(fb, 100, 290, SCREEN_W - 200, 8 * 68 + 28);
    text(fb, 160, 322, "First-time setup", 40, WHITE, 1);
    for (int i = 0; i < 4; i++) {
        char n[4]; snprintf(n, sizeof n, "%d", i + 1);
        int y = 410 + i * 94;
        rrect(fb, 160, y, 64, 64, 32, mix(CYAN, PINK, i * 85));
        text(fb, 160 + (64 - FONT_W) / 2, y + 12, n, 1, RGB(16, 14, 32), 1);
        text(fb, 256, y + 12, step[i], 70, SOFT, 1);
    }
}
static void details(uint32_t *fb, const View *v) {
    const int x = 1290, w = SCREEN_W - 100 - x;
    card(fb, x, 290, w, 8 * 68 + 28);
    if (v->tab == TAB_WEB) {
        const Song *s = &v->songs[v->selected];
        char line[64]; int y = 322, len = (int)strlen(s->title), at = 0;
        for (int r = 0; r < 3 && at < len; r++) {
            int take = len - at > 23 ? 23 : len - at;
            if (take == 23) { int k = take; while (k > 12 && s->title[at + k] != ' ') k--; if (k > 12) take = k; }
            snprintf(line, sizeof line, "%.*s", take, s->title + at);
            text(fb, x + 24, y, line, 23, WHITE, 1);
            y += 44; at += take; if (s->title[at] == ' ') at++;
        }
        y += 20;
        const char *d = v->detail ? v->detail : "";
        while (*d && y < 290 + 8 * 68 - 20) {
            size_t k = strcspn(d, "\n");
            while (k) {
                size_t take = k > 23 ? 23 : k;
                if (take == 23) { size_t b = take; while (b > 10 && d[b] != ' ') b--; if (b > 10) take = b; }
                snprintf(line, sizeof line, "%.*s", (int)take, d);
                text(fb, x + 24, y, line, 23, SOFT, 1);
                y += 44; d += take; k -= take; if (k && *d == ' ') { d++; k--; }
            }
            if (*d == '\n') d++;
        }
        if (s->state == SONG_INSTALLED) pill(fb, x + 24, 290 + 8 * 68 - 66, "ADDED", GREEN, mix(CARD, GREEN, 50));
        else if (s->state == SONG_BAD) pill(fb, x + 24, 290 + 8 * 68 - 66, "UNSUPPORTED", RED, mix(CARD, RED, 50));
        return;
    }
    int ax = x + (w - ART_SIZE) / 2, ay = 322;
    grad(fb, ax - 6, ay - 6, ART_SIZE + 12, ART_SIZE + 12, 24, CYAN, PINK);
    if (v->art) {
        for (int j = 0; j < ART_SIZE; j++)
            for (int i = 0; i < ART_SIZE; i++) {
                int dx = i < 18 ? 18 - i : i >= ART_SIZE - 18 ? i - (ART_SIZE - 19) : 0, dy = j < 18 ? 18 - j : j >= ART_SIZE - 18 ? j - (ART_SIZE - 19) : 0;
                if (dx * dx + dy * dy > 18 * 18) continue;
                fb[(ay + j) * SCREEN_W + ax + i] = v->art[j * ART_SIZE + i];
            }
    } else {
        rrect(fb, ax, ay, ART_SIZE, ART_SIZE, 18, CARD2);
        text(fb, ax + (ART_SIZE - width("No cover")) / 2, ay + ART_SIZE / 2 - 20, "No cover", 20, DIM, 1);
    }
    const Song *s = &v->songs[v->selected];
    char line[64]; int y = ay + ART_SIZE + 24, len = (int)strlen(s->title), at = 0;
    for (int r = 0; r < 2 && at < len; r++) {
        int take = len - at > 23 ? 23 : len - at;
        if (take == 23 && r == 0) { int k = take; while (k > 12 && s->title[at + k] != ' ') k--; if (k > 12) take = k; }
        snprintf(line, sizeof line, "%.*s", take, s->title + at);
        text(fb, x + 24, y + r * 44, line, 23, WHITE, 1);
        at += take; if (s->title[at] == ' ') at++;
    }
    if (v->tab == TAB_USB && s->state == SONG_INSTALLED) pill(fb, x + 24, y + 100, "ADDED", GREEN, mix(CARD, GREEN, 50));
    else if (s->state == SONG_BAD) pill(fb, x + 24, y + 100, "DAMAGED", RED, mix(CARD, RED, 50));
}
static void list(uint32_t *fb, const View *v) {
    const int lw = 1150;
    card(fb, 100, 290, lw, 8 * 68 + 28);
    int first = v->selected >= ROWS ? v->selected - ROWS + 1 : 0;
    for (int i = first; i < v->count && i < first + ROWS; i++) {
        int y = 306 + (i - first) * 68, sel = i == v->selected;
        if (sel) { grad(fb, 116, y, lw - 56, 60, 18, mix(CARD2, VIOLET, 60), CARD2); rrect(fb, 116, y + 10, 6, 40, 3, CYAN); }
        text(fb, 150, y + 10, v->songs[i].title, 46, sel ? WHITE : SOFT, 1);
        if (v->tab != TAB_GAME && v->songs[i].state == SONG_INSTALLED) pill(fb, 100 + lw - 40 - 150, y + 10, "ADDED", GREEN, mix(CARD, GREEN, 50));
        if (v->songs[i].state == SONG_BAD) {
            if (v->tab == TAB_WEB) pill(fb, 100 + lw - 40 - 280, y + 10, "UNSUPPORTED", RED, mix(CARD, RED, 50));
            else pill(fb, 100 + lw - 40 - 200, y + 10, "DAMAGED", RED, mix(CARD, RED, 50));
        }
    }
    if (v->count > ROWS) {
        int track = 8 * 68 - 12, h = track * ROWS / v->count, y = 300 + (track - h) * first / (v->count - ROWS);
        rrect(fb, 100 + lw - 22, 300, 8, track, 4, CARD2);
        rrect(fb, 100 + lw - 22, y, 8, h, 4, SOFT);
    }
    details(fb, v);
    char s[48]; snprintf(s, sizeof s, "%d / %d", v->selected + 1, v->count);
    text(fb, SCREEN_W - 100 - width(s), 214, s, 20, DIM, 1);
}
static void toast(uint32_t *fb, const View *v) {
    static const uint32_t col[] = {0, CYAN, GREEN, GOLD, RED};
    uint32_t c = col[v->toast_kind];
    int w = width(v->toast) + 90, x = SCREEN_W - 100 - w;
    rrect(fb, x - 2, 876, w + 4, 56, 28, c);
    rrect(fb, x, 878, w, 52, 26, RGB(28, 24, 58));
    rrect(fb, x + 22, 896, 16, 16, 8, c);
    text(fb, x + 58, 884, v->toast, 60, WHITE, 1);
}
static void footer(uint32_t *fb, const View *v) {
    if (v->toast_left > 0 && v->toast) toast(fb, v);
    else rich(fb, 100, 884, v->status, GOLD);
    card(fb, 100, 940, SCREEN_W - 200, 90);
    int x = 140, y = 965;
    if (v->state != SETUP_READY) {
        x = hint(fb, x, y, B_TRIANGLE, "Check again");
        x = hint(fb, x, y, B_OPTIONS, "Options");
        hint(fb, x, y, B_CIRCLE, "Exit");
    } else if (v->tab == TAB_WEB) {
        char sl[40]; snprintf(sl, sizeof sl, "Sort: %s", v->sort_label ? v->sort_label : "");
        x = hint(fb, x, y, B_CROSS, "Install");
        x = hint(fb, x, y, B_SQUARE, "Search");
        x = hint(fb, x, y, B_L2, "Add by key");
        x = hint(fb, x, y, B_TRIANGLE, sl);
        x = hint(fb, x, y, B_OPTIONS, "Options");
        hint(fb, x, y, B_CIRCLE, "Exit");
    } else if (v->tab == TAB_USB) {
        x = hint(fb, x, y, B_CROSS, "Import");
        x = hint(fb, x, y, B_SQUARE, "Import all");
        x = hint(fb, x, y, B_TRIANGLE, "Refresh");
        x = hint(fb, x, y, B_OPTIONS, "Options");
        hint(fb, x, y, B_CIRCLE, "Exit");
    } else {
        x = hint(fb, x, y, B_SQUARE, "Remove");
        x = hint(fb, x, y, B_TRIANGLE, "Refresh");
        x = hint(fb, x, y, B_OPTIONS, "Options");
        hint(fb, x, y, B_CIRCLE, "Exit");
    }
}
static int wrap(const char *body, int cols, char lines[][96], int max) {
    int n = 0;
    while (*body && n < max) {
        int len = 0, brk = -1;
        while (body[len] && body[len] != '\n' && len < cols) { if (body[len] == ' ') brk = len; len++; }
        if (body[len] && body[len] != '\n' && brk > 0) len = brk;
        snprintf(lines[n++], 96, "%.*s", len, body);
        body += len;
        if (*body == ' ' || *body == '\n') body++;
    }
    return n;
}
static void popup(uint32_t *fb, const View *v) {
    static const struct { uint32_t c; const char *icon; } kind[] = {{0, ""}, {CYAN, "i"}, {GREEN, "OK"}, {GOLD, "!"}, {RED, "X"}};
    char lines[14][96];
    int n = wrap(v->popup_body, 58, lines, 14);
    int h = 250 + n * 50 + 110, w = 1300, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
    uint32_t c = kind[v->popup].c;
    rrect(fb, x - 4, y - 4, w + 8, h + 8, 36, c);
    rrect(fb, x, y, w, h, 32, RGB(24, 21, 50));
    rrect(fb, x + 50, y + 50, 84, 84, 42, c);
    text(fb, x + 50 + (84 - width(kind[v->popup].icon) * 2) / 2, y + 52, kind[v->popup].icon, 3, RGB(16, 14, 32), 2);
    text(fb, x + 170, y + 70, v->popup_title, 40, WHITE, 1);
    for (int i = 0; i < n; i++) rich(fb, x + 60, y + 170 + i * 50, lines[i], SOFT);
    int bx = x + 60, by = y + h - 90;
    bx = hint(fb, bx, by, B_CROSS, v->popup_ok);
    if (v->popup_extra) bx = hint(fb, bx, by, B_SQUARE, v->popup_extra);
    if (v->popup_cancel) hint(fb, bx, by, B_CIRCLE, v->popup_cancel);
}
/* ---- on-screen keyboard ---- */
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
static void keyboard(uint32_t *fb, const View *v) {
    const int w = 1300, h = 720, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
    rrect(fb, x - 4, y - 4, w + 8, h + 8, 36, CYAN);
    rrect(fb, x, y, w, h, 32, RGB(24, 21, 50));
    text(fb, x + 60, y + 36, v->kb_title ? v->kb_title : "", 50, WHITE, 1);
    rrect(fb, x + 60, y + 100, w - 120, 64, 16, CARD2);
    char shown[72]; snprintf(shown, sizeof shown, "%s_", v->kb_text ? v->kb_text : "");
    text(fb, x + 80, y + 110, shown, 62, WHITE, 1);
    const int gx = x + 96, gy = y + 200, kw = 100, kh = 74, gap = 12;
    for (int r = 0; r < KB_ROWS; r++) {
        int cols = ui_kb_cols(r), cw = cols == 10 ? kw : (10 * kw + 9 * gap - 4 * gap) / 5;
        for (int c = 0; c < cols; c++) {
            int kx = gx + c * (cw + gap), ky = gy + r * (kh + gap), sel = r == v->kb_row && c == v->kb_col;
            rrect(fb, kx, ky, cw, kh, 16, sel ? CYAN : CARD2);
            const char *k = ui_kb_key(r, c, v->kb_shift);
            uint32_t col_ = sel ? RGB(16, 14, 32) : (r == KB_ROWS - 1 && c == 0 && v->kb_shift ? GOLD : WHITE);
            text(fb, kx + (cw - width(k)) / 2, ky + 17, k, 8, col_, 1);
        }
    }
    int hx = x + 60, hy = y + h - 74;
    hx = hint(fb, hx, hy, B_CROSS, "Select"); hx = hint(fb, hx, hy, B_SQUARE, "Delete"); hx = hint(fb, hx, hy, B_TRIANGLE, "Space");
    hx = hint(fb, hx, hy, B_R1, "Shift"); hx = hint(fb, hx, hy, B_OPTIONS, "Done"); hint(fb, hx, hy, B_CIRCLE, "Cancel");
}
#define BUSY_W 1000
#define BUSY_H 320
static void busy_static(uint32_t *fb, const View *v) {
    const int w = BUSY_W, h = BUSY_H, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2, bw = w - 120;
    rrect(fb, x - 3, y - 3, w + 6, h + 6, 34, EDGE);
    rrect(fb, x, y, w, h, 32, RGB(24, 21, 50));
    text(fb, x + 60, y + 50, v->busy_title, 40, WHITE, 1);
    text(fb, x + 60, y + 108, v->busy_text, 46, SOFT, 1);
    rrect(fb, x + 60, y + 190, bw, 26, 13, CARD2);
    text(fb, x + 60, y + 238, "Please wait. Do not turn off your PS4.", 50, DIM, 1);
}
static void busy_dynamic(uint32_t *fb, const View *v) {
    const int w = BUSY_W, x = (SCREEN_W - w) / 2, y = (SCREEN_H - BUSY_H) / 2, bw = w - 120;
    if (v->percent >= 0) {
        int fw = bw * (v->percent > 100 ? 100 : v->percent) / 100;
        if (fw < 26) fw = 26;
        grad(fb, x + 60, y + 190, fw, 26, 13, CYAN, PINK);
        char s[8]; snprintf(s, sizeof s, "%d%%", v->percent);
        text(fb, x + w - 60 - width(s), y + 238, s, 5, WHITE, 1);
    } else {
        int seg = 220, pos = (v->tick * 9) % (bw + seg) - seg, a = pos < 0 ? 0 : pos, b = pos + seg > bw ? bw : pos + seg;
        if (b - a > 26) grad(fb, x + 60 + a, y + 190, b - a, 26, 13, CYAN, PINK);
    }
}
/* Things that move: the logo bars and the equalizer. Drawn over the cached scene. */
static void moving(uint32_t *fb, const View *v, int animated) {
    static const int bar[7] = {40, 70, 56, 96, 76, 48, 64};
    int t = animated ? v->tick : 0;
    for (int i = 0; i < 7; i++) {
        int phase = animated && v->playing ? (int)((t * (3 + i) + i * 31) % 40) - 20 : 0;
        int h = bar[i] + (phase < 0 ? -phase : phase) / 2;
        rrect(fb, 100 + i * 22, 112 - h, 14, h, 7, mix(CYAN, PINK, i * 255 / 6));
    }
    if (v->playing && v->state == SETUP_READY && v->count > 0) {
        const int x = 1290, w = SCREEN_W - 100 - x, y = 322 + ART_SIZE + 24;
        for (int i = 0; i < 5; i++) {
            int hgt = 12 + (int)(((t * (3 + i) + i * 37) % 60) * 28 / 60) + (i % 2) * 4;
            rrect(fb, x + w - 24 - 5 * 22 + i * 22, y + 140 - hgt, 12, hgt, 5, mix(CYAN, PINK, i * 60));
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
    background(fb);
    header(fb, v);
    tabs(fb, v);
    if (v->state == SETUP_NEEDS_GAME_RUN || v->state == SETUP_EXTRACT_FAILED) setup_card(fb);
    else if (v->state == SETUP_ERROR) empty(fb, "ModBeats cannot continue right now.", "Read the message below, then press {T} to try again.", NULL);
    else if (!v->count) {
        if (v->tab == TAB_WEB) empty(fb, "No songs found.", "Press {S} to search BeatSaver by name, artist or mapper.", "Left / Right switches page when there are more results.");
        else if (v->tab == TAB_GAME) empty(fb, "No custom songs in Beat Saber yet.", "Press {L1} to open the songs on your USB drive.", NULL);
        else if (!v->usb) empty(fb, "No USB drive found.", "Plug it in, wait a few seconds, then press {T}.", NULL);
        else empty(fb, "No songs on the USB drive yet.", "Put BeatSaver .zip files in the songs folder on your USB drive,", "plug it back in and press {T}. The PS4 converts them for you.");
    } else list(fb, v);
    footer(fb, v);
}

static int force_redraw;
void ui_invalidate(void) { force_redraw = 1; }
/* Draws one frame into fb (system memory) and returns 1, or returns 0 when nothing on screen changed. */
int ui_draw(uint32_t *fb, const View *v) {
    static uint32_t scene[SCREEN_W * SCREEN_H], layer[SCREEN_W * SCREEN_H];
    static uint32_t scene_sig, over_sig; static int have_scene, over_kind, shown_tick = -1, shown_animated, shown_over;
    uint32_t sig = 2166136261u;
    int scalars[] = {v->state, v->tab, v->usb, v->selected, v->usb_count, v->game_count, v->count, v->gen, v->toast_left > 0, v->toast_kind};
    sig = hash_add(sig, scalars, sizeof scalars);
    sig = hash_add(sig, &v->art, sizeof v->art);
    sig = hash_str(sig, v->status);
    sig = hash_str(sig, v->detail); sig = hash_str(sig, v->sort_label);
    sig = hash_add(sig, &v->web_count, sizeof v->web_count);
    if (v->toast_left > 0) sig = hash_str(sig, v->toast);
    int rebuilt = 0;
    if (force_redraw) { have_scene = 0; over_kind = 0; shown_animated = 1; force_redraw = 0; }
    if (!have_scene || sig != scene_sig) { draw_scene(scene, v); scene_sig = sig; have_scene = 1; over_kind = 0; rebuilt = 1; }
    int over = v->popup ? 1 : v->busy ? 2 : v->kb ? 3 : 0;
    if (over) {
        uint32_t o = 2166136261u;
        o = hash_add(o, &over, sizeof over); o = hash_add(o, &v->popup, sizeof v->popup);
        o = hash_str(o, v->popup_title); o = hash_str(o, v->popup_body); o = hash_str(o, v->popup_ok);
        o = hash_str(o, v->popup_cancel); o = hash_str(o, v->popup_extra);
        o = hash_str(o, v->busy_title); o = hash_str(o, v->busy_text);
        o = hash_str(o, v->kb_title); o = hash_str(o, v->kb_text); o = hash_add(o, &v->kb_row, sizeof v->kb_row); o = hash_add(o, &v->kb_col, sizeof v->kb_col); o = hash_add(o, &v->kb_shift, sizeof v->kb_shift);
        if (over_kind != over || o != over_sig) {
            memcpy(layer, scene, sizeof layer);
            moving(layer, v, 0);
            dim(layer, 80);
            if (v->popup) popup(layer, v); else if (v->kb) keyboard(layer, v); else busy_static(layer, v);
            over_sig = o; over_kind = over; rebuilt = 1;
        }
    } else over_kind = 0;
    /* A popup or busy screen that just went away must be drawn over, even when the scene itself did not change. */
#ifdef MB_ALPHA
    if (over != shown_over) rebuilt = 1;
#endif
    int animated = over ? over == 2 : v->playing;
    if (!rebuilt && !animated && !shown_animated) return 0;
    if (!rebuilt && animated && v->tick == shown_tick) return 0;
    memcpy(fb, over ? layer : scene, sizeof scene);
    if (over == 2) busy_dynamic(fb, v);
    else if (!over) moving(fb, v, 1);
    shown_tick = v->tick; shown_animated = animated; shown_over = over;
    return 1;
}
