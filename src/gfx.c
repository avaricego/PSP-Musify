/* Drawing helpers: fonts + text cache, icons, rounded shapes, album art cache. */
#include "gfx.h"
#include <SDL_image.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "assets_gen.h"
#ifdef __PSP__
#include <setjmp.h>
#include <jpeglib.h>
#endif

SDL_Renderer *R;
static TTF_Font *fonts[F_COUNT];
static int font_heights[F_COUNT];
static SDL_Texture *icons[IC_COUNT];
static uint32_t frame_no;

static const char *ICON_FILES[IC_COUNT] = { "play.png", "pause.png", "next.png", "prev.png", "shuffle.png", "repeat.png",
    "heart.png", "heart_fill.png", "home.png", "search.png", "library.png", "back.png", "note.png", "plus.png", "circle.png", "fade.png",
    "btn_x.png", "btn_o.png", "btn_sq.png", "btn_tri.png", "gear.png" };

static const EmbeddedAsset *asset(const char *name) {
    for (int i = 0; ASSETS[i].name; i++) if (!strcmp(ASSETS[i].name, name)) return &ASSETS[i];
    return NULL;
}

int gfx_init(SDL_Renderer *r) {
    R = r;
    static const struct { const char *file; int size; } F[F_COUNT] = {
        { "Figtree-Medium.ttf", 11 }, { "Figtree-Medium.ttf", 13 }, { "Figtree-Bold.ttf", 13 },
        { "Figtree-Bold.ttf", 16 }, { "Figtree-Bold.ttf", 22 } };
    for (int i = 0; i < F_COUNT; i++) {
        const EmbeddedAsset *a = asset(F[i].file);
        fonts[i] = TTF_OpenFontRW(SDL_RWFromConstMem(a->data, a->len), 1, F[i].size);
        if (!fonts[i]) { SDL_Log("font: %s", TTF_GetError()); return -1; }
        TTF_SetFontHinting(fonts[i], TTF_HINTING_LIGHT);
        font_heights[i] = TTF_FontHeight(fonts[i]);
    }
    for (int i = 0; i < IC_COUNT; i++) {
        const EmbeddedAsset *a = asset(ICON_FILES[i]);
        SDL_Surface *s = a ? IMG_Load_RW(SDL_RWFromConstMem(a->data, a->len), 1) : NULL;
        if (!s) { SDL_Log("icon %s: %s", ICON_FILES[i], IMG_GetError()); return -1; }
        icons[i] = SDL_CreateTextureFromSurface(R, s);
        SDL_FreeSurface(s);
        SDL_SetTextureBlendMode(icons[i], SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(icons[i], SDL_ScaleModeLinear);
    }
    return 0;
}

int gfx_has_glyph(uint32_t cp) { return TTF_GlyphIsProvided32(fonts[F_BODY], cp) && TTF_GlyphIsProvided32(fonts[F_H1], cp); }
int font_h(int f) { return font_heights[f]; }

/* ------------------------------------------------------------ primitives */
static Col with_alpha(Col c, int a) { c.a = a; return c; }

void fill(int x, int y, int w, int h, Col c) {
    if (w <= 0 || h <= 0) return;
    SDL_SetRenderDrawBlendMode(R, c.a < 255 ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, c.a);
    SDL_Rect rc = { x, y, w, h };
    SDL_RenderFillRect(R, &rc);
}

static void tex_draw(SDL_Texture *t, const SDL_Rect *src, int x, int y, int w, int h, Col c) {
    SDL_SetTextureColorMod(t, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(t, c.a);
    SDL_Rect d = { x, y, w, h };
    SDL_RenderCopy(R, t, src, &d);
}

void fill_round(int x, int y, int w, int h, int r, Col c) {
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    if (r <= 1) { fill(x, y, w, h, c); return; }
    fill(x + r, y, w - 2 * r, h, c);
    fill(x, y + r, r, h - 2 * r, c);
    fill(x + w - r, y + r, r, h - 2 * r, c);
    SDL_Texture *t = icons[IC_CIRCLE];
    SDL_Rect q[4] = { { 0, 0, 32, 32 }, { 32, 0, 32, 32 }, { 0, 32, 32, 32 }, { 32, 32, 32, 32 } };
    tex_draw(t, &q[0], x, y, r, r, c);
    tex_draw(t, &q[1], x + w - r, y, r, r, c);
    tex_draw(t, &q[2], x, y + h - r, r, r, c);
    tex_draw(t, &q[3], x + w - r, y + h - r, r, r, c);
}

void icon(int id, int x, int y, int size, Col c) { tex_draw(icons[id], NULL, x, y, size, size, c); }
void fade_rect(int x, int y, int w, int h, Col c) { tex_draw(icons[IC_FADE], NULL, x, y, w, h, c); }

/* ------------------------------------------------------------ text cache */
#define TCACHE 320
typedef struct { uint32_t hash; int font, maxw; char *s; SDL_Texture *t; int w, h, tw; uint32_t last; } TEnt;  /* w = text width, tw = texture width */
static TEnt tcache[TCACHE];

static uint32_t hash_str(const char *s, int font, int maxw) {
    uint32_t h = 2166136261u ^ (uint32_t)(font * 131 + maxw * 7919);
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    return h;
}

int text_w(int font, const char *s) { int w = 0, h; TTF_SizeUTF8(fonts[font], s, &w, &h); return w; }

static TEnt *text_get(int font, const char *s, int maxw) {
    uint32_t h = hash_str(s, font, maxw);
    TEnt *victim = &tcache[0];
    for (int i = 0; i < TCACHE; i++) {
        TEnt *e = &tcache[i];
        if (e->t && e->hash == h && e->font == font && e->maxw == maxw && !strcmp(e->s, s)) { e->last = frame_no; return e; }
        if (!e->t) { victim = e; }
        else if (victim->t && e->last < victim->last) victim = e;
    }
    if (victim->t) { SDL_DestroyTexture(victim->t); free(victim->s); victim->t = NULL; }
    char buf[600];
    snprintf(buf, sizeof buf, "%s", s);
    if (maxw > 0 && text_w(font, buf) > maxw) {
        /* ellipsize on a UTF-8 boundary */
        int lo = 0, hi = (int)strlen(buf), best = 0;
        char tmp[604];
        while (lo <= hi) {
            int mid = (lo + hi) / 2, m = mid;
            while (m > 0 && ((uint8_t)buf[m] & 0xC0) == 0x80) m--;
            memcpy(tmp, buf, m); strcpy(tmp + m, "\xE2\x80\xA6");
            if (text_w(font, tmp) <= maxw) { best = m; lo = mid + 1; } else hi = mid - 1;
        }
        while (best > 0 && buf[best - 1] == ' ') best--;
        strcpy(buf + best, "\xE2\x80\xA6");
    }
    SDL_Color white = { 255, 255, 255, 255 };
    SDL_Surface *surf = TTF_RenderUTF8_Blended(fonts[font], buf[0] ? buf : " ", white);
    if (!surf) return NULL;
    victim->w = surf->w; victim->h = surf->h;
    /* the PSP renders very narrow textures (e.g. a bold "I") wrongly: pad to >= 8 px, multiple of 4 */
    int pw = surf->w < 8 ? 8 : (surf->w + 3) & ~3;
    if (pw != surf->w) {
        SDL_Surface *p = SDL_CreateRGBSurfaceWithFormat(0, pw, surf->h, 32, SDL_PIXELFORMAT_ARGB8888);
        if (p) {
            SDL_FillRect(p, NULL, 0);
            SDL_SetSurfaceBlendMode(surf, SDL_BLENDMODE_NONE);
            SDL_BlitSurface(surf, NULL, p, NULL);
            SDL_FreeSurface(surf); surf = p;
        }
    }
    victim->tw = surf->w;
    victim->t = SDL_CreateTextureFromSurface(R, surf);
    SDL_FreeSurface(surf);
    SDL_SetTextureBlendMode(victim->t, SDL_BLENDMODE_BLEND);
    victim->hash = h; victim->font = font; victim->maxw = maxw; victim->s = xstrdup(s); victim->last = frame_no;
    return victim;
}

int text(int font, const char *s, int x, int y, Col c, int maxw, int align) {
    if (!s || !*s) return 0;
    TEnt *e = text_get(font, s, maxw);
    if (!e) return 0;
    if (align == ALIGN_C) x -= e->w / 2; else if (align == ALIGN_R) x -= e->w;
    tex_draw(e->t, NULL, x, y, e->tw, e->h, c);
    return e->w;
}

/* ------------------------------------------------------------ artwork */
static const int ART_PX[3] = { 56, 112, 176 };
#define ACACHE 64
typedef struct { int kind, id, size, state; SDL_Texture *t; Col avg; uint32_t last; } AEnt;   /* state 1 pending 2 ready 3 none */
static AEnt acache[ACACHE];

static AEnt *art_find(int kind, int id, int size, int create) {
    AEnt *victim = NULL;
    for (int i = 0; i < ACACHE; i++) {
        AEnt *e = &acache[i];
        if (e->state && e->kind == kind && e->id == id && e->size == size) { e->last = frame_no; return e; }
        if (!e->state) { if (!victim || victim->state) victim = e; }
        else if (!victim || (victim->state && e->last < victim->last)) victim = e;
    }
    if (!create || !victim) return NULL;
    if (victim->t) SDL_DestroyTexture(victim->t);
    memset(victim, 0, sizeof *victim);
    victim->kind = kind; victim->id = id; victim->size = size; victim->state = 1; victim->last = frame_no;
    victim->avg = RGB(0x404040);
    return victim;
}

SDL_Texture *art_get(int kind, int id, int size, Col *avg) {
    if (id < 0) return NULL;
    AEnt *e = art_find(kind, id, size, 1);
    if (avg && e->state == 2) *avg = e->avg;
    return e->state == 2 ? e->t : NULL;
}

int art_pending(void) {
    for (int i = 0; i < ACACHE; i++) if (acache[i].state == 1 && frame_no - acache[i].last < 3) return 1;
    return 0;
}

#ifdef __PSP__
/* JPEG with libjpeg's DCT scaling: decoding a 1000px cover at 1/4 size is ~10x faster */
struct jerr { struct jpeg_error_mgr pub; jmp_buf jb; };
static void jerr_exit(j_common_ptr c) { longjmp(((struct jerr *)c->err)->jb, 1); }
static SDL_Surface *load_jpeg_scaled(const uint8_t *data, size_t len, int want) {
    struct jpeg_decompress_struct ci; struct jerr je;
    SDL_Surface *volatile s = NULL;
    ci.err = jpeg_std_error(&je.pub); je.pub.error_exit = jerr_exit;
    if (setjmp(je.jb)) { jpeg_destroy_decompress(&ci); if (s) SDL_FreeSurface(s); return NULL; }
    jpeg_create_decompress(&ci);
    jpeg_mem_src(&ci, (unsigned char *)data, len);
    jpeg_read_header(&ci, TRUE);
    int side = ci.image_width < ci.image_height ? ci.image_width : ci.image_height;
    int denom = 1; while (denom < 8 && side / (denom * 2) >= want) denom *= 2;
    ci.scale_num = 1; ci.scale_denom = denom; ci.out_color_space = JCS_RGB;
    jpeg_start_decompress(&ci);
    s = SDL_CreateRGBSurfaceWithFormat(0, ci.output_width, ci.output_height, 24, SDL_PIXELFORMAT_RGB24);
    if (!s) { jpeg_destroy_decompress(&ci); return NULL; }
    while (ci.output_scanline < ci.output_height) {
        JSAMPROW row = (uint8_t *)s->pixels + ci.output_scanline * s->pitch;
        jpeg_read_scanlines(&ci, &row, 1);
    }
    jpeg_finish_decompress(&ci);
    jpeg_destroy_decompress(&ci);
    return s;
}
#endif

static SDL_Surface *load_bytes(const uint8_t *buf, size_t len, int want) {
    (void)want;
#ifdef __PSP__
    if (len > 3 && buf[0] == 0xFF && buf[1] == 0xD8) { SDL_Surface *s = load_jpeg_scaled(buf, len, want); if (s) return s; }
#endif
    return IMG_Load_RW(SDL_RWFromConstMem(buf, len), 1);
}

/* read len bytes at off (len 0 = whole file); returns malloc'd buffer, *outlen = bytes */
static uint8_t *read_file_part(const char *path, uint32_t off, uint32_t len, uint32_t *outlen) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    if (!len) { fseek(f, 0, SEEK_END); len = ftell(f); off = 0; }
    *outlen = len;
    uint8_t *buf = len && len < 8 * 1024 * 1024 ? malloc(len) : NULL;
    if (buf && (fseek(f, off, SEEK_SET) || fread(buf, 1, len, f) != len)) { free(buf); buf = NULL; }
    fclose(f);
    return buf;
}

static SDL_Surface *load_album_surface(int album, int want) {
    Album *a = &LIB.albums[album];
    SDL_Surface *s = NULL;
    uint8_t *buf = NULL; uint32_t len = 0;
    if (a->cover && (buf = read_file_part(a->cover, 0, 0, &len))) { s = load_bytes(buf, len, want); free(buf); }
    if (!s && a->art_song >= 0) {
        Song *so = &LIB.songs[a->art_song];
        if ((buf = read_file_part(so->path, so->art_off, so->art_len, &len))) { s = load_bytes(buf, len, want); free(buf); }
    }
    return s;
}

/* Area-average downscale of the centre square of src to n x n ARGB8888. */
static SDL_Surface *square_downscale(SDL_Surface *src, int n) {
    SDL_Surface *s = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_ARGB8888, 0);
    if (!s) return NULL;
    int side = s->w < s->h ? s->w : s->h, ox = (s->w - side) / 2, oy = (s->h - side) / 2;
    SDL_Surface *d = SDL_CreateRGBSurfaceWithFormat(0, n, n, 32, SDL_PIXELFORMAT_ARGB8888);
    for (int y = 0; y < n; y++) {
        int y0 = oy + y * side / n, y1 = oy + (y + 1) * side / n; if (y1 <= y0) y1 = y0 + 1;
        uint32_t *drow = (uint32_t *)((uint8_t *)d->pixels + y * d->pitch);
        for (int x = 0; x < n; x++) {
            int x0 = ox + x * side / n, x1 = ox + (x + 1) * side / n; if (x1 <= x0) x1 = x0 + 1;
            uint32_t r = 0, g = 0, b = 0, cnt = 0;
            int stepy = (y1 - y0) > 4 ? (y1 - y0) / 4 : 1, stepx = (x1 - x0) > 4 ? (x1 - x0) / 4 : 1;
            for (int yy = y0; yy < y1; yy += stepy) {
                uint32_t *row = (uint32_t *)((uint8_t *)s->pixels + yy * s->pitch);
                for (int xx = x0; xx < x1; xx += stepx) { uint32_t p = row[xx]; r += p >> 16 & 255; g += p >> 8 & 255; b += p & 255; cnt++; }
            }
            drow[x] = 0xFF000000u | (r / cnt) << 16 | (g / cnt) << 8 | (b / cnt);
        }
    }
    SDL_FreeSurface(s);
    return d;
}

