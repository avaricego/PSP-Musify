/* Music library: folder scan, ID3 tags, cache, albums/artists, liked songs. */
#include "common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <sys/stat.h>

Library LIB;
char DATA_DIR[256] = ".";

/* ------------------------------------------------------------ util */
void *xmalloc(size_t n) { void *p = malloc(n ? n : 1); if (!p) { SDL_Log("out of memory"); exit(1); } return p; }
char *xstrdup(const char *s) { size_t n = strlen(s ? s : ""); char *p = xmalloc(n + 1); memcpy(p, s ? s : "", n + 1); return p; }

static int lower_ascii(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
int str_icmp(const char *a, const char *b) {
    for (;; a++, b++) {
        int x = lower_ascii((unsigned char)*a), y = lower_ascii((unsigned char)*b);
        if (x != y || !x) return x - y;
    }
}
int str_icontains(const char *hay, const char *needle) {
    if (!*needle) return 1;
    for (; *hay; hay++) {
        const char *h = hay, *n = needle;
        while (*h && *n && lower_ascii((unsigned char)*h) == lower_ascii((unsigned char)*n)) h++, n++;
        if (!*n) return 1;
    }
    return 0;
}

/* ------------------------------------------------------------ text decoding */
typedef struct { char *p; int n, cap; } Buf;
static void put_utf8(Buf *b, uint32_t c) {
    char t[4]; int k;
    if (c < 0x80) { t[0] = c; k = 1; }
    else if (c < 0x800) { t[0] = 0xC0 | c >> 6; t[1] = 0x80 | (c & 63); k = 2; }
    else if (c < 0x10000) { t[0] = 0xE0 | c >> 12; t[1] = 0x80 | (c >> 6 & 63); t[2] = 0x80 | (c & 63); k = 3; }
    else { t[0] = 0xF0 | c >> 18; t[1] = 0x80 | (c >> 12 & 63); t[2] = 0x80 | (c >> 6 & 63); t[3] = 0x80 | (c & 63); k = 4; }
    if (b->n + k < b->cap) { memcpy(b->p + b->n, t, k); b->n += k; }
}
static const uint16_t CP1252[32] = {
    0x20AC,0,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x0160,0x2039,0x0152,0,0x017D,0,
    0,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x02DC,0x2122,0x0161,0x203A,0x0153,0,0x017E,0x0178 };

/* Decode an ID3 text field (encoding byte already split off) to UTF-8. */
static void id3_text(int enc, const uint8_t *s, int len, char *out, int outsz) {
    Buf b = { out, 0, outsz };
    int i = 0;
    if (enc == 1 || enc == 2) {
        int be = enc == 2;
        if (len >= 2 && s[0] == 0xFF && s[1] == 0xFE) { be = 0; i = 2; }
        else if (len >= 2 && s[0] == 0xFE && s[1] == 0xFF) { be = 1; i = 2; }
        while (i + 1 < len) {
            uint32_t c = be ? (s[i] << 8 | s[i + 1]) : (s[i + 1] << 8 | s[i]); i += 2;
            if (c >= 0xD800 && c < 0xDC00 && i + 1 < len) {
                uint32_t d = be ? (s[i] << 8 | s[i + 1]) : (s[i + 1] << 8 | s[i]);
                if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i += 2; }
            }
            if (!c) break;
            if (c == 0xFEFF) continue;
            put_utf8(&b, c < 0x20 ? ' ' : c);
        }
    } else if (enc == 3) {
        while (i < len && s[i]) { if (b.n + 1 < b.cap) b.p[b.n++] = s[i] < 0x20 ? ' ' : s[i]; i++; }
        if (b.n >= 3 && (uint8_t)b.p[0] == 0xEF && (uint8_t)b.p[1] == 0xBB && (uint8_t)b.p[2] == 0xBF) { memmove(b.p, b.p + 3, b.n - 3); b.n -= 3; }
    } else {
        for (; i < len && s[i]; i++) {
            uint32_t c = s[i];
            if (c >= 0x80 && c < 0xA0) c = CP1252[c - 0x80] ? CP1252[c - 0x80] : '?';
            put_utf8(&b, c < 0x20 ? ' ' : c);
        }
    }
    b.p[b.n] = 0;
    /* trim */
    while (b.n && b.p[b.n - 1] == ' ') b.p[--b.n] = 0;
    int k = 0; while (b.p[k] == ' ') k++;
    if (k) memmove(b.p, b.p + k, b.n - k + 1);
}

