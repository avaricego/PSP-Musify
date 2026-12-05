#ifndef TUGTOG_GFX_H
#define TUGTOG_GFX_H
#include "common.h"

typedef struct { uint8_t r, g, b, a; } Col;
#define RGB(x) ((Col){ (x) >> 16 & 255, (x) >> 8 & 255, (x) & 255, 255 })
#define RGBA(x, a) ((Col){ (x) >> 16 & 255, (x) >> 8 & 255, (x) & 255, (a) })

enum { F_SMALL, F_BODY, F_BOLD, F_TITLE, F_H1, F_COUNT };
enum { ALIGN_L, ALIGN_C, ALIGN_R };
enum { IC_PLAY, IC_PAUSE, IC_NEXT, IC_PREV, IC_SHUFFLE, IC_REPEAT, IC_HEART, IC_HEART_FILL,
       IC_HOME, IC_SEARCH, IC_LIBRARY, IC_BACK, IC_NOTE, IC_PLUS, IC_CIRCLE, IC_FADE,
       IC_BX, IC_BO, IC_BSQ, IC_BTRI, IC_GEAR, IC_COUNT };

extern SDL_Renderer *R;

int  gfx_init(SDL_Renderer *r);
void gfx_frame_end(void);
int  gfx_has_glyph(uint32_t cp);

void fill(int x, int y, int w, int h, Col c);
void fill_round(int x, int y, int w, int h, int r, Col c);
void icon(int id, int x, int y, int size, Col c);
void fade_rect(int x, int y, int w, int h, Col c);   /* c at top fading to transparent */
void fade_rect_up(int x, int y, int w, int h, Col c); /* transparent at top, c at bottom */
void icon_rot(int id, int x, int y, int size, double angle, Col c);
int  text(int font, const char *s, int x, int y, Col c, int maxw, int align);
int  text_w(int font, const char *s);
int  font_h(int font);

/* artwork: kind 0 = album, 1 = artist (round). size class: 0 = 56px, 1 = 112px, 2 = 176px */
SDL_Texture *art_get(int kind, int id, int size, Col *avg);
int  hint(int x, int y, int ic, const char *key, const char *label, Col c);  /* button hint, returns width */
void art_pump(void);           /* decode at most one pending image */
void art_draw(int kind, int id, int x, int y, int sz, int size_class);
int  art_pending(void);

#endif
