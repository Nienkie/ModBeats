#pragma once
#include <stddef.h>
/* All console paths are built from these, so the same code runs in host tests. */
typedef struct {
    const char *data;    /* "/data" */
    const char *sandbox; /* "/mnt/sandbox" */
    const char *usb;     /* "<mount>/modbeats", "" when no drive */
    const unsigned char *plugin;
    size_t plugin_size;
    void (*progress)(void *user, int percent); /* optional, 0..100, called from the working thread */
    void *user;
} Cfg;
enum { SETUP_ERROR, SETUP_NEEDS_GAME_RUN, SETUP_EXTRACT_FAILED, SETUP_READY };
enum { SONG_NEW, SONG_INSTALLED, SONG_BAD };
typedef struct {
    char file[200]; char title[160]; int state; /* installed list: file = level id */
    /* Installed songs only (read from the song list of the mod) */
    char author[100];   /* artist */
    char hash[41];      /* BeatSaver hash (SHA1), "" when unknown */
    int old;            /* made by an older converter; mb_renew_zip makes it again */
    int chroma;         /* its Chroma lights were translated, so they show in the game */
    int bpm, seconds;
    int mask;           /* bit 0..4 = Easy .. Expert+ in the Standard set */
    int modes;          /* bit 0 One Saber, 1 No Arrows, 2 90 Degree, 3 360 Degree */
    int notes[5], bombs[5], walls[5], njs10[5]; /* per level, njs x10 */
} Song;
#define MAX_SONG_FILES 200
#define MAX_INSTALLED 64   /* limit of the plugin */
#ifdef MB_ALPHA
#define APP_ID "MODA00001"
#else
#define APP_ID "MODB00001"
#endif

/* Installs or updates the mod and moves the first-time setup forward. */
int mb_setup(const Cfg *c, char *msg, size_t n);
/* Puts the game template on the USB drive for the PC app. 0 = it is there. */
int mb_export_template(const Cfg *c, char *msg, size_t n);
int mb_scan_usb(const Cfg *c, Song *songs, int max);
int mb_installed(const Cfg *c, Song *songs, int max);
int mb_import(const Cfg *c, const char *file, char *msg, size_t n);
/* Same, but a zip must hash to expect (BeatSaver SHA1, 40 hex) or nothing is added. expect may be NULL. */
int mb_import_checked(const Cfg *c, const char *file, const char *expect, char *msg, size_t n);
/* Installs a downloaded BeatSaver zip straight into the game, without a .modsong in between. zip = full path, expect = its BeatSaver hash. */
int mb_install_zip(const Cfg *c, const char *zip, const char *expect, char *msg, size_t n);
/* Makes an installed song again from its BeatSaver zip. It keeps its id and its place in the list; until the new version is complete
   the old one stays, also when the power goes out halfway. */
int mb_renew_zip(const Cfg *c, const char *id, const char *zip, const char *expect, char *msg, size_t n);
/* Removes what an interrupted download or install left behind. Call once at startup. */
void mb_clean_leftovers(const Cfg *c);
/* Saves an installed song to <usb>/songs as a .modsong (a backup, or a way to move it to another console). */
int mb_backup_song(const Cfg *c, const char *id, char *msg, size_t n);
int mb_remove(const Cfg *c, const char *id, char *msg, size_t n);
/* Removes the mod. full = 0 keeps the songs (reinstall), full = 1 deletes them as well. */
int mb_uninstall(const Cfg *c, int full, char *msg, size_t n);
/* Cover art (PNG) or preview (WAV) of a song. installed = key is a level id, else a .modsong file name.
   Returns the byte count, or -1 when there is none. */
long mb_media(const Cfg *c, int installed, const char *key, int preview, unsigned char *out, size_t cap);
/* 1 when the USB drive was already prepared (songs folder and game template are in place). */
int mb_usb_ready(const Cfg *c);
