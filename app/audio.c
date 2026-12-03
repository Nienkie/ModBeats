#include <string.h>
#include <orbis/AudioOut.h>
#include <orbis/libkernel.h>
#include "audio.h"

#define GRAIN 256
#define CAP (48000 * 30)
static int16_t bufs[2][CAP * 2];
static volatile int active, ready;
static volatile size_t length[2];
static volatile unsigned generation;
static int port = -1;
static int fill; /* buffer main may write */

static void *thread(void *arg) {
    static int16_t silence[GRAIN * 2], mix[GRAIN * 2];
    size_t pos = 0; unsigned seen = ~0u;
    (void)arg;
    for (;;) {
        int a = active; size_t n = length[a];
        if (generation != seen) { seen = generation; pos = 0; }
        if (!n) { sceAudioOutOutput(port, silence); continue; }
        for (int i = 0; i < GRAIN; i++) {
            if (pos >= n) pos = 0;
            int fade = pos < 480 ? (int)pos : 480; /* 10 ms fade-in against clicks */
            mix[i * 2] = (int16_t)(bufs[a][pos * 2] * fade / 480);
            mix[i * 2 + 1] = (int16_t)(bufs[a][pos * 2 + 1] * fade / 480);
            pos++;
        }
        sceAudioOutOutput(port, mix);
    }
    return NULL;
}
void audio_init(void) {
    OrbisPthread t;
    if (sceAudioOutInit() < 0) return;
    port = sceAudioOutOpen(0xFF, ORBIS_AUDIO_OUT_PORT_TYPE_MAIN, 0, GRAIN, 48000, ORBIS_AUDIO_OUT_PARAM_FORMAT_S16_STEREO);
    if (port < 0) return;
    if (scePthreadCreate(&t, NULL, thread, NULL, "preview") == 0) ready = 1;
}
int16_t *audio_buffer(size_t *capacity) {
    if (!ready) return NULL;
    fill = active ^ 1;
    *capacity = CAP;
    return bufs[fill];
}
void audio_play(size_t frames) {
    if (!ready) return;
    length[fill] = frames; generation++; active = fill;
}
void audio_stop(void) { if (ready) { length[active] = 0; generation++; } }
int audio_active(void) { return ready && length[active] > 0; }
