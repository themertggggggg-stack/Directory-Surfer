/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* gfx_aros.c - Directory Surfer: text + presenting on an Intuition window (AROS) */
#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <graphics/gfx.h>
#include <graphics/rastport.h>
#include <graphics/text.h>
#include <graphics/rpattr.h>
#include <graphics/gfx.h>
#include <cybergraphx/cybergraphics.h>
#include <diskfont/diskfont.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/diskfont.h>
#include <proto/cybergraphics.h>
#include <workbench/icon.h>
#include <proto/icon.h>
#include <string.h>
#include <stdio.h>
#include "gfx.h"

extern unsigned char *G_Buf;

static struct Window *win;
static struct BitMap *obm;          /* off-screen bitmap for text layers */
static struct RastPort orp;         /* rastport on obm */
static struct TextFont *font, *sfont;
static int ow, oh, ownFont;

static void LoadFont(void)
{
    static const char *names[] = { "DejaVuSans.font", "dejavusans.font", "DejaVu Sans.font", "Ubuntu.font", NULL };
    int i, sizes[2] = { 14, 13 }, k;
    for (k = 0; k < 2 && !font; k++)
            for (i = 0; names[i] && !font; i++) {
                struct TextAttr ta; ta.ta_Name = (STRPTR)names[i]; ta.ta_YSize = sizes[k]; ta.ta_Style = FS_NORMAL; ta.ta_Flags = 0;
                font = OpenDiskFont(&ta); if (font) ownFont = 1;
            }
    if (!font) font = win->WScreen->RastPort.Font;
    for (k = 0; k < 2 && !sfont; k++)                               /* small font for secondary text (flag 2) */
        for (i = 0; names[i] && !sfont; i++) {
            struct TextAttr ta; ta.ta_Name = (STRPTR)names[i]; ta.ta_YSize = k ? 10 : 11; ta.ta_Style = FS_NORMAL; ta.ta_Flags = 0;
            sfont = OpenDiskFont(&ta);
        }
    if (!sfont) sfont = font;
}

static void FreeOff(void) { if (obm) { WaitBlit(); FreeBitMap(obm); obm = NULL; } }

static void MakeOff(int w, int h)
{
    FreeOff();
    obm = AllocBitMap(w, h, 24, BMF_MINPLANES, win->RPort->BitMap);
    ow = w; oh = h;
    InitRastPort(&orp);
    if (obm) orp.BitMap = obm;
    if (font) SetFont(&orp, font);
    SetDrMd(&orp, JAM1);
}

void GA_Attach(struct Window *w)
{
    win = w;
    if (!IconBase) IconBase = OpenLibrary((CONST_STRPTR)"icon.library", 0);      /* belt and braces: the auto-open can leave it NULL */
    if (!font) LoadFont();
    MakeOff(w->GZZWidth, w->GZZHeight);
}
void G_Busy(int on)
{
    if (win) SetWindowPointer(win, WA_BusyPointer, on ? TRUE : FALSE, WA_PointerDelay, FALSE, TAG_DONE);
}
void GA_Detach(void)
{
    FreeOff();
    if (sfont && sfont != font) CloseFont(sfont);
    sfont = NULL;
    if (ownFont && font) CloseFont(font);
    font = NULL; ownFont = 0;
    win = NULL;
}
void GA_Resized(void) { if (win) MakeOff(win->GZZWidth, win->GZZHeight); }

int G_TextH(void) { return font ? font->tf_YSize : 8; }
int G_TextW(const char *s, int len) { return font ? (int)TextLength(&orp, (STRPTR)s, len) : len * 8; }

#define MAXQ 1800
static struct TQ { short x, y, maxw, flags; u32 col; char s[120]; } q[MAXQ];
static int nq;

