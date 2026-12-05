/* Lyrics from an .lrc file next to the song (same name, .lrc extension).
   Timed [mm:ss.xx] lines scroll with the music; plain text files are shown as-is. */
#include "common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

Lyrics LY = { .song = -2 };

static void lyrics_clear(void) {
    for (int i = 0; i < LY.nsegs; i++) free(LY.segs[i]);
    free(LY.segs); free(LY.lines);
    LY.segs = NULL; LY.lines = NULL; LY.n = LY.nsegs = 0; LY.timed = 0;
}

static char *read_all(const char *path, long *len) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 512 * 1024) { fclose(f); return NULL; }
    char *b = malloc(n + 1);
    if (b && fread(b, 1, n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[n] = 0; *len = n; }
    return b;
}

static int valid_utf8(const uint8_t *s) {
    while (*s) {
        if (*s < 0x80) { s++; continue; }
        int k = (*s & 0xE0) == 0xC0 ? 1 : (*s & 0xF0) == 0xE0 ? 2 : (*s & 0xF8) == 0xF0 ? 3 : -1;
        if (k < 0) return 0;
        for (int i = 1; i <= k; i++) if ((s[i] & 0xC0) != 0x80) return 0;
        s += k + 1;
    }
    return 1;
}

/* Windows-1252 / Latin-1 text to UTF-8 */
static char *latin_to_utf8(const uint8_t *s) {
    static const uint16_t W[32] = { 0x20AC,0,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x0160,0x2039,0x0152,0,0x017D,0,
        0,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x02DC,0x2122,0x0161,0x203A,0x0153,0,0x017E,0x0178 };
    size_t n = strlen((const char *)s);
    char *o = malloc(n * 3 + 1), *p = o;
    for (; *s; s++) {
        uint32_t c = *s;
        if (c >= 0x80 && c < 0xA0) c = W[c - 0x80] ? W[c - 0x80] : '?';
        if (c < 0x80) *p++ = c;
        else if (c < 0x800) { *p++ = 0xC0 | c >> 6; *p++ = 0x80 | (c & 63); }
        else { *p++ = 0xE0 | c >> 12; *p++ = 0x80 | (c >> 6 & 63); *p++ = 0x80 | (c & 63); }
    }
    *p = 0;
    return o;
}

/* parse "mm:ss", "mm:ss.xx" or "mm:ss:xx"; returns ms or -1 */
static int parse_time(const char *t, int len) {
    int mm = 0, i = 0, digits = 0;
    while (i < len && isdigit((unsigned char)t[i])) { mm = mm * 10 + (t[i] - '0'); i++; digits++; }
    if (!digits || i >= len || t[i] != ':') return -1;
    i++;
    int ss = 0; digits = 0;
    while (i < len && isdigit((unsigned char)t[i])) { ss = ss * 10 + (t[i] - '0'); i++; digits++; }
    if (!digits) return -1;
    int frac = 0, scale = 1000;
    if (i < len && (t[i] == '.' || t[i] == ':')) {
        i++;
        while (i < len && isdigit((unsigned char)t[i])) { if (scale > 1) { scale /= 10; frac += (t[i] - '0') * scale; } i++; }
    }
    return i == len ? (mm * 60 + ss) * 1000 + frac : -1;
}

typedef struct { int ms; char *text; int order; } Raw;
static int cmp_raw(const void *a, const void *b) {
    const Raw *x = a, *y = b;
    return x->ms != y->ms ? x->ms - y->ms : x->order - y->order;
}

static void add_seg(const char *s, int len) {
    LY.segs = realloc(LY.segs, (LY.nsegs + 1) * sizeof(char *));
    char *c = malloc(len + 1); memcpy(c, s, len); c[len] = 0;
    LY.segs[LY.nsegs++] = c;
}

/* word-wrap one lyric line into segments no wider than maxw */
static void wrap(const char *t, int (*measure)(const char *), int maxw) {
    char buf[600];
    const char *p = t;
    while (*p) {
        while (*p == ' ') p++;
        if (!*p) break;
        int best = 0, i = 0;
        for (;;) {                       /* extend word by word */
            int j = i;
            while (p[j] == ' ') j++;
            while (p[j] && p[j] != ' ') j++;
            int n = j < (int)sizeof buf - 1 ? j : (int)sizeof buf - 1;
            memcpy(buf, p, n); buf[n] = 0;
            if (best && measure(buf) > maxw) break;
            best = j; i = j;
            if (!p[j]) break;
        }
        add_seg(p, best);
        p += best;
    }
}