static void mask_round(SDL_Surface *s, int radius) {
    int n = s->w;
    for (int y = 0; y < n; y++) {
        uint32_t *row = (uint32_t *)((uint8_t *)s->pixels + y * s->pitch);
        for (int x = 0; x < n; x++) {
            float cx = x < radius ? radius : x >= n - radius ? n - radius - 1 : x;
            float cy = y < radius ? radius : y >= n - radius ? n - radius - 1 : y;
            if (cx == x && cy == y) continue;
            float dx = x - cx, dy = y - cy, d = SDL_sqrtf(dx * dx + dy * dy) - radius + 0.5f;
            if (d <= 0) continue;
            int a = d >= 1 ? 0 : (int)((1 - d) * 255);
            row[x] = (row[x] & 0x00FFFFFFu) | (uint32_t)a << 24;
        }
    }
}

void art_pump(void) {
    AEnt *e = NULL;
    for (int i = 0; i < ACACHE; i++)
        if (acache[i].state == 1 && (!e || acache[i].last > e->last)) e = &acache[i];
    if (!e) return;
    int album = e->id;
    if (e->kind == 1) {
        Artist *ar = &LIB.artists[e->id]; album = -1;
        for (int k = 0; k < ar->nalbums; k++) {
            Album *al = &LIB.albums[ar->albums[k]];
            if (al->cover || al->art_song >= 0) { album = ar->albums[k]; break; }
        }
    }
    SDL_Surface *src = album >= 0 ? load_album_surface(album, ART_PX[e->size]) : NULL;
    if (!src) { e->state = 3; return; }
    int n = ART_PX[e->size];
    SDL_Surface *d = square_downscale(src, n);
    SDL_FreeSurface(src);
    if (!d) { e->state = 3; return; }
    /* average colour, nudged to be usable as a dark tint */
    uint32_t r = 0, g = 0, b = 0, *px = d->pixels;
    for (int i = 0; i < n * n; i += 7) { r += px[i] >> 16 & 255; g += px[i] >> 8 & 255; b += px[i] & 255; }
    int cnt = (n * n + 6) / 7;
    e->avg = (Col){ r / cnt, g / cnt, b / cnt, 255 };
    mask_round(d, e->kind == 1 ? n / 2 : (n > 100 ? 6 : 4));
    e->t = SDL_CreateTextureFromSurface(R, d);
    SDL_FreeSurface(d);
    if (!e->t) { e->state = 3; return; }
    SDL_SetTextureBlendMode(e->t, SDL_BLENDMODE_BLEND);
    SDL_SetTextureScaleMode(e->t, SDL_ScaleModeLinear);
    e->state = 2;
}

