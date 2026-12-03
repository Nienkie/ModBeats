#pragma once
#include "mbjson.h"
/* BeatSaver Info v4 / beatmap v4 support: turns the v4 files into the v3 form the rest of the converter handles. */
/* AudioData (4.0.0) -> tempo events [{"b","m"}] for the v3 path. 0 = ok. */
int mb_v4_tempo(const JV *audio, JV **events, char *err, size_t es);
/* One v4 beatmap + lightshow -> v3 beatmap (3.3.0). Gameplay is converted exactly; light effects it cannot carry are left out (counted in mb_warn). */
int mb_v4_to_v3(const JV *chart, const JV *light, const JV *events, JV **out, char *err, size_t es);
