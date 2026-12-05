/* Musify - screens, input and main loop. */
#include "gfx.h"
#include <SDL_image.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>

#ifdef __PSP__
#include <pspkernel.h>
#include <psppower.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <psphprm.h>
#include <psprtc.h>
PSP_MODULE_INFO("Musify", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER | PSP_THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(-2048);
PSP_MAIN_THREAD_STACK_SIZE_KB(512);
#endif

/* ------------------------------------------------------------ palette */
#define C_BG      RGB(0x121212)
#define C_TILE    RGB(0x2a2a2a)
#define C_TILE_HI RGB(0x3e3e3e)
#define C_ROW_HI  RGB(0x2c2c2c)
#define C_TEXT    RGB(0xFFFFFF)
#define C_SUB     RGB(0xB3B3B3)
#define C_DIM     RGB(0x7c7c7c)
#define C_GREEN   RGB(0x1ED760)
#define C_BLACK   RGB(0x000000)

#define NAV_Y   244
#define MINI_Y  203
#define MINI_H  38

static int quit_requested;
static uint32_t t_now;
static float dt_scale = 1;

/* ------------------------------------------------------------ helpers */
static Col mix(Col a, Col b, float t) {
    return (Col){ a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 255 };
}
static Col tint(Col c, int maxv) {    /* scale colour so its brightest channel is maxv */
    int m = c.r > c.g ? c.r : c.g; if (c.b > m) m = c.b; if (m < 8) return RGB(0x404040);
    float k = (float)maxv / m;
    Col o = { c.r * k > 255 ? 255 : c.r * k, c.g * k > 255 ? 255 : c.g * k, c.b * k > 255 ? 255 : c.b * k, 255 };
    return o;
}
static Col with_a(Col c, int a) { c.a = a; return c; }
static float approach(float cur, float target) {
    float d = target - cur; if (fabsf(d) < 0.5f) return target;
    float k = 0.25f * dt_scale; if (k > 1) k = 1;
    return cur + d * k;
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

uint32_t now_ms(void) { return SDL_GetTicks(); }
int local_hour(void) {
#ifdef __PSP__
    ScePspDateTime t; sceRtcGetCurrentClockLocalTime(&t); return t.hour;
#else
    time_t t = time(NULL); struct tm *tm = localtime(&t); return tm ? tm->tm_hour : 12;
#endif
}

static void fmt_time(double s, char *out) {
    int t = (int)(s < 0 ? 0 : s);
    sprintf(out, "%d:%02d", t / 60, t % 60);
}

static void eq_bars(int x, int y, int h, Col c) {      /* little "now playing" equalizer */
    int playing = !audio_paused();
    for (int i = 0; i < 3; i++) {
        float ph = t_now / 1000.0f * (5.0f + i * 1.7f) + i * 2.1f;
        int bh = playing ? (int)(h * (0.35f + 0.65f * fabsf(sinf(ph)))) : h / 3 + i * 2;
        fill(x + i * 4, y + h - bh, 3, bh, c);
    }
}

/* special artwork tiles */
static void liked_art(int x, int y, int sz) {
    fill_round(x, y, sz, sz, sz > 60 ? 6 : 4, RGB(0x4527d6));
    fade_rect(x, y, sz, sz, with_a(RGB(0x9ad7cf), 200));
    int is = sz / 2;
    icon(IC_HEART_FILL, x + (sz - is) / 2, y + (sz - is) / 2, is, C_TEXT);
}
static void shuffle_art(int x, int y, int sz) {
    fill_round(x, y, sz, sz, sz > 60 ? 6 : 4, RGB(0x158a3e));
    fade_rect(x, y, sz, sz, with_a(RGB(0x9df5bd), 170));
    int is = sz / 2;
    icon(IC_SHUFFLE, x + (sz - is) / 2, y + (sz - is) / 2, is, C_TEXT);
}
static void allsongs_art(int x, int y, int sz) {
    fill_round(x, y, sz, sz, sz > 60 ? 6 : 4, RGB(0xc0392b));
    fade_rect(x, y, sz, sz, with_a(RGB(0xf5b041), 190));
    int is = sz / 2;
    icon(IC_NOTE, x + (sz - is) / 2, y + (sz - is) / 2, is, C_TEXT);
}
static void song_art(int s, int x, int y, int sz) { art_draw(0, LIB.songs[s].album_id, x, y, sz, sz > 60 ? 1 : 0); }

/* playlist cover: 2x2 mosaic of its first four albums, like streaming apps do */
static void playlist_art(int p, int x, int y, int sz) {
    int al[4], na = 0;
    for (int k = 0; k < PLS[p].n && na < 4; k++) {
        int a = LIB.songs[PLS[p].songs[k]].album_id, dup = 0;
        for (int j = 0; j < na; j++) if (al[j] == a) dup = 1;
        if (!dup) al[na++] = a;
    }
    if (na == 0) {
        fill_round(x, y, sz, sz, sz > 60 ? 6 : 4, RGB(0x2f6f6a));
        fade_rect(x, y, sz, sz, with_a(RGB(0x86d3c4), 150));
        int is = sz / 2; icon(IC_NOTE, x + (sz - is) / 2, y + (sz - is) / 2, is, C_TEXT);
    } else if (na < 4) art_draw(0, al[0], x, y, sz, sz > 60 ? 2 : 0);
    else {
        int h = sz / 2, cls = sz > 100 ? 1 : 0;
        for (int k = 0; k < 4; k++) art_draw(0, al[k], x + (k % 2) * h, y + (k / 2) * h, h, cls);
    }
}

/* ------------------------------------------------------------ input */
static uint32_t held, pressed;
static uint32_t hold_since[16], last_rep[16];
static uint32_t last_input;

#ifdef __PSP__
static uint32_t read_buttons(void) {
    SceCtrlData pad; sceCtrlPeekBufferPositive(&pad, 1);
    uint32_t b = 0, p = pad.Buttons;
    if (p & PSP_CTRL_UP) b |= BTN_UP;        if (p & PSP_CTRL_DOWN) b |= BTN_DOWN;
    if (p & PSP_CTRL_LEFT) b |= BTN_LEFT;    if (p & PSP_CTRL_RIGHT) b |= BTN_RIGHT;
    if (p & PSP_CTRL_CROSS) b |= BTN_CROSS;  if (p & PSP_CTRL_CIRCLE) b |= BTN_CIRCLE;
    if (p & PSP_CTRL_SQUARE) b |= BTN_SQUARE; if (p & PSP_CTRL_TRIANGLE) b |= BTN_TRIANGLE;
    if (p & PSP_CTRL_LTRIGGER) b |= BTN_L;   if (p & PSP_CTRL_RTRIGGER) b |= BTN_R;
    if (p & PSP_CTRL_START) b |= BTN_START;  if (p & PSP_CTRL_SELECT) b |= BTN_SELECT;
    /* analog stick doubles as d-pad */
    if (pad.Ly < 40) b |= BTN_UP; else if (pad.Ly > 215) b |= BTN_DOWN;
    if (pad.Lx < 40) b |= BTN_LEFT; else if (pad.Lx > 215) b |= BTN_RIGHT;
    return b;
}
#else
static uint32_t script_buttons;
static uint32_t read_buttons(void) {
    const Uint8 *k = SDL_GetKeyboardState(NULL);
    uint32_t b = script_buttons;
    if (k[SDL_SCANCODE_UP]) b |= BTN_UP;       if (k[SDL_SCANCODE_DOWN]) b |= BTN_DOWN;
    if (k[SDL_SCANCODE_LEFT]) b |= BTN_LEFT;   if (k[SDL_SCANCODE_RIGHT]) b |= BTN_RIGHT;
    if (k[SDL_SCANCODE_Z]) b |= BTN_CROSS;     if (k[SDL_SCANCODE_X]) b |= BTN_CIRCLE;
    if (k[SDL_SCANCODE_A]) b |= BTN_SQUARE;    if (k[SDL_SCANCODE_S]) b |= BTN_TRIANGLE;
    if (k[SDL_SCANCODE_Q]) b |= BTN_L;         if (k[SDL_SCANCODE_W]) b |= BTN_R;
    if (k[SDL_SCANCODE_RETURN]) b |= BTN_START; if (k[SDL_SCANCODE_C]) b |= BTN_SELECT;
    return b;
}
#endif

static void poll_input(void) {
    uint32_t b = read_buttons();
    pressed = b & ~held;
    for (int i = 0; i < 12; i++) {
        uint32_t m = 1u << i;
        if (pressed & m) { hold_since[i] = t_now; last_rep[i] = t_now; }
        else if ((b & m) && (m & (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT | BTN_SQUARE))) {
            uint32_t held_for = t_now - hold_since[i], gap = held_for > 1500 ? 40 : 75;
            if (held_for > 300 && t_now - last_rep[i] >= gap) { pressed |= m; last_rep[i] = t_now; }
        }
    }
    held = b;
    if (b) last_input = t_now;
}

/* ------------------------------------------------------------ navigation state */
enum { V_ROOT, V_ALBUM, V_ARTIST, V_LIKED, V_ALL, V_PLAYLIST, V_SETTINGS, V_EQ };
enum { TAB_HOME, TAB_SEARCH, TAB_LIB, TAB_NP, NTABS };
typedef struct { int type, id, sel; float scroll; } View;
static View stack[NTABS][8];
static int depth[NTABS];
static int tab;

/* home */
static int hrow, hcol[5];
static float hscroll, hx[5];
static int recent[8], nrecent;
/* library */
static int lchip, lsel = 0; static float lscroll;
/* search */
static char query[48];
static int kfocus = 1, krow, kcol, rsel; static float rscroll;
typedef struct { int type, id; } Hit;            /* type 0 song 1 album 2 artist */
static Hit *hits; static int nhits; static int *hit_songs; static int nhit_songs;

static int tab_is_np(void);
static int content_h(void) { return PL.cur >= 0 && !tab_is_np() ? MINI_Y - 1 : NAV_Y; }

static void push_view(int type, int id) {
    if (depth[tab] >= 7) return;
    View *v = &stack[tab][++depth[tab]];
    memset(v, 0, sizeof *v); v->type = type; v->id = id; v->sel = -1;
}

/* songs shown by a detail view */
static const int *view_songs(View *v, int *n) {
    switch (v->type) {
    case V_ALBUM: *n = LIB.albums[v->id].n; return LIB.albums[v->id].songs;
    case V_ARTIST: *n = LIB.artists[v->id].n; return LIB.artists[v->id].songs;
    case V_LIKED: *n = LIB.nliked; return LIB.liked;
    case V_PLAYLIST: *n = PLS[v->id].n; return PLS[v->id].songs;
    default: *n = LIB.nsongs; return LIB.by_title;
    }
}
static int view_ctx(View *v) { return v->type == V_ALBUM ? CTX_ALBUM : v->type == V_ARTIST ? CTX_ARTIST : v->type == V_LIKED ? CTX_LIKED : v->type == V_PLAYLIST ? CTX_PLAYLIST : CTX_ALL; }
static const char *view_name(View *v) {
    return v->type == V_ALBUM ? LIB.albums[v->id].name : v->type == V_ARTIST ? LIB.artists[v->id].name : v->type == V_LIKED ? "Liked Songs"
         : v->type == V_PLAYLIST ? PLS[v->id].name : "All Songs";
}
static int view_is_playing(View *v) {
    return PL.cur >= 0 && PL.ctx == view_ctx(v) && (v->type == V_LIKED || v->type == V_ALL || PL.ctx_id == v->id);
}

/* recently played albums (home tiles) */
static void recent_note(int album) {
    int k; for (k = 0; k < nrecent && recent[k] != album; k++);
    if (k == nrecent && nrecent < 8) nrecent++;
    if (k >= nrecent) k = nrecent - 1;
    memmove(recent + 1, recent, k * sizeof(int));
    recent[0] = album;
}
static void recent_save(void) {
    char p[300]; snprintf(p, sizeof p, "%s/recent.txt", DATA_DIR);
    FILE *f = fopen(p, "wb"); if (!f) return;
    for (int i = 0; i < nrecent; i++) fprintf(f, "%s\t%s\n", LIB.albums[recent[i]].dir, LIB.albums[recent[i]].name);
    fclose(f);
}
static void recent_load(void) {
    char p[300]; snprintf(p, sizeof p, "%s/recent.txt", DATA_DIR);
    FILE *f = fopen(p, "rb"); if (!f) return;
    char line[700];
    while (nrecent < 8 && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *t = strchr(line, '\t'); if (!t) continue; *t++ = 0;
        for (int a = 0; a < LIB.nalbums; a++)
            if (!strcmp(LIB.albums[a].dir, line) && !strcmp(LIB.albums[a].name, t)) { recent[nrecent++] = a; break; }
    }
    fclose(f);
}

/* home tiles: liked, shuffle all, playlists (-100 - index), then recent albums */
static int tiles[6], ntiles;
static void build_tiles(void) {
    ntiles = 0; tiles[ntiles++] = -1; tiles[ntiles++] = -2;
    for (int i = NPLS - 1; i >= 0 && ntiles < 4; i--) tiles[ntiles++] = -100 - i;
    for (int i = 0; i < nrecent && ntiles < 6; i++) tiles[ntiles++] = recent[i];
    for (int i = 0; i < LIB.nalbums && ntiles < 6; i++) {
        int a = LIB.by_album[i], dup = 0;
        for (int k = 2; k < ntiles; k++) if (tiles[k] == a) dup = 1;
        if (!dup) tiles[ntiles++] = a;
    }
}

/* ------------------------------------------------------------ search */
static void run_search(void) {
    nhits = 0; nhit_songs = 0;
    free(hits); free(hit_songs);
    hits = xmalloc((LIB.nsongs + LIB.nalbums + LIB.nartists + 1) * sizeof(Hit));
    hit_songs = xmalloc((LIB.nsongs + 1) * sizeof(int));
    if (!query[0]) return;
    for (int i = 0; i < LIB.nartists; i++) { int a = LIB.by_artist[i]; if (str_icontains(LIB.artists[a].name, query)) hits[nhits++] = (Hit){ 2, a }; }
    for (int i = 0; i < LIB.nalbums; i++) { int a = LIB.by_album[i]; if (str_icontains(LIB.albums[a].name, query) || str_icontains(LIB.albums[a].artist, query)) hits[nhits++] = (Hit){ 1, a }; }
    for (int i = 0; i < LIB.nsongs; i++) {
        int s = LIB.by_title[i]; Song *so = &LIB.songs[s];
        if (str_icontains(so->title, query) || str_icontains(so->artist, query) || str_icontains(so->album, query)) {
            hits[nhits++] = (Hit){ 0, s }; hit_songs[nhit_songs++] = s;
        }
    }
    rsel = 0; rscroll = 0;
}

/* keyboard pages: 36 keys each (6 x 6), UTF-8 strings */
/* keyboard pages (6 columns, UTF-8 keys) */
typedef struct { int rows; const char *k[36]; } KbPage;
static const KbPage KB_UP = { 5, { "A","B","C","D","E","F","G","H","I","J","K","L","M","N","O","P","Q","R",
    "S","T","U","V","W","X","Y","Z","'","-","&","." } };
static const KbPage KB_LO = { 5, { "a","b","c","d","e","f","g","h","i","j","k","l","m","n","o","p","q","r",
    "s","t","u","v","w","x","y","z","'","-","&","." } };
static const KbPage KB_NUM = { 3, { "1","2","3","4","5","6","7","8","9","0",".",",","(",")","/",":","-","'" } };
static const KbPage KB_SYM = { 3, { "!","?",".",",","'","\"","-","_","/","\\",":",";","(",")","[","]","&","@" } };
static const KbPage KB_MORE = { 3, { "#","+","=","*","%","$","~","^","<",">","|","`","{","}" } };
static int kmode, kcase;        /* kmode 0 letters, 1 numbers, 2 symbols, 3 more symbols; kcase 0 = ABC, 1 = abc */
/* bottom row: ABC/abc, 123, space, del, #+=/more -> start column and width in columns */
#define NBOT 5
static const int BOT_COL[NBOT] = { 0, 1, 2, 4, 5 }, BOT_SPAN[NBOT] = { 1, 1, 2, 1, 1 };
static const KbPage *kb_page(void) { return kmode == 0 ? (kcase ? &KB_LO : &KB_UP) : kmode == 1 ? &KB_NUM : kmode == 2 ? &KB_SYM : &KB_MORE; }
static void kb_set_mode(int m) {
    int was_bottom = krow >= kb_page()->rows;
    kmode = m;
    int r = kb_page()->rows;
    if (was_bottom) krow = r; else if (krow >= r) krow = r - 1;
}
static void str_backspace(char *s) {
    int len = strlen(s);
    while (len > 0) { len--; if (((uint8_t)s[len] & 0xC0) != 0x80) break; }   /* whole UTF-8 char */
    s[len] = 0;
}
static void query_backspace(void) { str_backspace(query); }

/* forward declarations for menus */
static void open_song_menu(int song, int pl, int pos);
static void open_playlist_menu(int pl);
static void open_name_dialog(int mode, int arg);

/* ------------------------------------------------------------ actions */
static void play_list(const int *songs, int n, int start, int ctx, int id, const char *name, int shuf) {
    if (n <= 0) return;
    player_play(songs, n, start, ctx, id, name, shuf);
}

static void open_np(void);

/* ------------------------------------------------------------ drawing: shared */
static void focus_ring(int x, int y, int w, int h, int r) { fill_round(x - 2, y - 2, w + 4, h + 4, r + 2, C_TEXT); }

static void song_row(int s, int x, int y, int w, int focused, int mode) {
    /* mode 0: art + title/artist, 1: track number + title/artist (album view) */
    Song *so = &LIB.songs[s];
    if (focused) fill_round(x - 6, y, w + 12, 38, 6, C_ROW_HI);
    int tx;
    if (mode == 1) {
        if (PL.cur == s) eq_bars(x + 2, y + 13, 12, C_GREEN);
        else { char n[8]; sprintf(n, "%d", so->track ? so->track : 0); if (so->track) text(F_BODY, n, x + 6, y + 11, C_SUB, 0, ALIGN_C); }
        tx = x + 24;
    } else { song_art(s, x, y + 3, 32); tx = x + 42; }
    int right = w - (tx - x) - (so->liked ? 28 : 4);
    text(F_BOLD, so->title, tx, y + 3, PL.cur == s ? C_GREEN : C_TEXT, right, ALIGN_L);
    text(F_SMALL, so->artist, tx, y + 20, C_SUB, right, ALIGN_L);
    if (so->liked) icon(IC_HEART_FILL, x + w - 18, y + 11, 16, C_GREEN);
}

static void draw_header_bg(Col c, int h) { fade_rect(0, 0, SCREEN_W, h, with_a(tint(c, 120), 255)); }

/* ------------------------------------------------------------ home */
static void draw_home(void) {
    int ch = content_h();
    build_tiles();
    float targ = hrow <= 2 ? 0 : hrow == 3 ? 166 : 9999;
    int maxs = 516 - ch; if (targ > maxs) targ = maxs; if (targ < 0) targ = 0;
    hscroll = approach(hscroll, targ);
    int y0 = 8 - (int)hscroll;
    draw_header_bg(RGB(0x1f5135), 140 - (int)hscroll > 0 ? 140 - (int)hscroll : 0);

    int hr = local_hour();
    text(F_H1, hr < 5 ? "Good evening" : hr < 12 ? "Good morning" : hr < 18 ? "Good afternoon" : "Good evening", 16, y0 + 2, C_TEXT, 0, ALIGN_L);
    if (hrow == -1) fill_round(SCREEN_W - 46, y0 - 2, 32, 32, 16, C_TEXT);
    icon(IC_GEAR, SCREEN_W - 42, y0 + 2, 24, hrow == -1 ? C_BLACK : C_TEXT);

    int tw = (SCREEN_W - 32 - 8) / 2, th = 40;
    for (int i = 0; i < ntiles; i++) {
        int r = i / 2, c = i % 2, x = 16 + c * (tw + 8), y = y0 + 40 + r * (th + 6);
        int foc = hrow == r && hcol[r] == c;
        if (foc) focus_ring(x, y, tw, th, 4);
        fill_round(x, y, tw, th, 4, foc ? C_TILE_HI : C_TILE);
        const char *label; int playing = 0;
        if (tiles[i] == -1) { liked_art(x, y, th); label = "Liked Songs"; playing = PL.ctx == CTX_LIKED; }
        else if (tiles[i] == -2) { shuffle_art(x, y, th); label = "Shuffle all songs"; playing = PL.ctx == CTX_ALL; }
        else if (tiles[i] <= -100) { int p = -100 - tiles[i]; playlist_art(p, x, y, th); label = PLS[p].name; playing = PL.ctx == CTX_PLAYLIST && PL.ctx_id == p; }
        else { art_draw(0, tiles[i], x, y, th, 0); label = LIB.albums[tiles[i]].name; playing = PL.ctx == CTX_ALBUM && PL.ctx_id == tiles[i]; }
        text(F_BOLD, label, x + th + 10, y + 12, C_TEXT, tw - th - 34, ALIGN_L);
        if (playing && PL.cur >= 0) eq_bars(x + tw - 20, y + 14, 12, C_GREEN);
    }

    /* albums carousel */
    int ay = y0 + 182;
    text(F_TITLE, "Your albums", 16, ay, C_TEXT, 0, ALIGN_L);
    int cw = 96, gap = 14;
    float tx = hcol[3] * (cw + gap) - (cw + gap); if (tx < 0) tx = 0;
    hx[3] = approach(hx[3], tx);
    for (int i = 0; i < LIB.nalbums; i++) {
        int x = 16 + i * (cw + gap) - (int)hx[3], y = ay + 28;
        if (x > SCREEN_W || x + cw < 0) continue;
        int a = LIB.by_album[i], foc = hrow == 3 && hcol[3] == i;
        if (foc) focus_ring(x, y, cw, cw, 6);
        art_draw(0, a, x, y, cw, 1);
        text(F_BOLD, LIB.albums[a].name, x, y + cw + 6, C_TEXT, cw, ALIGN_L);
        text(F_SMALL, LIB.albums[a].artist, x, y + cw + 23, C_SUB, cw, ALIGN_L);
    }

    /* artists carousel */
    int ry = y0 + 356;
    text(F_TITLE, "Artists", 16, ry, C_TEXT, 0, ALIGN_L);
    int aw = 84; gap = 22;
    tx = hcol[4] * (aw + gap) - (aw + gap); if (tx < 0) tx = 0;
    hx[4] = approach(hx[4], tx);
    for (int i = 0; i < LIB.nartists; i++) {
        int x = 16 + i * (aw + gap) - (int)hx[4], y = ry + 28;
        if (x > SCREEN_W || x + aw < 0) continue;
        int a = LIB.by_artist[i], foc = hrow == 4 && hcol[4] == i;
        if (foc) fill_round(x - 3, y - 3, aw + 6, aw + 6, aw / 2 + 3, C_TEXT);
        art_draw(1, a, x, y, aw, 1);
        text(F_BOLD, LIB.artists[a].name, x + aw / 2, y + aw + 6, C_TEXT, aw + 16, ALIGN_C);
    }
}

static void input_home(void) {
    int rows_n[5] = { ntiles > 0 ? (ntiles > 1 ? 2 : 1) : 0, ntiles > 2 ? (ntiles > 3 ? 2 : 1) : 0, ntiles > 4 ? (ntiles > 5 ? 2 : 1) : 0, LIB.nalbums, LIB.nartists };
    if (hrow == -1) {                      /* settings gear */
        if (pressed & BTN_DOWN) hrow = 0;
        if (pressed & BTN_CROSS) push_view(V_SETTINGS, 0);
        return;
    }
    if (pressed & BTN_UP) { int r = hrow - 1; while (r >= 0 && !rows_n[r]) r--; hrow = r >= 0 ? r : -1; if (hrow == -1) return; }
    if (pressed & BTN_DOWN) { int r = hrow + 1; while (r < 5 && !rows_n[r]) r++; if (r < 5) hrow = r; }
    if (hrow < 3) {
        if ((pressed & BTN_DOWN) && hrow < 2 && hcol[hrow] >= rows_n[hrow]) hcol[hrow] = 0;
        for (int r = 0; r < 3; r++) hcol[r] = hcol[hrow];
    }
    if (pressed & BTN_LEFT) hcol[hrow] = clampi(hcol[hrow] - 1, 0, rows_n[hrow] - 1);
    if (pressed & BTN_RIGHT) hcol[hrow] = clampi(hcol[hrow] + 1, 0, rows_n[hrow] - 1);
    hcol[hrow] = clampi(hcol[hrow], 0, rows_n[hrow] > 0 ? rows_n[hrow] - 1 : 0);
    if (pressed & BTN_CROSS) {
        if (hrow < 3) {
            int t = tiles[hrow * 2 + hcol[hrow]];
            if (t == -1) push_view(V_LIKED, 0);
            else if (t == -2) { play_list(LIB.by_title, LIB.nsongs, -1, CTX_ALL, 0, "All Songs", 1); open_np(); }
            else if (t <= -100) push_view(V_PLAYLIST, -100 - t);
            else push_view(V_ALBUM, t);
        } else if (hrow == 3 && LIB.nalbums) push_view(V_ALBUM, LIB.by_album[hcol[3]]);
        else if (hrow == 4 && LIB.nartists) push_view(V_ARTIST, LIB.by_artist[hcol[4]]);
    }
}

/* ------------------------------------------------------------ detail views */
static void draw_detail(View *v) {
    int ch = content_h(), n;
    const int *songs = view_songs(v, &n);
    float targ = 0;
    if (v->sel >= 0) {
        int ry = 128 + v->sel * 40;
        targ = v->scroll;
        if (ry - targ < 70) targ = ry - 70;
        if (ry + 40 - targ > ch - 8) targ = ry + 40 - (ch - 8);
        if (targ < 0) targ = 0;
    }
    v->scroll = approach(v->scroll, targ);
    int y0 = -(int)v->scroll;

    Col avg = RGB(0x535353);
    if (v->type == V_ALBUM) art_get(0, v->id, 2, &avg);
    else if (v->type == V_ARTIST) art_get(1, v->id, 2, &avg);
    else if (v->type == V_LIKED) avg = RGB(0x5038a0);
    else if (v->type == V_PLAYLIST) { avg = RGB(0x2f6f6a); if (n) art_get(0, LIB.songs[songs[0]].album_id, 2, &avg); }
    else avg = RGB(0x9a3a2a);
    draw_header_bg(avg, 190 + y0 > 0 ? 190 + y0 : 0);

    /* header */
    int ax = 40, ay = y0 + 12, as = 100;
    if (v->type == V_ALBUM) art_draw(0, v->id, ax, ay, as, 2);
    else if (v->type == V_ARTIST) art_draw(1, v->id, ax, ay, as, 2);
    else if (v->type == V_LIKED) liked_art(ax, ay, as);
    else if (v->type == V_PLAYLIST) playlist_art(v->id, ax, ay, as);
    else allsongs_art(ax, ay, as);
    fill_round(8, y0 + 10, 24, 24, 12, with_a(C_BLACK, 140));
    icon(IC_BACK, 12, y0 + 14, 16, C_TEXT);

    const char *kind = v->type == V_ALBUM ? "ALBUM" : v->type == V_ARTIST ? "ARTIST" : "PLAYLIST";
    int hx0 = ax + as + 16, hw = SCREEN_W - hx0 - 16;
    text(F_SMALL, kind, hx0, y0 + 18, C_TEXT, 0, ALIGN_L);
    text(F_H1, view_name(v), hx0, y0 + 32, C_TEXT, hw, ALIGN_L);
    char sub[160];
    if (v->type == V_ALBUM) snprintf(sub, sizeof sub, "%s  \xE2\x80\xA2  %d song%s", LIB.albums[v->id].artist, n, n == 1 ? "" : "s");
    else snprintf(sub, sizeof sub, "%d song%s", n, n == 1 ? "" : "s");
    text(F_SMALL, sub, hx0, y0 + 62, C_SUB, hw, ALIGN_L);

    int by = y0 + 80, pfoc = v->sel < 0;
    icon(IC_SHUFFLE, hx0, by + 8, 20, PL.shuffle ? C_GREEN : C_SUB);
    if (PL.shuffle) fill(hx0 + 9, by + 31, 3, 3, C_GREEN);
    int px = hx0 + 34;
    if (pfoc) fill_round(px - 3, by - 3, 42, 42, 21, C_TEXT);
    fill_round(px, by, 36, 36, 18, C_GREEN);
    int ctx_playing = view_is_playing(v);
    icon(ctx_playing && !audio_paused() ? IC_PAUSE : IC_PLAY, px + 8, by + 8, 20, C_BLACK);
    int hx1 = px + 52;
    hx1 += hint(hx1, by + 11, IC_BX, NULL, "play", C_DIM) + 14;
    hx1 += hint(hx1, by + 11, IC_BSQ, NULL, "shuffle", C_DIM) + 14;
    hint(hx1, by + 11, -1, "SELECT", "more", C_DIM);

    /* rows */
    if (!n) text(F_BODY, v->type == V_LIKED ? "Press SELECT on any song to like it."
                       : v->type == V_PLAYLIST ? "Empty. Press SELECT on any song, then \"Add to playlist\"." : "Nothing here yet.",
                 24, y0 + 140, C_SUB, 0, ALIGN_L);
    for (int i = 0; i < n; i++) {
        int y = y0 + 128 + i * 40;
        if (y > ch || y + 40 < 0) continue;
        song_row(songs[i], 16, y, SCREEN_W - 32, v->sel == i, v->type == V_ALBUM ? 1 : 0);
    }
}

static void input_detail(View *v) {
    int n; const int *songs = view_songs(v, &n);
    if (pressed & BTN_UP) v->sel = v->sel > -1 ? v->sel - 1 : -1;
    if (pressed & BTN_DOWN) v->sel = v->sel + 1 < n ? v->sel + 1 : v->sel;
    if (v->sel >= n) v->sel = n - 1;
    if (pressed & BTN_CROSS) {
        int ctx = view_ctx(v);
        int same = view_is_playing(v);
        if (v->sel < 0 && same) player_toggle();
        else play_list(songs, n, v->sel, ctx, v->id, view_name(v), 0);
    }
    if (pressed & BTN_SQUARE) play_list(songs, n, -1, view_ctx(v), v->id, view_name(v), 1);
    if (pressed & BTN_SELECT) {
        if (v->sel >= 0 && v->sel < n) open_song_menu(songs[v->sel], v->type == V_PLAYLIST ? v->id : -1, v->sel);
        else if (v->type == V_PLAYLIST) open_playlist_menu(v->id);
    }
}

/* ------------------------------------------------------------ settings */
/* equalizer presets: bass / mid / treble in dB */
#define NPRESETS 9
static const char *EQ_NAMES[NPRESETS] = { "Flat", "Bass Boost", "Rock", "Pop", "Hip-Hop", "Electronic", "Jazz", "Vocal", "Custom" };
static const int EQ_VALS[NPRESETS - 1][3] = { {0,0,0}, {7,0,0}, {4,-2,4}, {-1,3,2}, {6,-1,2}, {5,-2,4}, {3,-1,3}, {-2,4,1} };
static int eq_band(int b) { return SET_EQ_PRESET >= 0 && SET_EQ_PRESET < NPRESETS - 1 ? EQ_VALS[SET_EQ_PRESET][b] : SET_EQ[b]; }
static void eq_apply(void) {
    if (SET_EQ_PRESET < 0 || SET_EQ_PRESET >= NPRESETS) SET_EQ_PRESET = 0;
    for (int b = 0; b < 3; b++) { if (SET_EQ[b] < -12) SET_EQ[b] = -12; if (SET_EQ[b] > 12) SET_EQ[b] = 12; }
    audio_set_eq(eq_band(0), eq_band(1), eq_band(2));
}

static void open_sleep_menu(void);
static void sleep_label(char *out, size_t n) {
    if (SLEEP_MODE == 2) snprintf(out, n, "End of song");
    else if (SLEEP_MODE == 1) { int s = (int)(SLEEP_AT - t_now) / 1000; if (s < 0) s = 0; snprintf(out, n, "%d:%02d left", s / 60, s % 60); }
    else snprintf(out, n, "Off");
}

#define NSET 5
static const int SET_H[NSET] = { 54, 40, 40, 40, 40 };
static void draw_settings(View *v) {
    int ch = content_h(), sel = v->sel < 0 ? 0 : v->sel;
    int ys[NSET], y = 50;
    for (int i = 0; i < NSET; i++) { ys[i] = y; y += SET_H[i] + 4; }
    float targ = v->scroll;
    if (ys[sel] - targ < 46) targ = ys[sel] - 46;
    if (ys[sel] + SET_H[sel] - targ > ch - 6) targ = ys[sel] + SET_H[sel] - (ch - 6);
    if (targ < 0) targ = 0;
    v->scroll = approach(v->scroll, targ);
    int y0 = -(int)v->scroll;
    fade_rect(0, y0, SCREEN_W, 120, with_a(RGB(0x2a3a4a), 255));
    fill_round(8, y0 + 10, 24, 24, 12, with_a(C_BLACK, 140));
    icon(IC_BACK, 12, y0 + 14, 16, C_TEXT);
    text(F_H1, "Settings", 44, y0 + 8, C_TEXT, 0, ALIGN_L);
    for (int i = 0; i < NSET; i++) {
        int yy = y0 + ys[i], h = SET_H[i], foc = sel == i;
        if (yy > ch || yy + h < 0) continue;
        if (foc) fill_round(10, yy, SCREEN_W - 20, h, 8, C_ROW_HI);
        char val[48];
        switch (i) {
        case 0: {
            text(F_BOLD, "Crossfade", 22, yy + 6, C_TEXT, 0, ALIGN_L);
            text(F_SMALL, "Songs fade into each other", 22, yy + 24, C_SUB, 0, ALIGN_L);
            if (SET_CROSSFADE) snprintf(val, sizeof val, "%d s", SET_CROSSFADE); else snprintf(val, sizeof val, "Off");
            int sx = 230, sw = 180;
            text(F_SMALL, "Off", sx - 8, yy + 13, C_DIM, 0, ALIGN_R);
            fill_round(sx, yy + 18, sw, 4, 2, RGB(0x535353));
            int kx = sx + sw * SET_CROSSFADE / 12;
            fill_round(sx, yy + 18, kx - sx > 4 ? kx - sx : 4, 4, 2, SET_CROSSFADE ? C_GREEN : C_DIM);
            fill_round(kx - 6, yy + 14, 12, 12, 6, C_TEXT);
            text(F_BOLD, val, sx + sw + 12, yy + 11, SET_CROSSFADE ? C_GREEN : C_SUB, 0, ALIGN_L);
            if (foc) text(F_SMALL, "\xE2\x86\x90 \xE2\x86\x92 change", sx, yy + 32, C_DIM, 0, ALIGN_L);
            break;
        }
        case 1:
            text(F_BOLD, "Equalizer", 22, yy + 4, C_TEXT, 0, ALIGN_L);
            text(F_SMALL, "Bass, mid and treble, or a preset", 22, yy + 21, C_SUB, 0, ALIGN_L);
            text(F_BOLD, EQ_NAMES[SET_EQ_PRESET], SCREEN_W - 40, yy + 12, SET_EQ_PRESET ? C_GREEN : C_SUB, 0, ALIGN_R);
            icon_rot(IC_BACK, SCREEN_W - 34, yy + 13, 14, 180, C_SUB);
            break;
        case 2:
            text(F_BOLD, "Sleep timer", 22, yy + 4, C_TEXT, 0, ALIGN_L);
            text(F_SMALL, "Stop the music after a while", 22, yy + 21, C_SUB, 0, ALIGN_L);
            sleep_label(val, sizeof val);
            text(F_BOLD, val, SCREEN_W - 40, yy + 12, SLEEP_MODE ? C_GREEN : C_SUB, 0, ALIGN_R);
            icon_rot(IC_BACK, SCREEN_W - 34, yy + 13, 14, 180, C_SUB);
            break;
        case 3: {
            text(F_BOLD, "Pause when headphones are unplugged", 22, yy + 4, C_TEXT, 330, ALIGN_L);
            text(F_SMALL, "Stops the music if the plug comes out", 22, yy + 21, C_SUB, 0, ALIGN_L);
            int on = SET_HP_PAUSE, tx = SCREEN_W - 64;
            fill_round(tx, yy + 10, 40, 22, 11, on ? C_GREEN : RGB(0x535353));
            fill_round(on ? tx + 20 : tx + 2, yy + 12, 18, 18, 9, C_TEXT);
            break;
        }
        default:
            text(F_BOLD, "About Musify", 22, yy + 4, C_TEXT, 0, ALIGN_L);
            text(F_SMALL, "v1.9  \xE2\x80\xA2  MP3 decoding by minimp3  \xE2\x80\xA2  Figtree font", 22, yy + 21, C_SUB, 0, ALIGN_L);
        }
    }
}
static void input_settings(View *v) {
    if (v->sel < 0) v->sel = 0;
    if (pressed & BTN_UP) v->sel = v->sel > 0 ? v->sel - 1 : 0;
    if (pressed & BTN_DOWN) v->sel = v->sel + 1 < NSET ? v->sel + 1 : v->sel;
    int ch = 0;
    if (v->sel == 0) {
        if (pressed & BTN_LEFT) { SET_CROSSFADE = SET_CROSSFADE > 0 ? SET_CROSSFADE - 1 : 0; ch = 1; }
        if (pressed & BTN_RIGHT) { SET_CROSSFADE = SET_CROSSFADE < 12 ? SET_CROSSFADE + 1 : 12; ch = 1; }
        if (pressed & BTN_CROSS) { SET_CROSSFADE = SET_CROSSFADE ? 0 : 6; ch = 1; }
    } else if (v->sel == 1 && (pressed & (BTN_CROSS | BTN_RIGHT))) push_view(V_EQ, 0);
    else if (v->sel == 2 && (pressed & (BTN_CROSS | BTN_RIGHT))) open_sleep_menu();
    else if (v->sel == 3 && (pressed & (BTN_CROSS | BTN_LEFT | BTN_RIGHT))) { SET_HP_PAUSE = !SET_HP_PAUSE; ch = 1; }
    if (ch) player_save_state();
}

/* ------------------------------------------------------------ equalizer view */
static int eq_col;            /* 0 = preset list, 1..3 = bass / mid / treble */
static float eq_lscroll;
static void draw_eq(View *v) {
    (void)v;
    int ch = content_h();
    fade_rect(0, 0, SCREEN_W, 120, with_a(RGB(0x1d4d3a), 255));
    fill_round(8, 10, 24, 24, 12, with_a(C_BLACK, 140));
    icon(IC_BACK, 12, 14, 16, C_TEXT);
    text(F_H1, "Equalizer", 44, 8, C_TEXT, 0, ALIGN_L);

    /* presets */
    int lx = 14, ly = 40, rh = 17, vis = (ch - ly - 4) / rh;
    float targ = eq_lscroll;
    if (SET_EQ_PRESET * rh < targ) targ = SET_EQ_PRESET * rh;
    if ((SET_EQ_PRESET + 1) * rh > targ + vis * rh) targ = (SET_EQ_PRESET + 1) * rh - vis * rh;
    eq_lscroll = approach(eq_lscroll, targ);
    SDL_Rect clip = { 0, ly, 200, ch - ly };
    SDL_RenderSetClipRect(R, &clip);
    for (int i = 0; i < NPRESETS; i++) {
        int y = ly + i * rh - (int)eq_lscroll;
        int act = SET_EQ_PRESET == i, foc = eq_col == 0 && act;
        if (foc) fill_round(lx, y, 160, rh - 2, 6, C_TEXT);
        else if (act) fill_round(lx, y, 160, rh - 2, 6, RGB(0x2e2e2e));
        if (act && !foc) icon(IC_PLAY, lx + 6, y + 2, 12, C_GREEN);
        text(F_BODY, EQ_NAMES[i], lx + 24, y, foc ? C_BLACK : act ? C_GREEN : C_TEXT, 130, ALIGN_L);
    }
    SDL_RenderSetClipRect(R, &(SDL_Rect){ 0, 0, SCREEN_W, ch });

    /* sliders */
    static const char *BN[3] = { "Bass", "Mid", "Treble" };
    int top = 58, bot = ch - 40; if (bot - top > 130) bot = top + 130;
    for (int b = 0; b < 3; b++) {
        int x = 236 + b * 80, val = eq_band(b), foc = eq_col == b + 1;
        int mid = (top + bot) / 2, ky = mid - val * (bot - top) / 24;
        char t[8]; snprintf(t, sizeof t, "%+d", val); if (!val) snprintf(t, sizeof t, "0");
        text(F_BOLD, t, x + 3, top - 18, foc ? C_GREEN : C_SUB, 0, ALIGN_C);
        fill_round(x, top, 6, bot - top, 3, RGB(0x3a3a3a));
        fill(x - 6, mid, 18, 1, RGB(0x6a6a6a));
        int y0 = ky < mid ? ky : mid, h = abs(ky - mid);
        if (h) fill(x, y0, 6, h, foc ? C_GREEN : RGB(0x9a9a9a));
        if (foc) fill_round(x - 9, ky - 9, 24, 24, 12, with_a(C_GREEN, 90));
        fill_round(x - 5, ky - 5, 16, 16, 8, C_TEXT);
        text(F_SMALL, BN[b], x + 3, bot + 8, foc ? C_TEXT : C_SUB, 0, ALIGN_C);
    }
    hint(214, ch - 14 > bot + 26 ? bot + 26 : ch - 14, -1, "\xE2\x86\x91\xE2\x86\x93", eq_col ? "adjust   \xE2\x86\x90\xE2\x86\x92 band" : "preset   \xE2\x86\x92 sliders", C_DIM);
}
static void input_eq(View *v) {
    (void)v;
    int changed = 0;
    if (eq_col == 0) {
        if (pressed & BTN_UP) { SET_EQ_PRESET = SET_EQ_PRESET > 0 ? SET_EQ_PRESET - 1 : 0; changed = 1; }
        if (pressed & BTN_DOWN) { SET_EQ_PRESET = SET_EQ_PRESET + 1 < NPRESETS ? SET_EQ_PRESET + 1 : SET_EQ_PRESET; changed = 1; }
        if (pressed & (BTN_RIGHT | BTN_CROSS)) eq_col = 1;
    } else {
        int b = eq_col - 1;
        if (pressed & (BTN_UP | BTN_DOWN)) {
            if (SET_EQ_PRESET != NPRESETS - 1) {           /* start a custom curve from the current preset */
                for (int k = 0; k < 3; k++) SET_EQ[k] = eq_band(k);
                SET_EQ_PRESET = NPRESETS - 1;
            }
            SET_EQ[b] += (pressed & BTN_UP) ? 1 : -1;
            if (SET_EQ[b] > 12) SET_EQ[b] = 12; if (SET_EQ[b] < -12) SET_EQ[b] = -12;
            changed = 1;
        }
        if (pressed & BTN_LEFT) eq_col--;
        if ((pressed & BTN_RIGHT) && eq_col < 3) eq_col++;
        if (pressed & BTN_SQUARE) { SET_EQ[b] = 0; SET_EQ_PRESET = NPRESETS - 1; changed = 1; }
    }
    if (changed) { eq_apply(); player_save_state(); }
}

/* ------------------------------------------------------------ library */
#define NCHIPS 5
static const char *CHIPS[NCHIPS] = { "Playlists", "Liked Songs", "Albums", "Artists", "Songs" };
static int lib_count(void) { return lchip == 0 ? NPLS + 1 : lchip == 1 ? LIB.nliked : lchip == 2 ? LIB.nalbums : lchip == 3 ? LIB.nartists : LIB.nsongs; }

static void draw_library(void) {
    int ch = content_h(), n = lib_count();
    if (lsel >= n) lsel = n - 1;
    float targ = lscroll;
    if (lsel < 0) targ = 0;
    else {
        int ry = 72 + lsel * 44;
        if (ry - targ < 72) targ = ry - 72;
        if (ry + 44 - targ > ch - 6) targ = ry + 44 - (ch - 6);
    }
    if (targ < 0) targ = 0;
    lscroll = approach(lscroll, targ);
    int y0 = -(int)lscroll;

    for (int i = 0; i < n; i++) {
        int y = y0 + 72 + i * 44;
        if (y > ch || y + 44 < 66) continue;
        int foc = lsel == i, x = 16, w = SCREEN_W - 32;
        if (lchip == 1 || lchip == 4) {
            int s = lchip == 1 ? LIB.liked[i] : LIB.by_title[i];
            song_row(s, x, y + 3, w, foc, 0);
            continue;
        }
        if (foc) fill_round(x - 6, y + 1, w + 12, 42, 6, C_ROW_HI);
        if (lchip == 0) {
            if (i == 0) {
                fill_round(x, y + 4, 36, 36, 4, RGB(0x2a2a2a));
                icon(IC_PLUS, x + 6, y + 10, 24, C_TEXT);
                text(F_BOLD, "Create playlist", x + 48, y + 14, C_TEXT, w - 60, ALIGN_L);
            } else {
                int p = i - 1;
                playlist_art(p, x, y + 4, 36);
                int playing = PL.ctx == CTX_PLAYLIST && PL.ctx_id == p && PL.cur >= 0;
                text(F_BOLD, PLS[p].name, x + 48, y + 6, playing ? C_GREEN : C_TEXT, w - 60, ALIGN_L);
                char sub[64]; snprintf(sub, sizeof sub, "Playlist  \xE2\x80\xA2  %d song%s", PLS[p].n, PLS[p].n == 1 ? "" : "s");
                text(F_SMALL, sub, x + 48, y + 24, C_SUB, w - 60, ALIGN_L);
            }
        } else if (lchip == 2) {
            int a = LIB.by_album[i];
            art_draw(0, a, x, y + 4, 36, 0);
            int playing = PL.ctx == CTX_ALBUM && PL.ctx_id == a && PL.cur >= 0;
            text(F_BOLD, LIB.albums[a].name, x + 48, y + 6, playing ? C_GREEN : C_TEXT, w - 60, ALIGN_L);
            char sub[160]; snprintf(sub, sizeof sub, "Album  \xE2\x80\xA2  %s", LIB.albums[a].artist);
            text(F_SMALL, sub, x + 48, y + 24, C_SUB, w - 60, ALIGN_L);
        } else {
            int a = LIB.by_artist[i];
            art_draw(1, a, x, y + 4, 36, 0);
            text(F_BOLD, LIB.artists[a].name, x + 48, y + 6, C_TEXT, w - 60, ALIGN_L);
            char sub[64]; snprintf(sub, sizeof sub, "Artist  \xE2\x80\xA2  %d song%s", LIB.artists[a].n, LIB.artists[a].n == 1 ? "" : "s");
            text(F_SMALL, sub, x + 48, y + 24, C_SUB, w - 60, ALIGN_L);
        }
    }
    if (!n) text(F_BODY, lchip == 1 ? "No liked songs yet. Press SELECT on a song to like it." : "Nothing here yet.", 24, 90, C_SUB, 0, ALIGN_L);

    /* header over the list */
    fill(0, 0, SCREEN_W, 68, C_BG);
    fill_round(16, 9, 26, 26, 13, C_GREEN);
    text(F_BOLD, "M", 29, 14, C_BLACK, 0, ALIGN_C);
    text(F_TITLE, "Your Library", 52, 12, C_TEXT, 0, ALIGN_L);
    int cx = 16;
    for (int i = 0; i < NCHIPS; i++) {
        int w = text_w(F_BODY, CHIPS[i]) + 20, sel = lchip == i;
        if (sel && lsel < 0) fill_round(cx - 2, 38, w + 4, 28, 14, C_TEXT);
        fill_round(cx, 40, w, 24, 12, sel ? C_GREEN : C_TILE);
        text(F_BODY, CHIPS[i], cx + 10, 44, sel ? C_BLACK : C_TEXT, 0, ALIGN_L);
        cx += w + 6;
    }
    fade_rect(0, 68, SCREEN_W, 8, with_a(C_BG, 255));
}

static void input_library(void) {
    int n = lib_count();
    if (lsel < 0) {
        if (pressed & BTN_LEFT) { lchip = (lchip + NCHIPS - 1) % NCHIPS; lscroll = 0; }
        if (pressed & BTN_RIGHT) { lchip = (lchip + 1) % NCHIPS; lscroll = 0; }
        if ((pressed & BTN_DOWN) && lib_count() > 0) lsel = 0;
        return;
    }
    if (pressed & BTN_UP) lsel--;
    if ((pressed & BTN_DOWN) && lsel + 1 < n) lsel++;
    if (lsel < 0) return;
    if (pressed & BTN_CROSS) {
        if (lchip == 0) { if (lsel == 0) open_name_dialog(0, -1); else push_view(V_PLAYLIST, lsel - 1); }
        else if (lchip == 1) play_list(LIB.liked, LIB.nliked, lsel, CTX_LIKED, 0, "Liked Songs", 0);
        else if (lchip == 4) play_list(LIB.by_title, LIB.nsongs, lsel, CTX_ALL, 0, "All Songs", 0);
        else if (lchip == 2) push_view(V_ALBUM, LIB.by_album[lsel]);
        else push_view(V_ARTIST, LIB.by_artist[lsel]);
    }
    if (pressed & BTN_SELECT) {
        if (lchip == 1 || lchip == 4) open_song_menu(lchip == 1 ? LIB.liked[lsel] : LIB.by_title[lsel], -1, -1);
        else if (lchip == 0 && lsel > 0) open_playlist_menu(lsel - 1);
    }
    if ((pressed & BTN_SQUARE) && lchip == 1) play_list(LIB.liked, LIB.nliked, -1, CTX_LIKED, 0, "Liked Songs", 1);
}

/* ------------------------------------------------------------ search */
#define KB_X 16
#define KB_Y 62
#define KEY_W 26
#define KEY_H 17
#define KEY_GX 3
#define KEY_GY 3

/* on-screen keyboard shared by Search and the playlist name dialog */
#define KB_AREA_H (6 * (KEY_H + KEY_GY) - KEY_GY)          /* height of the key rows; the bottom row sits below */
static void kb_draw(int ox, int oy, int focused) {
    const KbPage *p = kb_page();
    int R = p->rows, kh = (KB_AREA_H - (R - 1) * KEY_GY) / R;
    for (int r = 0; r <= R; r++) {
        int cols = r < R ? 6 : NBOT;
        for (int c = 0; c < cols; c++) {
            int idx = r * 6 + c;
            if (r < R && (idx >= 36 || !p->k[idx])) continue;
            int x = ox + c * (KEY_W + KEY_GX), y = oy + r * (kh + KEY_GY), w = KEY_W, h = kh;
            if (r == R) { x = ox + BOT_COL[c] * (KEY_W + KEY_GX); w = BOT_SPAN[c] * KEY_W + (BOT_SPAN[c] - 1) * KEY_GX; y = oy + KB_AREA_H + KEY_GY; h = KEY_H; }
            int foc = focused && krow == r && kcol == c;
            int special = r == R && c != 2;
            int active = r == R && ((c == 1 && kmode == 1) || (c == 4 && kmode >= 2));
            fill_round(x, y, w, h, 4, foc ? C_TEXT : active ? C_GREEN : special ? RGB(0x4a4a4a) : C_TILE);
            const char *lab;
            if (r < R) lab = p->k[idx];
            else lab = c == 0 ? (kmode == 0 ? (kcase ? "ABC" : "abc") : "ABC") : c == 1 ? "123" : c == 2 ? "space" : c == 3 ? "del" : (kmode == 2 ? "more" : "#+=");
            int fh = r < R ? font_h(F_BOLD) : font_h(F_SMALL);
            text(r < R ? F_BOLD : F_SMALL, lab, x + w / 2, y + (h - fh) / 2, foc || active ? C_BLACK : C_TEXT, 0, ALIGN_C);
        }
    }
}

/* returns 1 if buf changed, 2 if the user moved right past the last column */
static int kb_input(char *buf, int cap) {
    const KbPage *p = kb_page();
    int R = p->rows;
    if (krow > R) krow = R;
    if (pressed & BTN_UP) { if (krow > 0) { if (krow == R) kcol = BOT_COL[kcol]; krow--; } }
    if (pressed & BTN_DOWN) {
        if (krow < R) {
            krow++;
            if (krow == R) { int k = NBOT - 1; while (k > 0 && BOT_COL[k] > kcol) k--; kcol = k; }
        }
    }
    int cols = krow < R ? 6 : NBOT, ret = 0;
    if (krow < R) while (kcol > 0 && (krow * 6 + kcol >= 36 || !p->k[krow * 6 + kcol])) kcol--;   /* short last row */
    if (pressed & BTN_LEFT) kcol = kcol > 0 ? kcol - 1 : 0;
    if (pressed & BTN_RIGHT) {
        int nxt = kcol + 1;
        if (nxt < cols && (krow == R || (krow * 6 + nxt < 36 && p->k[krow * 6 + nxt]))) kcol = nxt; else ret = 2;
    }
    int len = strlen(buf);
    if (pressed & BTN_CROSS) {
        if (krow < R) { const char *k = p->k[krow * 6 + kcol]; if (k && len + (int)strlen(k) < cap) { strcat(buf, k); ret = 1; } }
        else if (kcol == 0) { if (kmode == 0) kcase = !kcase; else kb_set_mode(0); }
        else if (kcol == 1) kb_set_mode(kmode == 1 ? 0 : 1);
        else if (kcol == 2 && len && len + 1 < cap && buf[len - 1] != ' ') { strcat(buf, " "); ret = 1; }
        else if (kcol == 3 && len) { str_backspace(buf); ret = 1; }
        else if (kcol == 4) kb_set_mode(kmode == 2 ? 3 : 2);
    }
    if ((pressed & BTN_SQUARE) && len) { str_backspace(buf); ret = 1; }
    if (pressed & BTN_SELECT) { if (kmode == 0) kcase = !kcase; else kb_set_mode(0); }   /* quick ABC / abc */
    return ret;
}

static void draw_search(void) {
    int ch = content_h();
    text(F_TITLE, "Search", 16, 6, C_TEXT, 0, ALIGN_L);
    fill_round(16, 30, SCREEN_W - 32, 24, 4, C_TEXT);
    icon(IC_SEARCH, 24, 34, 16, RGB(0x121212));
    if (query[0]) {
        int w = text(F_BODY, query, 46, 34, RGB(0x121212), SCREEN_W - 90, ALIGN_L);
        if (kfocus && (t_now / 500) % 2) fill(47 + w, 35, 1, 15, RGB(0x121212));
    } else text(F_BODY, "What do you want to listen to?", 46, 34, RGB(0x6a6a6a), 0, ALIGN_L);

    kb_draw(KB_X, KB_Y, kfocus);

    /* results */
    int rx = 208, rw = SCREEN_W - rx - 16, top = 62;
    if (!query[0]) {
        text(F_BOLD, "Find songs, albums and artists", rx, top + 4, C_TEXT, rw, ALIGN_L);
        hint(rx, top + 30, IC_BX, NULL, " type a letter", C_SUB);
        hint(rx, top + 48, IC_BSQ, NULL, " delete", C_SUB);
        hint(rx, top + 66, -1, "SELECT", "ABC / abc", C_SUB);
        hint(rx, top + 84, -1, "\xE2\x86\x92", "go to results", C_SUB);
        return;
    }
    if (!nhits) {
        char m[96]; snprintf(m, sizeof m, "No results for \"%s\"", query);
        text(F_BOLD, m, rx, top + 4, C_TEXT, rw, ALIGN_L);
        return;
    }
    float targ = rscroll;
    int ry = rsel * 36;
    if (ry - targ < 0) targ = ry;
    if (ry + 36 - targ > ch - top - 4) targ = ry + 36 - (ch - top - 4);
    rscroll = approach(rscroll, targ);
    SDL_Rect clip = { 0, top, SCREEN_W, ch - top };
    SDL_RenderSetClipRect(R, &clip);
    for (int i = 0; i < nhits; i++) {
        int y = top + i * 36 - (int)rscroll;
        if (y > ch || y + 36 < top) continue;
        Hit h = hits[i]; int foc = !kfocus && rsel == i;
        if (foc) fill_round(rx - 6, y, rw + 12, 34, 6, C_ROW_HI);
        char sub[200]; const char *title;
        if (h.type == 0) { song_art(h.id, rx, y + 3, 28); title = LIB.songs[h.id].title; snprintf(sub, sizeof sub, "Song  \xE2\x80\xA2  %s", LIB.songs[h.id].artist); }
        else if (h.type == 1) { art_draw(0, h.id, rx, y + 3, 28, 0); title = LIB.albums[h.id].name; snprintf(sub, sizeof sub, "Album  \xE2\x80\xA2  %s", LIB.albums[h.id].artist); }
        else { art_draw(1, h.id, rx, y + 3, 28, 0); title = LIB.artists[h.id].name; snprintf(sub, sizeof sub, "Artist"); }
        text(F_BOLD, title, rx + 38, y + 2, h.type == 0 && PL.cur == h.id ? C_GREEN : C_TEXT, rw - 40, ALIGN_L);
        text(F_SMALL, sub, rx + 38, y + 18, C_SUB, rw - 40, ALIGN_L);
    }
    SDL_RenderSetClipRect(R, NULL);
}

static void input_search(void) {
    if (kfocus) {
        int r = kb_input(query, 41);
        if (r == 2 && nhits) { kfocus = 0; if (rsel >= nhits) rsel = 0; }
        if (r == 1) run_search();
        return;
    }
    if (pressed & BTN_LEFT) { kfocus = 1; return; }
    if (pressed & BTN_UP) rsel = rsel > 0 ? rsel - 1 : 0;
    if (pressed & BTN_DOWN) rsel = rsel + 1 < nhits ? rsel + 1 : rsel;
    if (rsel >= nhits) return;
    Hit h = hits[rsel];
    if (pressed & BTN_CROSS) {
        if (h.type == 0) {
            int start = 0; for (int i = 0; i < nhit_songs; i++) if (hit_songs[i] == h.id) start = i;
            char nm[80]; snprintf(nm, sizeof nm, "Search: %s", query);
            play_list(hit_songs, nhit_songs, start, CTX_SEARCH, 0, nm, 0);
        } else push_view(h.type == 1 ? V_ALBUM : V_ARTIST, h.id);
    }
    if ((pressed & BTN_SELECT) && h.type == 0) open_song_menu(h.id, -1, -1);
    if (pressed & BTN_SQUARE) { if (query[0]) { query_backspace(); run_search(); } kfocus = 1; }
}

/* ------------------------------------------------------------ mini player + nav */
static void draw_mini(void) {
    if (PL.cur < 0) return;
    Song *s = &LIB.songs[PL.cur];
    Col avg = RGB(0x404040);
    art_get(0, s->album_id, 0, &avg);
    Col bg = mix(tint(avg, 150), C_BLACK, 0.45f);
    int x = 6, y = MINI_Y, w = SCREEN_W - 12, h = MINI_H;
    fill_round(x, y, w, h, 6, bg);
    art_draw(0, s->album_id, x + 5, y + 5, 28, 0);
    text(F_BOLD, s->title, x + 42, y + 4, C_TEXT, w - 140, ALIGN_L);
    text(F_SMALL, s->artist, x + 42, y + 20, mix(C_SUB, C_TEXT, 0.2f), w - 140, ALIGN_L);
    icon(s->liked ? IC_HEART_FILL : IC_HEART, x + w - 74, y + 10, 18, s->liked ? C_GREEN : C_TEXT);
    icon(audio_paused() ? IC_PLAY : IC_PAUSE, x + w - 40, y + 9, 20, C_TEXT);
    double d = audio_dur(), p = audio_pos();
    int pw = w - 12;
    fill(x + 6, y + h - 3, pw, 2, with_a(C_TEXT, 60));
    if (d > 0) fill(x + 6, y + h - 3, (int)(pw * (p / d)), 2, C_TEXT);
}

static void draw_nav(void) {
    if (tab != TAB_NP) fade_rect_up(0, NAV_Y - 30, SCREEN_W, 30, with_a(C_BG, 230));
    fill(0, NAV_Y, SCREEN_W, SCREEN_H - NAV_Y, with_a(RGB(0x0b0b0b), 245));
    static const char *L[4] = { "Home", "Search", "Your Library", "Now Playing" };
    static const int I[4] = { IC_HOME, IC_SEARCH, IC_LIBRARY, IC_NOTE };
    for (int i = 0; i < 4; i++) {
        Col c = tab == i ? C_TEXT : RGB(0x8a8a8a);
        int w = 16 + 5 + text_w(F_SMALL, L[i]), cx = 84 + i * 104 - w / 2;
        if (i == 3 && tab != 3 && PL.cur >= 0 && !audio_paused()) { eq_bars(cx + 2, NAV_Y + 8, 12, C_GREEN); }
        else icon(I[i], cx, NAV_Y + 6, 16, c);
        text(F_SMALL, L[i], cx + 21, NAV_Y + 7, c, 0, ALIGN_L);
    }
    fill_round(6, NAV_Y + 6, 18, 16, 4, RGB(0x2a2a2a)); text(F_SMALL, "L", 15, NAV_Y + 7, C_SUB, 0, ALIGN_C);
    fill_round(SCREEN_W - 24, NAV_Y + 6, 18, 16, 4, RGB(0x2a2a2a)); text(F_SMALL, "R", SCREEN_W - 15, NAV_Y + 7, C_SUB, 0, ALIGN_C);
}

/* ------------------------------------------------------------ now playing tab */
static int show_lyrics, prev_tab;
static float ly_scroll; static uint32_t ly_manual_until; static float ly_manual;
static int measure_lyric(const char *s) { return text_w(F_TITLE, s); }
#define LY_W 236

static void np_controls(int cx, int cy, int big) {
    int play = big ? 48 : 34, ic = big ? 26 : 20, gap = big ? 54 : 40;
    if (big) {
        icon(IC_SHUFFLE, cx - 112, cy - 11, 22, PL.shuffle ? C_GREEN : C_TEXT);
        if (PL.shuffle) fill(cx - 102, cy + 14, 3, 3, C_GREEN);
        icon(IC_REPEAT, cx + 90, cy - 11, 22, PL.repeat ? C_GREEN : C_TEXT);
        if (PL.repeat) fill(cx + 100, cy + 14, 3, 3, C_GREEN);
        if (PL.repeat == REPEAT_ONE) { fill_round(cx + 104, cy - 15, 12, 12, 6, C_GREEN); text(F_SMALL, "1", cx + 110, cy - 16, C_BLACK, 0, ALIGN_C); }
    }
    icon(IC_PREV, cx - gap - ic / 2, cy - ic / 2, ic, C_TEXT);
    fill_round(cx - play / 2, cy - play / 2, play, play, play / 2, C_TEXT);
    icon(audio_paused() ? IC_PLAY : IC_PAUSE, cx - ic / 2, cy - ic / 2, ic, C_BLACK);
    icon(IC_NEXT, cx + gap - ic / 2, cy - ic / 2, ic, C_TEXT);
}

static void np_progress(int x, int y, int w) {
    double d = audio_dur(), p = audio_pos();
    fill_round(x, y, w, 4, 2, with_a(C_TEXT, 70));
    int fw = d > 0 ? (int)(w * (p / d)) : 0;
    fill_round(x, y, fw > 4 ? fw : 4, 4, 2, C_TEXT);
    fill_round(x + fw - 5, y - 3, 10, 10, 5, C_TEXT);
    char a[16], b[16]; fmt_time(p, a); fmt_time(d, b);
    text(F_SMALL, a, x, y + 9, C_SUB, 0, ALIGN_L);
    text(F_SMALL, d > 0 ? b : "--:--", x + w, y + 9, C_SUB, 0, ALIGN_R);
}

static void draw_lyrics_panel(int x, int y, int w, int h, Col tintc) {
    fill_round(x, y, w, h, 8, mix(tintc, C_BLACK, 0.35f));
    text(F_BOLD, "Lyrics", x + 12, y + 8, C_TEXT, 0, ALIGN_L);
    if (!LY.n) {
        text(F_BOLD, "No lyrics for this song", x + w / 2, y + h / 2 - 18, C_TEXT, w - 20, ALIGN_C);
        text(F_SMALL, "Put a .lrc file with the same name", x + w / 2, y + h / 2 + 4, C_SUB, w - 20, ALIGN_C);
        text(F_SMALL, "next to the MP3.", x + w / 2, y + h / 2 + 18, C_SUB, w - 20, ALIGN_C);
        return;
    }
    int top = y + 30, vh = h - 36, lh = 20, gap = 9;
    int cur = lyrics_current(audio_pos());
    /* where does each line start? */
    int total = 0, cur_y = 0;
    for (int i = 0; i < LY.n; i++) { if (i == cur) cur_y = total; total += LY.lines[i].nseg * lh + gap; }
    float target = cur >= 0 ? cur_y - vh / 3 : 0;
    if (t_now < ly_manual_until || !LY.timed) target = ly_manual;
    float maxs = total - vh + 20; if (maxs < 0) maxs = 0;
    if (target > maxs) target = maxs; if (target < 0) target = 0;
    if (!LY.timed || t_now < ly_manual_until) { if (ly_manual > maxs) ly_manual = maxs; if (ly_manual < 0) ly_manual = 0; }
    ly_scroll = approach(ly_scroll, target);
    SDL_Rect clip = { x, top, w, vh };
    SDL_RenderSetClipRect(R, &clip);
    int yy = top - (int)ly_scroll;
    for (int i = 0; i < LY.n; i++) {
        LyLine *L = &LY.lines[i];
        int hgt = L->nseg * lh;
        if (yy + hgt >= top && yy <= top + vh) {
            Col c = !LY.timed ? C_TEXT : i == cur ? C_TEXT : i < cur ? with_a(C_TEXT, 140) : with_a(C_BLACK, 150);
            for (int k = 0; k < L->nseg; k++) text(F_TITLE, LY.segs[L->seg0 + k], x + 12, yy + k * lh, c, w - 22, ALIGN_L);
        }
        yy += hgt + gap;
    }
    SDL_RenderSetClipRect(R, NULL);
    fade_rect(x, top, w, 10, with_a(mix(tintc, C_BLACK, 0.35f), 255));
}

static void draw_np_tab(void) {
    if (PL.cur < 0) {
        icon(IC_NOTE, SCREEN_W / 2 - 24, 60, 48, C_DIM);
        text(F_TITLE, "Nothing playing yet", SCREEN_W / 2, 124, C_TEXT, 0, ALIGN_C);
        text(F_BODY, "Pick a song in Home, Search or Your Library.", SCREEN_W / 2, 150, C_SUB, 0, ALIGN_C);
        return;
    }
    Song *s = &LIB.songs[PL.cur];
    lyrics_load(PL.cur, measure_lyric, LY_W);
    Col avg = RGB(0x404040);
    art_get(0, s->album_id, 2, &avg);
    Col tc = tint(avg, 135);
    fade_rect(0, 0, SCREEN_W, NAV_Y, with_a(tc, 255));

    static const char *ctxs[] = { "", "PLAYING FROM ALBUM", "PLAYING FROM ARTIST", "PLAYING FROM PLAYLIST", "PLAYING FROM YOUR LIBRARY", "PLAYING FROM SEARCH", "PLAYING FROM PLAYLIST" };
    Col hc = with_a(C_TEXT, 165);

    if (!show_lyrics) {
        text(F_SMALL, ctxs[PL.ctx % 7], SCREEN_W / 2, 6, mix(C_SUB, C_TEXT, 0.4f), 0, ALIGN_C);
        text(F_BOLD, PL.ctx_name, SCREEN_W / 2, 19, C_TEXT, 300, ALIGN_C);
        int as = 160, ax = 26, ay = 42;
        art_draw(0, s->album_id, ax, ay, as, 2);
        int px = ax + as + 24, pw = SCREEN_W - px - 22;
        text(F_H1, s->title, px, 50, C_TEXT, pw - 32, ALIGN_L);
        icon(s->liked ? IC_HEART_FILL : IC_HEART, px + pw - 22, 54, 22, s->liked ? C_GREEN : C_TEXT);
        text(F_BODY, s->artist, px, 80, mix(C_SUB, C_TEXT, 0.3f), pw - 32, ALIGN_L);
        np_progress(px, 116, pw);
        np_controls(px + pw / 2, 166, 1);
        int hx1 = 18, hy = 220;
        hx1 += hint(hx1, hy, -1, "hold L/R", "prev/next", hc) + 12;
        hx1 += hint(hx1, hy, -1, "\xE2\x86\x90\xE2\x86\x92", "seek", hc) + 12;
        hx1 += hint(hx1, hy, IC_BSQ, NULL, "shuffle", hc) + 12;
        hx1 += hint(hx1, hy, -1, "\xE2\x86\x91", "repeat", hc) + 12;
        hx1 += hint(hx1, hy, -1, "SELECT", "more", hc) + 12;
        hint(hx1, hy, IC_BTRI, NULL, "lyrics", LY.n ? C_GREEN : hc);
        return;
    }

    /* lyrics view: compact player on the left, lyrics on the right */
    int lw = 186, cx = 12 + lw / 2;
    art_draw(0, s->album_id, cx - 52, 10, 104, 2);
    text(F_BOLD, s->title, cx, 122, C_TEXT, lw - 8, ALIGN_C);
    text(F_SMALL, s->artist, cx, 140, mix(C_SUB, C_TEXT, 0.3f), lw - 8, ALIGN_C);
    if (s->liked) icon(IC_HEART_FILL, cx - 8, 156, 16, C_GREEN);
    np_progress(18, 178, lw - 12);
    np_controls(cx, 220, 0);
    draw_lyrics_panel(12 + lw + 10, 8, SCREEN_W - (12 + lw + 10) - 10, NAV_Y - 14, tc);
}

static void input_np(void) {
    if (PL.cur < 0) { if (pressed & BTN_CIRCLE) tab = prev_tab; return; }
    if (pressed & BTN_TRIANGLE) { show_lyrics = !show_lyrics; ly_manual_until = 0; ly_manual = 0; }
    if (pressed & BTN_CIRCLE) { if (show_lyrics) show_lyrics = 0; else tab = prev_tab; return; }
    if (pressed & BTN_CROSS) player_toggle();
    if (pressed & BTN_SQUARE) player_set_shuffle(!PL.shuffle);
    if (pressed & BTN_SELECT) open_song_menu(PL.cur, -1, -1);
    if (show_lyrics) {
        if (pressed & (BTN_UP | BTN_DOWN)) {
            if (t_now >= ly_manual_until && LY.timed) ly_manual = ly_scroll;
            ly_manual += (pressed & BTN_UP) ? -40 : 40;
            ly_manual_until = t_now + 3000;
        }
    } else if (pressed & BTN_UP) player_cycle_repeat();
    /* d-pad left / right = seek: tap 10 s, hold to keep seeking */
    if (pressed & (BTN_LEFT | BTN_RIGHT)) {
        int dir = (pressed & BTN_RIGHT) ? 1 : -1, bit = dir > 0 ? 3 : 2;
        int step = hold_since[bit] == t_now ? 10 : 5;
        audio_seek(audio_pos() + dir * step);
    }
}

/* ------------------------------------------------------------ toast + headphone watch */
static char toast_msg[96]; static uint32_t toast_until;
static void toast(const char *m) { snprintf(toast_msg, sizeof toast_msg, "%s", m); toast_until = t_now + 2500; }
static void draw_toast(void) {
    if (t_now >= toast_until) return;
    int w = text_w(F_BOLD, toast_msg) + 28, x = (SCREEN_W - w) / 2;
    fill_round(x, 10, w, 26, 13, with_a(RGB(0xFFFFFF), 240));
    text(F_BOLD, toast_msg, SCREEN_W / 2, 15, C_BLACK, 0, ALIGN_C);
}

#ifndef __PSP__
static int fake_headphones = 1;     /* test scripts: "unplug" / "plug" */
#endif
static int headphones_present(void) {
#ifdef __PSP__
    return sceHprmIsHeadphoneExist() > 0;
#else
    return fake_headphones;
#endif
}
/* pause when headphones are pulled out (checked a few frames in a row to ignore glitches) */
static void watch_headphones(void) {
    static int was = -1, gone_frames;
    int now = headphones_present();
    if (was < 0) { was = now; return; }
    if (was && !now) {
        if (++gone_frames >= 3) {
            if (SET_HP_PAUSE && PL.cur >= 0 && !audio_paused()) { audio_set_paused(1); toast("Headphones unplugged \xE2\x80\x94 paused"); }
            was = 0; gone_frames = 0;
        }
        return;
    }
    gone_frames = 0;
    was = now;
}

/* ------------------------------------------------------------ menus + playlist name dialog */
enum { A_LIKE = 1, A_ADD, A_ADDTO, A_NEWADD, A_REMOVE, A_UP, A_DOWN, A_ALBUM, A_ARTIST, A_RENAME, A_DELETE, A_DELETE_YES, A_CANCEL,
       A_PLAYNEXT, A_QUEUE, A_SHOWQUEUE, A_SLEEPMENU, A_SLEEP, A_EQ };
enum { MOD_NONE, MOD_MENU, MOD_NAME, MOD_QUEUE };
static int modal;
typedef struct { char label[80]; int act, arg, ic; } MItem;
static MItem mitems[128]; static int mn, msel; static float mscroll;
static char mtitle[160], msub[160]; static int m_song = -1, m_pl = -1, m_pos = -1, m_head;   /* m_head: 0 song art, 1 playlist art, 2 none */
static char name_buf[48]; static int name_mode, name_arg;   /* mode 0 create, 1 create + add m_song, 2 rename */

static void madd(const char *label, int act, int arg, int ic) {
    if (mn >= 128) return;
    snprintf(mitems[mn].label, sizeof mitems[mn].label, "%s", label);
    mitems[mn].act = act; mitems[mn].arg = arg; mitems[mn].ic = ic; mn++;
}
static void menu_begin(const char *title, const char *sub, int head) {
    snprintf(mtitle, sizeof mtitle, "%s", title); snprintf(msub, sizeof msub, "%s", sub ? sub : "");
    m_head = head; mn = 0; msel = 0; mscroll = 0; modal = MOD_MENU;
}

static void open_song_menu(int song, int pl, int pos) {
    if (song < 0) return;
    Song *s = &LIB.songs[song];
    m_song = song; m_pl = pl; m_pos = pos;
    menu_begin(s->title, s->artist, 0);
    madd(s->liked ? "Remove from Liked Songs" : "Add to Liked Songs", A_LIKE, 0, s->liked ? IC_HEART_FILL : IC_HEART);
    madd("Add to playlist", A_ADD, 0, IC_PLUS);
    if (song != PL.cur) { madd("Play next", A_PLAYNEXT, 0, -8); madd("Add to queue", A_QUEUE, 0, -9); }
    if (pl >= 0) {
        madd("Remove from this playlist", A_REMOVE, 0, -2);
        if (pos > 0) madd("Move up", A_UP, 0, -3);
        if (pos + 1 < PLS[pl].n) madd("Move down", A_DOWN, 0, -4);
    }
    madd("Go to album", A_ALBUM, 0, IC_NOTE);
    madd("Go to artist", A_ARTIST, 0, IC_LIBRARY);
    if (tab == TAB_NP && song == PL.cur) {
        madd("Queue", A_SHOWQUEUE, 0, -9);
        char sl[48], lab[80]; sleep_label(sl, sizeof sl);
        snprintf(lab, sizeof lab, SLEEP_MODE ? "Sleep timer (%s)" : "Sleep timer", sl);
        madd(lab, A_SLEEPMENU, 0, -10);
        snprintf(lab, sizeof lab, "Equalizer (%s)", EQ_NAMES[SET_EQ_PRESET]);
        madd(lab, A_EQ, 0, IC_GEAR);
    }
}

static void open_sleep_menu(void) {
    char sl[48]; sleep_label(sl, sizeof sl);
    menu_begin("Sleep timer", SLEEP_MODE ? sl : "Music stops after the time you pick", 2);
    static const int MIN[] = { 15, 30, 45, 60, 90 };
    for (int i = 0; i < 5; i++) { char l[32]; if (MIN[i] < 60) snprintf(l, sizeof l, "%d minutes", MIN[i]); else snprintf(l, sizeof l, MIN[i] == 60 ? "1 hour" : "1 hour 30 minutes"); madd(l, A_SLEEP, MIN[i], -10); }
    madd("End of this song", A_SLEEP, -1, -10);
    if (SLEEP_MODE) madd("Turn off timer", A_SLEEP, 0, -2);
}

static void open_playlist_menu(int pl) {
    m_pl = pl; m_song = -1;
    char sub[48]; snprintf(sub, sizeof sub, "Playlist  \xE2\x80\xA2  %d song%s", PLS[pl].n, PLS[pl].n == 1 ? "" : "s");
    menu_begin(PLS[pl].name, sub, 1);
    madd("Rename playlist", A_RENAME, 0, -5);
    madd("Delete playlist", A_DELETE, 0, -2);
}

static void open_name_dialog(int mode, int arg) {
    name_mode = mode; name_arg = arg;
    if (mode == 2) snprintf(name_buf, sizeof name_buf, "%s", PLS[arg].name);
    else snprintf(name_buf, sizeof name_buf, "My Playlist #%d", NPLS + 1);
    krow = 0; kcol = 0;
    modal = MOD_NAME;
}

/* a playlist was deleted: fix every place that points at playlists by index */
static void after_playlist_delete(int p) {
    for (int t = 0; t < NTABS; t++)
        for (int d = 1; d <= depth[t]; d++) {
            View *v = &stack[t][d];
            if (v->type != V_PLAYLIST) continue;
            if (v->id == p) { depth[t] = d - 1; break; }
            if (v->id > p) v->id--;
        }
    if (PL.ctx == CTX_PLAYLIST) { if (PL.ctx_id == p) PL.ctx_id = -1; else if (PL.ctx_id > p) PL.ctx_id--; }
    if (lchip == 0 && lsel > NPLS) lsel = NPLS;
}

static void goto_view(int type, int id) {
    if (tab == TAB_NP) tab = prev_tab == TAB_NP ? TAB_LIB : prev_tab;
    push_view(type, id);
}

static void run_action(MItem *it) {
    char m[120];
    switch (it->act) {
    case A_LIKE: lib_toggle_like(m_song); toast(LIB.songs[m_song].liked ? "Added to Liked Songs" : "Removed from Liked Songs"); break;
    case A_ADD: {
        char sub[200]; snprintf(sub, sizeof sub, "%s", LIB.songs[m_song].title);
        menu_begin("Add to playlist", sub, 0);
        madd("New playlist", A_NEWADD, 0, IC_PLUS);
        for (int i = 0; i < NPLS; i++) madd(PLS[i].name, A_ADDTO, i, -6);
        return;                                     /* stay open: picker */
    }
    case A_ADDTO:
        snprintf(m, sizeof m, pl_add(it->arg, m_song) ? "Added to %s" : "Already in %s", PLS[it->arg].name);
        toast(m); break;
    case A_NEWADD: open_name_dialog(1, m_song); return;
    case A_REMOVE:
        pl_remove_at(m_pl, m_pos);
        snprintf(m, sizeof m, "Removed from %s", PLS[m_pl].name); toast(m);
        break;
    case A_UP: case A_DOWN: {
        int dir = it->act == A_UP ? -1 : 1;
        pl_move(m_pl, m_pos, dir);
        View *v = &stack[tab][depth[tab]];
        if (v->type == V_PLAYLIST && v->sel == m_pos) v->sel += dir;
        break;
    }
    case A_ALBUM: modal = MOD_NONE; goto_view(V_ALBUM, LIB.songs[m_song].album_id); return;
    case A_ARTIST: modal = MOD_NONE; goto_view(V_ARTIST, LIB.songs[m_song].artist_id); return;
    case A_RENAME: open_name_dialog(2, m_pl); return;
    case A_DELETE: {
        char t[120]; snprintf(t, sizeof t, "Delete \"%s\"?", PLS[m_pl].name);
        menu_begin(t, "This can't be undone.", 2);
        madd("Delete", A_DELETE_YES, 0, -2);
        madd("Cancel", A_CANCEL, 0, -7);
        return;
    }
    case A_PLAYNEXT: player_queue_add(m_song, 1); toast("Will play next"); break;
    case A_QUEUE: player_queue_add(m_song, 0); toast("Added to queue"); break;
    case A_SHOWQUEUE: modal = MOD_QUEUE; msel = 0; mscroll = 0; return;
    case A_SLEEPMENU: open_sleep_menu(); return;
    case A_EQ: modal = MOD_NONE; goto_view(V_SETTINGS, 0); push_view(V_EQ, 0); return;
    case A_SLEEP:
        audio_set_gain(1);
        if (it->arg > 0) { SLEEP_MODE = 1; SLEEP_AT = t_now + it->arg * 60000u; snprintf(m, sizeof m, "Sleep timer set: %s", it->label); }
        else if (it->arg < 0) { SLEEP_MODE = 2; snprintf(m, sizeof m, "Music will stop after this song"); }
        else { SLEEP_MODE = 0; snprintf(m, sizeof m, "Sleep timer off"); }
        toast(m); break;
    case A_DELETE_YES:
        snprintf(m, sizeof m, "Deleted %s", PLS[m_pl].name);
        pl_delete(m_pl); after_playlist_delete(m_pl); toast(m);
        break;
    }
    modal = MOD_NONE;
}

static void name_confirm(void) {
    char nm[48]; snprintf(nm, sizeof nm, "%s", name_buf);
    int l = strlen(nm); while (l && nm[l - 1] == ' ') nm[--l] = 0;
    char *p = nm; while (*p == ' ') p++;
    if (!*p) { toast("Type a name first"); return; }
    int ex = pl_find(p);
    if (ex >= 0 && !(name_mode == 2 && ex == name_arg)) { toast("You already have a playlist with that name"); return; }
    char m[120];
    if (name_mode == 2) { pl_rename(name_arg, p); snprintf(m, sizeof m, "Renamed to %s", p); }
    else {
        int i = pl_create(p);
        if (name_mode == 1) { pl_add(i, name_arg); snprintf(m, sizeof m, "Added to %s", p); }
        else { snprintf(m, sizeof m, "Created %s", p); if (tab != TAB_NP) push_view(V_PLAYLIST, i); }
    }
    toast(m);
    modal = MOD_NONE;
}

/* queue screen rows: 0 = now playing, then queued songs, then the next songs of the album/playlist */
static int q_ctx_count(void) {
    if (PL.n <= 0) return 0;
    int k = PL.n - 1; if (k > 40) k = 40;
    if (PL.repeat == REPEAT_OFF && PL.pos + k >= PL.n) k = PL.n - 1 - PL.pos;
    return k < 0 ? 0 : k;
}
static void input_queue(void) {
    int n = PL.nupq + q_ctx_count();
    if (pressed & BTN_CIRCLE) { modal = MOD_NONE; return; }
    if (pressed & BTN_UP) msel = msel > 0 ? msel - 1 : 0;
    if (pressed & BTN_DOWN) msel = msel + 1 < n ? msel + 1 : msel;
    if (msel >= n) msel = n > 0 ? n - 1 : 0;
    if (!n) return;
    if (pressed & BTN_CROSS) {
        if (msel < PL.nupq) player_play_queued(msel);
        else player_jump_ahead(msel - PL.nupq + 1);
        msel = 0;
    }
    if ((pressed & (BTN_SQUARE | BTN_SELECT)) && msel < PL.nupq) { player_queue_remove(msel); toast("Removed from queue"); }
}

static void input_modal(void) {
    if (modal == MOD_QUEUE) { input_queue(); return; }
    if (modal == MOD_NAME) {
        if (pressed & BTN_START) { name_confirm(); return; }
        if (pressed & BTN_CIRCLE) { modal = MOD_NONE; return; }
        kb_input(name_buf, 41);
        return;
    }
    if (pressed & (BTN_CIRCLE | BTN_SELECT)) { modal = MOD_NONE; return; }
    if (pressed & BTN_UP) msel = msel > 0 ? msel - 1 : mn - 1;
    if (pressed & BTN_DOWN) msel = msel + 1 < mn ? msel + 1 : 0;
    if (pressed & BTN_CROSS) run_action(&mitems[msel]);
}

static void menu_icon(int ic, int x, int y, Col c) {
    if (ic >= 0) { icon(ic, x, y, 18, c); return; }
    switch (ic) {
    case -2: icon_rot(IC_PLUS, x, y, 18, 45, c); break;            /* remove / delete: an x */
    case -3: icon_rot(IC_BACK, x, y, 18, 90, c); break;            /* up */
    case -4: icon_rot(IC_BACK, x, y, 18, -90, c); break;           /* down */
    case -5: text(F_BOLD, "Aa", x + 9, y, c, 0, ALIGN_C); break;    /* rename */
    case -6: icon(IC_NOTE, x, y, 18, c); break;
    case -8: icon(IC_PLAY, x, y, 18, c); break;                   /* play next */
    case -9: icon(IC_LIBRARY, x, y, 18, c); break;                /* queue */
    case -10: text(F_BOLD, "z", x + 9, y - 1, c, 0, ALIGN_C); text(F_SMALL, "z", x + 15, y - 5, c, 0, ALIGN_C); break;  /* sleep */
    default: break;
    }
}

static void draw_queue(void) {
    int x = 10, y = 8, w = SCREEN_W - 20, h = SCREEN_H - 16;
    fill_round(x, y, w, h, 10, RGB(0x202020));
    text(F_TITLE, "Queue", x + 14, y + 8, C_TEXT, 0, ALIGN_L);
    hint(x + w - 230, y + 12, IC_BX, NULL, "play", C_DIM);
    hint(x + w - 180, y + 12, IC_BSQ, NULL, "remove", C_DIM);
    hint(x + w - 108, y + 12, IC_BO, NULL, "close", C_DIM);
    int nq = PL.nupq, nc = q_ctx_count(), rowh = 30;
    /* list layout: headers + rows, measured in pixels */
    int top = y + 34, vh = h - 40;
    int sel_y = 0, yy = 0;
    #define QROW(idx) ((idx) < nq ? 44 + 20 + (idx) * rowh : 44 + (nq ? 20 + nq * rowh + 6 : 0) + 20 + ((idx) - nq) * rowh)
    sel_y = (nq + nc) ? QROW(msel) : 0;
    float targ = mscroll;
    if (sel_y - targ < 60) targ = sel_y - 60;
    if (sel_y + rowh - targ > vh) targ = sel_y + rowh - vh;
    if (targ < 0) targ = 0;
    mscroll = approach(mscroll, targ);
    SDL_Rect clip = { x, top, w, vh };
    SDL_RenderSetClipRect(R, &clip);
    int base = top - (int)mscroll;
    if (PL.cur >= 0) {                              /* now playing */
        Song *s = &LIB.songs[PL.cur];
        song_art(PL.cur, x + 14, base + 4, 34);
        text(F_SMALL, "NOW PLAYING", x + 56, base + 2, C_GREEN, 0, ALIGN_L);
        text(F_BOLD, s->title, x + 56, base + 15, C_TEXT, w - 80, ALIGN_L);
        text(F_SMALL, s->artist, x + 56, base + 31, C_SUB, w - 80, ALIGN_L);
    }
    yy = base + 44;
    if (nq) {
        text(F_BOLD, "Next in queue", x + 14, yy + 2, C_TEXT, 0, ALIGN_L); yy += 20;
        for (int i = 0; i < nq; i++, yy += rowh) {
            if (yy > top + vh || yy + rowh < top) continue;
            if (msel == i) fill_round(x + 8, yy, w - 16, rowh - 2, 6, RGB(0x3a3a3a));
            Song *s = &LIB.songs[PL.upq[i]];
            song_art(PL.upq[i], x + 14, yy + 2, 24);
            text(F_BOLD, s->title, x + 46, yy + 1, C_TEXT, w - 200, ALIGN_L);
            text(F_SMALL, s->artist, x + 46, yy + 15, C_SUB, w - 200, ALIGN_L);
        }
        yy += 6;
    }
    if (nc) {
        char hdr[140]; snprintf(hdr, sizeof hdr, "Next from: %s", PL.ctx_name[0] ? PL.ctx_name : "your library");
        text(F_BOLD, hdr, x + 14, yy + 2, C_TEXT, w - 28, ALIGN_L); yy += 20;
        for (int k = 0; k < nc; k++, yy += rowh) {
            if (yy > top + vh || yy + rowh < top) continue;
            int song = PL.list[PL.order[(PL.pos + k + 1) % PL.n]];
            if (msel == nq + k) fill_round(x + 8, yy, w - 16, rowh - 2, 6, RGB(0x3a3a3a));
            song_art(song, x + 14, yy + 2, 24);
            text(F_BOLD, LIB.songs[song].title, x + 46, yy + 1, C_TEXT, w - 200, ALIGN_L);
            text(F_SMALL, LIB.songs[song].artist, x + 46, yy + 15, C_SUB, w - 200, ALIGN_L);
        }
    }
    if (!nq && !nc) text(F_BODY, "Nothing up next. Use SELECT \xE2\x86\x92 Play next on any song.", x + 14, base + 56, C_SUB, w - 28, ALIGN_L);
    #undef QROW
    SDL_RenderSetClipRect(R, NULL);
}

static void draw_modal(void) {
    if (!modal) return;
    fill(0, 0, SCREEN_W, SCREEN_H, with_a(C_BLACK, 170));
    if (modal == MOD_QUEUE) { draw_queue(); return; }
    if (modal == MOD_NAME) {
        int x = 10, y = 8, w = SCREEN_W - 20, h = SCREEN_H - 16;
        fill_round(x, y, w, h, 10, RGB(0x242424));
        text(F_TITLE, name_mode == 2 ? "Rename playlist" : "Give your playlist a name", x + 16, y + 10, C_TEXT, w - 32, ALIGN_L);
        fill_round(x + 16, y + 36, w - 32, 28, 4, RGB(0x3a3a3a));
        int tw = text(F_TITLE, name_buf, x + 26, y + 40, C_TEXT, w - 60, ALIGN_L);
        if ((t_now / 500) % 2) fill(x + 28 + tw, y + 41, 2, 19, C_GREEN);
        fill(x + 16, y + 63, w - 32, 1, C_GREEN);
        kb_draw(x + 16, y + 76, 1);
        int hx = x + 212, hy = y + 82;
        hint(hx, hy, -1, "START", name_mode == 2 ? "save" : "create", C_GREEN);
        hint(hx, hy + 22, IC_BO, NULL, " cancel", C_SUB);
        hint(hx, hy + 44, IC_BSQ, NULL, " delete", C_SUB);
        hint(hx, hy + 66, -1, "SELECT", "ABC / abc", C_SUB);
        hint(hx, hy + 88, -1, "#+=", "symbols", C_SUB);
        return;
    }
    int rowh = 30, vis = mn < 6 ? mn : 6;
    int w = 320, head = 52, h = head + vis * rowh + 10, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
    fill_round(x, y, w, h, 10, RGB(0x282828));
    int tx = x + 14;
    if (m_head == 0 && m_song >= 0) { song_art(m_song, x + 12, y + 10, 34); tx = x + 56; }
    else if (m_head == 1 && m_pl >= 0) { playlist_art(m_pl, x + 12, y + 10, 34); tx = x + 56; }
    text(F_BOLD, mtitle, tx, y + 11, C_TEXT, x + w - tx - 12, ALIGN_L);
    text(F_SMALL, msub, tx, y + 29, C_SUB, x + w - tx - 12, ALIGN_L);
    fill(x + 12, y + head - 2, w - 24, 1, RGB(0x3e3e3e));
    float targ = mscroll;
    if (msel * rowh < targ) targ = msel * rowh;
    if ((msel + 1) * rowh > targ + vis * rowh) targ = (msel + 1) * rowh - vis * rowh;
    mscroll = approach(mscroll, targ);
    SDL_Rect clip = { x, y + head, w, vis * rowh + 4 };
    SDL_RenderSetClipRect(R, &clip);
    for (int i = 0; i < mn; i++) {
        int ry = y + head + 2 + i * rowh - (int)mscroll;
        if (ry + rowh < y + head || ry > y + head + vis * rowh) continue;
        int foc = i == msel;
        if (foc) fill_round(x + 6, ry, w - 12, rowh - 2, 6, RGB(0x3e3e3e));
        Col c = mitems[i].act == A_DELETE_YES ? RGB(0xff6b6b) : C_TEXT;
        if (mitems[i].act == A_LIKE && LIB.songs[m_song].liked) menu_icon(IC_HEART_FILL, x + 16, ry + 5, C_GREEN);
        else menu_icon(mitems[i].ic, x + 16, ry + 5, c);
        text(F_BODY, mitems[i].label, x + 46, ry + 6, c, w - 60, ALIGN_L);
    }
    SDL_RenderSetClipRect(R, NULL);
}

static int tab_is_np(void) { return tab == TAB_NP; }
static void open_np(void) { if (PL.cur >= 0 && tab != TAB_NP) { prev_tab = tab; tab = TAB_NP; } }

/* ------------------------------------------------------------ frame */
static void handle_input(void) {
    if (modal) { if ((pressed & BTN_START) && modal != MOD_NAME) player_toggle(); input_modal(); return; }
    if (pressed & BTN_START) player_toggle();
    /* Now Playing: tap L/R = switch tab (on release), hold L/R = previous / next song */
    static int lr_btn, lr_fired; static uint32_t lr_t0;
    if (tab == TAB_NP && PL.cur >= 0) {
        if (!lr_btn && (pressed & (BTN_L | BTN_R))) { lr_btn = (pressed & BTN_R) ? BTN_R : BTN_L; lr_t0 = t_now; lr_fired = 0; }
        if (lr_btn) {
            if (held & lr_btn) {
                if (!lr_fired && t_now - lr_t0 >= 450) {
                    lr_fired = 1;
                    if (lr_btn == BTN_R) { player_next(); toast("Next song"); } else { player_prev(); toast("Previous song"); }
                }
            } else {
                int b = lr_btn; lr_btn = 0;
                if (!lr_fired) { tab = (tab + (b == BTN_R ? 1 : NTABS - 1)) % NTABS; return; }
            }
        }
        pressed &= ~(BTN_L | BTN_R);
    } else lr_btn = 0;
    if (pressed & (BTN_L | BTN_R)) {
        int nt = (tab + ((pressed & BTN_R) ? 1 : NTABS - 1)) % NTABS;
        if (pressed & BTN_L && pressed & BTN_R) nt = tab;
        if (nt != tab && tab != TAB_NP) prev_tab = tab;
        tab = nt;
        return;
    }
    if (tab == TAB_NP) { input_np(); return; }
    if (pressed & BTN_CIRCLE) {
        if (depth[tab] > 0 && stack[tab][depth[tab]].type == V_EQ && eq_col) { eq_col = 0; return; }
        if (depth[tab] > 0) { depth[tab]--; return; }
        if (tab == TAB_SEARCH && !kfocus) { kfocus = 1; return; }
        if (tab == TAB_LIB && lsel >= 0) { lsel = -1; return; }
    }
    View *v = &stack[tab][depth[tab]];
    if (depth[tab] > 0) { if (v->type == V_SETTINGS) input_settings(v); else if (v->type == V_EQ) input_eq(v); else input_detail(v); return; }
    if (tab == TAB_HOME) input_home();
    else if (tab == TAB_SEARCH) input_search();
    else input_library();
}

static void draw_frame(void) {
    SDL_SetRenderDrawColor(R, 0x12, 0x12, 0x12, 255);
    SDL_RenderClear(R);
    int ch = content_h();
    SDL_Rect clip = { 0, 0, SCREEN_W, ch };
    SDL_RenderSetClipRect(R, &clip);
    View *v = &stack[tab][depth[tab]];
    if (tab == TAB_NP) draw_np_tab();
    else if (depth[tab] > 0) { if (v->type == V_SETTINGS) draw_settings(v); else if (v->type == V_EQ) draw_eq(v); else draw_detail(v); }
    else if (tab == TAB_HOME) draw_home();
    else if (tab == TAB_SEARCH) draw_search();
    else draw_library();
    SDL_RenderSetClipRect(R, NULL);
    draw_nav();
    if (tab != TAB_NP) draw_mini();
    draw_modal();
    draw_toast();
}

/* ------------------------------------------------------------ startup screens */
static void draw_logo(int cx, int cy, int sz) {
    fill_round(cx - sz / 2, cy - sz / 2, sz, sz, sz / 4, C_GREEN);
    static const float H[5] = { 0.30f, 0.55f, 0.38f, 0.62f, 0.30f };
    for (int k = 0; k < 5; k++) {
        int bx = cx - sz / 2 + (int)(sz * (0.24f + k * 0.13f)), bh = (int)(sz * H[k]), bw = sz / 12 > 2 ? sz / 12 : 2;
        fill_round(bx - bw / 2, cy - bh / 2, bw, bh, bw / 2, RGB(0x121212));
    }
}

static int scan_count; static char scan_name[128]; static uint32_t scan_last;
static void scan_progress(int done, const char *what) {
    scan_count = done;
    if (what) snprintf(scan_name, sizeof scan_name, "%s", what);
    uint32_t t = SDL_GetTicks();
    if (t - scan_last < 100) return;
    scan_last = t;
    SDL_SetRenderDrawColor(R, 0x12, 0x12, 0x12, 255); SDL_RenderClear(R);
    draw_logo(SCREEN_W / 2, 100, 64);
    text(F_TITLE, "Musify", SCREEN_W / 2, 142, C_TEXT, 0, ALIGN_C);
    char m[64]; snprintf(m, sizeof m, "Scanning your music\xE2\x80\xA6  %d songs found", scan_count);
    text(F_BODY, m, SCREEN_W / 2, 172, C_SUB, 0, ALIGN_C);
    text(F_SMALL, scan_name, SCREEN_W / 2, 192, C_DIM, 400, ALIGN_C);
    SDL_RenderPresent(R);
    gfx_frame_end();
}

static void draw_empty(void) {
    SDL_SetRenderDrawColor(R, 0x12, 0x12, 0x12, 255); SDL_RenderClear(R);
    draw_logo(SCREEN_W / 2, 90, 64);
    text(F_TITLE, "No music found", SCREEN_W / 2, 136, C_TEXT, 0, ALIGN_C);
    text(F_BODY, "Copy MP3 files to the MUSIC folder on your Memory Stick", SCREEN_W / 2, 166, C_SUB, 0, ALIGN_C);
    text(F_BODY, "(ms0:/MUSIC or ef0:/MUSIC), then open Musify again.", SCREEN_W / 2, 186, C_SUB, 0, ALIGN_C);
    text(F_SMALL, "Press HOME to exit", SCREEN_W / 2, 226, C_DIM, 0, ALIGN_C);
}

/* ------------------------------------------------------------ test harness (desktop only) */
#ifndef __PSP__
static FILE *script; static int script_wait; static SDL_Surface *shot_surface;
static uint32_t btn_by_name(const char *n) {
    static const struct { const char *n; uint32_t b; } M[] = { { "up", BTN_UP }, { "down", BTN_DOWN }, { "left", BTN_LEFT }, { "right", BTN_RIGHT },
        { "x", BTN_CROSS }, { "o", BTN_CIRCLE }, { "sq", BTN_SQUARE }, { "tri", BTN_TRIANGLE }, { "l", BTN_L }, { "r", BTN_R },
        { "start", BTN_START }, { "select", BTN_SELECT } };
    for (size_t i = 0; i < sizeof M / sizeof *M; i++) if (!strcmp(M[i].n, n)) return M[i].b;
    return 0;
}
/* returns 0 to quit */
static int script_step(void) {
    static uint32_t hold_b; static int hold_n;
    script_buttons = 0;
    if (!script) return 1;
    if (hold_n > 0) { hold_n--; script_buttons = hold_b; return 1; }
    if (script_wait > 0) { script_wait--; return 1; }
    char line[256];
    while (fgets(line, sizeof line, script)) {
        char cmd[32], arg[200] = ""; int n = 0;
        if (sscanf(line, "%31s %199s %d", cmd, arg, &n) < 1 || cmd[0] == '#') continue;
        if (!strcmp(cmd, "wait")) { script_wait = atoi(arg); return 1; }
        if (!strcmp(cmd, "press")) { script_buttons = btn_by_name(arg); return 1; }
        if (!strcmp(cmd, "hold")) { hold_b = btn_by_name(arg); hold_n = n > 0 ? n : 30; script_buttons = hold_b; return 1; }
        if (!strcmp(cmd, "shot")) { draw_frame(); SDL_SaveBMP(shot_surface, arg); continue; }
        if (!strcmp(cmd, "unplug")) { fake_headphones = 0; continue; }
        if (!strcmp(cmd, "plug")) { fake_headphones = 1; continue; }
        if (!strcmp(cmd, "query")) { snprintf(query, sizeof query, "%s", arg); run_search(); continue; }
        if (!strcmp(cmd, "quit")) return 0;
    }
    return 0;
}
#endif

/* ------------------------------------------------------------ main */
#ifdef __PSP__
static volatile int state_saved;
static int exit_cb(int a, int b, void *c) {
    (void)a; (void)b; (void)c;
    quit_requested = 1;
    for (int i = 0; i < 40 && !state_saved; i++) sceKernelDelayThread(50 * 1000);   /* let main save */
    sceKernelExitGame();
    return 0;
}
static int cb_thread(SceSize a, void *b) {
    (void)a; (void)b;
    int cbid = sceKernelCreateCallback("Exit Callback", exit_cb, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}
#endif

int main(int argc, char **argv) {
    const char *roots[4]; int nroots = 0;
#ifdef __PSP__
    SceUID th = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, 0);
    if (th >= 0) sceKernelStartThread(th, 0, 0);
    scePowerSetClockFrequency(333, 333, 166);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    if (argc > 0 && argv[0]) {
        snprintf(DATA_DIR, sizeof DATA_DIR, "%s", argv[0]);
        char *sl = strrchr(DATA_DIR, '/'); if (sl) *sl = 0; else strcpy(DATA_DIR, "ms0:/PSP/GAME/Musify");
    }
    roots[nroots++] = "ms0:/MUSIC";
    roots[nroots++] = "ef0:/MUSIC";
    SDL_SetMainReady();
#else
    roots[nroots++] = argc > 1 ? argv[1] : "MUSIC";
    if (argc > 2) snprintf(DATA_DIR, sizeof DATA_DIR, "%s", argv[2]);
    const char *sp = getenv("MUSIFY_SCRIPT");
    if (sp) script = fopen(sp, "r");
#endif
    srand((unsigned)time(NULL));
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) < 0) { SDL_Log("SDL_Init: %s", SDL_GetError()); return 1; }
    TTF_Init();
    IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG);

    SDL_Window *win = NULL; SDL_Renderer *ren = NULL;
