#pragma once
#include <stddef.h>
#include <stdint.h>
/* Decode ogg/vorbis to stereo 44.1 kHz PCM16 (interleaved). Returns frames, -1 = not decodable, -2 = out of memory. Free with mb_pcm_free. */
#define MB_PCM_HEAD 128
void mb_pcm_free(int16_t *pcm);
long mb_decode_ogg(const uint8_t *ogg, size_t len, int16_t **out);
/* Build a PCM16 stereo 44.1k WAV from frames [start, start+n). Returns malloc'd buffer. */
uint8_t *mb_make_wav(const int16_t *pcm, long start, long n, size_t *size);
/* Decode jpg/png, fit-crop to size x size, write PNG (stored deflate). Returns malloc'd buffer. */
uint8_t *mb_cover_png(const uint8_t *img, size_t len, int size, size_t *outlen);
