/* Play queue: context list, shuffle, repeat, resume state. */
#include "common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Player PL = { .cur = -1 };
int SET_CROSSFADE = 0;
int SET_HP_PAUSE = 1;
int SET_EQ_PRESET = 0, SET_EQ[3];     /* preset index, custom bass/mid/treble dB */
int SLEEP_MODE; uint32_t SLEEP_AT;   /* 0 off, 1 at SLEEP_AT (ms), 2 end of song */

/* ---- "Up next" queue: songs added with Play next / Add to queue ---- */
void player_queue_add(int song, int front) {
    PL.upq = realloc(PL.upq, (PL.nupq + 1) * sizeof(int));
    if (front) { memmove(PL.upq + 1, PL.upq, PL.nupq * sizeof(int)); PL.upq[0] = song; }
    else PL.upq[PL.nupq] = song;
    PL.nupq++;
}
void player_queue_remove(int i) {
    if (i < 0 || i >= PL.nupq) return;
    memmove(PL.upq + i, PL.upq + i + 1, (PL.nupq - i - 1) * sizeof(int));
    PL.nupq--;
}
static int queue_pop(void) { int s = PL.upq[0]; player_queue_remove(0); return s; }

static void make_order(int keep_first) {
    free(PL.order);
    PL.order = xmalloc((PL.n + 1) * sizeof(int));
    for (int i = 0; i < PL.n; i++) PL.order[i] = i;
    if (PL.shuffle && PL.n > 1) {
        for (int i = PL.n - 1; i > 0; i--) { int j = rand() % (i + 1); int t = PL.order[i]; PL.order[i] = PL.order[j]; PL.order[j] = t; }
        if (keep_first >= 0)
            for (int i = 0; i < PL.n; i++) if (PL.order[i] == keep_first) { PL.order[i] = PL.order[0]; PL.order[0] = keep_first; break; }
    }
}

static void start_song(int s) {
    PL.cur = s;
    if (audio_open(LIB.songs[s].path)) SDL_Log("cannot open %s", LIB.songs[s].path);
}

static void start_current(void) {
    PL.from_queue = 0;
    if (PL.n <= 0) { PL.cur = -1; return; }
    PL.cur = PL.list[PL.order[PL.pos]];
    if (audio_open(LIB.songs[PL.cur].path)) SDL_Log("cannot open %s", LIB.songs[PL.cur].path);
}

void player_play(const int *songs, int n, int start, int ctx, int ctx_id, const char *ctx_name, int force_shuffle) {
    if (n <= 0) return;
    if (PL.list != songs) {
        free(PL.list); PL.list = xmalloc(n * sizeof(int)); memcpy(PL.list, songs, n * sizeof(int));
    }
    PL.n = n; PL.ctx = ctx; PL.ctx_id = ctx_id;
    snprintf(PL.ctx_name, sizeof PL.ctx_name, "%s", ctx_name ? ctx_name : "");
    if (force_shuffle) PL.shuffle = 1;
    if (start < 0) start = PL.shuffle ? rand() % n : 0;
    make_order(start);
    PL.pos = 0;
    if (!PL.shuffle) PL.pos = start;
    start_current();
}

void player_toggle(void) {
    if (PL.cur < 0) return;
    if (!audio_loaded()) { start_current(); return; }
    audio_set_paused(!audio_paused());
}

void player_next(void) {
    if (PL.nupq > 0) { PL.from_queue = 1; start_song(queue_pop()); return; }
    if (PL.n <= 0) return;
    PL.pos = (PL.pos + 1) % PL.n;
    start_current();
}

void player_prev(void) {
    if (audio_loaded() && audio_pos() > 3.0) { audio_seek(0); return; }
    if (PL.n <= 0) return;
    if (!PL.from_queue) PL.pos = (PL.pos - 1 + PL.n) % PL.n;   /* from a queued song: back to the album/playlist song */
    start_current();
}

/* jump to the k-th upcoming song of the current context (used by the queue screen) */
void player_jump_ahead(int k) {
    if (PL.n <= 0) return;
    PL.pos = (PL.pos + k) % PL.n;
    start_current();
}
void player_play_queued(int i) {
    if (i < 0 || i >= PL.nupq) return;
    int s = PL.upq[i]; player_queue_remove(i);
    PL.from_queue = 1; start_song(s);
}

void player_set_shuffle(int on) {
    if (PL.shuffle == on) return;
    PL.shuffle = on;
    if (PL.n <= 0) return;
    int cur_idx = PL.order ? PL.order[PL.pos] : 0;
    make_order(cur_idx);
    PL.pos = 0;
    if (!on) PL.pos = cur_idx;
}

void player_cycle_repeat(void) { PL.repeat = (PL.repeat + 1) % 3; }

