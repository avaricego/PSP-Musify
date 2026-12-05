/* Streaming MP3 playback: minimp3 decoder thread -> ring buffers -> SDL audio.
   Two "decks" so the next song can fade in while the current one fades out (crossfade).
   No full-file scan, so tracks start instantly even on a slow Memory Stick. */
#include "common.h"
#include <stdio.h>
#include <string.h>
#include <math.h>
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#include "minimp3.h"

#define OUT_HZ 44100
#define RING_FRAMES (OUT_HZ * 2)            /* 2 seconds of stereo audio per deck */

typedef struct {
    int16_t ring[RING_FRAMES * 2];
    SDL_atomic_t head, tail, played;
    FILE *fp;
    mp3dec_t dec;
    uint8_t inbuf[32 * 1024];
    int inlen, in_eof;
    SDL_AudioStream *stream;
    int st_hz, st_ch;
    volatile int dec_eof, finished, loaded;
    double seek_base, duration;
    long first_frame, data_end;
    uint32_t vbr_bytes;
    uint8_t toc[100]; int has_toc;
    char vbuf[16 * 1024];
} Deck;

static Deck decks[2];
static volatile int cur;                    /* deck that is "the song" (position, seek, finished) */
static volatile int fading;                 /* the other deck is fading out */
static int fade_total, fade_done;           /* in output frames */
static SDL_mutex *mtx;
static SDL_Thread *thr;
static SDL_AudioDeviceID dev;
static volatile int running, paused;
static mp3d_sample_t pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
static int16_t mixa[4096 * 2], mixb[4096 * 2];

static int ring_fill(Deck *d) { return (SDL_AtomicGet(&d->head) - SDL_AtomicGet(&d->tail) + RING_FRAMES) % RING_FRAMES; }

/* copy up to n frames from a deck's ring; returns frames copied */
static int ring_read(Deck *d, int16_t *o, int n) {
    int got = 0, tail = SDL_AtomicGet(&d->tail), head = SDL_AtomicGet(&d->head);
    while (got < n && tail != head) {
        int run = (head > tail ? head : RING_FRAMES) - tail;
        if (run > n - got) run = n - got;
        memcpy(o + got * 2, d->ring + tail * 2, run * 4);
        got += run; tail = (tail + run) % RING_FRAMES;
    }
    SDL_AtomicSet(&d->tail, tail);
    return got;
}

static void SDLCALL audio_cb(void *u, Uint8 *out, int len);
static void audio_fill(int16_t *o, int need) {
    Deck *in = &decks[cur];
    if (!fading) {
        int got = ring_read(in, o, need);
        if (got < need) memset(o + got * 2, 0, (need - got) * 4);
        SDL_AtomicAdd(&in->played, got);
        if (in->loaded && in->dec_eof && got == 0 && ring_fill(in) == 0) in->finished = 1;
        return;
    }
    Deck *outd = &decks[cur ^ 1];
    for (int done = 0; done < need;) {
        int n = need - done; if (n > 4096) n = 4096;
        int ga = ring_read(in, mixa, n), gb = ring_read(outd, mixb, n);
        if (ga < n) memset(mixa + ga * 2, 0, (n - ga) * 4);
        if (gb < n) memset(mixb + gb * 2, 0, (n - gb) * 4);
        SDL_AtomicAdd(&in->played, ga);
        for (int i = 0; i < n; i++) {
            float t = (float)(fade_done + i) / fade_total; if (t > 1) t = 1;
            float gi = sinf(t * 1.5707963f), go = cosf(t * 1.5707963f);     /* equal-power curve */
            for (int c = 0; c < 2; c++) {
                float s = mixa[i * 2 + c] * gi + mixb[i * 2 + c] * go;
                o[(done + i) * 2 + c] = s > 32767 ? 32767 : s < -32768 ? -32768 : (int16_t)s;
            }
        }
        fade_done += n; done += n;
        if (fade_done >= fade_total || (outd->dec_eof && gb == 0)) { fading = 0; outd->loaded = 0; }
        if (!fading && done < need) {
            int g = ring_read(in, o + done * 2, need - done);
            if (g < need - done) memset(o + (done + g) * 2, 0, (need - done - g) * 4);
            SDL_AtomicAdd(&in->played, g);
            break;
        }
    }
}