void lyrics_load(int song, int (*measure)(const char *s), int maxw) {
    if (LY.song == song) return;
    lyrics_clear();
    LY.song = song;
    if (song < 0) return;

    char path[600]; long len = 0; char *txt = NULL;
    snprintf(path, sizeof path, "%s", LIB.songs[song].path);
    char *dot = strrchr(path, '.'), *sl = strrchr(path, '/');
    if (!dot || (sl && dot < sl)) dot = path + strlen(path);
    static const char *EXT[] = { ".lrc", ".LRC", ".Lrc", ".txt" };
    for (int k = 0; k < 4 && !txt; k++) { strcpy(dot, EXT[k]); txt = read_all(path, &len); }
    if (!txt) return;

    char *u = txt;
    if ((uint8_t)u[0] == 0xEF && (uint8_t)u[1] == 0xBB && (uint8_t)u[2] == 0xBF) u += 3;
    char *conv = NULL;
    if (!valid_utf8((uint8_t *)u)) { conv = latin_to_utf8((uint8_t *)u); u = conv; }

    Raw *raw = NULL; int nraw = 0, cap = 0, offset = 0, any_time = 0, order = 0;
    for (char *line = u, *next; line; line = next) {
        next = strchr(line, '\n');
        if (next) *next++ = 0;
        int l = strlen(line);
        while (l && (line[l - 1] == '\r' || line[l - 1] == ' ')) line[--l] = 0;
        int times[16], nt = 0, meta = 0;
        char *p = line;
        while (*p == '[') {
            char *e = strchr(p, ']'); if (!e) break;
            int ms = parse_time(p + 1, (int)(e - p - 1));
            if (ms >= 0) { if (nt < 16) times[nt++] = ms; }
            else {
                meta = 1;
                if (!strncmp(p + 1, "offset:", 7)) offset = atoi(p + 8);
            }
            p = e + 1;
        }
        if (meta && !nt) continue;                 /* [ar:], [ti:] ... */
        /* drop enhanced-LRC word timings <mm:ss.xx> */
        char clean[600]; int ci = 0;
        for (char *q = p; *q && ci < (int)sizeof clean - 1; q++) {
            if (*q == '<') { char *e = strchr(q, '>'); if (e && parse_time(q + 1, (int)(e - q - 1)) >= 0) { q = e; continue; } }
            clean[ci++] = *q;
        }
        clean[ci] = 0;
        char *c = clean; while (*c == ' ') c++;
        lib_sanitize_text(c);
        if (nt) any_time = 1;
        if (!nt) { times[0] = -1; nt = 1; }
        for (int k = 0; k < nt; k++) {
            if (nraw == cap) { cap = cap ? cap * 2 : 64; raw = realloc(raw, cap * sizeof *raw); }
            raw[nraw].ms = times[k]; raw[nraw].text = strdup(c); raw[nraw].order = order++; nraw++;
        }
    }
    free(txt); free(conv);

    LY.timed = any_time;
    if (any_time) {
        int k = 0;                                   /* keep only timed lines */
        for (int i = 0; i < nraw; i++) { if (raw[i].ms >= 0) raw[k++] = raw[i]; else free(raw[i].text); }
        nraw = k;
        qsort(raw, nraw, sizeof *raw, cmp_raw);
    } else {
        /* plain text: trim empty lines at the start and end */
        while (nraw && !raw[nraw - 1].text[0]) free(raw[--nraw].text);
        int k = 0; while (k < nraw && !raw[k].text[0]) free(raw[k++].text);
        memmove(raw, raw + k, (nraw - k) * sizeof *raw); nraw -= k;
    }
    LY.lines = malloc((nraw + 1) * sizeof(LyLine));
    for (int i = 0; i < nraw; i++) {
        LyLine *L = &LY.lines[LY.n++];
        L->ms = raw[i].ms >= 0 ? raw[i].ms - offset : -1;
        L->seg0 = LY.nsegs;
        const char *t = raw[i].text;
        if (!t[0]) t = LY.timed ? "\xE2\x80\xA2 \xE2\x80\xA2 \xE2\x80\xA2" : "";
        if (t[0]) wrap(t, measure, maxw); else add_seg("", 0);
        L->nseg = LY.nsegs - L->seg0;
        free(raw[i].text);
    }
    free(raw);
}

int lyrics_current(double pos) {
    if (!LY.timed) return -1;
    int ms = (int)(pos * 1000) + 150, cur = -1;      /* show a line a touch early, like karaoke */
    for (int i = 0; i < LY.n; i++) { if (LY.lines[i].ms <= ms) cur = i; else break; }
    return cur;
}
