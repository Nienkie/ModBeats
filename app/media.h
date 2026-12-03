#pragma once
#include <stddef.h>
#include <stdint.h>
/* Decodes an 8-bit PNG (gray, RGB, palette or RGBA, not interlaced) and scales it to size x size
   pixels in the UI pixel format. Returns 0 on success. */
int png_thumb(const uint8_t *png, size_t len, uint32_t *out, int size);
/* Converts a PCM16 WAV (mono or stereo, any rate) to stereo 48 kHz. Returns frames, or -1. */
long wav_to_48k(const uint8_t *wav, size_t len, int16_t *out, size_t cap_frames);
