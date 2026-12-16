/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* wallcol.c - the colours of the Workbench wallpaper, for the start-file outline.
   The wallpaper is found the way the SanpOS bars find it: Wanderer's own settings (ENV:SYS/Wanderer/global.prefs), then the picture is read through
   picture.datatype.  A solid-colour background gives a ring built from that colour.  Nothing is copied or saved anywhere. */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <datatypes/datatypes.h>
#include <datatypes/pictureclass.h>
#include <proto/exec.h>
#include <proto/dos.h>
#define DataTypesBase WCDTBase
#include <proto/datatypes.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "fsys.h"

#define PREFS_ENV  "ENV:SYS/Wanderer/global.prefs"
#define PREFS_ARC  "ENVARC:SYS/Wanderer/global.prefs"
struct Library *WCDTBase = NULL;

static unsigned long be32(const UBYTE *p) { return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) | ((unsigned long)p[2] << 8) | p[3]; }
static UBYTE *ReadFile(const char *name, long *len)
{
    BPTR f = Open((CONST_STRPTR)name, MODE_OLDFILE); UBYTE *b = NULL; LONG got; struct FileInfoBlock *fib;
    if (!f) return NULL;
    fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
    if (fib && ExamineFH(f, fib) && fib->fib_Size > 0 && fib->fib_Size < 1000000)
    {
        b = (UBYTE *)AllocVec((ULONG)fib->fib_Size + 8, MEMF_CLEAR);
        if (b) { got = Read(f, b, fib->fib_Size); if (got != fib->fib_Size) { FreeVec(b); b = NULL; } else *len = got; }
    }
    if (fib) FreeDosObject(DOS_FIB, fib);
    Close(f);
    return b;
}

/* the Workbench background spec: "5:path" (a picture) or "2:rRRRRRRRR,GGGGGGGG,BBBBBBBB" (a colour) */
static BOOL ReadSpec(char *spec, int max)
{
    long len = 0, p; UBYTE *b = ReadFile(PREFS_ENV, &len); BOOL found = FALSE, pending = FALSE;
    if (!b) b = ReadFile(PREFS_ARC, &len);
    if (!b) return FALSE;
    if (len < 20 || memcmp(b, "FORM", 4)) { FreeVec(b); return FALSE; }
    p = 12;
    while (p + 8 <= len && !found)
    {
        unsigned long sz = be32(b + p + 4); long adv = 8 + (long)sz + (long)(sz & 1); UBYTE *d = b + p + 8;
        if (p + adv > len) break;
        if (pending)
        {
            long sl = 0;
            while (sl < (long)sz && d[sl]) sl++;
            snprintf(spec, max, "%.*s", sl < max - 1 ? (int)sl : max - 1, (const char *)d);
            found = TRUE;
        }
        else if (sz == 104 && !strncmp((const char *)d, "wanderer:viewsettings.Workbench", 31) && d[31] == 0) pending = TRUE;
        p += adv;
    }
    FreeVec(b);
    return found;
}
static int HexPair(const char *s) { int v = 0, i; for (i = 0; i < 2; i++) { char c = s[i]; v <<= 4; if (c >= '0' && c <= '9') v |= c - '0'; else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10; else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10; else return -1; } return v; }

static UBYTE *LoadPicture(const char *path, LONG *iw, LONG *ih)
{
    Object *dt; struct BitMapHeader *bmh = NULL; UBYTE *px = NULL;
    dt = NewDTObject((APTR)path, DTA_GroupID, GID_PICTURE, PDTA_Remap, FALSE, PDTA_DestMode, PMODE_V43, TAG_END);
    if (!dt) return NULL;
    DoDTMethod(dt, NULL, NULL, DTM_PROCLAYOUT, NULL, DTSIF_NEWSIZE);
    GetDTAttrs(dt, PDTA_BitMapHeader, (IPTR)&bmh, TAG_END);
    if (bmh && bmh->bmh_Width > 0 && bmh->bmh_Height > 0 && (long)bmh->bmh_Width * bmh->bmh_Height < 40000000L)
    {
        LONG w = bmh->bmh_Width, h = bmh->bmh_Height;
        px = (UBYTE *)AllocVec((ULONG)(w * h * 3), MEMF_ANY);
        if (px)
        {
            struct pdtBlitPixelArray pa;
            pa.MethodID = PDTM_READPIXELARRAY; pa.pbpa_PixelData = px; pa.pbpa_PixelFormat = PBPAFMT_RGB; pa.pbpa_PixelArrayMod = (ULONG)(w * 3);
            pa.pbpa_Left = 0; pa.pbpa_Top = 0; pa.pbpa_Width = (ULONG)w; pa.pbpa_Height = (ULONG)h;
            DoMethodA(dt, (Msg)&pa);
            *iw = w; *ih = h;
        }
    }
    DisposeDTObject(dt);
    return px;
}

/* ---- colour helpers */
static void ToHSV(int r, int g, int b, float *h, float *s, float *v)
{
    float R = r / 255.0f, G = g / 255.0f, B = b / 255.0f, mx = fmaxf(R, fmaxf(G, B)), mn = fminf(R, fminf(G, B)), d = mx - mn, hh = 0;
    if (d > 1e-5f) {
        if (mx == R) hh = fmodf((G - B) / d, 6.0f); else if (mx == G) hh = (B - R) / d + 2; else hh = (R - G) / d + 4;
        hh *= 60; if (hh < 0) hh += 360;
    }
    *h = hh; *s = mx > 0 ? d / mx : 0; *v = mx;
}
static unsigned int FromHSV(float h, float s, float v)
{
    float c = v * s, x, m = v - c, R = 0, G = 0, B = 0;
    h = fmodf(h, 360.0f); if (h < 0) h += 360;
    x = c * (1 - fabsf(fmodf(h / 60.0f, 2.0f) - 1));
    if (h < 60) { R = c; G = x; } else if (h < 120) { R = x; G = c; } else if (h < 180) { G = c; B = x; } else if (h < 240) { G = x; B = c; } else if (h < 300) { R = x; B = c; } else { R = c; B = x; }
    return ((unsigned int)((R + m) * 255 + 0.5f) << 16) | ((unsigned int)((G + m) * 255 + 0.5f) << 8) | (unsigned int)((B + m) * 255 + 0.5f);
}
static float HueDist(float a, float b) { float d = fabsf(a - b); return d > 180 ? 360 - d : d; }