void player_update(void) {
    /* crossfade: start the next song a few seconds before this one ends */
    if (SET_CROSSFADE > 0 && SLEEP_MODE != 2 && PL.cur >= 0 && audio_loaded() && !audio_paused() && !audio_fading() && PL.repeat != REPEAT_ONE) {
        double d = audio_dur(), left = d - audio_pos();
        int have_next = PL.nupq > 0 || (PL.n > 0 && (PL.pos + 1 < PL.n || PL.repeat == REPEAT_ALL));
        if (d > SET_CROSSFADE * 2 + 2 && left <= SET_CROSSFADE && left > 0.3 && have_next) {
            if (PL.nupq > 0) {
                int ns = PL.upq[0];
                if (!audio_crossfade(LIB.songs[ns].path, left)) { queue_pop(); PL.cur = ns; PL.from_queue = 1; }
            } else {
                int np = (PL.pos + 1) % PL.n, ns = PL.list[PL.order[np]];
                if (!audio_crossfade(LIB.songs[ns].path, left)) { PL.pos = np; PL.cur = ns; PL.from_queue = 0; }
            }
            return;
        }
    }
    if (!audio_take_finished()) return;
    if (SLEEP_MODE == 2) {               /* sleep timer "end of song": load the next one, paused */
        SLEEP_MODE = 0;
        player_next(); audio_set_paused(1);
        return;
    }
    if (PL.nupq > 0 && PL.repeat != REPEAT_ONE) { player_next(); return; }
    if (PL.repeat == REPEAT_ONE) { start_current(); return; }
    if (PL.pos + 1 >= PL.n && PL.repeat == REPEAT_OFF) {
        PL.pos = 0;                 /* stop at the end, ready to play again */
        if (PL.n) PL.cur = PL.list[PL.order[0]];
        return;
    }
    player_next();
}

/* ---- resume state: shuffle/repeat, queue and current track ---- */
void player_save_state(void) {
    char p[300]; snprintf(p, sizeof p, "%s/state.txt", DATA_DIR);
    FILE *f = fopen(p, "wb"); if (!f) return;
    fprintf(f, "shuffle=%d\nrepeat=%d\ncrossfade=%d\nhp_pause=%d\neq_preset=%d\neq=%d,%d,%d\n", PL.shuffle, PL.repeat, SET_CROSSFADE, SET_HP_PAUSE,
            SET_EQ_PRESET, SET_EQ[0], SET_EQ[1], SET_EQ[2]);
    if (PL.cur >= 0) {
        fprintf(f, "ctx=%d\nctxname=%s\npos=%d\n", PL.ctx, PL.ctx_name, (int)audio_pos());
        fprintf(f, "current=%s\n", LIB.songs[PL.cur].path);
        for (int i = 0; i < PL.n; i++) fprintf(f, "q=%s\n", LIB.songs[PL.list[i]].path);
    }
    fclose(f);
}

void player_load_state(void) {
    char p[300]; snprintf(p, sizeof p, "%s/state.txt", DATA_DIR);
    FILE *f = fopen(p, "rb"); if (!f) return;
    char line[600], cur[520] = ""; int pos = 0, ctx = CTX_NONE, n = 0, cap = 64;
    int *q = xmalloc(cap * sizeof(int));
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *v = strchr(line, '='); if (!v) continue; *v++ = 0;
        if (!strcmp(line, "shuffle")) PL.shuffle = atoi(v);
        else if (!strcmp(line, "repeat")) PL.repeat = atoi(v) % 3;
        else if (!strcmp(line, "crossfade")) { SET_CROSSFADE = atoi(v); if (SET_CROSSFADE < 0 || SET_CROSSFADE > 12) SET_CROSSFADE = 0; }
        else if (!strcmp(line, "hp_pause")) SET_HP_PAUSE = atoi(v) != 0;
        else if (!strcmp(line, "eq_preset")) SET_EQ_PRESET = atoi(v);
        else if (!strcmp(line, "eq")) sscanf(v, "%d,%d,%d", &SET_EQ[0], &SET_EQ[1], &SET_EQ[2]);
        else if (!strcmp(line, "ctx")) ctx = atoi(v);
        else if (!strcmp(line, "ctxname")) snprintf(PL.ctx_name, sizeof PL.ctx_name, "%s", v);
        else if (!strcmp(line, "pos")) pos = atoi(v);
        else if (!strcmp(line, "current")) snprintf(cur, sizeof cur, "%s", v);
        else if (!strcmp(line, "q")) {
            int s = lib_find_song(v);
            if (s >= 0) { if (n == cap) { cap *= 2; q = realloc(q, cap * sizeof(int)); } q[n++] = s; }
        }
    }
    fclose(f);
    int c = lib_find_song(cur);
    if (c >= 0 && n > 0) {
        int start = 0;
        for (int i = 0; i < n; i++) if (q[i] == c) start = i;
        char name[96]; snprintf(name, sizeof name, "%s", PL.ctx_name);
        player_play(q, n, start, ctx, -1, name, 0);
        audio_set_paused(1);
        if (pos > 2) audio_seek(pos);
    }
    free(q);
}