/* ------------------------------------------------------------ ID3 parsing */
typedef struct {
    char title[160], artist[128], album[128], albumartist[128];
    int track; uint32_t art_off, art_len; int art_type;
} Tags;

static uint32_t syncsafe(const uint8_t *p) { return (p[0] & 127) << 21 | (p[1] & 127) << 14 | (p[2] & 127) << 7 | (p[3] & 127); }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

static void read_id3v2(FILE *f, Tags *t) {
    uint8_t h[10];
    if (fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3)) return;
    int ver = h[3], flags = h[5];
    uint32_t tagsz = syncsafe(h + 6), pos = 10, end = 10 + tagsz;
    if (ver < 2 || ver > 4) return;
    int unsync = (flags & 0x80) && ver < 4;
    if ((flags & 0x40) && ver >= 3) {
        uint8_t e[4]; if (fread(e, 1, 4, f) != 4) return;
        pos += ver == 4 ? syncsafe(e) : be32(e) + 4;
    }
    static uint8_t data[1024];
    while (pos + (ver == 2 ? 6 : 10) <= end) {
        uint8_t fh[10]; char id[5] = {0}; uint32_t fsz; int hl = ver == 2 ? 6 : 10;
        if (fseek(f, pos, SEEK_SET) || fread(fh, 1, hl, f) != (size_t)hl) break;
        if (!fh[0]) break;
        if (ver == 2) { memcpy(id, fh, 3); fsz = fh[3] << 16 | fh[4] << 8 | fh[5]; }
        else { memcpy(id, fh, 4); fsz = ver == 4 ? syncsafe(fh + 4) : be32(fh + 4); }
        for (int k = 0; id[k]; k++) if (!isalnum((unsigned char)id[k])) { fsz = 0; break; }
        if (!fsz || pos + hl + fsz > end) break;
        uint32_t dpos = pos + hl;
        pos = dpos + fsz;
        int fflags = ver == 2 ? 0 : fh[9];
        if (ver == 4 && (fflags & 0x0C)) continue;      /* compressed/encrypted */
        if (ver == 3 && (fflags & 0xC0)) continue;
        int skip = (ver == 4 && (fflags & 0x01)) ? 4 : 0; /* data length indicator */
        char *dst = NULL; int dsz = 0;
        if (!strcmp(id, "TIT2") || !strcmp(id, "TT2")) { dst = t->title; dsz = sizeof t->title; }
        else if (!strcmp(id, "TPE1") || !strcmp(id, "TP1")) { dst = t->artist; dsz = sizeof t->artist; }
        else if (!strcmp(id, "TALB") || !strcmp(id, "TAL")) { dst = t->album; dsz = sizeof t->album; }
        else if (!strcmp(id, "TPE2") || !strcmp(id, "TP2")) { dst = t->albumartist; dsz = sizeof t->albumartist; }
        if (dst || !strcmp(id, "TRCK") || !strcmp(id, "TRK")) {
            uint32_t n = fsz - skip; if (n > sizeof data) n = sizeof data;
            if (n < 2 || fread(data, 1, skip, f) != (size_t)skip || fread(data, 1, n, f) != n) continue;
            if (dst) { if (!*dst) id3_text(data[0], data + 1, n - 1, dst, dsz); }
            else { char tr[16]; id3_text(data[0], data + 1, n - 1, tr, sizeof tr); t->track = atoi(tr); }
        } else if ((!strcmp(id, "APIC") || !strcmp(id, "PIC")) && !unsync && !skip) {
            uint32_t n = fsz < 300 ? fsz : 300;
            if (fread(data, 1, n, f) != n) continue;
            int enc = data[0], i = 1, type;
            if (ver == 2) i = 4; else { while (i < (int)n && data[i]) i++; i++; }
            if (i >= (int)n) continue;
            type = data[i++];
            if (enc == 1 || enc == 2) { while (i + 1 < (int)n && (data[i] || data[i + 1])) i += 2; i += 2; }
            else { while (i < (int)n && data[i]) i++; i++; }
            if (i >= (int)n) continue;
            if (!t->art_len || (type == 3 && t->art_type != 3)) {
                t->art_off = dpos + i; t->art_len = fsz - i; t->art_type = type;
            }
        }
    }
}

