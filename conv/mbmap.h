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
typedef struct { int notes_dropped, walls_dropped, walls_fixed, light_dropped, slider_dropped, env_mixed; } MbWarn;
extern MbWarn mb_warn;
/* Set while a 90Degree/360Degree V2 map is converted: its rotation events (types 14 and 15) are kept. */
extern int mb_allow_rotations;
void mb_strip_boxes(JV *map);   /* removes event-box lighting */