static void refill_input(Deck *d) {
    if (d->in_eof || d->inlen >= (int)sizeof d->inbuf / 2) return;
    size_t want = sizeof d->inbuf - d->inlen;
    long here = ftell(d->fp);
    if (d->data_end > 0 && here + (long)want > d->data_end) want = here < d->data_end ? (size_t)(d->data_end - here) : 0;
    size_t n = want ? fread(d->inbuf + d->inlen, 1, want, d->fp) : 0;
    d->inlen += n;
    if (n < want || !want) d->in_eof = 1;
}

static void ring_push_from_stream(Deck *d) {
    int head = SDL_AtomicGet(&d->head);
    for (;;) {
        int space = RING_FRAMES - 1 - ring_fill(d);
        if (space <= 0) break;
        int run = RING_FRAMES - head; if (run > space) run = space;
        int got = SDL_AudioStreamGet(d->stream, d->ring + head * 2, run * 4);
        if (got <= 0) break;
        head = (head + got / 4) % RING_FRAMES;
        SDL_AtomicSet(&d->head, head);
        if (got < run * 4) break;
    }
}

/* Decode one MP3 frame into a deck's ring. Returns 0 when nothing more to do. */
static int decode_step(Deck *d) {
    if (!d->fp || d->dec_eof) return 0;
    refill_input(d);
    mp3dec_frame_info_t info;
    int samples = mp3dec_decode_frame(&d->dec, d->inbuf, d->inlen, pcm, &info);
    if (info.frame_bytes) { memmove(d->inbuf, d->inbuf + info.frame_bytes, d->inlen - info.frame_bytes); d->inlen -= info.frame_bytes; }
    else if (d->in_eof || d->inlen == 0) { d->dec_eof = 1; if (d->stream) { SDL_AudioStreamFlush(d->stream); ring_push_from_stream(d); } return 0; }
    else if (d->inlen >= (int)sizeof d->inbuf / 2) { d->inlen = 0; }   /* garbage, drop it */
    if (samples > 0) {
        if (!d->stream || d->st_hz != info.hz || d->st_ch != info.channels) {
            if (d->stream) { SDL_AudioStreamFlush(d->stream); ring_push_from_stream(d); SDL_FreeAudioStream(d->stream); }
            d->stream = SDL_NewAudioStream(AUDIO_S16SYS, info.channels, info.hz, AUDIO_S16SYS, 2, OUT_HZ);
            d->st_hz = info.hz; d->st_ch = info.channels;
        }
        if (d->stream) SDL_AudioStreamPut(d->stream, pcm, samples * info.channels * 2);
    }
    if (d->stream) ring_push_from_stream(d);
    return 1;
}

static int SDLCALL decoder_thread(void *u) {
    (void)u;
    SDL_SetThreadPriority(SDL_THREAD_PRIORITY_HIGH);
    while (running) {
        int did = 0, low = 0;
        SDL_LockMutex(mtx);
        for (int k = 0; k < 2; k++) {           /* current deck first */
            Deck *d = &decks[k == 0 ? cur : cur ^ 1];
            if (d->loaded && ring_fill(d) < RING_FRAMES - 4 * 1152) { did |= decode_step(d); if (ring_fill(d) < OUT_HZ / 3) low = 1; }
        }
        SDL_UnlockMutex(mtx);
        if (!did) SDL_Delay(10);
        else if (!low) SDL_Delay(2);           /* leave CPU for the UI */
    }
    return 0;
}

int audio_init(void) {
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = OUT_HZ; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = audio_cb;
    dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!dev) { SDL_Log("audio: %s", SDL_GetError()); return -1; }
    mtx = SDL_CreateMutex();
    running = 1;
    thr = SDL_CreateThreadWithStackSize(decoder_thread, "decoder", 128 * 1024, NULL);  /* minimp3 needs ~20KB of stack */
    return 0;
}