void G_Text(int x, int y, const char *s, u32 col, int maxw, int flags)
{
    int x0, y0, x1, y1;
    struct TQ *t;
    if (!win || !s[0] || maxw < 4 || nq >= MAXQ) return;
    G_GetClip(&x0, &y0, &x1, &y1);
    if (y < y0 || y + G_TextH() > y1 || x >= x1 || x + 4 < x0) return;   /* only whole lines are drawn */
    if (x + maxw > x1) maxw = x1 - x;
    t = &q[nq++]; t->x = (short)x; t->y = (short)y; t->maxw = (short)maxw; t->flags = (short)flags; t->col = col;
    strncpy(t->s, s, sizeof t->s - 1); t->s[sizeof t->s - 1] = 0;
}

static void DrawQ(struct RastPort *rp)
{
    int i;
    if (font) SetFont(rp, font);
    SetDrMd(rp, JAM1);
    for (i = 0; i < nq; i++) {
        struct TQ *t = &q[i];
        struct TextFont *f = (t->flags & 2) && sfont ? sfont : font;
        int len = (SetFont(rp, f), (int)strlen(t->s)), ew = (t->flags & 1) ? (int)TextLength(rp, (STRPTR)"...", 3) : 0, fit = len, cut = 0;
        if ((int)TextLength(rp, (STRPTR)t->s, len) > t->maxw) {
            struct TextExtent te;
            fit = (int)TextFit(rp, (STRPTR)t->s, len, &te, NULL, 1, t->maxw - ew, G_TextH() + 8);
            cut = 1;
            if (fit < 1) continue;
        }
        SetFont(rp, f);
        SetRPAttrs(rp, RPTAG_PenMode, FALSE, RPTAG_FgColor, t->col & 0xFFFFFF, TAG_DONE);
        Move(rp, t->x, t->y + f->tf_Baseline + (f == font ? 0 : (font->tf_YSize - f->tf_YSize) / 2));
        Text(rp, (STRPTR)t->s, fit);
        if (cut && ew) Text(rp, (STRPTR)"...", 3);
    }
    nq = 0;
}

void G_Present(int more)
{
    int w = G_W(), h = G_H();
    if (!win) { nq = 0; return; }
    if (obm && w == ow && h == oh) {
        WritePixelArray(G_Buf, 0, 0, w * 3, &orp, 0, 0, w, h, RECTFMT_RGB);
        DrawQ(&orp);
        if (more) ReadPixelArray(G_Buf, 0, 0, w * 3, &orp, 0, 0, w, h, RECTFMT_RGB);
        else BltBitMapRastPort(obm, 0, 0, win->RPort, win->BorderLeft, win->BorderTop, w, h, 0xC0);
    } else {
        WritePixelArray(G_Buf, 0, 0, w * 3, win->RPort, win->BorderLeft, win->BorderTop, w, h, RECTFMT_RGB);
        nq = 0;
    }
}

/* ---------------------------------------------------------------- real icons (.info) ---------------------------------
   The icon is drawn twice (on black and on white) into a small bitmap; the difference gives per-pixel alpha, so
   any icon format (planar, palette, PNG/ARGB) can be scaled with our own filter and blended into the frame. */
#include <workbench/icon.h>
#include <proto/icon.h>
#include <stdlib.h>
#include <math.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <proto/dos.h>
#include "drawer_icon.h"

/* A drawer without its own .info used to get the system default (96 px, flat). Ours is the 64 px drawer: the same PNG icon is
   written once to T:SurferDrawer.info and loaded through icon.library, so it is scaled/blended like every other icon. */
static const char *DrawerOverride(const char *path)
{
    char ip[320]; BPTR l; size_t n = strlen(path);
    if (n < 2 || n > 300 || path[n - 1] == ':') return path;                  /* volumes keep their own icon */
    snprintf(ip, sizeof ip, "%s.info", path);
    if ((l = Lock((STRPTR)ip, SHARED_LOCK))) { UnLock(l); return path; }       /* it has an icon: use it */
    if (!(l = Lock((STRPTR)path, SHARED_LOCK))) return path;
    {   struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL); int isdir = 0;
        if (fib) { if (Examine(l, fib) && fib->fib_DirEntryType > 0) isdir = 1; FreeDosObject(DOS_FIB, fib); }
        UnLock(l);
        if (!isdir) return path;
    }
    if (!(l = Lock((STRPTR)"T:SurferDrawer.info", SHARED_LOCK))) {
        BPTR f = Open((STRPTR)"T:SurferDrawer.info", MODE_NEWFILE);
        if (!f) return path;
        Write(f, (APTR)drawer_info, (LONG)drawer_info_len); Close(f);
    } else UnLock(l);
    return "T:SurferDrawer";
}

