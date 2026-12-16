/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* imgdec.c - PNG, JPEG (baseline + progressive), GIF and BMP decoders for the Directory Surfer preview */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "imgdec.h"

typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
#define MAXPIX 16000000UL

static u8 *ReadAll(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb"); long sz; u8 *b;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz < 8 || sz > 120L * 1024 * 1024) { fclose(f); return NULL; }
    b = (u8 *)malloc((size_t)sz + 8);
    if (!b || fread(b, 1, (size_t)sz, f) != (size_t)sz) { free(b); fclose(f); return NULL; }
    memset(b + sz, 0, 8); fclose(f); *n = (size_t)sz; return b;
}
static u8 *NewRGB(int w, int h)
{
    if (w <= 0 || h <= 0 || (unsigned long)w * (unsigned long)h > MAXPIX) return NULL;
    return (u8 *)malloc((size_t)w * (size_t)h * 3);
}
static void Over(u8 *d, int x, int y, int r, int g, int b, int a)          /* pixel over a light checkerboard */
{
    int bg = (((x >> 3) + (y >> 3)) & 1) ? 0xD6 : 0xF0;
    d[0] = (u8)((r * a + bg * (255 - a)) / 255); d[1] = (u8)((g * a + bg * (255 - a)) / 255); d[2] = (u8)((b * a + bg * (255 - a)) / 255);
}

