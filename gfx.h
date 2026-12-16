/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* gfx.h - drawing interface used by the Directory Surfer UI.  Shapes are drawn by a portable software
 * renderer (anti-aliased, into an RGB buffer); text and presenting to the screen are platform code. */
#ifndef GFX_H
#define GFX_H
typedef unsigned int u32;
#define RGB(r,g,b) (((u32)(r)<<16)|((u32)(g)<<8)|(u32)(b))

int  G_Init(int w, int h);               /* (re)allocate the frame buffer; 0 on failure */
void G_Free(void);
int  G_W(void); int G_H(void);
void G_Clip(int x, int y, int w, int h); /* clip all drawing to this rectangle */
void G_ClipReset(void);
void G_GetClip(int *x0, int *y0, int *x1, int *y1);   /* current clip as x0,y0,x1,y1 (exclusive) */

void G_Fill(int x, int y, int w, int h, u32 col, int alpha);                 /* alpha 0..255 */
void G_RRect(int x, int y, int w, int h, int r, u32 col, int alpha);
void G_RStroke(int x, int y, int w, int h, int r, u32 col, int alpha);       /* 1px outline */
void G_Circle(int cx, int cy, int r, u32 col, int alpha);
void G_Line(float x1, float y1, float x2, float y2, float wid, u32 col, int alpha);
void G_Tri(float x1, float y1, float x2, float y2, float x3, float y3, u32 col, int alpha);
void G_Shadow(int x, int y, int w, int h, int r, int spread, int alpha);     /* soft drop shadow */

/* platform: text */
int  G_TextH(void);                                      /* line height in pixels */
int  G_TextW(const char *s, int len);
void G_Text(int x, int y, const char *s, u32 col, int maxw, int flags);   /* y = top of the line; flags: 1 = ellipsis if cut */
void G_Present(int more);                                /* show the frame (more=1: another layer follows) */
/* platform: real system icons (.info files). Draws the icon of `path` scaled into a size x size box; returns 0 if unavailable */
int  G_Icon(const char *path, int x, int y, int size);
void G_Busy(int on);                                      /* system busy (zZ) pointer on the window */
int  G_IconPalette(const char *path, unsigned int *out, int max);   /* the main colours of an icon, most colourful first; count (0 = grey icon) */
void G_IconShadow(int dark);                              /* the floating shadow under icons: none in light mode, a soft one in dark mode */
void G_IconFlush(void);                                   /* forget cached icons (after refresh) */
/* portable glass menu helpers (gfx_soft.c) */
int  G_OSH(void); int G_OSAsc(void); int G_OSW(const char *s, int len);
void G_OSText(int x, int y, const char *s, u32 col, int maxw, int flags);   /* Open Sans Bold, drawn straight into the frame buffer */
int  G_OSWS(const char *s, int len, float sc);                                   /* width of Open Sans Bold text scaled by sc (1.0 = 24px) */
void G_OSTextS(int x, int y, const char *s, u32 col, float sc);                  /* the same text, scaled down smoothly; y = top of the (scaled) line */
void G_RStrokeRing(int x, int y, int w, int h, int r, float thick, const u32 *cols, int ncols, float phase, int alpha);   /* rounded outline in a colour ring; phase 0..1 turns the colours, not the shape */
void G_Image(int x, int y, int w, int h, const unsigned char *rgb, int sw, int sh, int radius);   /* an RGB picture (sw x sh) scaled smoothly into the box, with rounded corners */
void G_Glass(int x, int y, int w, int h, int rad, u32 tint, float tintA, float shadowA, float edgeA);
void G_Tint(int x, int y, int w, int h, int rad, u32 col, float a);
void G_Sprite(int x, int y, int w, int h, const unsigned int *argb, int sw, int sh);   /* an ARGB picture (straight alpha) scaled smoothly into the box and blended over what is there */
#endif