void audio_quit(void) {
    running = 0;
    if (thr) SDL_WaitThread(thr, NULL);
    if (dev) SDL_CloseAudioDevice(dev);
    for (int k = 0; k < 2; k++) if (decks[k].fp) fclose(decks[k].fp);
}

/* ---- equalizer (3 biquads: low shelf, peak, high shelf) + master gain ---- */
typedef struct { float b0, b1, b2, a1, a2; } Biquad;
static Biquad eqf[3];
static float eqz[3][2][2];                    /* filter state [band][channel][2] */
static volatile int eq_on;
static float eq_pre = 1, master_gain = 1;

static Biquad make_biquad(int type, double f0, double db, double q) {
    double A = pow(10, db / 40), w = 2 * M_PI * f0 / OUT_HZ, cw = cos(w), sw = sin(w), al = sw / (2 * q);
    double b0, b1, b2, a0, a1, a2, sA = 2 * sqrt(A) * al;
    if (type == 0) {           /* low shelf */
        b0 = A * ((A + 1) - (A - 1) * cw + sA); b1 = 2 * A * ((A - 1) - (A + 1) * cw); b2 = A * ((A + 1) - (A - 1) * cw - sA);
        a0 = (A + 1) + (A - 1) * cw + sA; a1 = -2 * ((A - 1) + (A + 1) * cw); a2 = (A + 1) + (A - 1) * cw - sA;
    } else if (type == 1) {    /* peaking */
        b0 = 1 + al * A; b1 = -2 * cw; b2 = 1 - al * A; a0 = 1 + al / A; a1 = -2 * cw; a2 = 1 - al / A;
    } else {                   /* high shelf */
        b0 = A * ((A + 1) + (A - 1) * cw + sA); b1 = -2 * A * ((A - 1) + (A + 1) * cw); b2 = A * ((A + 1) + (A - 1) * cw - sA);
        a0 = (A + 1) - (A - 1) * cw + sA; a1 = 2 * ((A - 1) - (A + 1) * cw); a2 = (A + 1) - (A - 1) * cw - sA;
    }
    Biquad b = { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
    return b;
}

void audio_set_eq(int bass, int mid, int treble) {
    Biquad f[3] = { make_biquad(0, 110, bass, 0.707), make_biquad(1, 1100, mid, 0.8), make_biquad(2, 4000, treble, 0.707) };
    int mx = bass > mid ? bass : mid; if (treble > mx) mx = treble;
    SDL_LockAudioDevice(dev);
    memcpy(eqf, f, sizeof f);
    eq_pre = mx > 0 ? powf(10, -mx * 0.7f / 20) : 1;     /* headroom so boosts don't clip */
    eq_on = bass || mid || treble;
    SDL_UnlockAudioDevice(dev);
}
void audio_set_gain(float g) { master_gain = g < 0 ? 0 : g > 1 ? 1 : g; }

static void post_process(int16_t *o, int n) {
    float g = master_gain;
    if (!eq_on && g >= 0.999f) return;
    float pre = eq_on ? eq_pre * g : g;
    for (int i = 0; i < n; i++)
        for (int c = 0; c < 2; c++) {
            float x = o[i * 2 + c];
            if (eq_on)
                for (int b = 0; b < 3; b++) {           /* transposed direct form II */
                    Biquad *f = &eqf[b]; float *z = eqz[b][c];
                    float y = f->b0 * x + z[0];
                    z[0] = f->b1 * x - f->a1 * y + z[1];
                    z[1] = f->b2 * x - f->a2 * y;
                    x = y;
                }
            x *= pre;
            o[i * 2 + c] = x > 32767 ? 32767 : x < -32768 ? -32768 : (int16_t)x;
        }
}

static void SDLCALL audio_cb(void *u, Uint8 *out, int len) {
    (void)u;
    int16_t *o = (int16_t *)out; int need = len / 4;
    audio_fill(o, need);
    post_process(o, need);
}

/* call with the audio device locked */
static void reset_deck(Deck *d, double base) {
    SDL_AtomicSet(&d->head, 0); SDL_AtomicSet(&d->tail, 0); SDL_AtomicSet(&d->played, 0);
    d->seek_base = base; d->finished = 0; d->dec_eof = 0;
    if (d->stream) SDL_AudioStreamClear(d->stream);
    mp3dec_init(&d->dec);
    d->inlen = 0; d->in_eof = 0;
}

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

/* Work out duration (Xing/Info/VBRI header, else CBR estimate). */
static void probe(Deck *d) {
    FILE *fp = d->fp;
    d->duration = 0; d->has_toc = 0; d->vbr_bytes = 0;
    uint8_t h[10]; long start = 0;
    fseek(fp, 0, SEEK_END); d->data_end = ftell(fp);
    if (d->data_end >= 128) {
        uint8_t t[3]; fseek(fp, d->data_end - 128, SEEK_SET);
        if (fread(t, 1, 3, fp) == 3 && !memcmp(t, "TAG", 3)) d->data_end -= 128;
    }
    fseek(fp, 0, SEEK_SET);
    if (fread(h, 1, 10, fp) == 10 && !memcmp(h, "ID3", 3))
        start = 10 + ((h[6] & 127) << 21 | (h[7] & 127) << 14 | (h[8] & 127) << 7 | (h[9] & 127)) + ((h[5] & 0x10) ? 10 : 0);
    fseek(fp, start, SEEK_SET);
    mp3dec_init(&d->dec);
    d->inlen = 0; d->in_eof = 0; refill_input(d);
    mp3dec_frame_info_t info;
    int fo = -1;
    for (int tries = 0; tries < 8 && d->inlen; tries++) {
        mp3dec_decode_frame(&d->dec, d->inbuf, d->inlen, NULL, &info);
        if (info.frame_bytes) { fo = info.frame_offset; break; }
        if (d->in_eof) break;
        int half = d->inlen / 2;
        memmove(d->inbuf, d->inbuf + half, d->inlen - half); start += half; d->inlen -= half; refill_input(d);
    }
    d->first_frame = start + (fo > 0 ? fo : 0);
    if (fo >= 0 && info.hz) {
        const uint8_t *f = d->inbuf + fo;
        int mpeg1 = ((f[1] >> 3) & 3) == 3, mono = (f[3] >> 6) == 3;
        int side = mpeg1 ? (mono ? 17 : 32) : (mono ? 9 : 17);
        int spf = mpeg1 ? 1152 : 576;
        const uint8_t *x = f + 4 + side;
        if (fo + 4 + side + 120 < d->inlen && (!memcmp(x, "Xing", 4) || !memcmp(x, "Info", 4))) {
            uint32_t fl = rd32(x + 4); const uint8_t *p = x + 8; uint32_t frames = 0;
            if (fl & 1) { frames = rd32(p); p += 4; }
            if (fl & 2) { d->vbr_bytes = rd32(p); p += 4; }
            if (fl & 4) { memcpy(d->toc, p, 100); d->has_toc = 1; }
            if (frames) d->duration = (double)frames * spf / info.hz;
        } else if (fo + 36 + 18 < d->inlen && !memcmp(f + 36, "VBRI", 4)) {
            uint32_t frames = rd32(f + 36 + 14);
            d->vbr_bytes = rd32(f + 36 + 10);
            if (frames) d->duration = (double)frames * spf / info.hz;
        }
        if (d->duration <= 0 && info.bitrate_kbps > 0)
            d->duration = (double)(d->data_end - d->first_frame) * 8.0 / (info.bitrate_kbps * 1000.0);
    }
    fseek(fp, d->first_frame, SEEK_SET);
}

static int deck_open(Deck *d, const char *path) {   /* call with mtx held and device locked */
    if (d->fp) fclose(d->fp);
    d->loaded = 0;
    d->fp = fopen(path, "rb");
    if (!d->fp) { reset_deck(d, 0); return -1; }
    setvbuf(d->fp, d->vbuf, _IOFBF, sizeof d->vbuf);
    probe(d);
    reset_deck(d, 0);
    d->loaded = 1;
    return 0;
}

int audio_open(const char *path) {
    SDL_LockMutex(mtx);
    SDL_LockAudioDevice(dev);
    fading = 0;
    Deck *o = &decks[cur ^ 1];
    o->loaded = 0; if (o->fp) { fclose(o->fp); o->fp = NULL; } reset_deck(o, 0);
    int r = deck_open(&decks[cur], path);
    SDL_UnlockAudioDevice(dev);
    SDL_UnlockMutex(mtx);
    if (r) return -1;
    paused = 0;
    SDL_PauseAudioDevice(dev, 0);
    return 0;
}

int audio_crossfade(const char *path, double seconds) {
    SDL_LockMutex(mtx);
    SDL_LockAudioDevice(dev);
    int next = cur ^ 1;
    int r = deck_open(&decks[next], path);
    if (!r) {
        cur = next;                           /* the new song is now "the song" */
        fading = 1; fade_done = 0; fade_total = (int)(seconds * OUT_HZ); if (fade_total < 1) fade_total = 1;
    }
    SDL_UnlockAudioDevice(dev);
    SDL_UnlockMutex(mtx);
    if (r) return -1;
    paused = 0;
    SDL_PauseAudioDevice(dev, 0);
    return 0;
}

void audio_stop(void) {
    SDL_LockMutex(mtx);
    SDL_LockAudioDevice(dev);
    fading = 0;
    for (int k = 0; k < 2; k++) { Deck *d = &decks[k]; d->loaded = 0; if (d->fp) { fclose(d->fp); d->fp = NULL; } reset_deck(d, 0); }
    SDL_UnlockAudioDevice(dev);
    SDL_UnlockMutex(mtx);
    SDL_PauseAudioDevice(dev, 1);
}

void audio_set_paused(int p) { paused = p; SDL_PauseAudioDevice(dev, p); }
int audio_paused(void) { return paused || !decks[cur].loaded; }
int audio_loaded(void) { return decks[cur].loaded; }
int audio_fading(void) { return fading; }
double audio_dur(void) { return decks[cur].duration; }

double audio_pos(void) {
    Deck *d = &decks[cur];
    double p = d->seek_base + SDL_AtomicGet(&d->played) / (double)OUT_HZ;
    if (d->duration > 0 && p > d->duration) p = d->duration;
    return p;
}

void audio_seek(double sec) {
    Deck *d = &decks[cur];
    if (!d->loaded || d->duration <= 0) return;
    if (sec < 0) sec = 0;
    if (sec > d->duration - 0.5) sec = d->duration - 0.5;
    double frac = sec / d->duration;
    long span = d->data_end - d->first_frame, off;
    if (d->has_toc) {
        double p = frac * 100; int i = (int)p; if (i > 99) i = 99;
        double a = d->toc[i], b = i < 99 ? d->toc[i + 1] : 256;
        double fx = (a + (b - a) * (p - i)) / 256.0;
        off = (long)(fx * (d->vbr_bytes ? (long)d->vbr_bytes : span));
    } else off = (long)(frac * span);
    SDL_LockMutex(mtx);
    SDL_LockAudioDevice(dev);
    if (fading) { fading = 0; decks[cur ^ 1].loaded = 0; }   /* seeking ends a crossfade */
    fseek(d->fp, d->first_frame + off, SEEK_SET);
    reset_deck(d, sec);
    SDL_UnlockAudioDevice(dev);
    SDL_UnlockMutex(mtx);
}

int audio_take_finished(void) {
    Deck *d = &decks[cur];
    if (d->finished && d->loaded) { d->finished = 0; d->dec_eof = 0; d->loaded = 0; return 1; }
    return 0;
}
