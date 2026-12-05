/* User playlists, stored as .m3u files in <data dir>/playlists so other players can read them too. */
#include "common.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

Playlist *PLS;
int NPLS;

static void pl_dir(char *out, size_t n) { snprintf(out, n, "%s/playlists", DATA_DIR); }

static void safe_filename(const char *name, char *out, size_t n) {
    size_t k = 0;
    for (const char *p = name; *p && k + 1 < n; p++) {
        char c = *p;
        if (strchr("/\\:*?\"<>|", c) || (unsigned char)c < 32) c = '_';
        out[k++] = c;
    }
    out[k] = 0;
    if (!k) snprintf(out, n, "Playlist");
}

int pl_save(int i) {
    char dir[300]; pl_dir(dir, sizeof dir);
    mkdir(dir, 0777);
    Playlist *p = &PLS[i];
    FILE *f = fopen(p->file, "wb"); if (!f) return -1;
    fprintf(f, "#EXTM3U\n#PLAYLIST:%s\n", p->name);
    for (int k = 0; k < p->n; k++) {
        Song *s = &LIB.songs[p->songs[k]];
        fprintf(f, "#EXTINF:-1,%s - %s\n%s\n", s->artist, s->title, s->path);
    }
    fclose(f);
    return 0;
}

static int cmp_pl(const void *a, const void *b) { return str_icmp(((const Playlist *)a)->name, ((const Playlist *)b)->name); }

void pl_load_all(void) {
    char dir[300]; pl_dir(dir, sizeof dir);
    DIR *d = opendir(dir); if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        const char *ext = strrchr(e->d_name, '.');
        if (e->d_name[0] == '.' || !ext || (str_icmp(ext, ".m3u") && str_icmp(ext, ".m3u8"))) continue;
        char path[600]; snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        FILE *f = fopen(path, "rb"); if (!f) continue;
        PLS = realloc(PLS, (NPLS + 1) * sizeof(Playlist));
        Playlist *p = &PLS[NPLS++]; memset(p, 0, sizeof *p);
        snprintf(p->file, sizeof p->file, "%s", path);
        snprintf(p->name, sizeof p->name, "%.*s", (int)(ext - e->d_name), e->d_name);
        char line[700];
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            char *l = line;
            if ((uint8_t)l[0] == 0xEF && (uint8_t)l[1] == 0xBB && (uint8_t)l[2] == 0xBF) l += 3;
            if (!strncmp(l, "#PLAYLIST:", 10)) { snprintf(p->name, sizeof p->name, "%s", l + 10); continue; }
            if (!l[0] || l[0] == '#') continue;
            int s = lib_find_song(l);
            if (s < 0) {      /* relative path: resolve against the playlist folder's drive */
                char full[700]; snprintf(full, sizeof full, "%.4s/%s", DATA_DIR, l[0] == '/' ? l + 1 : l);
                s = lib_find_song(full);
            }
            if (s >= 0) { if (!(p->n & 15)) p->songs = realloc(p->songs, (p->n + 16) * sizeof(int)); p->songs[p->n++] = s; }
        }
        fclose(f);
        lib_sanitize_text(p->name);
    }
    closedir(d);
    qsort(PLS, NPLS, sizeof *PLS, cmp_pl);
}

int pl_find(const char *name) {
    for (int i = 0; i < NPLS; i++) if (!str_icmp(PLS[i].name, name)) return i;
    return -1;
}

static void unique_file(const char *name, char *out, size_t n) {
    char dir[300], base[80]; pl_dir(dir, sizeof dir);
    safe_filename(name, base, sizeof base);
    snprintf(out, n, "%s/%s.m3u", dir, base);
    for (int k = 2; k < 100; k++) {
        struct stat st; if (stat(out, &st)) return;
        snprintf(out, n, "%s/%s (%d).m3u", dir, base, k);
    }
}

int pl_create(const char *name) {
    PLS = realloc(PLS, (NPLS + 1) * sizeof(Playlist));
    Playlist *p = &PLS[NPLS]; memset(p, 0, sizeof *p);
    snprintf(p->name, sizeof p->name, "%s", name);
    unique_file(name, p->file, sizeof p->file);
    NPLS++;
    pl_save(NPLS - 1);
    return NPLS - 1;
}

void pl_rename(int i, const char *name) {
    Playlist *p = &PLS[i];
    char nf[300], dir[300], base[80];
    snprintf(p->name, sizeof p->name, "%s", name);
    pl_dir(dir, sizeof dir); safe_filename(name, base, sizeof base);
    snprintf(nf, sizeof nf, "%s/%s.m3u", dir, base);
    if (str_icmp(nf, p->file)) unique_file(name, nf, sizeof nf);
    if (strcmp(nf, p->file)) { remove(p->file); snprintf(p->file, sizeof p->file, "%s", nf); }
    pl_save(i);
}

void pl_delete(int i) {
    remove(PLS[i].file);
    free(PLS[i].songs);
    memmove(PLS + i, PLS + i + 1, (NPLS - i - 1) * sizeof(Playlist));
    NPLS--;
}

int pl_add(int i, int song) {          /* returns 0 if it was already there */
    Playlist *p = &PLS[i];
    for (int k = 0; k < p->n; k++) if (p->songs[k] == song) return 0;
    if (!(p->n & 15)) p->songs = realloc(p->songs, (p->n + 16) * sizeof(int));
    p->songs[p->n++] = song;
    pl_save(i);
    return 1;
}

void pl_remove_at(int i, int pos) {
    Playlist *p = &PLS[i];
    if (pos < 0 || pos >= p->n) return;
    memmove(p->songs + pos, p->songs + pos + 1, (p->n - pos - 1) * sizeof(int));
    p->n--;
    pl_save(i);
}

void pl_move(int i, int pos, int dir) {
    Playlist *p = &PLS[i];
    int to = pos + dir;
    if (pos < 0 || pos >= p->n || to < 0 || to >= p->n) return;
    int t = p->songs[pos]; p->songs[pos] = p->songs[to]; p->songs[to] = t;
    pl_save(i);
}
