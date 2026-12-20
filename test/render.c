#include <stdio.h>
#include <stdlib.h>
#include "ui.h"
static void save(const char *p, const uint32_t *fb) {
    FILE *f = fopen(p, "wb"); fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
    for (int i = 0; i < SCREEN_W * SCREEN_H; i++) { unsigned char c[3] = {fb[i] >> 16, fb[i] >> 8, fb[i]}; fwrite(c, 1, 3, f); }
    fclose(f);
}
int main(int argc, char **argv) {
    static uint32_t fb[SCREEN_W * SCREEN_H], art[ART_SIZE * ART_SIZE];
    static Song s[13]; char path[512];
    static const char *const fic[13] = {"Neon Skyline", "Midnight Drive", "Glass Horizon", "Static Bloom", "Afterglow Run", "Paper Moons", "Violet Circuit", "Low Tide Signal", "Echo Garden", "Hyperlight", "Cold Harbor", "Solar Parade", "Quiet Machines"};
    for (int i = 0; i < 13; i++) { if (getenv("SITE")) snprintf(s[i].title, 160, "%s", fic[i]); else snprintf(s[i].title, 160, "Example song %d - a fairly long song title", i + 1); s[i].state = i == 1; }
    s[3].state = SONG_BAD;
    for (int y = 0; y < ART_SIZE; y++) for (int x = 0; x < ART_SIZE; x++) {
        int d = (x - 180) * (x - 180) + (y - 180) * (y - 180);
        art[y * ART_SIZE + x] = 0x80000000u | (unsigned)(x * 255 / ART_SIZE) << 16 | (unsigned)(d < 8000 ? 255 : 60) << 8 | (unsigned)(y * 255 / ART_SIZE);
    }
    const char *first = "ModBeats is installed. Now Beat Saber has to run once so ModBeats can copy its song template.\n\n1. Open the GoldHEN settings and turn on Plugins Loader.\n2. Start Beat Saber and wait in the main menu until \"game template ready\" appears.\n3. Close Beat Saber completely, then open ModBeats again.\n\nPress {X} to close ModBeats.";
    const char *opts = "Reinstall mod: puts the mod back in place and keeps your songs. Use this if songs do not show up in Beat Saber.\n\nUninstall everything: removes the mod and every song ModBeats added, so Beat Saber is back to normal.";
    View v[] = {
        {.state = SETUP_NEEDS_GAME_RUN, .songs = s, .status = "Mod installed. Now start Beat Saber once.", .popup = POP_INFO, .popup_title = "One more step", .popup_body = first, .popup_ok = "Close ModBeats"},
        {.state = SETUP_READY, .usb = 1, .selected = 11, .usb_count = 13, .game_count = 4, .songs = s, .count = 13, .status = "Ready. Your USB drive is up to date.", .art = art, .playing = 1, .tick = 7, .toast = "Added: Example song 12", .toast_kind = 2, .toast_left = 100},
        {.state = SETUP_READY, .tab = TAB_GAME, .usb = 1, .selected = 2, .usb_count = 13, .game_count = 4, .songs = s, .count = 4, .status = "Ready."},
        {.state = SETUP_READY, .usb = 1, .selected = 1, .usb_count = 13, .game_count = 4, .songs = s, .count = 13, .status = "Ready.", .popup = POP_INFO, .popup_title = "Options", .popup_body = opts, .popup_ok = "Reinstall mod", .popup_cancel = "Back", .popup_extra = "Uninstall everything"},
        {.state = SETUP_READY, .usb = 1, .usb_count = 13, .game_count = 4, .songs = s, .count = 13, .status = "Ready.", .busy = 1, .busy_title = "Adding songs to Beat Saber", .busy_text = "Copying all new songs", .percent = 62, .tick = 5},
        {.state = SETUP_READY, .tab = TAB_GAME, .usb = 1, .game_count = 4, .songs = s, .count = 4, .status = "Ready.", .busy = 1, .busy_title = "Uninstalling", .busy_text = "Removing the mod and its songs", .percent = -1, .tick = 40},
        {.state = SETUP_READY, .songs = s, .status = "Ready. Plug in your USB drive and press {T}.", .toast = "No USB drive found", .toast_kind = 3, .toast_left = 100},
        {.state = SETUP_READY, .tab = TAB_GAME, .usb = 1, .selected = 2, .usb_count = 13, .game_count = 4, .songs = s, .count = 4, .status = "Ready.", .popup = POP_WARN, .popup_title = "Remove song", .popup_body = "Remove \"Example song 3 - a fairly long song title\" from Beat Saber?", .popup_ok = "Remove", .popup_cancel = "Cancel"},
        {.state = SETUP_ERROR, .songs = s, .status = "GoldHEN is not running.", .popup = POP_ERROR, .popup_title = "GoldHEN is not running", .popup_body = "GoldHEN is not running, and ModBeats needs it.\n\nRun GoldHEN first, then open ModBeats again.\n\nPress {X} to close ModBeats.", .popup_ok = "Close ModBeats"},
        {.state = SETUP_NEEDS_GAME_RUN, .songs = s, .status = "Mod installed. Now start Beat Saber once."},
    };
    static uint32_t cov[4][COVER_SIZE * COVER_SIZE]; static const uint32_t *covp[13];
    for (int k = 0; k < 4; k++) for (int y = 0; y < COVER_SIZE; y++) for (int x = 0; x < COVER_SIZE; x++)
        cov[k][y * COVER_SIZE + x] = 0x80000000u | (unsigned)((x * (k + 1) * 40 / COVER_SIZE) & 255) << 16 | (unsigned)(255 - y * 200 / COVER_SIZE) << 8 | (unsigned)(60 + k * 50);
    covp[0] = cov[0]; covp[1] = cov[1]; covp[3] = cov[2]; covp[4] = cov[3];
    static struct WebBadge badges[13] = {{"ADD 62%", 1}, {"", 0}, {"GET 18%", 1}, {"", 0}, {"QUEUED", 1}, {"SIMPLIFIED", 3}, {"FAILED", 4}};
    View web = {.state = SETUP_READY, .tab = TAB_WEB, .usb = 1, .selected = 1, .usb_count = 13, .game_count = 4, .web_count = 13, .songs = s, .count = 13, .status = "Page 1 of 4. Press {X} to install.",
                .detail = "Uploader: Some Mapper\nArtist: Some Artist\nRating: 96%  (1204 up, 31 down)\nLength: 3:21   BPM: 158\nLevels: Hard, Expert, Expert+\nTags: dance, pop\nBeatSaver key: 2a4f1", .sort_label = "Rating", .covers = covp, .playing = 0,
                .badges = badges, .queue = "Queue: 3 songs to go  -  Adding Neon Skyline 62%  -  Downloading Glass Horizon 18%"};
    View hubv = {.state = SETUP_READY, .usb = 1, .usb_count = 13, .game_count = 4, .songs = s, .hub = 1, .hub_sel = 1, .status = "Ready.", .queue = "Queue: 2 songs to go  -  Adding Neon Skyline 62%"};
    View load = {.state = SETUP_READY, .tab = TAB_WEB, .usb = 1, .songs = s, .loading = 1, .status = "Ready."};
    View kbv = {.state = SETUP_READY, .tab = TAB_WEB, .usb = 1, .selected = 1, .count = 13, .songs = s, .covers = covp, .kb = 1, .kb_title = "Search BeatSaver", .kb_text = "imagine dragons", .kb_row = 1, .kb_col = 3};
    static uint32_t th[4][THUMB_SIZE * THUMB_SIZE]; static const uint32_t *thp[13];
    for (int k = 0; k < 4; k++) for (int y = 0; y < THUMB_SIZE; y++) for (int x = 0; x < THUMB_SIZE; x++)
        th[k][y * THUMB_SIZE + x] = 0x80000000u | (unsigned)((x * (k + 1) * 40 / THUMB_SIZE) & 255) << 16 | (unsigned)(255 - y * 200 / THUMB_SIZE) << 8 | (unsigned)(60 + k * 50);
    thp[0] = th[0]; thp[2] = th[1]; thp[3] = th[2];
    static struct WebBadge gb[13] = {{"CHROMA", 5}, {"CHROMA", 2}, {"OLD", 1}, {"", 0}};
    if (getenv("SITE")) { s[3].state = SONG_NEW; gb[0].kind = gb[2].kind = 2; badges[6].text[0] = 0; badges[6].kind = 0; snprintf(gb[2].text, 16, "CHROMA"); snprintf(gb[3].text, 16, "CHROMA"); gb[3].kind = 5; }
    View gamev = {.state = SETUP_READY, .tab = TAB_GAME, .usb = 1, .selected = 2, .usb_count = 13, .game_count = 4, .songs = s, .count = 4, .status = "Ready.", .art = art, .thumbs = thp, .playing = 1, .tick = 3, .game_badges = gb, .old_songs = 3,
                  .detail = "Artist: Some Artist\nUploader: Some Mapper\nRating: 96%  (1204 up, 31 down)\nLength: 3:21   BPM: 158\nLevels: Easy, Normal, Hard, Expert, Expert+\nExpert+: 1234 notes, 56 bombs, NJS 18\nAlso: 90 Degree, 360 Degree\nTags: dance, pop\nBeatSaver key: 2a4f1"};
    ui_swap_confirm(getenv("SWAP") != NULL);
    int n = (int)(sizeof v / sizeof *v);
    for (int i = 0; i < n; i++) { ui_invalidate(); ui_draw(fb, &v[i]); snprintf(path, sizeof path, "%s/ui%d.ppm", argv[1], i); save(path, fb); }
    ui_invalidate(); ui_draw(fb, &web); snprintf(path, sizeof path, "%s/ui%d.ppm", argv[1], n); save(path, fb);
    View *extra[] = {&hubv, &load, &kbv, &gamev};
    for (int i = 0; i < 4; i++) { ui_invalidate(); ui_draw(fb, extra[i]); snprintf(path, sizeof path, "%s/ui%d.ppm", argv[1], n + 1 + i); save(path, fb); }
    printf("%d\n", n + 5);
    return 0;
}