void art_draw(int kind, int id, int x, int y, int sz, int size_class) {
    SDL_Texture *t = art_get(kind, id, size_class, NULL);
    if (t) { tex_draw(t, NULL, x, y, sz, sz, RGB(0xFFFFFF)); return; }
    fill_round(x, y, sz, sz, kind == 1 ? sz / 2 : 4, RGB(0x333333));
    int is = sz * 4 / 9;
    icon(IC_NOTE, x + (sz - is) / 2, y + (sz - is) / 2, is, RGB(0x8a8a8a));
}

void gfx_frame_end(void) { frame_no++; }

void fade_rect_up(int x, int y, int w, int h, Col c) {
    SDL_SetTextureColorMod(icons[IC_FADE], c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(icons[IC_FADE], c.a);
    SDL_Rect d = { x, y, w, h };
    SDL_RenderCopyEx(R, icons[IC_FADE], NULL, &d, 0, NULL, SDL_FLIP_VERTICAL);
}

void icon_rot(int id, int x, int y, int size, double angle, Col c) {
    SDL_SetTextureColorMod(icons[id], c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(icons[id], c.a);
    SDL_Rect d = { x, y, size, size };
    SDL_RenderCopyEx(R, icons[id], NULL, &d, angle, NULL, SDL_FLIP_NONE);
}

int hint(int x, int y, int ic, const char *key, const char *label, Col c) {
    int w = 0;
    if (ic >= 0) { icon(ic, x, y + 1, 12, c); w = 15; }
    else {
        int kw = text_w(F_SMALL, key) + 8;
        fill_round(x, y, kw, 14, 3, with_alpha(c, 50));
        text(F_SMALL, key, x + 4, y, c, 0, ALIGN_L);
        w = kw + 4;
    }
    w += text(F_SMALL, label, x + w, y, c, 0, ALIGN_L);
    return w;
}