static void read_id3v1(FILE *f, Tags *t) {
    uint8_t b[128];
    if (fseek(f, -128, SEEK_END) || fread(b, 1, 128, f) != 128 || memcmp(b, "TAG", 3)) return;
    if (!t->title[0]) id3_text(0, b + 3, 30, t->title, sizeof t->title);
    if (!t->artist[0]) id3_text(0, b + 33, 30, t->artist, sizeof t->artist);
    if (!t->album[0]) id3_text(0, b + 63, 30, t->album, sizeof t->album);
    if (!t->track && b[125] == 0 && b[126]) t->track = b[126];
}

/* ------------------------------------------------------------ cache */
typedef struct { char *path; uint32_t size, mtime; Tags t; } CacheEnt;
static CacheEnt *cache; static int ncache;

static void clean_field(char *s) { for (; *s; s++) if (*s == '\t' || *s == '\n' || *s == '\r') *s = ' '; }

static void cache_load(void) {
    char p[300]; snprintf(p, sizeof p, "%s/library.cache", DATA_DIR);
    FILE *f = fopen(p, "rb"); if (!f) return;
    static char line[2048];
    if (!fgets(line, sizeof line, f) || strncmp(line, "TUGTOG1", 7)) { fclose(f); return; }
    int cap = 256; cache = xmalloc(cap * sizeof *cache);
    while (fgets(line, sizeof line, f)) {
        char *fld[10]; int k = 0; char *s = line;
        line[strcspn(line, "\r\n")] = 0;
        while (k < 10) { fld[k++] = s; s = strchr(s, '\t'); if (!s) break; *s++ = 0; }
        if (k != 10) continue;
        if (ncache == cap) { cap *= 2; cache = realloc(cache, cap * sizeof *cache); }
        CacheEnt *c = &cache[ncache++]; memset(c, 0, sizeof *c);
        c->path = xstrdup(fld[0]); c->size = strtoul(fld[1], 0, 10); c->mtime = strtoul(fld[2], 0, 10);
        snprintf(c->t.title, sizeof c->t.title, "%s", fld[3]); snprintf(c->t.artist, sizeof c->t.artist, "%s", fld[4]);
        snprintf(c->t.album, sizeof c->t.album, "%s", fld[5]); snprintf(c->t.albumartist, sizeof c->t.albumartist, "%s", fld[6]);
        c->t.track = atoi(fld[7]); c->t.art_off = strtoul(fld[8], 0, 10); c->t.art_len = strtoul(fld[9], 0, 10);
    }
    fclose(f);
}
static int cache_cmp(const void *a, const void *b) { return strcmp(((const CacheEnt *)a)->path, ((const CacheEnt *)b)->path); }
static CacheEnt *cache_find(const char *path) {
    CacheEnt key; key.path = (char *)path;
    return ncache ? bsearch(&key, cache, ncache, sizeof *cache, cache_cmp) : NULL;
}

/* ------------------------------------------------------------ scan */
typedef struct { char *path; uint32_t size, mtime; } FileEnt;
static FileEnt *files; static int nfiles, capfiles;

static int is_audio(const char *n) {
    const char *e = strrchr(n, '.'); if (!e) return 0;
    return !str_icmp(e, ".mp3");
}
/* ---- simple string set: stops the scan from visiting a folder or file twice ---- */
typedef struct { char **v; int n, cap; } StrSet;
static StrSet seen_dirs, seen_files;
static FILE *scan_log;
static uint32_t str_hash(const char *s) { uint32_t h = 2166136261u; while (*s) { h ^= (uint8_t)lower_ascii((uint8_t)*s++); h *= 16777619u; } return h; }
static int set_add(StrSet *st, const char *key) {      /* returns 0 if already present */
    if (st->n * 2 >= st->cap) {
        int ncap = st->cap ? st->cap * 2 : 1024; char **nv = calloc(ncap, sizeof(char *));
        for (int i = 0; i < st->cap; i++) if (st->v[i]) {
            uint32_t h = str_hash(st->v[i]) & (ncap - 1);
            while (nv[h]) h = (h + 1) & (ncap - 1);
            nv[h] = st->v[i];
        }
        free(st->v); st->v = nv; st->cap = ncap;
    }
    uint32_t h = str_hash(key) & (st->cap - 1);
    while (st->v[h]) { if (!str_icmp(st->v[h], key)) return 0; h = (h + 1) & (st->cap - 1); }
    st->v[h] = xstrdup(key); st->n++;
    return 1;
}

