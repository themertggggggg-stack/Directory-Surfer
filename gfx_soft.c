/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* gfx_soft.c - portable anti-aliased shape renderer */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "gfx.h"
#include "osfont.h"

unsigned char *G_Buf;            /* RGB, 3 bytes per pixel */
static int bw, bh, cx0, cy0, cx1, cy1;

int G_W(void) { return bw; }
int G_H(void) { return bh; }

int G_Init(int w, int h)
{
    unsigned char *n;
    if (w < 1) w = 1; if (h < 1) h = 1;
    n = (unsigned char *)realloc(G_Buf, (size_t)w * h * 3);
    if (!n) return 0;
    G_Buf = n; bw = w; bh = h;
    memset(G_Buf, 0, (size_t)w * h * 3);
    G_ClipReset();
    return 1;
}
void G_Free(void) { free(G_Buf); G_Buf = 0; bw = bh = 0; }
void G_ClipReset(void) { cx0 = 0; cy0 = 0; cx1 = bw; cy1 = bh; }
void G_Clip(int x, int y, int w, int h)
{
    cx0 = x < 0 ? 0 : x; cy0 = y < 0 ? 0 : y; cx1 = x + w > bw ? bw : x + w; cy1 = y + h > bh ? bh : y + h;
}

static inline void px(int x, int y, u32 c, int a)         /* a: 0..255 coverage*alpha */
{
    unsigned char *p;
    if (x < cx0 || y < cy0 || x >= cx1 || y >= cy1 || a <= 0) return;
    p = G_Buf + ((size_t)y * bw + x) * 3;
    if (a >= 255) { p[0] = (c >> 16) & 255; p[1] = (c >> 8) & 255; p[2] = c & 255; return; }
    p[0] = (unsigned char)(p[0] + ((((int)(c >> 16) & 255) - p[0]) * a) / 255);
    p[1] = (unsigned char)(p[1] + ((((int)(c >> 8) & 255) - p[1]) * a) / 255);
    p[2] = (unsigned char)(p[2] + ((((int)c & 255) - p[2]) * a) / 255);
}

void G_Fill(int x, int y, int w, int h, u32 c, int alpha)
{
    int xx, yy, x1 = x + w, y1 = y + h;
    if (x < cx0) x = cx0; if (y < cy0) y = cy0; if (x1 > cx1) x1 = cx1; if (y1 > cy1) y1 = cy1;
    for (yy = y; yy < y1; yy++)
        for (xx = x; xx < x1; xx++) px(xx, yy, c, alpha);
}

/* signed distance to a rounded box centred (cx,cy) with half sizes (hw,hh) and radius r */
static inline float sdrr(float x, float y, float cx, float cy, float hw, float hh, float r)
{
    float dx = fabsf(x - cx) - (hw - r), dy = fabsf(y - cy) - (hh - r);
    float ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0;
    float in = dx > dy ? dx : dy; if (in > 0) in = 0;
    return sqrtf(ox * ox + oy * oy) + in - r;
}
static inline int cov(float d) { float c = 0.5f - d; return c <= 0 ? 0 : c >= 1 ? 255 : (int)(c * 255); }

void G_RRect(int x, int y, int w, int h, int r, u32 c, int alpha)
{
    int xx, yy;
    float hw = w / 2.0f, hh = h / 2.0f, cx = x + hw, cy = y + hh;
    if (r > (int)hw) r = (int)hw; if (r > (int)hh) r = (int)hh;
    if (r <= 0) { G_Fill(x, y, w, h, c, alpha); return; }
    for (yy = y; yy < y + h; yy++) {
        int corner = (yy < y + r) || (yy >= y + h - r);
        if (yy < cy0 || yy >= cy1) continue;
        if (!corner) { G_Fill(x, yy, w, 1, c, alpha); continue; }
        for (xx = x; xx < x + r + 1 && xx < x + w; xx++) px(xx, yy, c, cov(sdrr(xx + .5f, yy + .5f, cx, cy, hw, hh, (float)r)) * alpha / 255);
        for (xx = x + r + 1; xx < x + w - r - 1; xx++) px(xx, yy, c, alpha);
        for (xx = x + w - r - 1; xx < x + w; xx++) if (xx >= x + r + 1) px(xx, yy, c, cov(sdrr(xx + .5f, yy + .5f, cx, cy, hw, hh, (float)r)) * alpha / 255);
    }
}