typedef struct { char key[300]; int sz, w, h; unsigned char *rgba; int miss; unsigned char *sh; int shw, shh, shpad; } ICache;
#define MAXIC 600
static ICache ic[MAXIC]; static int nic;

void G_IconFlush(void) { int i; for (i = 0; i < nic; i++) { free(ic[i].rgba); free(ic[i].sh); } nic = 0; }

static unsigned char *RenderIcon(const char *path, int *ow_, int *oh_)
{
    struct DiskObject *d; IPTR w = 0, h = 0; struct BitMap *bm; struct RastPort rp; unsigned char *b, *wh, *o;
    int i, n, pass;
    d = GetIconTags((CONST_STRPTR)DrawerOverride(path), ICONGETA_FailIfUnavailable, FALSE, TAG_DONE);
    if (!d) return NULL;
    LayoutIconA(d, win->WScreen, NULL);
    IconControl(d, ICONCTRLA_GetWidth, (IPTR)&w, ICONCTRLA_GetHeight, (IPTR)&h, TAG_DONE);
    if (w < 4 || h < 4 || w > 256 || h > 256) { FreeDiskObject(d); return NULL; }
    {   ULONG *argb = NULL;                          /* PNG/ARGB icons: take the pixels directly, no drawing, no frame */
        IconControl(d, ICONCTRLA_GetARGBImageData1, (IPTR)&argb, TAG_DONE);
        if (argb) {
            int k, nn = (int)(w * h); unsigned char *oo = (unsigned char *)AllocVec((ULONG)(nn * 4), MEMF_ANY);
            if (oo) {
                /* byte order of the ARGB data differs between builds (memory A,R,G,B vs native 0xAARRGGBB): the alpha channel is the one
                   that is mostly 0/255, so pick the order by looking at the pixels */
                const unsigned char *bp = (const unsigned char *)argb; long e0 = 0, e3 = 0; int step = nn > 4096 ? nn / 4096 : 1;
                for (k = 0; k < nn; k += step) { if (bp[k*4] == 0 || bp[k*4] == 255) e0++; if (bp[k*4+3] == 0 || bp[k*4+3] == 255) e3++; }
                if (e0 > e3) for (k = 0; k < nn; k++) { oo[k*4] = bp[k*4+1]; oo[k*4+1] = bp[k*4+2]; oo[k*4+2] = bp[k*4+3]; oo[k*4+3] = bp[k*4]; }      /* A,R,G,B bytes */
                else for (k = 0; k < nn; k++) { oo[k*4] = bp[k*4]; oo[k*4+1] = bp[k*4+1]; oo[k*4+2] = bp[k*4+2]; oo[k*4+3] = bp[k*4+3]; }   /* R,G,B,A bytes (this is what the SanpOS PNG icons give) */
                FreeDiskObject(d); *ow_ = (int)w; *oh_ = (int)h;
                return oo;
            }
        }
    }
    bm = AllocBitMap((ULONG)w, (ULONG)h, 24, BMF_MINPLANES, win->RPort->BitMap);
    b = (unsigned char *)AllocVec((ULONG)(w * h * 3 * 2), MEMF_ANY);
    o = (unsigned char *)AllocVec((ULONG)(w * h * 4), MEMF_ANY);
    if (!bm || !b || !o) { if (bm) FreeBitMap(bm); if (b) FreeVec(b); if (o) FreeVec(o); FreeDiskObject(d); return NULL; }
    wh = b + w * h * 3; n = (int)(w * h);
    InitRastPort(&rp); rp.BitMap = bm;
    for (pass = 0; pass < 2; pass++) {
        SetRPAttrs(&rp, RPTAG_PenMode, FALSE, RPTAG_FgColor, pass ? 0xFFFFFF : 0x000000, TAG_DONE);
        RectFill(&rp, 0, 0, (LONG)w - 1, (LONG)h - 1);
        { struct TagItem dt[] = { { ICONDRAWA_Frameless, TRUE }, { ICONDRAWA_Borderless, TRUE }, { ICONDRAWA_EraseBackground, FALSE }, { TAG_DONE, 0 } };
            DrawIconStateA(&rp, d, NULL, 0, 0, IDS_NORMAL, dt); }
        WaitBlit();
        ReadPixelArray(pass ? wh : b, 0, 0, (ULONG)(w * 3), &rp, 0, 0, (ULONG)w, (ULONG)h, RECTFMT_RGB);
    }
    {   int diff = 0;
        for (i = 0; i < n * 3 && !diff; i++) if (b[i] != wh[i]) diff = 1;
        if (!diff) {                                /* fill didn't work: key out the corner colour instead */
            for (i = 0; i < n; i++) {
                int same = abs(b[i*3] - b[0]) < 6 && abs(b[i*3+1] - b[1]) < 6 && abs(b[i*3+2] - b[2]) < 6;
                o[i*4] = b[i*3]; o[i*4+1] = b[i*3+1]; o[i*4+2] = b[i*3+2]; o[i*4+3] = same ? 0 : 255;
            }
            FreeVec(b); FreeBitMap(bm); FreeDiskObject(d);
            *ow_ = (int)w; *oh_ = (int)h;
            return o;
        }
    }
    for (i = 0; i < n; i++) {                       /* alpha = 255 - (white - black); colour = black / alpha */
        int c, a = 0;
        for (c = 0; c < 3; c++) { int dd = 255 - (wh[i * 3 + c] - b[i * 3 + c]); if (dd > a) a = dd; }
        if (a < 0) a = 0; if (a > 255) a = 255;
        o[i * 4 + 3] = (unsigned char)a;
        for (c = 0; c < 3; c++) { int v = a ? b[i * 3 + c] * 255 / a : 0; o[i * 4 + c] = (unsigned char)(v > 255 ? 255 : v); }
    }
    FreeVec(b); FreeBitMap(bm); FreeDiskObject(d);
    *ow_ = (int)w; *oh_ = (int)h;
    return o;
}

