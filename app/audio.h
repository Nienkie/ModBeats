#pragma once
#include <stddef.h>
#include <stdint.h>
/* Looping preview player on its own thread. Everything is a no-op when audio cannot be opened. */
void audio_init(void);
/* Buffer to fill with stereo 48 kHz frames; call audio_play() when done. */
int16_t *audio_buffer(size_t *capacity_frames);
void audio_play(size_t frames);
void audio_stop(void);
int audio_active(void);