void G_RStroke(int x, int y, int w, int h, int r, u32 c, int alpha)
{
    int xx, yy;
    float hw = w / 2.0f, hh = h / 2.0f, cx = x + hw, cy = y + hh;
    if (r > (int)hw) r = (int)hw; if (r > (int)hh) r = (int)hh;
    for (yy = y; yy < y + h; yy++)
        for (xx = x; xx < x + w; xx++) {
            float d = sdrr(xx + .5f, yy + .5f, cx, cy, hw, hh, (float)r);
            float a = 0.5f - fabsf(d + 0.5f) + 0.5f;                 /* 1px wide band just inside the edge */
            a = a < 0 ? 0 : a > 1 ? 1 : a;
            if (d > 0.5f) continue;
            px(xx, yy, c, (int)(a * alpha));
        }
}


void G_RStrokeRing(int x, int y, int w, int h, int r, float th, const u32 *cols, int nc, float phase, int alpha)
{
    int xx, yy;
    float hw = w / 2.0f, hh = h / 2.0f, cx = x + hw, cy = y + hh;
    if (nc < 1 || w < 2 || h < 2) return;
    if (r > (int)hw) r = (int)hw; if (r > (int)hh) r = (int)hh;
    for (yy = y; yy < y + h; yy++)
        for (xx = x; xx < x + w; xx++) {
            float d = sdrr(xx + .5f, yy + .5f, cx, cy, hw, hh, (float)r), a, t, pos, f;
            int i0, k, c[3];
            u32 c0, c1;
            if (d > 0.5f || d < -th - 0.5f) continue;
            a = th * 0.5f - fabsf(d + th * 0.5f) + 0.5f;
            if (a <= 0) continue; if (a > 1) a = 1;
            t = atan2f((yy + .5f - cy) / hh, (xx + .5f - cx) / hw) * (0.5f / 3.14159265f) + 0.5f + phase;     /* the angle is taken in the box's own proportions, so a long row shows every colour */
            t -= floorf(t);
            pos = t * nc; i0 = (int)pos; f = pos - i0; f = f * f * (3 - 2 * f);
            c0 = cols[i0 % nc]; c1 = cols[(i0 + 1) % nc];
            for (k = 0; k < 3; k++) { int sh = 16 - 8 * k, p0 = (c0 >> sh) & 255, p1 = (c1 >> sh) & 255; c[k] = (int)(p0 + (p1 - p0) * f + 0.5f); }
            px(xx, yy, RGB(c[0], c[1], c[2]), (int)(a * alpha));
        }
}

void G_Circle(int cx, int cy, int r, u32 c, int alpha) { G_RRect(cx - r, cy - r, r * 2, r * 2, r, c, alpha); }

void G_Line(float x1, float y1, float x2, float y2, float wid, u32 c, int alpha)
{
    int xx, yy, ax = (int)floorf((x1 < x2 ? x1 : x2) - wid - 1), bx = (int)ceilf((x1 > x2 ? x1 : x2) + wid + 1);
    int ay = (int)floorf((y1 < y2 ? y1 : y2) - wid - 1), by = (int)ceilf((y1 > y2 ? y1 : y2) + wid + 1);
    float dx = x2 - x1, dy = y2 - y1, l2 = dx * dx + dy * dy, hw = wid / 2;
    for (yy = ay; yy <= by; yy++)
        for (xx = ax; xx <= bx; xx++) {
            float t = l2 > 0 ? ((xx + .5f - x1) * dx + (yy + .5f - y1) * dy) / l2 : 0, ex, ey, d;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            ex = x1 + dx * t - (xx + .5f); ey = y1 + dy * t - (yy + .5f);
            d = sqrtf(ex * ex + ey * ey) - hw;
            px(xx, yy, c, cov(d) * alpha / 255);
        }
}