/* Resampling in premultiplied colour, with exact area coverage when shrinking and bilinear when enlarging.  (The old filter cut the source at whole pixels, so
   neighbouring output pixels got uneven shares of the picture: edges crackled and broke up whenever the icon was not an exact multiple of the box.) */
#define MAXCON 264
static int Contrib(int x, int sw, int dw, int *idx, float *wt)       /* which source pixels feed output pixel x, and how much */
{
    int n = 0, i;
    if (sw > dw) {                                                   /* shrinking: every source pixel counts by the part of it that falls inside this output pixel */
        float lo = (float)x * sw / dw, hi = (float)(x + 1) * sw / dw, tot = hi - lo;
        for (i = (int)lo; i < (int)ceilf(hi) && i < sw && n < MAXCON; i++) {
            float l = lo > i ? lo : (float)i, h = hi < i + 1 ? hi : (float)(i + 1);
            if (h > l) { idx[n] = i; wt[n] = (h - l) / tot; n++; }
        }
    } else {                                                         /* enlarging (or same size): bilinear between the two nearest source pixels */
        float c = ((float)x + 0.5f) * sw / dw - 0.5f, f; int i0 = (int)floorf(c);
        f = c - i0;
        idx[0] = i0 < 0 ? 0 : i0 >= sw ? sw - 1 : i0; wt[0] = 1 - f;
        idx[1] = i0 + 1 < 0 ? 0 : i0 + 1 >= sw ? sw - 1 : i0 + 1; wt[1] = f;
        n = 2;
    }
    return n;
}
static unsigned char *Scale(const unsigned char *s, int sw, int sh, int box, int *ow_, int *oh_)
{
    int dw, dh, x, y, k, c, idx[MAXCON]; float wt[MAXCON], *tmp; unsigned char *d;
    if (sw >= sh) { dw = box; dh = sh * box / sw; } else { dh = box; dw = sw * box / sh; }
    if (dw < 1) dw = 1; if (dh < 1) dh = 1;
    tmp = (float *)malloc((size_t)dw * sh * 4 * sizeof(float));
    d = (unsigned char *)malloc((size_t)dw * dh * 4);
    if (!tmp || !d) { free(tmp); free(d); return NULL; }
    for (y = 0; y < sh; y++)                                         /* pass 1: across, into premultiplied floats */
        for (x = 0; x < dw; x++) {
            int n = Contrib(x, sw, dw, idx, wt); float acc[4] = { 0, 0, 0, 0 };
            for (k = 0; k < n; k++) {
                const unsigned char *p = s + ((size_t)y * sw + idx[k]) * 4; float a = p[3] / 255.0f;
                acc[0] += wt[k] * p[0] * a; acc[1] += wt[k] * p[1] * a; acc[2] += wt[k] * p[2] * a; acc[3] += wt[k] * a;
            }
            for (c = 0; c < 4; c++) tmp[((size_t)y * dw + x) * 4 + c] = acc[c];
        }
    for (y = 0; y < dh; y++) {                                       /* pass 2: down, then back to straight colour */
        int n = Contrib(y, sh, dh, idx, wt);
        for (x = 0; x < dw; x++) {
            float acc[4] = { 0, 0, 0, 0 }; unsigned char *q = d + ((size_t)y * dw + x) * 4; float al;
            for (k = 0; k < n; k++) for (c = 0; c < 4; c++) acc[c] += wt[k] * tmp[((size_t)idx[k] * dw + x) * 4 + c];
            al = acc[3];
            if (al > 0.002f) {
                for (c = 0; c < 3; c++) { float v = acc[c] / al + 0.5f; q[c] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v); }
                { float av = al * 255.0f + 0.5f; q[3] = (unsigned char)(av > 255 ? 255 : av); }
            } else q[0] = q[1] = q[2] = q[3] = 0;
        }
    }
    free(tmp);
    *ow_ = dw; *oh_ = dh;
    return d;
}


