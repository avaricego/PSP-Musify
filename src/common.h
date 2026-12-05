/* Musify - a music player for the PSP. Shared declarations. */
#ifndef TUGTOG_COMMON_H
#define TUGTOG_COMMON_H

#include <stdint.h>
#include <stddef.h>
#include <SDL.h>
#include <SDL_ttf.h>

#define SCREEN_W 480
#define SCREEN_H 272

/* ---------------- buttons ---------------- */
enum {
    BTN_UP = 1 << 0, BTN_DOWN = 1 << 1, BTN_LEFT = 1 << 2, BTN_RIGHT = 1 << 3,
    BTN_CROSS = 1 << 4, BTN_CIRCLE = 1 << 5, BTN_SQUARE = 1 << 6, BTN_TRIANGLE = 1 << 7,
    BTN_L = 1 << 8, BTN_R = 1 << 9, BTN_START = 1 << 10, BTN_SELECT = 1 << 11,
};

/* ---------------- library ---------------- */
typedef struct {
    char *path;
    char *title, *artist, *album, *albumartist;
    int track;
    int album_id, artist_id;
    uint32_t art_off, art_len;   /* embedded APIC image, 0 if none */
    uint32_t size, mtime;
    int liked;
} Song;

typedef struct {
    char *name, *artist, *dir, *cover;  /* cover: folder image path or NULL */
    int *songs; int n;
    int art_song;                       /* song with embedded art, or -1 */
} Album;

typedef struct {
    char *name;
    int *songs; int n;
    int *albums; int nalbums;
} Artist;

typedef struct {
    Song *songs; int nsongs;
    Album *albums; int nalbums;
    Artist *artists; int nartists;
    int *by_title;          /* all songs sorted by title */
    int *by_album;          /* album ids sorted by name */
    int *by_artist;         /* artist ids sorted by name */
    int *liked; int nliked; /* liked songs, most recent first */
} Library;

extern Library LIB;
extern char DATA_DIR[256];

typedef void (*ProgressFn)(int done, const char *what);
void lib_load(const char **roots, int nroots, ProgressFn progress);
void lib_toggle_like(int song);
void lib_rebuild_liked(void);
void lib_sanitize(int (*has_glyph)(uint32_t cp));
void lib_sanitize_text(char *s);   /* same glyph fallback for any UTF-8 text, max 500 bytes */
int  lib_find_song(const char *path);

/* ---------------- audio ---------------- */
int    audio_init(void);
void   audio_quit(void);
int    audio_open(const char *path);   /* starts playing */
void   audio_stop(void);
void   audio_set_paused(int paused);
int    audio_paused(void);
int    audio_loaded(void);
double audio_pos(void);
double audio_dur(void);
void   audio_seek(double sec);
int    audio_take_finished(void);      /* 1 once after a track ends */
int    audio_crossfade(const char *path, double seconds);   /* fade the current song into this one */
int    audio_fading(void);
void   audio_set_eq(int bass_db, int mid_db, int treble_db);
void   audio_set_gain(float g);          /* master volume 0..1 (sleep timer fade) */

/* ---------------- player ---------------- */
enum { REPEAT_OFF, REPEAT_ALL, REPEAT_ONE };
enum { CTX_NONE, CTX_ALBUM, CTX_ARTIST, CTX_LIKED, CTX_ALL, CTX_SEARCH, CTX_PLAYLIST };
typedef struct {
    int *list; int n;     /* songs in play order source */
    int *order;           /* order[i] -> index into list */
    int pos;              /* position in order */
    int shuffle, repeat;
    int cur;              /* current song id or -1 */
    int ctx, ctx_id;
    char ctx_name[96];
    int *upq; int nupq;   /* Up next queue */
    int from_queue;       /* current song came from the queue */
} Player;
extern Player PL;
extern int SET_CROSSFADE;   /* seconds, 0 = off */
extern int SET_HP_PAUSE;    /* pause when headphones are unplugged */
extern int SET_EQ_PRESET, SET_EQ[3];
extern int SLEEP_MODE; extern uint32_t SLEEP_AT;
void player_queue_add(int song, int front);
void player_queue_remove(int i);
void player_jump_ahead(int k);
void player_play_queued(int i);
void player_play(const int *songs, int n, int start, int ctx, int ctx_id, const char *ctx_name, int force_shuffle);
void player_toggle(void);
void player_next(void);
void player_prev(void);
void player_set_shuffle(int on);
void player_cycle_repeat(void);
void player_update(void);
void player_save_state(void);
void player_load_state(void);

/* ---------------- playlists (.m3u in <data dir>/playlists) ---------------- */
typedef struct { char name[64]; char file[300]; int *songs; int n; } Playlist;
extern Playlist *PLS;
extern int NPLS;
void pl_load_all(void);
int  pl_create(const char *name);     /* returns index */
void pl_rename(int i, const char *name);
void pl_delete(int i);
int  pl_add(int i, int song);         /* 0 if already in it */
void pl_remove_at(int i, int pos);
void pl_move(int i, int pos, int dir);
int  pl_find(const char *name);

/* ---------------- lyrics (.lrc next to the song) ---------------- */
typedef struct { int ms; int seg0, nseg; } LyLine;
typedef struct { LyLine *lines; int n; char **segs; int nsegs; int timed; int song; } Lyrics;
extern Lyrics LY;
void lyrics_load(int song, int (*measure)(const char *s), int maxw);
int  lyrics_current(double pos_sec);     /* index of the line being sung, -1 before the first */

/* ---------------- util ---------------- */
char *xstrdup(const char *s);
void *xmalloc(size_t n);
int  str_icontains(const char *hay, const char *needle);
int  str_icmp(const char *a, const char *b);
uint32_t now_ms(void);
int  local_hour(void);

#endif