static void scan_dir(const char *dir, int depth, ProgressFn progress) {
    if (depth > 8) return;
    if (!set_add(&seen_dirs, dir)) return;               /* already scanned (loops, odd dir entries) */
    if (scan_log) fprintf(scan_log, "%s\n", dir);
    DIR *d = opendir(dir); if (!d) return;
    struct dirent *e;
    char path[512];
    while ((e = readdir(d))) {
        const char *nm = e->d_name;
        if (!nm[0] || nm[0] == '.' || strchr(nm, '/')) continue;
        int dl = strlen(dir);
        snprintf(path, sizeof path, (dl && dir[dl - 1] == '/') ? "%s%s" : "%s/%s", dir, nm);
        struct stat st; if (stat(path, &st)) continue;
        if (S_ISDIR(st.st_mode)) scan_dir(path, depth + 1, progress);
        else if (is_audio(nm)) {
            /* same file seen through another drive letter (ms0:/ef0: can point to the same storage) */
            /* name + size + date identifies the physical file however we reached it */
            char key[300]; snprintf(key, sizeof key, "%s|%ld|%ld", nm, (long)st.st_size, (long)st.st_mtime);
            if (!set_add(&seen_files, key)) continue;
            if (nfiles == capfiles) { capfiles = capfiles ? capfiles * 2 : 256; files = realloc(files, capfiles * sizeof *files); }
            files[nfiles].path = xstrdup(path); files[nfiles].size = st.st_size; files[nfiles].mtime = (uint32_t)st.st_mtime; nfiles++;
            if (progress && nfiles % 16 == 0) progress(nfiles, NULL);
        }
    }
    closedir(d);
}