/* A soft shadow that makes a big icon float: the icon's own outline, blurred and pushed down, plus a darker oval of contact shadow below it.
   Built once per icon and size (together with the scaled picture). */
static void BoxBlur(float *p, int w, int h, int r)                 /* one horizontal + one vertical box pass */
{
    float *t = (float *)malloc(sizeof(float) * (size_t)(w > h ? w : h)); int x, y, k;
    if (!t || r < 1) { free(t); return; }
    for (y = 0; y < h; y++) {
        float *row = p + (size_t)y * w, sum = 0; int d = 2 * r + 1;
        for (k = -r; k <= r; k++) sum += row[k < 0 ? 0 : k >= w ? w - 1 : k];
        for (x = 0; x < w; x++) { t[x] = sum / d; sum += row[x + r + 1 >= w ? w - 1 : x + r + 1] - row[x - r < 0 ? 0 : x - r]; }
        memcpy(row, t, sizeof(float) * (size_t)w);
    }
    for (x = 0; x < w; x++) {
        float sum = 0; int d = 2 * r + 1;
        for (k = -r; k <= r; k++) sum += p[(size_t)(k < 0 ? 0 : k >= h ? h - 1 : k) * w + x];
        for (y = 0; y < h; y++) { t[y] = sum / d; sum += p[(size_t)(y + r + 1 >= h ? h - 1 : y + r + 1) * w + x] - p[(size_t)(y - r < 0 ? 0 : y - r) * w + x]; }
        for (y = 0; y < h; y++) p[(size_t)y * w + x] = t[y];
    }
    free(t);
}
static void BuildShadow(ICache *c, int size)
{
    int pad = size / 4, W = c->w + 2 * pad, H = c->h + 2 * pad, off = size / 11, r = size / 16 + 1, x, y, pass; float *f;
    int minx = c->w, maxx = -1, maxy = -1; float cxm, cym, rx, ry;
    if (size < 40) return;
    for (y = 0; y < c->h; y++) for (x = 0; x < c->w; x++) if (c->rgba[((size_t)y * c->w + x) * 4 + 3] > 40) { if (x < minx) minx = x; if (x > maxx) maxx = x; maxy = y; }
    if (maxx < 0) return;                                           /* nothing visible */
    cxm = pad + (minx + maxx) / 2.0f + 0.5f; cym = pad + maxy + 1 + off * 0.45f;                    /* the oval sits under what you can actually see, not under the empty margin of the picture */
    rx = (maxx - minx + 1) * 0.42f; ry = size * 0.07f + 1.0f;
    f = (float *)calloc((size_t)W * H, sizeof(float));
    c->sh = (unsigned char *)malloc((size_t)W * H);
    if (!f || !c->sh) { free(f); free(c->sh); c->sh = NULL; return; }
    for (y = 0; y < c->h; y++) for (x = 0; x < c->w; x++) {          /* the outline, one step lower */
        int dy = y + pad + off; if (dy >= H) continue;
        f[(size_t)dy * W + x + pad] = c->rgba[((size_t)y * c->w + x) * 4 + 3] / 255.0f * 0.50f;
    }
    for (pass = 0; pass < 3; pass++) BoxBlur(f, W, H, r);             /* three box passes ~ a gaussian */
    for (y = 0; y < H; y++) for (x = 0; x < W; x++) {                 /* the contact oval */
        float dx = (x + 0.5f - cxm) / rx, dy = (y + 0.5f - cym) / ry, d2 = dx * dx + dy * dy, v = d2 < 2.2f ? 0.58f * expf(-d2 * 1.7f) : 0, o = f[(size_t)y * W + x];
        if (v > o) o = v + o * 0.25f; else o = o + v * 0.25f;
        if (o > 0.75f) o = 0.75f;
        c->sh[(size_t)y * W + x] = (unsigned char)(o * 255.0f + 0.5f);
    }
    free(f);
    c->shw = W; c->shh = H; c->shpad = pad;
}

