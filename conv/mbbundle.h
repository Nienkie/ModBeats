#pragma once
#include "mbjson.h"
#include "mbunity.h"
typedef struct { char key[40]; char mode[16]; int diff; JV *beatmap; JV *lightshow; } MbMap;
/* PCM16 stereo 44.1k FSB5 container: writes the 125-byte header right before samples from mb_decode_ogg. The result is part of
   the pcm buffer, do not free it. */
uint8_t *mb_fsb5_pcm16(int16_t *pcm, long frames, size_t *outlen);
/* Fills a bundle from the template. maps[] must be sorted by (mode, difficulty). */
uint8_t *mb_build_bundle(Unity *tpl, const char *level_id, const char *cab_name, const uint8_t *fsb, size_t fsblen,
                         long frames, const JV *audio_json, MbMap *maps, int nmaps, size_t *outlen, char *err, size_t errsz);
