#pragma once
#include <stddef.h>
#include <stdint.h>
typedef struct { char name[160]; uint8_t *data; size_t len; } MbFile;
typedef struct { char title[160]; MbFile files[8]; int nfiles; char level_id[48]; char sha1[48]; char note[240]; } MbSong;
typedef void (*MbStep)(const char *what, int percent, void *user);
/* Converts a BeatSaver zip (Info v2, maps v2/v3) to the ModBeats song files.
   Returns 0 on success; otherwise err holds a short user-facing reason. */
/* Raised whenever the converter gives a better result, so the app can offer to renew songs. 3 = colours and Chroma lights (Beta 1.3). */
#define MB_CONVERTER 3
/* Set while an installed song is renewed: the result keeps this level id, so the game keeps its scores. NULL = normal. */
extern const char *mb_keep_id;
int mb_convert_zip(const uint8_t *zip, size_t zlen, const uint8_t *tpl, size_t tlen, MbSong *out,
                   MbStep step, void *user, char *err, size_t es);
void mb_song_free(MbSong *s);
/* Serialises as a .modsong container. */
uint8_t *mb_modsong_bytes(const MbSong *s, size_t *len);