void G_Tri(float x1, float y1, float x2, float y2, float x3, float y3, u32 c, int alpha)
{
    int xx, yy, ax = (int)floorf(fminf(x1, fminf(x2, x3))), bx = (int)ceilf(fmaxf(x1, fmaxf(x2, x3)));
    int ay = (int)floorf(fminf(y1, fminf(y2, y3))), by = (int)ceilf(fmaxf(y1, fmaxf(y2, y3)));
    for (yy = ay; yy <= by; yy++)
        for (xx = ax; xx <= bx; xx++) {
            int n = 0, sx, sy;
            for (sy = 0; sy < 3; sy++) for (sx = 0; sx < 3; sx++) {
                float X = xx + (sx + .5f) / 3, Y = yy + (sy + .5f) / 3;
                float d1 = (X - x2) * (y1 - y2) - (x1 - x2) * (Y - y2);
                float d2 = (X - x3) * (y2 - y3) - (x2 - x3) * (Y - y3);
                float d3 = (X - x1) * (y3 - y1) - (x3 - x1) * (Y - y1);
                int neg = d1 < 0 || d2 < 0 || d3 < 0, pos = d1 > 0 || d2 > 0 || d3 > 0;
                if (!(neg && pos)) n++;
            }
            if (n) px(xx, yy, c, n * 255 / 9 * alpha / 255);
        }
}

void G_Shadow(int x, int y, int w, int h, int r, int spread, int alpha)
{
    int xx, yy;
    float hw = w / 2.0f, hh = h / 2.0f, cx = x + hw, cy = y + hh;
    for (yy = y - spread; yy < y + h + spread; yy++)
        for (xx = x - spread; xx < x + w + spread; xx++) {
            float d = sdrr(xx + .5f, yy + .5f, cx, cy, hw, hh, (float)r);
            float a;
            if (d >= spread) continue;
            a = 1.0f - (d < 0 ? 0 : d) / spread; a = a * a;
            px(xx, yy, 0x000000, (int)(a * alpha));
        }
}
void G_GetClip(int *x0, int *y0, int *x1, int *y1) { *x0 = cx0; *y0 = cy0; *x1 = cx1; *y1 = cy1; }


/* ---------------------------------------------------------------- glass menu: Open Sans Bold text + blurred card */
static int os_idx(int c) { if (c >= 32 && c <= 126) return c - 32; if (c >= 160 && c <= 255) return 95 + (c - 160); return 31; }   /* 31 = '?' */
int G_OSH(void) { return OS_HEIGHT; }
int G_OSAsc(void) { return OS_ASC; }
int G_OSW(const char *s, int len)
{
    int w16 = 0, i;
    for (i = 0; i < len; i++) w16 += os_g[os_idx((unsigned char)s[i])].adv16;
    return (w16 + 8) >> 4;
}
void G_OSText(int x, int y, const char *s, u32 col, int maxw, int flags)      /* y = top of the line */
{
    int len = (int)strlen(s), n = len, pen16 = 0, i, ew = 0;
    int cr = (col >> 16) & 255, cg = (col >> 8) & 255, cb = col & 255;
    if (maxw > 0 && G_OSW(s, len) > maxw)
    {
        if (flags & 1) ew = G_OSW("...", 3);
        for (n = len; n > 0 && G_OSW(s, n) + ew > maxw; n--) ;
    }
    for (i = 0; i < n + (ew ? 3 : 0); i++)
    {
        int c = i < n ? (unsigned char)s[i] : '.';
        const OsGlyph *g = &os_g[os_idx(c)];
        int gx = x + ((pen16 + 8) >> 4) + g->bx, gy = y + OS_ASC + g->by, xx, yy;
        const unsigned char *b = os_bits + g->off;
        for (yy = 0; yy < g->h; yy++)
            for (xx = 0; xx < g->w; xx++)
            {
                unsigned char v = b[yy * g->w + xx]; unsigned char *p;
                int px = gx + xx, py = gy + yy;
                if (!v || px < 0 || py < 0 || px >= bw || py >= bh) continue;
                p = G_Buf + ((size_t)py * bw + px) * 3;
                p[0] = (unsigned char)(p[0] + (cr - p[0]) * v / 255); p[1] = (unsigned char)(p[1] + (cg - p[1]) * v / 255); p[2] = (unsigned char)(p[2] + (cb - p[2]) * v / 255);
            }
        pen16 += g->adv16;
    }
}