#ifndef __PSP__
    if (script) {
        shot_surface = SDL_CreateRGBSurfaceWithFormat(0, SCREEN_W, SCREEN_H, 32, SDL_PIXELFORMAT_ARGB8888);
        ren = SDL_CreateSoftwareRenderer(shot_surface);
    } else
#endif
    {
        win = SDL_CreateWindow("Musify", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, SCREEN_W, SCREEN_H, 0);
        ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    }
    if (!ren || gfx_init(ren)) { SDL_Log("init failed: %s", SDL_GetError()); return 1; }

    scan_last = 0; scan_progress(0, "");
    lib_load(roots, nroots, scan_progress);
    lib_sanitize(gfx_has_glyph);
    audio_init();
    recent_load();
    pl_load_all();
    player_load_state();
    eq_apply();
    run_search();
    for (int t = 0; t < NTABS; t++) { stack[t][0].type = V_ROOT; depth[t] = 0; }

    uint32_t last = SDL_GetTicks(), last_save = last, last_tick = 0;
    int last_cur = -2;
    while (!quit_requested) {
#ifndef __PSP__
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) if (ev.type == SDL_QUIT) quit_requested = 1;
        if (!script_step()) break;
#endif
        t_now = SDL_GetTicks();
        dt_scale = (t_now - last) / 16.67f; if (dt_scale > 3) dt_scale = 3; if (dt_scale < 0.2f) dt_scale = 0.2f;
        last = t_now;

        if (!LIB.nsongs) {
            draw_empty();
            SDL_RenderPresent(ren);
            gfx_frame_end();
#ifndef __PSP__
            if (script) continue;
            SDL_Delay(16);
#endif
            continue;
        }

        poll_input();
        handle_input();
        player_update();
        watch_headphones();
        if (SLEEP_MODE == 1) {                        /* sleep timer: fade out over the last 8 s, then pause */
            int left = (int)(SLEEP_AT - t_now);
            if (left <= 0) { audio_set_paused(1); audio_set_gain(1); SLEEP_MODE = 0; toast("Sleep timer: music paused"); }
            else audio_set_gain(left < 8000 ? left / 8000.0f : 1);
        }
        if (PL.cur != last_cur) {
            if (PL.cur >= 0) recent_note(LIB.songs[PL.cur].album_id);
            last_cur = PL.cur;
        }

        draw_frame();
        art_pump();
        SDL_RenderPresent(ren);
        gfx_frame_end();

        if (t_now - last_save > 15000) { player_save_state(); recent_save(); last_save = t_now; }
#ifdef __PSP__
        if (!audio_paused() && t_now - last_tick > 5000) { scePowerTick(PSP_POWER_TICK_SUSPEND); last_tick = t_now; }
        /* idle: nothing moving and no input for a while -> draw less often */
        if (t_now - last_input > 4000 && !art_pending() && tab != TAB_NP) { sceDisplayWaitVblankStart(); sceDisplayWaitVblankStart(); }
#else
        (void)last_tick;
        if (!script) SDL_Delay(1);
        else SDL_Delay(16);
#endif
    }
    player_save_state();
    recent_save();
#ifdef __PSP__
    state_saved = 1;
    audio_set_paused(1);
    sceKernelExitGame();
#endif
    audio_quit();
    SDL_Quit();
    return 0;
}