static int iconShadowDark = 1;
void G_IconShadow(int dark) { iconShadowDark = dark ? 1 : 0; }

static ICache *IconGet(const char *path, int size)
{
    int i; ICache *c = NULL;
    if (!win || !path || !path[0]) return NULL;
    if (!strncmp(path, "WBSHORTCUTS:", 12)) return NULL;           /* a virtual place, not a volume: never ask DOS for it */
    for (i = 0; i < nic; i++) if (ic[i].sz == size && !strcmp(ic[i].key, path)) { c = &ic[i]; break; }
    if (!c) {
        int rw, rh; unsigned char *raw;
        if (nic >= MAXIC) G_IconFlush();
        c = &ic[nic++]; memset(c, 0, sizeof *c);
        strncpy(c->key, path, sizeof c->key - 1); c->sz = size;
        raw = RenderIcon(path, &rw, &rh);
        if (raw) { c->rgba = Scale(raw, rw, rh, size, &c->w, &c->h); FreeVec(raw); }
        if (!c->rgba) c->miss = 1; else BuildShadow(c, size);
    }
    return c;
}

/* The two main colours of an icon (most colourful, different hues): 0 if it has none (a grey icon). */
int G_IconPalette(const char *path, unsigned int *out, int max)
{
    ICache *c = IconGet(path, 48); double wt[12], rs[12], gs[12], bs[12]; int x, y, k, b1 = -1, b2 = -1, n = 0; double bw = 0;
    if (!c || c->miss || !c->rgba || max < 1) return 0;
    for (k = 0; k < 12; k++) wt[k] = rs[k] = gs[k] = bs[k] = 0;
    for (y = 0; y < c->h; y++) for (x = 0; x < c->w; x++) {
        const unsigned char *s = c->rgba + ((size_t)y * c->w + x) * 4; float r = s[0] / 255.0f, g = s[1] / 255.0f, bl = s[2] / 255.0f, mx, mn, d, h, sat; int bin;
        if (s[3] < 200) continue;
        mx = r > g ? (r > bl ? r : bl) : (g > bl ? g : bl); mn = r < g ? (r < bl ? r : bl) : (g < bl ? g : bl); d = mx - mn;
        if (mx < 0.25f || d < 0.12f) continue;                       /* too dark or too grey to be a colour */
        sat = d / mx;
        if (mx == r) h = fmodf((g - bl) / d, 6.0f); else if (mx == g) h = (bl - r) / d + 2.0f; else h = (r - g) / d + 4.0f;
        if (h < 0) h += 6.0f;
        bin = (int)(h * 2.0f) % 12;
        { double w = (double)sat * mx; wt[bin] += w; rs[bin] += w * s[0]; gs[bin] += w * s[1]; bs[bin] += w * s[2]; }
    }
    for (k = 0; k < 12; k++) if (wt[k] > bw) { bw = wt[k]; b1 = k; }
    if (b1 < 0 || bw < 3.0) return 0;
    out[n++] = ((unsigned)(rs[b1] / wt[b1]) << 16) | ((unsigned)(gs[b1] / wt[b1]) << 8) | (unsigned)(bs[b1] / wt[b1]);
    if (max > 1) {
        double bw2 = 0;
        for (k = 0; k < 12; k++) { int dd = k > b1 ? k - b1 : b1 - k; if (dd > 6) dd = 12 - dd; if (dd >= 2 && wt[k] > bw2 && wt[k] > bw * 0.12) { bw2 = wt[k]; b2 = k; } }
        if (b2 >= 0) out[n++] = ((unsigned)(rs[b2] / wt[b2]) << 16) | ((unsigned)(gs[b2] / wt[b2]) << 8) | (unsigned)(bs[b2] / wt[b2]);
    }
    return n;
}