int G_OSWS(const char *s, int len, float sc)
{
    int w16 = 0, i;
    for (i = 0; i < len; i++) w16 += os_g[os_idx((unsigned char)s[i])].adv16;
    return (int)(w16 * sc / 16.0f + 0.5f);
}
void G_OSTextS(int x, int y, const char *s, u32 col, float sc)
{
    int len = (int)strlen(s), i;
    int cr = (col >> 16) & 255, cg = (col >> 8) & 255, cb = col & 255;
    float pen = 0;
    if (sc <= 0.05f) return;
    for (i = 0; i < len; i++)
    {
        const OsGlyph *g = &os_g[os_idx((unsigned char)s[i])];
        float ox = x + pen + g->bx * sc, oy = y + (OS_ASC + g->by) * sc;
        int ix0 = (int)floorf(ox), iy0 = (int)floorf(oy), dw = (int)ceilf(g->w * sc) + 2, dh = (int)ceilf(g->h * sc) + 2, dx, dy;
        const unsigned char *b = os_bits + g->off;
        for (dy = 0; dy < dh; dy++)
            for (dx = 0; dx < dw; dx++)
            {
                int X = ix0 + dx, Y = iy0 + dy, u, v, a;
                float sx0 = (X - ox) / sc, sx1 = (X + 1 - ox) / sc, sy0 = (Y - oy) / sc, sy1 = (Y + 1 - oy) / sc, acc = 0, area = 0;
                int a0 = (int)floorf(sx0), a1 = (int)ceilf(sx1), b0 = (int)floorf(sy0), b1 = (int)ceilf(sy1);
                unsigned char *p;
                if (X < 0 || Y < 0 || X >= bw || Y >= bh) continue;
                for (v = b0; v < b1; v++)
                    for (u = a0; u < a1; u++)
                    {
                        float wx = fminf((float)(u + 1), sx1) - fmaxf((float)u, sx0), wy = fminf((float)(v + 1), sy1) - fmaxf((float)v, sy0), wgt;
                        if (wx <= 0 || wy <= 0) continue;
                        wgt = wx * wy; area += wgt;
                        if (u >= 0 && u < g->w && v >= 0 && v < g->h) acc += wgt * b[v * g->w + u];
                    }
                if (area <= 0 || acc <= 0) continue;
                a = (int)(acc / area);
                p = G_Buf + ((size_t)Y * bw + X) * 3;
                p[0] = (unsigned char)(p[0] + (cr - p[0]) * a / 255); p[1] = (unsigned char)(p[1] + (cg - p[1]) * a / 255); p[2] = (unsigned char)(p[2] + (cb - p[2]) * a / 255);
            }
        pen += g->adv16 * sc / 16.0f;
    }
}
static void gl_blur(unsigned char *buf, int w, int h, int r)
{
    int x, y, k, d = 2 * r + 1, c; long *tmp, sum[3];
    if (r < 1) return;
    tmp = (long *)malloc(sizeof(long) * 3 * (size_t)(w > h ? w : h)); if (!tmp) return;
    for (y = 0; y < h; y++)
    {
        unsigned char *row = buf + (size_t)y * w * 3; sum[0] = sum[1] = sum[2] = 0;
        for (k = -r; k <= r; k++) { int xx = k < 0 ? 0 : (k >= w ? w - 1 : k); for (c = 0; c < 3; c++) sum[c] += row[xx * 3 + c]; }
        for (x = 0; x < w; x++)
        {
            int a = x + r + 1, b = x - r;
            for (c = 0; c < 3; c++) tmp[x * 3 + c] = sum[c] / d;
            a = a >= w ? w - 1 : a; b = b < 0 ? 0 : b;
            for (c = 0; c < 3; c++) sum[c] += row[a * 3 + c] - row[b * 3 + c];
        }
        for (x = 0; x < w * 3; x++) row[x] = (unsigned char)tmp[x];
    }
    for (x = 0; x < w; x++)
    {
        sum[0] = sum[1] = sum[2] = 0;
        for (k = -r; k <= r; k++) { int yy = k < 0 ? 0 : (k >= h ? h - 1 : k); for (c = 0; c < 3; c++) sum[c] += buf[((size_t)yy * w + x) * 3 + c]; }
        for (y = 0; y < h; y++)
        {
            int a = y + r + 1, b = y - r;
            for (c = 0; c < 3; c++) tmp[y * 3 + c] = sum[c] / d;
            a = a >= h ? h - 1 : a; b = b < 0 ? 0 : b;
            for (c = 0; c < 3; c++) sum[c] += buf[((size_t)a * w + x) * 3 + c] - buf[((size_t)b * w + x) * 3 + c];
        }
        for (y = 0; y < h; y++) for (c = 0; c < 3; c++) buf[((size_t)y * w + x) * 3 + c] = (unsigned char)tmp[y * 3 + c];
    }
    free(tmp);
}
static float gl_sdf(float px, float py, float cx, float cy, float hx, float hy, float r)
{
    float qx = fabsf(px - cx) - (hx - r), qy = fabsf(py - cy) - (hy - r);
    float ax = qx > 0 ? qx : 0, ay = qy > 0 ? qy : 0, m = qx > qy ? qx : qy;
    return sqrtf(ax * ax + ay * ay) + (m < 0 ? m : 0) - r;
}
static void gl_blend(unsigned char *p, int r, int g, int b, float a)
{
    if (a <= 0.0f) return; if (a > 1.0f) a = 1.0f;
    p[0] = (unsigned char)(p[0] + (r - p[0]) * a); p[1] = (unsigned char)(p[1] + (g - p[1]) * a); p[2] = (unsigned char)(p[2] + (b - p[2]) * a);
}
/* the Workbench right-click look: the picture under the card blurred (3 passes of radius 5 = ~15px), tinted, rounded corners, soft shadow, faint light edge */
void G_Glass(int x, int y, int w, int h, int rad, u32 tint, float ta, float shadowA, float edgeA)
{
    const int S = 22; int rx = x - S, ry = y - S, rw = w + 2 * S, rh = h + 2 * S, x0, y0, x1, y1, xx, yy, k;
    unsigned char *raw, *bl; float cxm, cym;
    int tr = (tint >> 16) & 255, tg = (tint >> 8) & 255, tb = tint & 255;
    x0 = rx < 0 ? 0 : rx; y0 = ry < 0 ? 0 : ry; x1 = rx + rw > bw ? bw : rx + rw; y1 = ry + rh > bh ? bh : ry + rh;
    if (x1 <= x0 || y1 <= y0) return;
    { int cw = x1 - x0, ch = y1 - y0;
      raw = (unsigned char *)malloc((size_t)cw * ch * 3); bl = (unsigned char *)malloc((size_t)cw * ch * 3);
      if (!raw || !bl) { free(raw); free(bl); return; }
      for (yy = 0; yy < ch; yy++) memcpy(raw + (size_t)yy * cw * 3, G_Buf + ((size_t)(y0 + yy) * bw + x0) * 3, (size_t)cw * 3);
      memcpy(bl, raw, (size_t)cw * ch * 3);
      for (k = 0; k < 3; k++) gl_blur(bl, cw, ch, 5);
      cxm = x + w / 2.0f; cym = y + h / 2.0f;
      for (yy = y0; yy < y1; yy++)
        for (xx = x0; xx < x1; xx++)
        {
            unsigned char *p = G_Buf + ((size_t)yy * bw + xx) * 3;
            float fx = xx + 0.5f, fy = yy + 0.5f, d, ds, bd;
            ds = gl_sdf(fx, fy - 4.0f, cxm, cym, w / 2.0f, h / 2.0f, (float)rad);
            if (ds > 0.0f && ds < S) { float t = 1.0f - ds / S; gl_blend(p, 0, 0, 0, shadowA * t * t); }
            d = gl_sdf(fx, fy, cxm, cym, w / 2.0f, h / 2.0f, (float)rad);
            if (d < 0.5f)
            {
                const unsigned char *b = bl + ((size_t)(yy - y0) * cw + (xx - x0)) * 3;
                float c = d < -0.5f ? 1.0f : 0.5f - d;
                gl_blend(p, (int)(b[0] + (tr - b[0]) * ta), (int)(b[1] + (tg - b[1]) * ta), (int)(b[2] + (tb - b[2]) * ta), c);
            }
            bd = 1.0f - fabsf(d + 0.5f);
            if (bd > 0.0f) gl_blend(p, 255, 255, 255, edgeA * bd);
        }
    }
    free(raw); free(bl);
}
/* soft pill / line of a translucent colour (hover highlight, separators) */
void G_Tint(int x, int y, int w, int h, int rad, u32 col, float a)
{
    int xx, yy; int cr = (col >> 16) & 255, cg = (col >> 8) & 255, cb = col & 255;
    for (yy = y; yy < y + h; yy++)
        for (xx = x; xx < x + w; xx++)
        {
            float d = gl_sdf(xx + 0.5f, yy + 0.5f, x + w / 2.0f, y + h / 2.0f, w / 2.0f, h / 2.0f, (float)rad);
            if (d < 0.5f && xx >= 0 && yy >= 0 && xx < bw && yy < bh) gl_blend(G_Buf + ((size_t)yy * bw + xx) * 3, cr, cg, cb, a * (d < -0.5f ? 1.0f : 0.5f - d));
        }
}