/* ================================================================== inflate (zlib) into a buffer of known size */
typedef struct { const u8 *in; size_t n, pos; u32 bb; int bc; u8 *out; size_t on, op; int err; } Z;
typedef struct { short cnt[16], sym[320]; } H;
static int Bits(Z *z, int need)
{
    long v = z->bb;
    while (z->bc < need) { if (z->pos >= z->n) { z->err = 1; return 0; } v |= (long)z->in[z->pos++] << z->bc; z->bc += 8; }
    z->bb = (u32)(v >> need); z->bc -= need; return (int)(v & ((1L << need) - 1));
}
static void Build(H *h, const short *len, int n)
{
    short off[16]; int i;
    memset(h->cnt, 0, sizeof h->cnt);
    for (i = 0; i < n; i++) h->cnt[len[i]]++;
    off[1] = 0; for (i = 1; i < 15; i++) off[i + 1] = (short)(off[i] + h->cnt[i]);
    for (i = 0; i < n; i++) if (len[i]) h->sym[off[len[i]]++] = (short)i;
}
static int Dec(Z *z, const H *h)
{
    int code = 0, first = 0, index = 0, len;
    for (len = 1; len <= 15; len++) {
        int c = Bits(z, 1), cnt;
        if (z->err) return -1;
        code |= c; cnt = h->cnt[len];
        if (code - cnt < first) return h->sym[index + (code - first)];
        index += cnt; first += cnt; first <<= 1; code <<= 1;
    }
    return -1;
}
static const short LB[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
static const short LE[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
static const short DB[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
static const short DE[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
static int Codes(Z *z, const H *lc, const H *dc)
{
    for (;;) {
        int s = Dec(z, lc);
        if (s < 0) return 1;
        if (s < 256) { if (z->op >= z->on) return 1; z->out[z->op++] = (u8)s; }
        else if (s == 256) return 0;
        else {
            int len, dist, e; s -= 257; if (s >= 29) return 1;
            e = Bits(z, LE[s]); len = LB[s] + e; if (z->err) return 1;
            s = Dec(z, dc); if (s < 0 || s >= 30) return 1;
            e = Bits(z, DE[s]); dist = DB[s] + e; if (z->err) return 1;
            if ((size_t)dist > z->op || z->op + (size_t)len > z->on) return 1;
            while (len--) { z->out[z->op] = z->out[z->op - (size_t)dist]; z->op++; }
        }
    }
}
static int Inflate(const u8 *in, size_t n, u8 *out, size_t on)       /* zlib stream; returns bytes written (0 on error) */
{
    Z z; int last; static H fl, fd; static int fi; memset(&z, 0, sizeof z);
    z.in = in + 2; z.n = n > 2 ? n - 2 : 0; z.out = out; z.on = on;
    if (!fi) { short l[320]; int i; for (i = 0; i < 144; i++) l[i] = 8; for (; i < 256; i++) l[i] = 9; for (; i < 280; i++) l[i] = 7; for (; i < 288; i++) l[i] = 8; Build(&fl, l, 288); for (i = 0; i < 30; i++) l[i] = 5; Build(&fd, l, 30); fi = 1; }
    do {
        int type; last = Bits(&z, 1); type = Bits(&z, 2); if (z.err) return 0;
        if (type == 0) {
            unsigned len, nl; z.bb = 0; z.bc = 0;
            if (z.pos + 4 > z.n) return 0;
            len = z.in[z.pos] | (z.in[z.pos + 1] << 8); nl = z.in[z.pos + 2] | (z.in[z.pos + 3] << 8); z.pos += 4;
            if (len != (~nl & 0xFFFF) || z.pos + len > z.n || z.op + len > z.on) return 0;
            memcpy(out + z.op, z.in + z.pos, len); z.pos += len; z.op += len;
        } else if (type == 1) { if (Codes(&z, &fl, &fd)) return 0; }
        else if (type == 2) {
            short l[320]; static const u8 ord[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 }; int nl = Bits(&z, 5) + 257, nd = Bits(&z, 5) + 1, nc = Bits(&z, 4) + 4, i; H a, b;
            if (z.err || nl > 286 || nd > 30) return 0;
            memset(l, 0, sizeof l);
            for (i = 0; i < nc; i++) l[ord[i]] = (short)Bits(&z, 3);
            Build(&a, l, 19);
            for (i = 0; i < nl + nd;) {
                int s = Dec(&z, &a), rep, v = 0;
                if (s < 0) return 0;
                if (s < 16) l[i++] = (short)s;
                else {
                    if (s == 16) { if (!i) return 0; v = l[i - 1]; rep = 3 + Bits(&z, 2); } else if (s == 17) rep = 3 + Bits(&z, 3); else rep = 11 + Bits(&z, 7);
                    if (z.err || i + rep > nl + nd) return 0;
                    while (rep--) l[i++] = (short)v;
                }
            }
            Build(&b, l, nl); Build(&a, l + nl, nd);
            if (Codes(&z, &b, &a)) return 0;
        } else return 0;
    } while (!last);
    return (int)z.op;
}

/* ================================================================== PNG */
static u32 Be32(const u8 *p) { return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | p[3]; }
static int Paeth(int a, int b, int c) { int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c); return (pa <= pb && pa <= pc) ? a : pb <= pc ? b : c; }
static u8 *LoadPng(const u8 *d, size_t n, int *ow, int *oh)
{
    size_t pos = 8, zn = 0, zcap = 0; u8 *z = NULL, *raw = NULL, *rgb = NULL; int w = 0, h = 0, depth = 0, ct = 0, il = 0, bpp, pass, havePal = 0; u8 pal[768]; u8 trns[256]; int ntrns = 0; int tr16[3] = { -1, -1, -1 };
    memset(trns, 255, sizeof trns); memset(pal, 0, sizeof pal);
    while (pos + 12 <= n) {
        u32 len = Be32(d + pos); const u8 *c = d + pos + 8;
        if ((size_t)len > n - pos - 12) break;
        if (!memcmp(d + pos + 4, "IHDR", 4) && len >= 13) { w = (int)Be32(c); h = (int)Be32(c + 4); depth = c[8]; ct = c[9]; il = c[12]; }
        else if (!memcmp(d + pos + 4, "PLTE", 4)) { size_t k = len > 768 ? 768 : len; memcpy(pal, c, k); havePal = 1; }
        else if (!memcmp(d + pos + 4, "tRNS", 4)) {
            if (ct == 3) { size_t k = len > 256 ? 256 : len; memcpy(trns, c, k); ntrns = (int)k; }
            else if (ct == 0 && len >= 2) tr16[0] = (c[0] << 8) | c[1];
            else if (ct == 2 && len >= 6) { tr16[0] = (c[0] << 8) | c[1]; tr16[1] = (c[2] << 8) | c[3]; tr16[2] = (c[4] << 8) | c[5]; }
        }
        else if (!memcmp(d + pos + 4, "IDAT", 4)) {
            if (zn + len > zcap) { u8 *nz; zcap = (zn + len) * 2; nz = (u8 *)realloc(z, zcap); if (!nz) { free(z); return NULL; } z = nz; }
            memcpy(z + zn, c, len); zn += len;
        }
        else if (!memcmp(d + pos + 4, "IEND", 4)) break;
        pos += 12 + (size_t)len;
    }
    (void)ntrns;
    if (!z || w <= 0 || h <= 0 || (unsigned long)w * (unsigned long)h > MAXPIX || (ct != 0 && ct != 2 && ct != 3 && ct != 4 && ct != 6) ||
        (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16) || (ct == 3 && !havePal)) { free(z); return NULL; }
    {   int ch = ct == 0 ? 1 : ct == 2 ? 3 : ct == 3 ? 1 : ct == 4 ? 2 : 4; size_t total = 0, rowb;
        bpp = (ch * depth + 7) / 8;
        if (!il) total = (size_t)h * (1 + ((size_t)w * (size_t)ch * (size_t)depth + 7) / 8);
        else {
            static const int xs[7] = { 0,4,0,2,0,1,0 }, ys[7] = { 0,0,4,0,2,0,1 }, dx[7] = { 8,8,4,4,2,2,1 }, dy[7] = { 8,8,8,4,4,2,2 };
            for (pass = 0; pass < 7; pass++) { int pw = (w - xs[pass] + dx[pass] - 1) / dx[pass], ph = (h - ys[pass] + dy[pass] - 1) / dy[pass]; if (pw > 0 && ph > 0) total += (size_t)ph * (1 + ((size_t)pw * (size_t)ch * (size_t)depth + 7) / 8); }
        }
        raw = (u8 *)malloc(total + 16);
        if (!raw || !Inflate(z, zn, raw, total)) { free(z); free(raw); return NULL; }
        free(z);
        rgb = NewRGB(w, h);
        if (!rgb) { free(raw); return NULL; }
        {   size_t rp = 0; int passes = il ? 7 : 1;
            static const int xs[7] = { 0,4,0,2,0,1,0 }, ys[7] = { 0,0,4,0,2,0,1 }, dx[7] = { 8,8,4,4,2,2,1 }, dy[7] = { 8,8,8,4,4,2,2 };
            u8 *prev = NULL, *cur = NULL;
            for (pass = 0; pass < passes; pass++) {
                int pw = il ? (w - xs[pass] + dx[pass] - 1) / dx[pass] : w, ph = il ? (h - ys[pass] + dy[pass] - 1) / dy[pass] : h, y, x;
                if (pw <= 0 || ph <= 0) continue;
                rowb = ((size_t)pw * (size_t)ch * (size_t)depth + 7) / 8;
                prev = (u8 *)calloc(rowb + 8, 1); cur = (u8 *)calloc(rowb + 8, 1);
                if (!prev || !cur) { free(prev); free(cur); free(raw); free(rgb); return NULL; }
                for (y = 0; y < ph; y++) {
                    int ft = raw[rp++]; size_t i;
                    memcpy(cur, raw + rp, rowb); rp += rowb;
                    for (i = 0; i < rowb; i++) {
                        int a = i >= (size_t)bpp ? cur[i - (size_t)bpp] : 0, b = prev[i], c = i >= (size_t)bpp ? prev[i - (size_t)bpp] : 0;
                        switch (ft) { case 1: cur[i] = (u8)(cur[i] + a); break; case 2: cur[i] = (u8)(cur[i] + b); break; case 3: cur[i] = (u8)(cur[i] + ((a + b) >> 1)); break; case 4: cur[i] = (u8)(cur[i] + Paeth(a, b, c)); break; default: break; }
                    }
                    for (x = 0; x < pw; x++) {
                        int px = il ? xs[pass] + x * dx[pass] : x, py = il ? ys[pass] + y * dy[pass] : y, r, g, b, a = 255;
                        int s[4], k;
                        for (k = 0; k < ch; k++) {
                            if (depth == 8) s[k] = cur[x * ch + k];
                            else if (depth == 16) s[k] = (cur[(x * ch + k) * 2] << 8) | cur[(x * ch + k) * 2 + 1];
                            else { int bit = (x * ch + k) * depth; s[k] = (cur[bit >> 3] >> (8 - depth - (bit & 7))) & ((1 << depth) - 1); }
                        }
                        if (ct == 3) { int i2 = s[0]; r = pal[i2 * 3]; g = pal[i2 * 3 + 1]; b = pal[i2 * 3 + 2]; a = trns[i2 & 255]; }
                        else {
                            int sh = depth == 16 ? 8 : 0, mx = depth == 16 ? 255 : (1 << depth) - 1, v0 = s[0];
                            if (ct == 0 || ct == 4) { r = g = b = depth == 16 ? v0 >> 8 : v0 * 255 / mx; if (ct == 4) a = depth == 16 ? s[1] >> 8 : s[1]; else if (tr16[0] == v0) a = 0; }
                            else { r = s[0] >> sh; g = s[1] >> sh; b = s[2] >> sh; if (depth < 8) { r = s[0] * 255 / mx; g = s[1] * 255 / mx; b = s[2] * 255 / mx; } if (ct == 6) a = s[3] >> sh; else if (tr16[0] == s[0] && tr16[1] == s[1] && tr16[2] == s[2]) a = 0; }
                        }
                        if (a == 255) { u8 *o = rgb + ((size_t)py * (size_t)w + (size_t)px) * 3; o[0] = (u8)r; o[1] = (u8)g; o[2] = (u8)b; }
                        else Over(rgb + ((size_t)py * (size_t)w + (size_t)px) * 3, px, py, r, g, b, a);
                    }
                    { u8 *t = prev; prev = cur; cur = t; }
                }
                free(prev); free(cur);
            }
        }
        free(raw);
    }
    *ow = w; *oh = h; return rgb;
}

/* ================================================================== BMP */
static u8 *LoadBmp(const u8 *d, size_t n, int *ow, int *oh)
{
    unsigned off, hs, comp = 0, bits, ncol = 0; int w, h, top = 0, x, y; u8 *rgb; const u8 *pal; size_t stride;
    if (n < 54 || d[0] != 'B' || d[1] != 'M') return NULL;
    off = d[10] | (d[11] << 8) | (d[12] << 16) | ((unsigned)d[13] << 24); hs = d[14] | (d[15] << 8) | (d[16] << 16) | ((unsigned)d[17] << 24);
    if (hs < 40) return NULL;
    w = (int)(d[18] | (d[19] << 8) | (d[20] << 16) | ((unsigned)d[21] << 24)); h = (int)(d[22] | (d[23] << 8) | (d[24] << 16) | ((unsigned)d[25] << 24));
    bits = d[28] | (d[29] << 8); comp = d[30] | (d[31] << 8) | (d[32] << 16) | ((unsigned)d[33] << 24); ncol = d[46] | (d[47] << 8);
    if (h < 0) { h = -h; top = 1; }
    if (comp != 0 && !(comp == 3 && (bits == 32 || bits == 16))) return NULL;
    if (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32) return NULL;
    rgb = NewRGB(w, h); if (!rgb) return NULL;
    if (!ncol && bits <= 8) ncol = 1u << bits;
    pal = d + 14 + hs; stride = (((size_t)w * bits + 31) / 32) * 4;
    if ((size_t)off + stride * (size_t)h > n) { free(rgb); return NULL; }
    for (y = 0; y < h; y++) {
        const u8 *row = d + off + stride * (size_t)(top ? y : h - 1 - y); u8 *o = rgb + (size_t)y * (size_t)w * 3;
        for (x = 0; x < w; x++, o += 3) {
            if (bits == 24) { o[0] = row[x * 3 + 2]; o[1] = row[x * 3 + 1]; o[2] = row[x * 3]; }
            else if (bits == 32) { int a = row[x * 4 + 3]; if (a == 0 && comp == 0) a = 255; if (a == 255) { o[0] = row[x * 4 + 2]; o[1] = row[x * 4 + 1]; o[2] = row[x * 4]; } else Over(o, x, y, row[x * 4 + 2], row[x * 4 + 1], row[x * 4], a); }
            else { unsigned i = bits == 8 ? row[x] : (row[(x * bits) >> 3] >> (8 - bits - ((x * bits) & 7))) & ((1u << bits) - 1); if (i >= ncol) i = 0; o[0] = pal[i * 4 + 2]; o[1] = pal[i * 4 + 1]; o[2] = pal[i * 4]; }
        }
    }
    *ow = w; *oh = h; return rgb;
}

/* ================================================================== GIF (first frame) */
static u8 *LoadGif(const u8 *d, size_t n, int *ow, int *oh)
{
    int sw, sh, flags, bg, pos = 13, transp = -1, gn = 0; u8 gpal[768]; u8 *rgb = NULL;
    if (n < 14 || memcmp(d, "GIF8", 4)) return NULL;
    sw = d[6] | (d[7] << 8); sh = d[8] | (d[9] << 8); flags = d[10]; bg = d[11]; (void)bg;
    if (flags & 0x80) { gn = 2 << (flags & 7); if ((size_t)pos + (size_t)gn * 3 > n) return NULL; memcpy(gpal, d + pos, (size_t)gn * 3); pos += gn * 3; }
    rgb = NewRGB(sw, sh); if (!rgb) return NULL;
    { int i; for (i = 0; i < sw * sh; i++) { int x = i % sw, y = i / sw; Over(rgb + (size_t)i * 3, x, y, 0, 0, 0, 0); } }
    while ((size_t)pos < n) {
        int b = d[pos++];
        if (b == 0x21) { int lab = d[pos++]; if (lab == 0xF9 && d[pos] >= 4) { if (d[pos + 1] & 1) transp = d[pos + 4]; } while ((size_t)pos < n && d[pos]) pos += d[pos] + 1; pos++; }
        else if (b == 0x2C) {
            int ix, iy, iw, ih, lf, lzw, inter, ln = gn; u8 lpal[768]; const u8 *pal = gpal; u8 *idx; int cnt = 0, total, clear, eoi, next, cs, prev = -1, bits = 0, x, y, pass = 0;
            static u16 pre[4096]; static u8 suf[4096], stk[4097]; u32 acc = 0; int nb = 0; size_t blkEnd = 0; int blkLeft = 0;
            if ((size_t)pos + 9 > n) break;
            ix = d[pos] | (d[pos + 1] << 8); iy = d[pos + 2] | (d[pos + 3] << 8); iw = d[pos + 4] | (d[pos + 5] << 8); ih = d[pos + 6] | (d[pos + 7] << 8); lf = d[pos + 8]; pos += 9;
            inter = (lf & 0x40) != 0;
            if (lf & 0x80) { ln = 2 << (lf & 7); if ((size_t)pos + (size_t)ln * 3 > n) break; memcpy(lpal, d + pos, (size_t)ln * 3); pos += ln * 3; pal = lpal; }
            if (!ln) break;
            lzw = d[pos++]; if (lzw < 2 || lzw > 11) break;
            total = iw * ih; idx = (u8 *)malloc((size_t)total + 1); if (!idx) break;
            clear = 1 << lzw; eoi = clear + 1; next = eoi + 1; cs = lzw + 1; (void)blkEnd;
            for (x = 0; x < clear; x++) { pre[x] = 0; suf[x] = (u8)x; }
            while (cnt < total) {
                int code, c2;
                while (nb < cs) {
                    if (!blkLeft) { if ((size_t)pos >= n) goto gdone; blkLeft = d[pos++]; if (!blkLeft) goto gdone; }
                    if ((size_t)pos >= n) goto gdone;
                    acc |= (u32)d[pos++] << nb; nb += 8; blkLeft--;
                }
                code = (int)(acc & ((1u << cs) - 1)); acc >>= cs; nb -= cs;
                if (code == clear) { next = eoi + 1; cs = lzw + 1; prev = -1; continue; }
                if (code == eoi) break;
                if (prev < 0) { if (code >= clear) goto gdone; idx[cnt++] = (u8)code; prev = code; continue; }
                { int sp = 0, cur = code; u8 first;
                  if (code >= next) { if (code > next) goto gdone; cur = prev; stk[sp++] = 0; }
                  while (cur >= clear && sp < 4096) { stk[sp++] = suf[cur]; cur = pre[cur]; }
                  first = (u8)cur; stk[sp++] = first;
                  if (code >= next) stk[0] = first;
                  while (sp && cnt < total) idx[cnt++] = stk[--sp];
                  if (next < 4096) { pre[next] = (u16)prev; suf[next] = first; next++; if (next == (1 << cs) && cs < 12) cs++; }
                  prev = code; (void)c2; (void)bits; }
            }
        gdone:
            for (y = 0; y < ih; y++) {
                int row = y; if (inter) { static const int st[4] = { 0,4,2,1 }, sp2[4] = { 8,8,4,2 }; int yy = y, p; for (p = 0; p < 4; p++) { int rows = (ih - st[p] + sp2[p] - 1) / sp2[p]; if (yy < rows) { row = st[p] + yy * sp2[p]; break; } yy -= rows; } (void)pass; }
                for (x = 0; x < iw; x++) {
                    int i = y * iw + x, px = ix + x, py = iy + row;
                    if (i >= cnt || px >= sw || py >= sh || px < 0 || py < 0) continue;
                    if (idx[i] == transp) continue;
                    if (idx[i] < ln) { u8 *o = rgb + ((size_t)py * (size_t)sw + (size_t)px) * 3; o[0] = pal[idx[i] * 3]; o[1] = pal[idx[i] * 3 + 1]; o[2] = pal[idx[i] * 3 + 2]; }
                }
            }
            free(idx);
            *ow = sw; *oh = sh; return rgb;
        }
        else break;
    }
    free(rgb); return NULL;
}

/* ================================================================== JPEG */
typedef struct { u8 bits[17]; u8 val[256]; int mincode[18], maxcode[18], valptr[18]; int ok; } JH;
typedef struct { int id, h, v, tq, td, ta, bw, bh, pred; short *co; int cw, ch; } JC;
typedef struct {
    const u8 *d; size_t n, pos; int w, h, nc, prog, hmax, vmax, mcux, mcuy, ri, ok; u16 q[4][64]; JH dc[4], ac[4]; JC c[4];
    u32 bb; int bc; int eobrun; int hitMarker;
} J;
static const u8 ZZ[64] = { 0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63 };
static void JBuild(JH *h)
{
    int code = 0, k = 0, l;
    for (l = 1; l <= 16; l++) { h->valptr[l] = k; h->mincode[l] = code; code += h->bits[l]; k += h->bits[l]; h->maxcode[l] = h->bits[l] ? code - 1 : -1; code <<= 1; }
    h->ok = 1;
}
static int JBit(J *j)
{
    if (!j->bc) {
        int b;
        if (j->pos >= j->n) { j->hitMarker = 1; b = 0; }
        else {
            b = j->d[j->pos];
            if (b == 0xFF) { int b2 = j->pos + 1 < j->n ? j->d[j->pos + 1] : 0xD9; if (b2 == 0) j->pos += 2; else { j->hitMarker = 1; b = 0; } }
            else j->pos++;
        }
        j->bb = (u32)b; j->bc = 8;
    }
    j->bc--; return (int)((j->bb >> j->bc) & 1);
}
static int JBits(J *j, int n) { int v = 0; while (n--) v = (v << 1) | JBit(j); return v; }
static int JDec(J *j, const JH *h)
{
    int code = 0, l;
    for (l = 1; l <= 16; l++) { code = (code << 1) | JBit(j); if (h->maxcode[l] >= 0 && code <= h->maxcode[l] && code >= h->mincode[l]) return h->val[h->valptr[l] + code - h->mincode[l]]; }
    j->ok = 0; return 0;
}
static int Ext(int v, int n) { return n && v < (1 << (n - 1)) ? v - (1 << n) + 1 : v; }
static void JReset(J *j) { int i; j->bc = 0; j->eobrun = 0; j->hitMarker = 0; for (i = 0; i < 4; i++) j->c[i].pred = 0;
    /* skip to after the restart marker */
    while (j->pos + 1 < j->n && !(j->d[j->pos] == 0xFF && j->d[j->pos + 1] >= 0xD0 && j->d[j->pos + 1] <= 0xD7)) { if (j->d[j->pos] == 0xFF && j->d[j->pos + 1] != 0 && j->d[j->pos + 1] != 0xFF) return; j->pos++; }
    if (j->pos + 1 < j->n) j->pos += 2; }

static void JBlock(J *j, JC *c, short *blk, int ss, int se, int ah, int al)
{
    if (!j->prog) {
        int t = JDec(j, &j->dc[c->td]), diff = t ? Ext(JBits(j, t), t) : 0, k;
        c->pred += diff; blk[0] = (short)c->pred;
        for (k = 1; k < 64;) {
            int rs = JDec(j, &j->ac[c->ta]), r = rs >> 4, s = rs & 15;
            if (!j->ok) return;
            if (!s) { if (r == 15) { k += 16; continue; } break; }
            k += r; if (k > 63) { j->ok = 0; return; }
            blk[ZZ[k]] = (short)Ext(JBits(j, s), s); k++;
        }
        return;
    }
    if (ss == 0) {                                                  /* DC scans */
        if (ah == 0) { int t = JDec(j, &j->dc[c->td]), diff = t ? Ext(JBits(j, t), t) : 0; c->pred += diff; blk[0] = (short)(c->pred * (1 << al)); }
        else if (JBit(j)) blk[0] |= (short)(1 << al);
        return;
    }
    if (ah == 0) {                                                  /* AC first */
        int k;
        if (j->eobrun > 0) { j->eobrun--; return; }
        for (k = ss; k <= se;) {
            int rs = JDec(j, &j->ac[c->ta]), r = rs >> 4, s = rs & 15;
            if (!j->ok) return;
            if (!s) { if (r < 15) { j->eobrun = (1 << r) - 1; if (r) j->eobrun += JBits(j, r); break; } k += 16; continue; }
            k += r; if (k > 63) { j->ok = 0; return; }
            blk[ZZ[k]] = (short)(Ext(JBits(j, s), s) * (1 << al)); k++;
        }
        return;
    }
    {                                                               /* AC refinement */
        int p1 = 1 << al, m1 = -1 * (1 << al), k = ss;
        if (j->eobrun <= 0) {
            for (; k <= se; k++) {
                int rs = JDec(j, &j->ac[c->ta]), r = rs >> 4, s = rs & 15, val = 0;
                if (!j->ok) return;
                if (!s) { if (r < 15) { j->eobrun = (1 << r); if (r) j->eobrun += JBits(j, r); break; } }
                else val = JBit(j) ? p1 : m1;
                for (; k <= se; k++) {
                    short *cf = &blk[ZZ[k]];
                    if (*cf) { if (JBit(j)) { if ((*cf & p1) == 0) *cf = (short)(*cf >= 0 ? *cf + p1 : *cf + m1); } }
                    else { if (r == 0) { if (val) *cf = (short)val; break; } r--; }
                }
            }
        }
        if (j->eobrun > 0) {
            for (; k <= se; k++) { short *cf = &blk[ZZ[k]]; if (*cf && JBit(j)) { if ((*cf & p1) == 0) *cf = (short)(*cf >= 0 ? *cf + p1 : *cf + m1); } }
            j->eobrun--;
        }
    }
}
static int JScan(J *j, const u8 *hdr, int hl)
{
    int ns = hdr[0], i, ss, se, ah, al, sc[4], mcus, m, restartCnt = 0; JC *cc[4];
    if (hl < 1 + ns * 2 + 3 || ns < 1 || ns > 4) return 0;
    for (i = 0; i < ns; i++) {
        int id = hdr[1 + i * 2], k;
        for (k = 0; k < j->nc; k++) if (j->c[k].id == id) break;
        if (k == j->nc) return 0;
        cc[i] = &j->c[k]; cc[i]->td = hdr[2 + i * 2] >> 4; cc[i]->ta = hdr[2 + i * 2] & 15; if (cc[i]->td > 3 || cc[i]->ta > 3) return 0; sc[i] = k;
    }
    ss = hdr[1 + ns * 2]; se = hdr[2 + ns * 2]; ah = hdr[3 + ns * 2] >> 4; al = hdr[3 + ns * 2] & 15;
    if (!j->prog) { ss = 0; se = 63; ah = al = 0; }
    if (ss > 63 || se > 63 || ss > se) return 0;
    j->bc = 0; j->eobrun = 0; j->hitMarker = 0; for (i = 0; i < 4; i++) j->c[i].pred = 0; j->ok = 1;
    if (ns == 1) {
        JC *c = cc[0]; int bw = (j->w * c->h + j->hmax * 8 - 1) / (j->hmax * 8), bh = (j->h * c->v + j->vmax * 8 - 1) / (j->vmax * 8), bx, by;
        mcus = bw * bh; (void)mcus;
        for (by = 0; by < bh; by++) for (bx = 0; bx < bw; bx++) {
            if (j->ri && restartCnt == j->ri) { JReset(j); restartCnt = 0; }
            JBlock(j, c, c->co + ((size_t)by * (size_t)c->bw + (size_t)bx) * 64, ss, se, ah, al); restartCnt++;
            if (!j->ok) return 0;
        }
    } else {
        for (m = 0; m < j->mcux * j->mcuy; m++) {
            int mx = m % j->mcux, my = m / j->mcux;
            if (j->ri && restartCnt == j->ri) { JReset(j); restartCnt = 0; }
            for (i = 0; i < ns; i++) {
                JC *c = cc[i]; int yy, xx;
                for (yy = 0; yy < c->v; yy++) for (xx = 0; xx < c->h; xx++)
                    JBlock(j, c, c->co + ((size_t)(my * c->v + yy) * (size_t)c->bw + (size_t)(mx * c->h + xx)) * 64, ss, se, ah, al);
            }
            restartCnt++;
            if (!j->ok) return 0;
        }
    }
    (void)sc;
    /* find the next marker */
    while (j->pos + 1 < j->n && !(j->d[j->pos] == 0xFF && j->d[j->pos + 1] != 0 && j->d[j->pos + 1] != 0xFF && !(j->d[j->pos + 1] >= 0xD0 && j->d[j->pos + 1] <= 0xD7))) j->pos++;
    return 1;
}
static void Idct(const short *in, const u16 *q, u8 *out, int stride)
{
    static float C[8][8]; static int init; float tmp[64], blk[64]; int i, x, y, u;
    if (!init) { for (x = 0; x < 8; x++) for (u = 0; u < 8; u++) C[x][u] = (float)((u == 0 ? sqrt(0.125) : 0.5) * cos((2 * x + 1) * u * 3.14159265358979 / 16.0)); init = 1; }
    for (i = 0; i < 64; i++) blk[ZZ[0] * 0 + i] = (float)in[i] * (float)q[i];            /* q[] is stored in natural order */
    for (y = 0; y < 8; y++) for (x = 0; x < 8; x++) { float s = 0; for (u = 0; u < 8; u++) s += C[x][u] * blk[y * 8 + u]; tmp[y * 8 + x] = s; }
    for (x = 0; x < 8; x++) for (y = 0; y < 8; y++) { float s = 0; int v; for (v = 0; v < 8; v++) s += C[y][v] * tmp[v * 8 + x]; s += 128.0f; out[y * stride + x] = (u8)(s < 0 ? 0 : s > 255 ? 255 : (int)(s + 0.5f)); }
}
static u8 *LoadJpg(const u8 *d, size_t n, int *ow, int *oh)
{
    J *j = (J *)calloc(1, sizeof *j); size_t pos = 2; u8 *rgb = NULL; int i, gotSof = 0, scans = 0, adobe = -1;
    if (!j) return NULL;
    j->d = d; j->n = n; j->ok = 1;
    if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) { free(j); return NULL; }
    while (pos + 4 <= n) {
        int m, len; const u8 *p;
        if (d[pos] != 0xFF) { pos++; continue; }
        m = d[pos + 1];
        if (m == 0xFF) { pos++; continue; }
        if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7) || m == 0) { pos += 2; continue; }
        if (m == 0xD9) break;
        len = (d[pos + 2] << 8) | d[pos + 3]; p = d + pos + 4;
        if (len < 2 || pos + 2 + (size_t)len > n) break;
        len -= 2;
        if (m == 0xDB) {
            int k = 0;
            while (k < len) { int pq = p[k] >> 4, tq = p[k] & 15, e; k++; if (tq > 3) goto fail; for (e = 0; e < 64; e++) { int v; if (pq) { v = (p[k] << 8) | p[k + 1]; k += 2; } else v = p[k++]; j->q[tq][ZZ[e]] = (u16)v; } }
        } else if (m == 0xC4) {
            int k = 0;
            while (k + 17 <= len) {
                int tc = p[k] >> 4, th = p[k] & 15, tot = 0, e; JH *h; if (th > 3) goto fail;
                h = tc ? &j->ac[th] : &j->dc[th]; memset(h, 0, sizeof *h);
                for (e = 1; e <= 16; e++) { h->bits[e] = p[k + e]; tot += p[k + e]; }
                if (tot > 256 || k + 17 + tot > len) goto fail;
                memcpy(h->val, p + k + 17, (size_t)tot); JBuild(h); k += 17 + tot;
            }
        } else if (m == 0xC0 || m == 0xC1 || m == 0xC2) {
            if (gotSof || len < 6) goto fail;
            j->prog = m == 0xC2; j->h = (p[1] << 8) | p[2]; j->w = (p[3] << 8) | p[4]; j->nc = p[5];
            if (p[0] != 8 || (j->nc != 1 && j->nc != 3) || len < 6 + j->nc * 3 || (unsigned long)j->w * (unsigned long)j->h > MAXPIX || j->w <= 0 || j->h <= 0) goto fail;
            for (i = 0; i < j->nc; i++) { j->c[i].id = p[6 + i * 3]; j->c[i].h = p[7 + i * 3] >> 4; j->c[i].v = p[7 + i * 3] & 15; j->c[i].tq = p[8 + i * 3] & 3;
                if (j->c[i].h < 1 || j->c[i].h > 4 || j->c[i].v < 1 || j->c[i].v > 4) goto fail;
                if (j->c[i].h > j->hmax) j->hmax = j->c[i].h; if (j->c[i].v > j->vmax) j->vmax = j->c[i].v; }
            j->mcux = (j->w + 8 * j->hmax - 1) / (8 * j->hmax); j->mcuy = (j->h + 8 * j->vmax - 1) / (8 * j->vmax);
            for (i = 0; i < j->nc; i++) {
                JC *c = &j->c[i]; c->bw = j->mcux * c->h; c->bh = j->mcuy * c->v;
                c->co = (short *)calloc((size_t)c->bw * (size_t)c->bh * 64, sizeof(short)); if (!c->co) goto fail;
            }
            gotSof = 1;
        } else if (m == 0xC3 || (m >= 0xC5 && m <= 0xCF && m != 0xC8 && m != 0xCC)) goto fail;       /* lossless, hierarchical, arithmetic */
        else if (m == 0xDD) j->ri = (p[0] << 8) | p[1];
        else if (m == 0xEE && len >= 12 && !memcmp(p, "Adobe", 5)) adobe = p[11];
        else if (m == 0xDA) {
            if (!gotSof) goto fail;
            j->pos = pos + 2 + (size_t)len + 2;
            if (!JScan(j, p, len)) { if (!scans) goto fail; break; }
            scans++; pos = j->pos; continue;
        }
        pos += 4 + (size_t)len;
    }
    if (!gotSof || !scans) goto fail;
    {   u8 *pl[3]; int pw[3], ph[3];
        rgb = NewRGB(j->w, j->h); if (!rgb) goto fail;
        for (i = 0; i < j->nc; i++) {
            JC *c = &j->c[i]; int bx, by; pw[i] = c->bw * 8; ph[i] = c->bh * 8;
            pl[i] = (u8 *)malloc((size_t)pw[i] * (size_t)ph[i]); if (!pl[i]) goto fail;
            for (by = 0; by < c->bh; by++) for (bx = 0; bx < c->bw; bx++) Idct(c->co + ((size_t)by * (size_t)c->bw + (size_t)bx) * 64, j->q[c->tq], pl[i] + (size_t)by * 8 * (size_t)pw[i] + (size_t)bx * 8, pw[i]);
        }
        {   int x, y;
            for (y = 0; y < j->h; y++) for (x = 0; x < j->w; x++) {
                u8 *o = rgb + ((size_t)y * (size_t)j->w + (size_t)x) * 3; int Y, Cb, Cr, r, g, b;
                { JC *c = &j->c[0]; Y = pl[0][(size_t)(y * c->v / j->vmax) * (size_t)pw[0] + (size_t)(x * c->h / j->hmax)]; }
                if (j->nc == 1) { o[0] = o[1] = o[2] = (u8)Y; continue; }
                { JC *c = &j->c[1]; Cb = pl[1][(size_t)(y * c->v / j->vmax) * (size_t)pw[1] + (size_t)(x * c->h / j->hmax)]; }
                { JC *c = &j->c[2]; Cr = pl[2][(size_t)(y * c->v / j->vmax) * (size_t)pw[2] + (size_t)(x * c->h / j->hmax)]; }
                if (adobe == 0) { o[0] = (u8)Y; o[1] = (u8)Cb; o[2] = (u8)Cr; continue; }               /* plain RGB */
                r = Y + ((91881 * (Cr - 128)) >> 16); g = Y - ((22554 * (Cb - 128) + 46802 * (Cr - 128)) >> 16); b = Y + ((116130 * (Cb - 128)) >> 16);
                o[0] = (u8)(r < 0 ? 0 : r > 255 ? 255 : r); o[1] = (u8)(g < 0 ? 0 : g > 255 ? 255 : g); o[2] = (u8)(b < 0 ? 0 : b > 255 ? 255 : b);
            }
        }
        for (i = 0; i < j->nc; i++) free(pl[i]);
    }
    *ow = j->w; *oh = j->h;
    for (i = 0; i < 4; i++) free(j->c[i].co);
    free(j); return rgb;
fail:
    for (i = 0; i < 4; i++) free(j->c[i].co);
    free(rgb); free(j); return NULL;
}

unsigned char *Img_Load(const char *path, int *w, int *h)
{
    size_t n; u8 *d = ReadAll(path, &n), *r = NULL;
    if (!d) return NULL;
    if (n > 8 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8)) r = LoadPng(d, n, w, h);
    else if (d[0] == 0xFF && d[1] == 0xD8) r = LoadJpg(d, n, w, h);
    else if (!memcmp(d, "GIF8", 4)) r = LoadGif(d, n, w, h);
    else if (d[0] == 'B' && d[1] == 'M') r = LoadBmp(d, n, w, h);
    free(d); return r;
}
