#pragma once
#include <stddef.h>
#include "net.h"
#define WEB_PAGE 20
enum { WEB_SORT_RELEVANCE, WEB_SORT_RATING, WEB_SORT_LATEST, WEB_SORTS };
typedef struct {
    char id[16], name[96], mapper[48], hash[48], url[200], diffs[96];
    int score;      /* upvote share, 0..100 (-1 = unknown) */
    int seconds, bpm;
    char song[96], artist[64], level_author[48]; /* BeatSaver metadata, used to match searches */
    char cover[160]; /* cover image address (BeatSaver CDN), may be empty */
    int up, down;     /* votes */
    char tags[96];    /* comma separated */
    char blocked[80]; /* PC mods this map asks for; it is installed without their effects */
} WebSong;
/* query may be empty (browse). UTF-8. Returns the number of results (>= 0) or -1 with err filled. */
int mb_web_search(const char *query, int sort, int page, WebSong *out, int max, int *pages, char *err, size_t es);
/* Downloads the zip of one result into dst (written as dst.part first). Returns 0 or -1 with err. */
int mb_web_download(const WebSong *s, const char *dst, NetProgress prog, void *puser, char *err, size_t es);
/* Same; setting *stop to 1 from another thread ends it. */
int mb_web_download_stop(const WebSong *s, const char *dst, NetProgress prog, void *puser, volatile int *stop, char *err, size_t es);
/* One map by its key (the PC app's "paste a link"). 0 or -1 with err. */
/* One map by its hash (SHA1, 40 hex): the details of a song that is already installed. */
int mb_web_by_hash(const char *hash, WebSong *out, char *err, size_t es);
int mb_web_by_key(const char *key, WebSong *out, char *err, size_t es);
/* Pulls BeatSaver keys out of pasted text (keys, links, beatsaver://, !bsr). Returns the count; *unknown counts words that were not keys. */
int mb_web_parse_keys(const char *text, char keys[][16], int max, int *unknown);
/* Downloads and decodes the cover of one result into out (size x size UI pixels). 0 or -1 with err. */
int mb_web_cover(const WebSong *s, uint32_t *out, int size, char *err, size_t es);
/* Overridable for tests. */
extern const char *mb_web_api;
