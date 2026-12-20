#pragma once
#include <stdint.h>
#include "core.h"
#define SCREEN_W 1920
#define SCREEN_H 1080
#define ROWS 8
#define ART_SIZE 360
#define COVER_SIZE 256 /* BeatSaver cover thumbnails */
#define THUMB_SIZE 96  /* list thumbnails of installed songs */
#ifdef MB_ALPHA
#ifndef MB_VERSION
#define MB_VERSION "1.0"   /* only used by host tests; the Makefile passes the real one */
#endif
#define APP_VERSION MB_VERSION " beta"
#define APP_NAME "ModBeats (Beta)"
#else
#define APP_VERSION "1.06"
#define APP_NAME "ModBeats"
#endif
enum { TAB_USB, TAB_GAME, TAB_WEB };
enum { POP_NONE, POP_INFO, POP_OK, POP_WARN, POP_ERROR };
struct WebBadge { char text[16]; int kind; /* toast colours: 1 blue, 2 green, 3 amber, 4 red, 5 yellow */ };
typedef struct {
    int state;               /* SETUP_* */
    int tab, usb, selected;
    int usb_count, game_count;
    const Song *songs;       /* list of the active tab */
    int count;
    const char *status;
    /* Modal dialog; blocks everything else while kind != POP_NONE. */
    int popup;
    const char *popup_title, *popup_body;
    const char *popup_ok;     /* label for the Cross button */
    const char *popup_cancel; /* label for the Circle button, NULL = none */
    const char *popup_extra;  /* label for the Square button, NULL = none */
    /* Details of the selected song. */
    const uint32_t *art;      /* ART_SIZE x ART_SIZE pixels, NULL = no cover */
    int playing;              /* preview audio is playing */
    int gen;                  /* main raises it when anything on screen changes besides the fields above */
    int tick;                 /* frame counter for animations */
    /* Short message that fades by itself. */
    const char *toast; int toast_kind; int toast_left;
    /* Progress overlay while the console works. percent < 0 = unknown. */
    int busy; const char *busy_title, *busy_text; int percent;
    /* BeatSaver tab (Beta) */
    int web_count; const char *detail; const char *sort_label;
    const uint32_t *const *covers; /* per result COVER_SIZE x COVER_SIZE pixels, NULL entry = not loaded (yet) */
    /* On-screen keyboard (Beta) */
    const uint32_t *const *thumbs; /* per installed song THUMB_SIZE x THUMB_SIZE pixels, NULL entry = not loaded (yet) */
    int hub, hub_sel;  /* start screen with big choices (0 = BeatSaver, 1 = USB drive, 2 = In Beat Saber) */
    int loading;       /* the console is still reading something: show placeholders, never "no songs" */
    int kb; const char *kb_title, *kb_text; int kb_row, kb_col, kb_shift;
    const struct WebBadge *badges; /* per BeatSaver result (Beta) */
    const struct WebBadge *game_badges; /* per installed song (Beta) */
    int old_songs;                 /* installed songs that can be made again with a newer converter */
    const char *queue;             /* what the download queue is doing, NULL or "" = nothing */
} View;
#define KB_ROWS 5
int ui_kb_cols(int row);
const char *ui_kb_key(int row, int col, int shift);
int ui_draw(uint32_t *fb, const View *v);
void ui_invalidate(void); /* forces the next ui_draw to redraw everything */
void ui_swap_confirm(int on); /* 1 = Circle confirms (shows the Circle glyph where Cross is meant) */