void G_Image(int x, int y, int w, int h, const unsigned char *rgb, int sw, int sh, int radius)
{
    int xx, yy;
    if (!rgb || w < 1 || h < 1 || sw < 2 || sh < 2) return;
    for (yy = y < cy0 ? cy0 : y; yy < y + h && yy < cy1; yy++) {
        float v = (yy - y + 0.5f) * sh / h - 0.5f; int v0 = (int)floorf(v), v1; float fv;
        if (v0 < 0) v0 = 0; if (v0 > sh - 2) v0 = sh - 2; v1 = v0 + 1; fv = v - v0; if (fv < 0) fv = 0; if (fv > 1) fv = 1;
        for (xx = x < cx0 ? cx0 : x; xx < x + w && xx < cx1; xx++) {
            float u = (xx - x + 0.5f) * sw / w - 0.5f; int u0 = (int)floorf(u), u1, c, a; float fu; u32 col = 0;
            if (u0 < 0) u0 = 0; if (u0 > sw - 2) u0 = sw - 2; u1 = u0 + 1; fu = u - u0; if (fu < 0) fu = 0; if (fu > 1) fu = 1;
            for (c = 0; c < 3; c++) {
                float p00 = rgb[((size_t)v0 * sw + u0) * 3 + c], p10 = rgb[((size_t)v0 * sw + u1) * 3 + c], p01 = rgb[((size_t)v1 * sw + u0) * 3 + c], p11 = rgb[((size_t)v1 * sw + u1) * 3 + c];
                float t = (p00 * (1 - fu) + p10 * fu) * (1 - fv) + (p01 * (1 - fu) + p11 * fu) * fv;
                col = (col << 8) | (u32)(t < 0 ? 0 : t > 255 ? 255 : t + 0.5f);
            }
            a = radius > 0 ? cov(sdrr(xx + 0.5f, yy + 0.5f, x + w * 0.5f, y + h * 0.5f, w * 0.5f, h * 0.5f, (float)radius)) : 255;
            px(xx, yy, col, a);
        }
    }
}

