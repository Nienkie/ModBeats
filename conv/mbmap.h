#pragma once
#include "mbjson.h"
/* Map conversion (BeatSaver v2/v3 -> normalized constant-tempo v3). All return 0 on success, -1 with a message. */
int mb_v2_to_v3(const JV *data, double base_bpm, JV **out, char *err, size_t es);
int mb_v3_normalize(const JV *data, double bpm, JV **out, char *err, size_t es);
/* Final per-map checks/completion done when the song is loaded (maxbeat = duration * bpm / 60). */
int mb_map_finish(JV *map, double maxbeat, int *has_boxes, char *err, size_t es);
JV *mb_lightshow(const JV *map);
int mb_is_native_environment(const char *name);
double mb_njs(const char *diff, double v, char *err, size_t es, int *bad); /* resolve_note_jump_speed */
/* What was left out or adjusted to make a map playable. Reset by the caller before each song. */
typedef struct { int notes_dropped, walls_dropped, walls_fixed, light_dropped, slider_dropped, env_mixed;
    int njs_fixed, jump_fixed;
    int mods;             /* MB_MOD_*: what the map asks for and has to do without */
    int chroma;           /* Chroma lights were translated to the colours of the game */
    int levels_skipped;   /* difficulties that could not be used */ } MbWarn;
enum { MB_MOD_CHROMA = 1, MB_MOD_NOODLE = 2, MB_MOD_MAPEXT = 4, MB_MOD_OTHER = 8 };
extern MbWarn mb_warn;
/* Set while a 90Degree/360Degree V2 map is converted: its rotation events (types 14 and 15) are kept. */
extern int mb_allow_rotations;
void mb_strip_boxes(JV *map);   /* removes event-box lighting */
/* Repairs a parsed chart in place before conversion (mod data off, broken objects out). -1 when too many notes only
   make sense with Noodle or Mapping Extensions, so the level would not be playable. */
int mb_clean_v2(JV *chart, int rotations);
int mb_clean_v3(JV *chart);
/* Colours of one level in the order of the song list: saber A, B, light 0, 1, white, the same three for boost, walls. */
typedef struct { uint32_t mask; float c[9][4]; } MbPalette;
void mb_palette_info(const JV *info, const JV *level, MbPalette *p);
/* Both work on the chart as it was read, before mb_clean_*. Returns 1 when Chroma lights were rewritten. */
int mb_chroma_lights(JV *chart, double bpm, MbPalette *p);
void mb_chroma_notes(const JV *chart, MbPalette *p);