int G_Icon(const char *path, int x, int y, int size)
{
    int w = G_W(), h = G_H(), ix, iy, px, py;
    ICache *c = IconGet(path, size);
    if (!c) return 0;
    if (c->miss) return 0;
    ix = x + (size - c->w) / 2; iy = y + (size - c->h) / 2;
    {   int cx0, cy0, cx1, cy1; G_GetClip(&cx0, &cy0, &cx1, &cy1);
    if (c->sh && iconShadowDark) {                                 /* the floating shadow first, under the icon (dark mode only, and a light one) */
        for (py = 0; py < c->shh; py++) {
            int yy = iy - c->shpad + py; if (yy < cy0 || yy >= cy1) continue;
            for (px = 0; px < c->shw; px++) {
                int a = c->sh[(size_t)py * c->shw + px] * 5 / 11, xx = ix - c->shpad + px; unsigned char *d;
                if (!a || xx < cx0 || xx >= cx1) continue;
                d = G_Buf + ((size_t)yy * w + xx) * 3;
                d[0] = (unsigned char)(d[0] * (255 - a) / 255); d[1] = (unsigned char)(d[1] * (255 - a) / 255); d[2] = (unsigned char)(d[2] * (255 - a) / 255);
            }
        }
    }
    for (py = 0; py < c->h; py++) {
        int yy = iy + py; if (yy < cy0 || yy >= cy1) continue;
        for (px = 0; px < c->w; px++) {
            const unsigned char *s = c->rgba + ((size_t)py * c->w + px) * 4; unsigned char *d; int a = s[3], xx = ix + px;
            if (!a || xx < cx0 || xx >= cx1) continue;
            d = G_Buf + ((size_t)yy * w + xx) * 3;
            d[0] = (unsigned char)((s[0] * a + d[0] * (255 - a)) / 255); d[1] = (unsigned char)((s[1] * a + d[1] * (255 - a)) / 255); d[2] = (unsigned char)((s[2] * a + d[2] * (255 - a)) / 255);
        }
    }
    }
    return 1;
}