/* a ring of related colours around one base colour (a solid background, or when there is no wallpaper picture) */
static int RingFromBase(unsigned int base, unsigned int *out, int max)
{
    static const float off[] = { 0, 28, 62, -30, -62, 150 };
    float h, s, v; int i, n = max < 6 ? max : 6;
    ToHSV((base >> 16) & 255, (base >> 8) & 255, base & 255, &h, &s, &v);
    if (s < 0.25f) s = 0.55f;
    if (v < 0.7f) v = 0.85f;
    for (i = 0; i < n; i++) out[i] = FromHSV(h + off[i], s, v);
    return n;
}

/* up to max colours that stand out in the wallpaper, in hue order so the ring blends; 0 if the wallpaper cannot be read */
int Fs_WallPalette(unsigned int *out, int max, unsigned int fallback)
{
    char spec[400]; UBYTE *pic; LONG iw = 0, ih = 0; int gx = 16, gy = 9, cx, cy, n = 0, i, j, k;
    float ch[16 * 9], cs[16 * 9], cv[16 * 9], wt[16 * 9];
    unsigned int pick[8]; float ph[8];
    if (max < 2) return 0;
    if (max > 8) max = 8;
    if (!WCDTBase) WCDTBase = OpenLibrary((CONST_STRPTR)"datatypes.library", 0);
    if (!ReadSpec(spec, sizeof spec)) return RingFromBase(fallback, out, max);
    if (spec[0] == '2' && spec[1] == ':' && spec[2] == 'r')
    {
        int r = HexPair(spec + 3), g = HexPair(spec + 12), b = HexPair(spec + 21);
        float h, s, v;
        if (r < 0 || g < 0 || b < 0) return RingFromBase(fallback, out, max);
        ToHSV(r, g, b, &h, &s, &v);
        return RingFromBase(s < 0.15f ? fallback : (((unsigned)r << 16) | ((unsigned)g << 8) | (unsigned)b), out, max);   /* a grey background gives no hue to borrow */
    }
    if (!(spec[0] == '5' && spec[1] == ':') || !WCDTBase) return RingFromBase(fallback, out, max);
    pic = LoadPicture(spec + 2, &iw, &ih);
    if (!pic || iw < gx || ih < gy) { if (pic) FreeVec(pic); return RingFromBase(fallback, out, max); }
    for (cy = 0; cy < gy; cy++)                                  /* the wallpaper as a 16 x 9 grid of average colours */
        for (cx = 0; cx < gx; cx++)
        {
            long x0 = (long)iw * cx / gx, x1 = (long)iw * (cx + 1) / gx, y0 = (long)ih * cy / gy, y1 = (long)ih * (cy + 1) / gy, sx = (x1 - x0) / 8 + 1, sy = (y1 - y0) / 8 + 1, x, y, cnt = 0, R = 0, G = 0, B = 0;
            float h, s, v;
            for (y = y0; y < y1; y += sy) for (x = x0; x < x1; x += sx) { const UBYTE *p = pic + ((size_t)y * iw + x) * 3; R += p[0]; G += p[1]; B += p[2]; cnt++; }
            if (!cnt) cnt = 1;
            ToHSV((int)(R / cnt), (int)(G / cnt), (int)(B / cnt), &h, &s, &v);
            i = cy * gx + cx; ch[i] = h; cs[i] = s; cv[i] = v; wt[i] = s * (0.35f + v);               /* colourful and not too dark */
        }
    FreeVec(pic);
    while (n < max)                                              /* greedy: the most colourful cell not already close in hue to one taken */
    {
        int best = -1; float bw = 0;
        for (i = 0; i < gx * gy; i++)
        {
            float w = wt[i], md = 360;
            if (w <= 0.02f) continue;
            for (j = 0; j < n; j++) { float d = HueDist(ch[i], ph[j]); if (d < md) md = d; }
            if (n && md < 24) continue;
            if (n) w *= 0.5f + md / 180.0f;
            if (w > bw) { bw = w; best = i; }
        }
        if (best < 0) break;
        {   float s = cs[best], v = cv[best];
            if (s >= 0.12f) { s = fminf(1.0f, s * 1.3f + 0.1f); if (s < 0.5f) s = 0.5f; }              /* make it readable as an outline */
            if (v < 0.75f) v = 0.75f;
            pick[n] = FromHSV(ch[best], s, v); ph[n] = ch[best]; n++;
            wt[best] = 0;
        }
    }
    if (n < 2) return RingFromBase(n == 1 ? pick[0] : fallback, out, max);      /* a nearly grey picture: build the ring around its one colour */
    for (i = 0; i < n; i++) for (j = i + 1; j < n; j++) if (ph[j] < ph[i]) { float t = ph[i]; unsigned int u = pick[i]; ph[i] = ph[j]; ph[j] = t; pick[i] = pick[j]; pick[j] = u; }
    for (k = 0; k < n; k++) out[k] = pick[k];
    return n;
}