static const char *basename_of(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static char *dirname_of(const char *p) {
    char *d = xstrdup(p); char *s = strrchr(d, '/'); if (s) *s = 0; return d;
}

static int find_or_add_album(const char *name, const char *dir) {
    for (int i = LIB.nalbums - 1; i >= 0; i--)
        if (!strcmp(LIB.albums[i].name, name) && !strcmp(LIB.albums[i].dir, dir)) return i;
    static int cap; if (LIB.nalbums == cap) { cap = cap ? cap * 2 : 64; LIB.albums = realloc(LIB.albums, cap * sizeof *LIB.albums); }
    Album *a = &LIB.albums[LIB.nalbums]; memset(a, 0, sizeof *a);
    a->name = xstrdup(name); a->dir = xstrdup(dir); a->art_song = -1;
    return LIB.nalbums++;
}
static int find_or_add_artist(const char *name) {
    for (int i = 0; i < LIB.nartists; i++) if (!str_icmp(LIB.artists[i].name, name)) return i;
    static int cap; if (LIB.nartists == cap) { cap = cap ? cap * 2 : 64; LIB.artists = realloc(LIB.artists, cap * sizeof *LIB.artists); }
    Artist *a = &LIB.artists[LIB.nartists]; memset(a, 0, sizeof *a);
    a->name = xstrdup(name);
    return LIB.nartists++;
}
static void push_int(int **arr, int *n, int v) { if (!(*n & 15)) *arr = realloc(*arr, (*n + 16) * sizeof(int)); (*arr)[(*n)++] = v; }

static int cmp_title(const void *a, const void *b) {
    int r = str_icmp(LIB.songs[*(const int *)a].title, LIB.songs[*(const int *)b].title);
    return r ? r : *(const int *)a - *(const int *)b;
}
static int cmp_album(const void *a, const void *b) { return str_icmp(LIB.albums[*(const int *)a].name, LIB.albums[*(const int *)b].name); }
static int cmp_artist(const void *a, const void *b) { return str_icmp(LIB.artists[*(const int *)a].name, LIB.artists[*(const int *)b].name); }
static int cmp_track(const void *a, const void *b) {
    const Song *x = &LIB.songs[*(const int *)a], *y = &LIB.songs[*(const int *)b];
    if (x->track != y->track) return (x->track ? x->track : 9999) - (y->track ? y->track : 9999);
    return strcmp(x->path, y->path);
}
static int cmp_artist_song(const void *a, const void *b) {
    const Song *x = &LIB.songs[*(const int *)a], *y = &LIB.songs[*(const int *)b];
    int r = str_icmp(LIB.albums[x->album_id].name, LIB.albums[y->album_id].name);
    return r ? r : cmp_track(a, b);
}

static const char *COVER_NAMES[] = { "cover.jpg", "folder.jpg", "front.jpg", "albumart.jpg", "cover.png", "folder.png", "cover.jpeg", NULL };

static void build_index(void) {
    for (int i = 0; i < LIB.nsongs; i++) {
        Song *s = &LIB.songs[i];
        char *dir = dirname_of(s->path);
        const char *aname = s->album[0] ? s->album : basename_of(dir);
        if (!s->album[0] && !str_icmp(aname, "MUSIC")) aname = "Unsorted";
        if (!s->album[0]) { free(s->album); s->album = xstrdup(aname); }
        s->album_id = find_or_add_album(s->album, dir);
        s->artist_id = find_or_add_artist(s->artist);
        Album *a = &LIB.albums[s->album_id];
        push_int(&a->songs, &a->n, i);
        if (a->art_song < 0 && s->art_len) a->art_song = i;
        free(dir);
    }
    for (int i = 0; i < LIB.nalbums; i++) {
        Album *a = &LIB.albums[i];
        qsort(a->songs, a->n, sizeof(int), cmp_track);
        /* album artist: TPE2, else common artist, else Various Artists */
        const Song *f = &LIB.songs[a->songs[0]];
        const char *art = f->albumartist[0] ? f->albumartist : f->artist;
        for (int k = 1; k < a->n && !f->albumartist[0]; k++)
            if (str_icmp(LIB.songs[a->songs[k]].artist, f->artist)) { art = "Various Artists"; break; }
        a->artist = xstrdup(art);
        /* a folder image only belongs to this album if no other album shares the folder;
           otherwise (e.g. everything in one MUSIC folder) use the art embedded in the MP3s */
        int shared = 0;
        for (int j = 0; j < LIB.nalbums && !shared; j++)
            if (j != i && !strcmp(LIB.albums[j].dir, a->dir)) shared = 1;
        for (int k = 0; COVER_NAMES[k] && !(shared && a->art_song >= 0); k++) {
            char p[512]; struct stat st;
            snprintf(p, sizeof p, "%s/%s", a->dir, COVER_NAMES[k]);
            if (!stat(p, &st)) { a->cover = xstrdup(p); break; }
        }
        for (int k = 0; k < a->n; k++) {
            Artist *ar = &LIB.artists[LIB.songs[a->songs[k]].artist_id];
            int has = 0; for (int j = 0; j < ar->nalbums; j++) if (ar->albums[j] == i) has = 1;
            if (!has) push_int(&ar->albums, &ar->nalbums, i);
        }
    }
    for (int i = 0; i < LIB.nsongs; i++) push_int(&LIB.artists[LIB.songs[i].artist_id].songs, &LIB.artists[LIB.songs[i].artist_id].n, i);
    for (int i = 0; i < LIB.nartists; i++) qsort(LIB.artists[i].songs, LIB.artists[i].n, sizeof(int), cmp_artist_song);

    LIB.by_title = xmalloc(LIB.nsongs * sizeof(int));
    for (int i = 0; i < LIB.nsongs; i++) LIB.by_title[i] = i;
    qsort(LIB.by_title, LIB.nsongs, sizeof(int), cmp_title);
    LIB.by_album = xmalloc(LIB.nalbums * sizeof(int));
    for (int i = 0; i < LIB.nalbums; i++) LIB.by_album[i] = i;
    qsort(LIB.by_album, LIB.nalbums, sizeof(int), cmp_album);
    LIB.by_artist = xmalloc(LIB.nartists * sizeof(int));
    for (int i = 0; i < LIB.nartists; i++) LIB.by_artist[i] = i;
    qsort(LIB.by_artist, LIB.nartists, sizeof(int), cmp_artist);
}

/* ------------------------------------------------------------ liked */
static char **liked_paths; static int nliked_paths;

static void liked_load(void) {
    char p[300]; snprintf(p, sizeof p, "%s/liked.txt", DATA_DIR);
    FILE *f = fopen(p, "rb"); if (!f) return;
    char line[600];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0]) continue;
        liked_paths = realloc(liked_paths, (nliked_paths + 1) * sizeof(char *));
        liked_paths[nliked_paths++] = xstrdup(line);
    }
    fclose(f);
}
static void liked_save(void) {
    char p[300]; snprintf(p, sizeof p, "%s/liked.txt", DATA_DIR);
    FILE *f = fopen(p, "wb"); if (!f) return;
    for (int i = 0; i < nliked_paths; i++) fprintf(f, "%s\n", liked_paths[i]);
    fclose(f);
}
int lib_find_song(const char *path) {
    for (int i = 0; i < LIB.nsongs; i++) if (!strcmp(LIB.songs[i].path, path)) return i;
    return -1;
}
void lib_rebuild_liked(void) {
    free(LIB.liked); LIB.liked = xmalloc((nliked_paths + 1) * sizeof(int)); LIB.nliked = 0;
    for (int i = 0; i < LIB.nsongs; i++) LIB.songs[i].liked = 0;
    for (int k = nliked_paths - 1; k >= 0; k--) {       /* newest first */
        int s = lib_find_song(liked_paths[k]);
        if (s >= 0 && !LIB.songs[s].liked) { LIB.songs[s].liked = 1; LIB.liked[LIB.nliked++] = s; }
    }
}
void lib_toggle_like(int song) {
    if (song < 0 || song >= LIB.nsongs) return;
    Song *s = &LIB.songs[song];
    if (s->liked) {
        for (int k = 0; k < nliked_paths; k++)
            if (!strcmp(liked_paths[k], s->path)) { free(liked_paths[k]); memmove(liked_paths + k, liked_paths + k + 1, (nliked_paths - k - 1) * sizeof(char *)); nliked_paths--; k--; }
    } else {
        liked_paths = realloc(liked_paths, (nliked_paths + 1) * sizeof(char *));
        liked_paths[nliked_paths++] = xstrdup(s->path);
    }
    liked_save();
    lib_rebuild_liked();
}