void G_Sprite(int x, int y, int w, int h, const unsigned int *src, int sw, int sh)
{
    int dx, dy;
    if (w < 1 || h < 1 || sw < 1 || sh < 1) return;
    for (dy = 0; dy < h; dy++) {
        int y0 = dy * sh / h, y1 = (dy + 1) * sh / h; if (y1 <= y0) y1 = y0 + 1; if (y1 > sh) y1 = sh;
        for (dx = 0; dx < w; dx++) {
            int x0 = dx * sw / w, x1 = (dx + 1) * sw / w, sx, sy, n = 0; unsigned long ra = 0, rr = 0, rg = 0, rb = 0;
            if (x1 <= x0) x1 = x0 + 1; if (x1 > sw) x1 = sw;
            for (sy = y0; sy < y1; sy++) for (sx = x0; sx < x1; sx++) {          /* box average in premultiplied form */
                unsigned int p = src[sy * sw + sx], a = p >> 24;
                ra += a; rr += ((p >> 16) & 255) * a; rg += ((p >> 8) & 255) * a; rb += (p & 255) * a; n++;
            }
            if (!ra || !n) continue;
            px(x + dx, y + dy, RGB((unsigned)(rr / ra), (unsigned)(rg / ra), (unsigned)(rb / ra)), (int)(ra / (unsigned long)n));
        }
    }
}