/* ------------------------------------------------------------ load */
static int cmp_file(const void *a, const void *b) { return str_icmp(((const FileEnt *)a)->path, ((const FileEnt *)b)->path); }

void lib_load(const char **roots, int nroots, ProgressFn progress) {
    cache_load();
    qsort(cache, ncache, sizeof *cache, cache_cmp);
    char lp[300]; snprintf(lp, sizeof lp, "%s/scan_log.txt", DATA_DIR);
    scan_log = fopen(lp, "wb");                              /* list of scanned folders, for troubleshooting */
    for (int r = 0; r < nroots; r++) scan_dir(roots[r], 0, progress);
    if (scan_log) { fprintf(scan_log, "%d songs\n", nfiles); fclose(scan_log); scan_log = NULL; }
    qsort(files, nfiles, sizeof *files, cmp_file);
    LIB.songs = xmalloc((nfiles + 1) * sizeof(Song));
    int fresh = 0;
    for (int i = 0; i < nfiles; i++) {
        FileEnt *fe = &files[i];
        Tags t; memset(&t, 0, sizeof t);
        CacheEnt *c = cache_find(fe->path);
        if (c && c->size == fe->size && c->mtime == fe->mtime) t = c->t;
        else {
            FILE *f = fopen(fe->path, "rb");
            if (f) { read_id3v2(f, &t); if (!t.title[0] || !t.artist[0]) read_id3v1(f, &t); fclose(f); }
            fresh++;
            if (progress && fresh % 4 == 0) { char m[64]; snprintf(m, sizeof m, "Reading tags %d / %d", i + 1, nfiles); progress(nfiles, m); }
        }
        if (!t.title[0]) {
            snprintf(t.title, sizeof t.title, "%s", basename_of(fe->path));
            char *dot = strrchr(t.title, '.'); if (dot) *dot = 0;
        }
        if (!t.artist[0]) snprintf(t.artist, sizeof t.artist, "Unknown Artist");
        clean_field(t.title); clean_field(t.artist); clean_field(t.album); clean_field(t.albumartist);
        Song *s = &LIB.songs[LIB.nsongs++]; memset(s, 0, sizeof *s);
        s->path = fe->path; s->title = xstrdup(t.title); s->artist = xstrdup(t.artist);
        s->album = xstrdup(t.album); s->albumartist = xstrdup(t.albumartist);
        s->track = t.track; s->art_off = t.art_off; s->art_len = t.art_len; s->size = fe->size; s->mtime = fe->mtime;
    }
    /* write cache (raw tags, before index building changes anything) */
    if (fresh || ncache != LIB.nsongs) {
        char p[300]; snprintf(p, sizeof p, "%s/library.cache", DATA_DIR);
        FILE *f = fopen(p, "wb");
        if (f) {
            fprintf(f, "TUGTOG1\n");
            for (int i = 0; i < LIB.nsongs; i++) {
                Song *s = &LIB.songs[i];
                fprintf(f, "%s\t%u\t%u\t%s\t%s\t%s\t%s\t%d\t%u\t%u\n", s->path, (unsigned)s->size, (unsigned)s->mtime,
                        s->title, s->artist, s->album, s->albumartist, s->track, (unsigned)s->art_off, (unsigned)s->art_len);
            }
            fclose(f);
        }
    }
    for (int i = 0; i < ncache; i++) free(cache[i].path);
    free(cache); cache = NULL; ncache = 0;
    build_index();
    liked_load();
    lib_rebuild_liked();
}

/* ------------------------------------------------------------ glyph fallback */
static uint32_t fold_cp(uint32_t c) {
    switch (c) {
    case 0x2018: case 0x2019: case 0x201A: case 0x201B: case 0x2032: case 0xB4: return '\'';
    case 0x201C: case 0x201D: case 0x201E: case 0x2033: return '"';
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: case 0x2212: return '-';
    case 0x2026: return '.';
    case 0x0394: case 0x2206: case 0x039B: case 0x0391: return 'A';
    case 0x03A3: return 'E';
    case 0x00A0: return ' ';
    }
    return 0;
}
static void sanitize_str(char *s, int (*has)(uint32_t)) {
    uint8_t *r = (uint8_t *)s; char out[512]; Buf b = { out, 0, sizeof out };
    while (*r) {
        uint32_t c; int k;
        if (*r < 0x80) { c = *r; k = 1; }
        else if ((*r & 0xE0) == 0xC0 && (r[1] & 0xC0) == 0x80) { c = (*r & 31) << 6 | (r[1] & 63); k = 2; }
        else if ((*r & 0xF0) == 0xE0 && (r[1] & 0xC0) == 0x80 && (r[2] & 0xC0) == 0x80) { c = (*r & 15) << 12 | (r[1] & 63) << 6 | (r[2] & 63); k = 3; }
        else if ((*r & 0xF8) == 0xF0 && (r[1] & 0xC0) == 0x80 && (r[2] & 0xC0) == 0x80 && (r[3] & 0xC0) == 0x80) { c = (*r & 7) << 18 | (r[1] & 63) << 12 | (r[2] & 63) << 6 | (r[3] & 63); k = 4; }
        else { c = '?'; k = 1; }
        r += k;
        if (c >= 0x80 && !has(c)) {
            uint32_t f = fold_cp(c);
            if (f) c = f;
            else { if (b.n && b.p[b.n - 1] == '?') continue; c = '?'; }
        }
        put_utf8(&b, c);
    }
    b.p[b.n] = 0;
    strcpy(s, out);   /* never longer: folds only shrink, '?' replaces >=2 bytes */
}
static int (*glyph_fn)(uint32_t);
void lib_sanitize_text(char *s) { if (glyph_fn && s) sanitize_str(s, glyph_fn); }
void lib_sanitize(int (*has_glyph)(uint32_t)) {
    glyph_fn = has_glyph;
    for (int i = 0; i < LIB.nsongs; i++) {
        Song *s = &LIB.songs[i];
        sanitize_str(s->title, has_glyph); sanitize_str(s->artist, has_glyph);
        sanitize_str(s->album, has_glyph);
    }
    for (int i = 0; i < LIB.nalbums; i++) { sanitize_str(LIB.albums[i].name, has_glyph); sanitize_str(LIB.albums[i].artist, has_glyph); }
    for (int i = 0; i < LIB.nartists; i++) sanitize_str(LIB.artists[i].name, has_glyph);
}
