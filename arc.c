/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* arc.c - archive support for Directory Surfer (portable C: uses only fsys.h, stdio, string, stdlib, time).
 *   Built in:   ZIP create/extract (stored + deflate), TAR, TAR.GZ/TGZ, GZ extract.
 *   Helpers:    RAR, LhA/LZH, LZX, 7z and many more extract via UnRAR / LhA / 7za / UnArc when they are installed;
 *               LhA and 7z archives can also be created that way. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <time.h>
#include "fsys.h"
#include "arc.h"

typedef unsigned int   au32;
typedef unsigned short au16;
typedef unsigned char  au8;

void (*Arc_Progress)(const char *what);
int Arc_Done, Arc_Skipped, Arc_Failed;
int Arc_NeedPassword;
static const char *zipPw;            /* password for the zip being read or written (NULL / empty = none) */
static int lhaUnsupported;
/* listing / single-entry extraction: the readers below are shared by Arc_List and Arc_ExtractOne */
static void (*listCb)(void *ud, const char *name, int isdir, unsigned long long size, long days, long mins);
static void *listUd;
static const char *onlyPrefix;       /* extract only this entry (or this drawer and what is in it) */
static const char *OnlyRel(const char *name)      /* NULL if name is not the wanted entry; else the name relative to the entry's parent drawer */
{
    size_t n, pl = strlen(onlyPrefix); const char *ls;
    while (name[0] == '.' && name[1] == '/') name += 2;
    n = strlen(name);
    while (n && name[n - 1] == '/') n--;
    if (n < pl || strncmp(name, onlyPrefix, pl) || (n > pl && name[pl] != '/')) return NULL;
    ls = strrchr(onlyPrefix, '/');
    return name + (ls ? (size_t)(ls - onlyPrefix) + 1 : 0);
}
static long DosToAmiga(unsigned dd, unsigned dt, long *mins)   /* DOS date/time -> AmigaDOS days since 1978-01-01 and minutes */
{
    long y = 1980 + (long)(dd >> 9), m = (long)((dd >> 5) & 15), d = (long)(dd & 31), era, yoe, doy, doe, days;
    if (m < 1 || m > 12) m = 1; if (d < 1) d = 1;
    y -= m <= 2; era = (y >= 0 ? y : y - 399) / 400; yoe = y - era * 400;
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1; doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    days = era * 146097 + doe - 719468;
    *mins = (long)((dt >> 11) * 60 + ((dt >> 5) & 63));
    return days - 2922;
}
unsigned long long Arc_Cur, Arc_Tot;
static FILE *progF;                  /* stream archives: progress = read position in the archive file */
static char firstErr[220];

static void Prog(const char *s) { if (Arc_Progress) Arc_Progress(s); }
static void SetErr(char *e, int n, const char *f, ...)
{
    va_list a;
    if (!e || n <= 0) return;
    va_start(a, f); vsnprintf(e, (size_t)n, f, a); va_end(a);
}
static void FirstErr(const char *f, ...)           /* remember the first problem of an operation */
{
    va_list a;
    if (firstErr[0]) return;
    va_start(a, f); vsnprintf(firstErr, sizeof firstErr, f, a); va_end(a);
}

/* ------------------------------------------------------------------ names */
static int EndsWith(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && !strcasecmp(s + a - b, suf);
}
int Arc_Kind(const char *n)
{
    static const char *other[] = { ".lzx", ".cab", ".arj", ".zoo", ".dms", ".bz2", ".xz", ".tbz", ".tbz2", ".txz", ".iso", ".cpio", ".rpm", ".deb", ".ace", ".z", ".arc", NULL };
    int i;
    if (EndsWith(n, ".info")) return AK_NONE;
    if (EndsWith(n, ".zip") || EndsWith(n, ".jar")) return AK_ZIP;
    if (EndsWith(n, ".tar.gz") || EndsWith(n, ".tgz") || EndsWith(n, ".taz")) return AK_TGZ;
    if (EndsWith(n, ".tar.bz2") || EndsWith(n, ".tar.xz")) return AK_OTHER;
    if (EndsWith(n, ".tar")) return AK_TAR;
    if (EndsWith(n, ".gz")) return AK_GZ;
    if (EndsWith(n, ".rar")) return AK_RAR;
    if (EndsWith(n, ".lha") || EndsWith(n, ".lzh")) return AK_LHA;
    if (EndsWith(n, ".7z")) return AK_7Z;
    for (i = 0; other[i]; i++) if (EndsWith(n, other[i])) return AK_OTHER;
    return AK_NONE;
}
const char *Arc_CreateExt(int fmt) { return fmt == AC_LHA ? ".lha" : fmt == AC_7Z ? ".7z" : fmt == AC_RAR ? ".rar" : ".zip"; }
int Arc_CanPassword(int fmt) { return fmt == AC_ZIP || fmt == AC_7Z || fmt == AC_RAR; }
void Arc_Stem(const char *name, char *out, int size)
{
    char *dot; size_t l;
    strncpy(out, name, (size_t)size - 1); out[size - 1] = 0;
    l = strlen(out);
    if (EndsWith(out, ".tar.gz")) { out[l - 7] = 0; return; }
    if (EndsWith(out, ".tar.bz2")) { out[l - 8] = 0; return; }
    if (EndsWith(out, ".tar.xz")) { out[l - 7] = 0; return; }
    dot = strrchr(out, '.');
    if (dot && dot != out) *dot = 0;
}

/* ------------------------------------------------------------------ crc, small helpers */
static au32 crct[256]; static int crcok;
static void CrcInit(void)
{
    au32 n, c; int k;
    for (n = 0; n < 256; n++) { c = n; for (k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; crct[n] = c; }
    crcok = 1;
}
static au32 Crc(au32 crc, const au8 *p, size_t n)
{
    if (!crcok) CrcInit();
    crc = ~crc;
    while (n--) crc = crct[(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}
static unsigned Le16(const au8 *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static au32 Le32(const au8 *p) { return (au32)p[0] | ((au32)p[1] << 8) | ((au32)p[2] << 16) | ((au32)p[3] << 24); }
static void Pu16(au8 *p, unsigned v) { p[0] = (au8)v; p[1] = (au8)(v >> 8); }
static void Pu32(au8 *p, au32 v) { p[0] = (au8)v; p[1] = (au8)(v >> 8); p[2] = (au8)(v >> 16); p[3] = (au8)(v >> 24); }

/* ------------------------------------------------------------------ zip password (traditional PKWARE encryption) */
typedef struct { au32 k[3]; } ZK;
static void ZkUpd(ZK *z, au8 c)
{
    z->k[0] = crct[(z->k[0] ^ c) & 255] ^ (z->k[0] >> 8);
    z->k[1] = (z->k[1] + (z->k[0] & 255)) * 134775813u + 1u;
    z->k[2] = crct[(z->k[2] ^ (z->k[1] >> 24)) & 255] ^ (z->k[2] >> 8);
}
static void ZkInit(ZK *z, const char *pw)
{
    if (!crcok) CrcInit();
    z->k[0] = 0x12345678u; z->k[1] = 0x23456789u; z->k[2] = 0x34567890u;
    for (; *pw; pw++) ZkUpd(z, (au8)*pw);
}
static au8 ZkStream(const ZK *z) { unsigned t = (z->k[2] & 0xFFFFu) | 2u; return (au8)((t * (t ^ 1u)) >> 8); }
static au8 ZkDec(ZK *z, au8 c) { c ^= ZkStream(z); ZkUpd(z, c); return c; }
static au8 ZkEnc(ZK *z, au8 p) { au8 c = (au8)(p ^ ZkStream(z)); ZkUpd(z, p); return c; }

/* a name inside an archive -> a safe path below dest; makes the parent drawers. 0 = refused (.. or volume change) */
static int EnsureDir(const char *p)
{
    if (Fs_IsDir(p)) return 1;
    if (Fs_Exists(p)) return 0;
    return Fs_MkDir(p);
}
static int IsRootName(const char *n)      /* "./" "/" "." "" : the extraction drawer itself */
{
    while (*n == '.' || *n == '/' || *n == '\\') n++;
    return *n == 0;
}
static int PrepPath(const char *dest, const char *rel, char *out, int osz)
{
    char tmp[700], cur[700]; char *comp[64]; int nc = 0, i;
    char *p;
    strncpy(tmp, rel, sizeof tmp - 1); tmp[sizeof tmp - 1] = 0;
    for (p = tmp; *p; p++) if (*p == '\\') *p = '/';
    p = tmp;
    while (*p) {
        char *s = p;
        while (*p && *p != '/') p++;
        if (*p) *p++ = 0;
        if (!*s || !strcmp(s, ".")) continue;
        if (!strcmp(s, "..") || strchr(s, ':') || strlen(s) > 107) return 0;
        if (nc >= 63) return 0;
        comp[nc++] = s;
    }
    if (!nc) return 0;
    strncpy(cur, dest, sizeof cur - 1); cur[sizeof cur - 1] = 0;
    for (i = 0; i < nc; i++) {
        char nx[700];
        Fs_Join(nx, sizeof nx, cur, comp[i]);
        if (i < nc - 1 && !EnsureDir(nx)) return 0;
        strncpy(cur, nx, sizeof cur - 1); cur[sizeof cur - 1] = 0;
    }
    strncpy(out, cur, (size_t)osz - 1); out[osz - 1] = 0;
    return 1;
}

/* ------------------------------------------------------------------ inflate (streaming, own implementation of RFC 1951) */
typedef struct {
    FILE *in; long inLeft;                    /* inLeft < 0: read to the end of the file */
    au8 ib[8192]; int ip, il;
    au32 bb; int bc;
    au8 win[32768]; unsigned wp, fl; unsigned long long total;
    int (*sink)(void *, const au8 *, size_t); void *sud;
    int err; ZK *zk;                          /* zip password: decrypt what is read */
} Inf;

static int IbFill(Inf *s)
{
    size_t want = sizeof s->ib, g;
    if (s->inLeft >= 0 && (long)want > s->inLeft) want = (size_t)s->inLeft;
    if (!want) return -1;
    g = fread(s->ib, 1, want, s->in);
    if (!g) return -1;
    if (s->zk) { size_t q; for (q = 0; q < g; q++) s->ib[q] = ZkDec(s->zk, s->ib[q]); }
    s->ip = 0; s->il = (int)g;
    if (s->inLeft >= 0) s->inLeft -= (long)g;
    return 0;
}
static int NextByte(Inf *s)
{
    if (s->ip >= s->il && IbFill(s)) { s->err = -1; return 0; }
    return s->ib[s->ip++];
}
static unsigned GetBits(Inf *s, int need)
{
    au32 v = s->bb;
    while (s->bc < need) { v |= (au32)NextByte(s) << s->bc; s->bc += 8; }
    s->bb = v >> need; s->bc -= need;
    return v & ((1u << need) - 1u);
}
static int FlushW(Inf *s)
{
    if (s->wp > s->fl && s->sink(s->sud, s->win + s->fl, s->wp - s->fl)) { s->err = -2; return -1; }
    s->fl = s->wp;
    return 0;
}
static void PutB(Inf *s, au8 b)
{
    s->win[s->wp++] = b; s->total++;
    if (s->wp == 32768) { FlushW(s); s->wp = 0; s->fl = 0; }
}

struct Huff { short count[16]; short symbol[288]; };

static int Construct(struct Huff *h, const short *length, int n)
{
    int sym, len, left; short offs[16];
    for (len = 0; len <= 15; len++) h->count[len] = 0;
    for (sym = 0; sym < n; sym++) h->count[length[sym]]++;
    if (h->count[0] == n) return 0;
    left = 1;
    for (len = 1; len <= 15; len++) { left <<= 1; left -= h->count[len]; if (left < 0) return left; }
    offs[1] = 0;
    for (len = 1; len < 15; len++) offs[len + 1] = (short)(offs[len] + h->count[len]);
    for (sym = 0; sym < n; sym++) if (length[sym]) h->symbol[offs[length[sym]]++] = (short)sym;
    return left;
}
static int Decode(Inf *s, const struct Huff *h)
{
    int len, code = 0, first = 0, index = 0, count;
    for (len = 1; len <= 15; len++) {
        code |= (int)GetBits(s, 1);
        count = h->count[len];
        if (code - count < first) return h->symbol[index + (code - first)];
        index += count; first += count; first <<= 1; code <<= 1;
    }
    return -10;
}
static const short LENS[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
static const short LEXT[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
static const short DISTS[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
static const short DEXT[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };

static int Codes(Inf *s, const struct Huff *lc, const struct Huff *dc)
{
    int sym;
    for (;;) {
        sym = Decode(s, lc);
        if (s->err) return s->err;
        if (sym < 0) return sym;
        if (sym < 256) PutB(s, (au8)sym);
        else if (sym == 256) return 0;
        else {
            int len, dist;
            sym -= 257;
            if (sym >= 29) return -9;
            len = LENS[sym] + (int)GetBits(s, LEXT[sym]);
            sym = Decode(s, dc);
            if (sym < 0) return sym;
            if (sym >= 30) return -9;
            dist = DISTS[sym] + (int)GetBits(s, DEXT[sym]);
            if ((unsigned long long)dist > s->total) return -11;
            while (len--) PutB(s, s->win[(s->wp - (unsigned)dist) & 32767]);
        }
        if (s->err) return s->err;
    }
}
static struct Huff fixLen, fixDist; static int fixInit;
static int Fixed(Inf *s)
{
    if (!fixInit) {
        short l[288]; int i;
        for (i = 0; i < 144; i++) l[i] = 8;
        for (; i < 256; i++) l[i] = 9;
        for (; i < 280; i++) l[i] = 7;
        for (; i < 288; i++) l[i] = 8;
        Construct(&fixLen, l, 288);
        for (i = 0; i < 30; i++) l[i] = 5;
        Construct(&fixDist, l, 30);
        fixInit = 1;
    }
    return Codes(s, &fixLen, &fixDist);
}
static int Dynamic(Inf *s)
{
    static const short order[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
    int nlen, ndist, ncode, index, err; short lengths[320]; struct Huff lc, dc;
    nlen = (int)GetBits(s, 5) + 257; ndist = (int)GetBits(s, 5) + 1; ncode = (int)GetBits(s, 4) + 4;
    if (nlen > 286 || ndist > 30) return -3;
    for (index = 0; index < ncode; index++) lengths[order[index]] = (short)GetBits(s, 3);
    for (; index < 19; index++) lengths[order[index]] = 0;
    if (Construct(&lc, lengths, 19) != 0) return -4;
    index = 0;
    while (index < nlen + ndist) {
        int symbol = Decode(s, &lc);
        if (symbol < 0) return symbol;
        if (s->err) return s->err;
        if (symbol < 16) lengths[index++] = (short)symbol;
        else {
            int len = 0, rep;
            if (symbol == 16) { if (!index) return -5; len = lengths[index - 1]; rep = 3 + (int)GetBits(s, 2); }
            else if (symbol == 17) rep = 3 + (int)GetBits(s, 3);
            else rep = 11 + (int)GetBits(s, 7);
            if (index + rep > nlen + ndist) return -6;
            while (rep--) lengths[index++] = (short)len;
        }
    }
    if (!lengths[256]) return -9;
    err = Construct(&lc, lengths, nlen);
    if (err < 0 || (err > 0 && nlen - lc.count[0] != 1)) return -7;
    err = Construct(&dc, lengths + nlen, ndist);
    if (err < 0 || (err > 0 && ndist - dc.count[0] != 1)) return -8;
    return Codes(s, &lc, &dc);
}
static int Stored(Inf *s)
{
    unsigned len, nlen;
    s->bb = 0; s->bc = 0;
    len = (unsigned)NextByte(s); len |= (unsigned)NextByte(s) << 8;
    nlen = (unsigned)NextByte(s); nlen |= (unsigned)NextByte(s) << 8;
    if (s->err) return s->err;
    if (len != (~nlen & 0xFFFFu)) return -2;
    while (len--) { PutB(s, (au8)NextByte(s)); if (s->err) return s->err; }
    return 0;
}
static int Inflate(Inf *s)
{
    int last, type, err = 0;
    do {
        last = (int)GetBits(s, 1); type = (int)GetBits(s, 2);
        if (s->err) return s->err;
        if (type == 0) err = Stored(s);
        else if (type == 1) err = Fixed(s);
        else if (type == 2) err = Dynamic(s);
        else err = -1;
        if (err) break;
    } while (!last);
    if (!err && FlushW(s)) err = -2;
    if (!err && s->err) err = s->err;
    return err;
}
static Inf *InfNew(FILE *f, long limit, int (*sink)(void *, const au8 *, size_t), void *ud)
{
    Inf *s = (Inf *)calloc(1, sizeof *s);
    if (!s) return NULL;
    s->in = f; s->inLeft = limit; s->sink = sink; s->sud = ud;
    return s;
}

/* ------------------------------------------------------------------ file sink */
typedef struct { FILE *f; au32 crc; unsigned long long n, since; int bad; const char *name; } OutS;
static int SinkFile(void *ud, const au8 *b, size_t n)
{
    OutS *o = (OutS *)ud;
    if (fwrite(b, 1, n, o->f) != n) { o->bad = 1; return 1; }
    o->crc = Crc(o->crc, b, n); o->n += n; o->since += n;
    if (progF) Arc_Cur = (unsigned long long)ftell(progF); else Arc_Cur += n;
    if (o->since >= 65536) { o->since = 0; Prog(o->name); }
    return 0;
}

/* ------------------------------------------------------------------ ZIP extract */
typedef struct { ArcEnt *a; int n, cap; } ArcList;
static void ArcListAdd(void *ud, const char *name, int isdir, unsigned long long size, long days, long mins)
{
    ArcList *L = (ArcList *)ud; ArcEnt *e; char t[260]; size_t k, l;
    if (!name[0]) return;
    snprintf(t, sizeof t, "%s", name); l = strlen(t);
    for (k = 0; k < l; k++) if (t[k] == '\\') t[k] = '/';
    while (l && t[l - 1] == '/') t[--l] = 0;
    { char *s = t; while (s[0] == '.' && s[1] == '/') s += 2; if (s != t) { memmove(t, s, strlen(s) + 1); l = strlen(t); } }
    if (!l || !strcmp(t, ".") || l >= sizeof e->name) return;
    if (L->n == L->cap) { ArcEnt *na = (ArcEnt *)realloc(L->a, sizeof(ArcEnt) * (size_t)(L->cap = L->cap ? L->cap * 2 : 256)); if (!na) return; L->a = na; }
    e = &L->a[L->n++]; memset(e, 0, sizeof *e); memcpy(e->name, t, l + 1); e->dir = isdir; e->size = size; e->days = days; e->mins = mins;
}
static int ZipExtract(const char *arc, const char *dest, char *err, int es)
{
    FILE *f = fopen(arc, "rb");
    long sz, tail, i, cdoff = 0; au8 *tb = NULL, *cd = NULL; size_t cdsz = 0, pos = 0; unsigned nent = 0, e; ZK zk; int zkOn = 0, stop = 0;
    if (!f) { SetErr(err, es, "Could not open the archive."); return 0; }
    fseek(f, 0, SEEK_END); sz = ftell(f);
    if (sz < 22) { fclose(f); SetErr(err, es, "This is not a zip file."); return 0; }
    tail = sz < 65557L ? sz : 65557L;
    tb = (au8 *)malloc((size_t)tail);
    if (!tb) { fclose(f); SetErr(err, es, "Not enough memory."); return 0; }
    fseek(f, sz - tail, SEEK_SET);
    if (fread(tb, 1, (size_t)tail, f) != (size_t)tail) { free(tb); fclose(f); SetErr(err, es, "Could not read the archive."); return 0; }
    for (i = tail - 22; i >= 0; i--) if (tb[i] == 'P' && tb[i + 1] == 'K' && tb[i + 2] == 5 && tb[i + 3] == 6) break;
    if (i < 0) { free(tb); fclose(f); SetErr(err, es, "This is not a zip file (or it is damaged)."); return 0; }
    nent = Le16(tb + i + 10); cdsz = Le32(tb + i + 12); cdoff = (long)Le32(tb + i + 16);
    if (nent == 0xFFFF || cdoff == -1L || Le32(tb + i + 12) == 0xFFFFFFFFu) { free(tb); fclose(f); SetErr(err, es, "Zip64 archives (over 4 GB) are not supported."); return 0; }
    free(tb);
    if (cdoff < 0 || cdoff + (long)cdsz > sz) { fclose(f); SetErr(err, es, "The zip directory is damaged."); return 0; }
    cd = (au8 *)malloc(cdsz ? cdsz : 1);
    if (!cd) { fclose(f); SetErr(err, es, "Not enough memory."); return 0; }
    fseek(f, cdoff, SEEK_SET);
    if (fread(cd, 1, cdsz, f) != cdsz) { free(cd); fclose(f); SetErr(err, es, "Could not read the zip directory."); return 0; }

    {   size_t q = 0; unsigned k; Arc_Tot = 0; Arc_Cur = 0;                   /* total = bytes to unpack, for the progress bar */
        for (k = 0; k < nent && q + 46 <= cdsz; k++) {
            const au8 *p = cd + q; unsigned nl = Le16(p + 28), xl = Le16(p + 30), cl = Le16(p + 32);
            if (Le32(p) != 0x02014b50u) break;
            Arc_Tot += (unsigned long long)Le32(p + 24) + 4096u; q += 46 + nl + xl + cl;
        }
    }
    for (e = 0; e < nent; e++) {
        const au8 *p = cd + pos; unsigned flags, method, nlen, xlen, clen, made; au32 crc, csize, usize, lho, extattr;
        char name[700], out[760]; int isdir; au8 lh[30]; long dataoff;
        if (pos + 46 > cdsz || Le32(p) != 0x02014b50u) { FirstErr("The zip directory is damaged."); Arc_Failed++; break; }
        made = Le16(p + 4); flags = Le16(p + 8); method = Le16(p + 10); crc = Le32(p + 16); csize = Le32(p + 20); usize = Le32(p + 24);
        nlen = Le16(p + 28); xlen = Le16(p + 30); clen = Le16(p + 32); extattr = Le32(p + 38); lho = Le32(p + 42);
        if (pos + 46 + nlen + xlen + clen > cdsz) { FirstErr("The zip directory is damaged."); Arc_Failed++; break; }
        pos += 46 + nlen + xlen + clen;
        if (nlen >= sizeof name) { Arc_Failed++; FirstErr("A file name is too long."); continue; }
        memcpy(name, p + 46, nlen); name[nlen] = 0;
        isdir = nlen && name[nlen - 1] == '/';
        if (listCb) {
            long mn, dy = DosToAmiga(Le16(p + 14), Le16(p + 12), &mn);
            if (!(isdir && IsRootName(name))) listCb(listUd, name, isdir, usize, dy, mn);
            continue;
        }
        if (onlyPrefix) { const char *r = OnlyRel(name); if (!r) continue; memmove(name, r, strlen(r) + 1); }
        { static unsigned long long zb; if (e == 0) zb = 0; Arc_Cur = zb; zb += (unsigned long long)usize + 4096u; }
        Prog(name);
        if (csize == 0xFFFFFFFFu || usize == 0xFFFFFFFFu || lho == 0xFFFFFFFFu) { Arc_Failed++; FirstErr("Zip64 entries are not supported."); continue; }
        if (isdir && IsRootName(name)) continue;
        if (!PrepPath(dest, name, out, sizeof out)) { Arc_Failed++; FirstErr("Skipped an unsafe or invalid name: %s", name); continue; }
        if (isdir) { if (EnsureDir(out)) Arc_Done++; else Arc_Failed++; continue; }
        if ((flags & 1) && method == 99) { Arc_Failed++; FirstErr("This zip uses AES encryption, which is not supported. Use a 7z archive for strong encryption."); continue; }
        if (method != 0 && method != 8) { Arc_Failed++; FirstErr("Unsupported zip compression method %u.", method); continue; }
        if (Fs_Exists(out)) { Arc_Skipped++; continue; }
        fseek(f, (long)lho, SEEK_SET);
        if (fread(lh, 1, 30, f) != 30 || Le32(lh) != 0x04034b50u) { Arc_Failed++; FirstErr("A zip entry header is damaged."); continue; }
        dataoff = (long)lho + 30 + (long)Le16(lh + 26) + (long)Le16(lh + 28);
        fseek(f, dataoff, SEEK_SET);
        zkOn = 0;
        if (flags & 1) {
            au8 eh[12]; int q; au8 chk;
            if (!zipPw || !zipPw[0]) { Arc_NeedPassword = 1; FirstErr("This archive is password protected."); Arc_Failed++; stop = 1; break; }
            if (csize < 12 || fread(eh, 1, 12, f) != 12) { Arc_Failed++; FirstErr("A zip entry is damaged."); continue; }
            ZkInit(&zk, zipPw);
            for (q = 0; q < 12; q++) eh[q] = ZkDec(&zk, eh[q]);
            chk = (flags & 8) ? (au8)(Le16(p + 12) >> 8) : (au8)(crc >> 24);
            if (eh[11] != chk) { Arc_NeedPassword = 1; FirstErr("The password is wrong."); Arc_Failed++; stop = 1; break; }
            csize -= 12; zkOn = 1;
        }
        {
            OutS o; int ok = 1;
            memset(&o, 0, sizeof o); o.name = name;
            o.f = fopen(out, "wb");
            if (!o.f) { Arc_Failed++; FirstErr("Could not create %s", name); continue; }
            if (method == 0) {
                au8 *buf = (au8 *)malloc(32768); au32 left = csize;
                if (!buf) ok = 0;
                while (ok && left) {
                    size_t want = left < 32768 ? left : 32768, g = fread(buf, 1, want, f);
                    if (zkOn) { size_t q; for (q = 0; q < g; q++) buf[q] = ZkDec(&zk, buf[q]); }
                    if (g != want || SinkFile(&o, buf, g)) ok = 0;
                    left -= (au32)g;
                }
                free(buf);
            } else {
                Inf *s = InfNew(f, (long)csize, SinkFile, &o);
                if (s && zkOn) s->zk = &zk;
                if (!s) ok = 0;
                else { if (Inflate(s)) ok = 0; free(s); }
            }
            fclose(o.f);
            if (ok && (o.bad || o.crc != crc || o.n != usize)) ok = 0;
            if (!ok) { Fs_Delete(out); Arc_Failed++; if (zkOn) { Arc_NeedPassword = 1; FirstErr("%s could not be unpacked: the password is wrong, or the data is damaged.", name); } else FirstErr("%s is damaged (checksum or data error).", name); }
            else {
                Arc_Done++;
                if ((made >> 8) == 3 && ((extattr >> 16) & 0111)) Fs_SetExec(out);
            }
        }
    }
    free(cd); fclose(f);
    if (stop) { SetErr(err, es, "%s", firstErr); return 0; }
    return 1;
}

/* ------------------------------------------------------------------ TAR (push parser, also fed by gzip) */
typedef struct {
    au8 h[512]; int hl, mode;                 /* 0 header, 1 file data, 2 skip, 3 long name, 4 pax header */
    unsigned long long remain, pad;
    FILE *out; char path[760]; int exec;
    char lname[700]; int gl, haveL;
    char pax[2048]; int pl; char paxPath[700];
    const char *dest; unsigned long long since; int bad;
} Tar;

static void TarClose(Tar *t)
{
    if (t->out) { fclose(t->out); t->out = NULL; if (t->exec) Fs_SetExec(t->path); Arc_Done++; }
}
static unsigned long long Oct(const au8 *p, int n)
{
    unsigned long long v = 0; int i;
    if (p[0] & 0x80) { for (i = 1; i < n; i++) v = (v << 8) | p[i]; return v; }
    for (i = 0; i < n; i++) { if (p[i] == ' ' && !v) continue; if (p[i] < '0' || p[i] > '7') break; v = v * 8 + (unsigned)(p[i] - '0'); }
    return v;
}
static void TarAfterData(Tar *t, unsigned long long size)
{
    t->pad = (512 - (size & 511)) & 511;
    t->mode = 2; t->remain = t->pad;
    if (!t->remain) t->mode = 0;
}
static void TarParsePax(Tar *t)
{
    char *p = t->pax; int left = t->pl;
    t->paxPath[0] = 0;
    while (left > 0) {
        int len = 0; char *q = p;
        while (left > 0 && *q >= '0' && *q <= '9') { len = len * 10 + (*q - '0'); q++; }
        if (len <= 0 || len > left) break;
        if (!strncmp(q, " path=", 6)) {
            int k = len - (int)(q - p) - 6 - 1;       /* minus the trailing newline */
            if (k > 0 && k < (int)sizeof t->paxPath) { memcpy(t->paxPath, q + 6, (size_t)k); t->paxPath[k] = 0; }
        }
        p += len; left -= len;
    }
}
static void TarHeader(Tar *t)
{
    const au8 *h = t->h; int i, zero = 1; unsigned long long size, sum = 0, want; int type; char nm[760]; const char *use;
    for (i = 0; i < 512; i++) if (h[i]) { zero = 0; break; }
    if (zero) return;
    for (i = 0; i < 512; i++) sum += (i >= 148 && i < 156) ? ' ' : h[i];
    want = Oct(h + 148, 8);
    if (sum != want) { if (!t->bad) { t->bad = 1; Arc_Failed++; FirstErr("This does not look like a valid tar archive."); } t->mode = 0; return; }
    size = Oct(h + 124, 12); type = h[156];
    if (type == 'L') { t->mode = 3; t->remain = size; t->gl = 0; t->pad = (512 - (size & 511)) & 511; return; }
    if (type == 'x') { t->mode = 4; t->remain = size; t->pl = 0; t->pad = (512 - (size & 511)) & 511; return; }
    if (type == 'g') { t->mode = 2; t->remain = size + ((512 - (size & 511)) & 511); if (!t->remain) t->mode = 0; return; }
    {
        char a[101], pre[156];
        memcpy(a, h, 100); a[100] = 0;
        if (!memcmp(h + 257, "ustar", 5) && h[345]) { memcpy(pre, h + 345, 155); pre[155] = 0; snprintf(nm, sizeof nm, "%s/%s", pre, a); }
        else snprintf(nm, sizeof nm, "%s", a);
    }
    use = nm;
    if (t->paxPath[0]) { use = t->paxPath; }
    if (t->haveL) { use = t->lname; }
    Prog(use);
    if ((type == '5' || (strlen(use) && use[strlen(use) - 1] == '/')) && IsRootName(use)) { TarAfterData(t, size); t->haveL = 0; t->paxPath[0] = 0; return; }
    if (type == '5' || (strlen(use) && use[strlen(use) - 1] == '/')) {
        char out[760];
        if (PrepPath(t->dest, use, out, sizeof out) && EnsureDir(out)) Arc_Done++;
        else { Arc_Failed++; FirstErr("Skipped an unsafe or invalid name: %s", use); }
        TarAfterData(t, size);
    } else if (type == '0' || type == 0 || type == '7') {
        char out[760];
        if (!PrepPath(t->dest, use, out, sizeof out)) { Arc_Failed++; FirstErr("Skipped an unsafe or invalid name: %s", use); t->mode = 2; t->remain = size + ((512 - (size & 511)) & 511); if (!t->remain) t->mode = 0; }
        else if (Fs_Exists(out)) { Arc_Skipped++; t->mode = 2; t->remain = size + ((512 - (size & 511)) & 511); if (!t->remain) t->mode = 0; }
        else {
            t->out = fopen(out, "wb");
            if (!t->out) { Arc_Failed++; FirstErr("Could not create %s", use); t->mode = 2; t->remain = size + ((512 - (size & 511)) & 511); if (!t->remain) t->mode = 0; }
            else {
                strncpy(t->path, out, sizeof t->path - 1); t->path[sizeof t->path - 1] = 0;
                t->exec = (Oct(h + 100, 8) & 0111) != 0;
                t->remain = size; t->pad = (512 - (size & 511)) & 511; t->mode = 1;
                if (!size) { TarClose(t); TarAfterData(t, 0); }
            }
        }
    } else {
        t->mode = 2; t->remain = size + ((512 - (size & 511)) & 511); if (!t->remain) t->mode = 0;       /* links, devices ... */
    }
    t->haveL = 0; t->paxPath[0] = 0;
}
static int TarFeed(void *ud, const au8 *b, size_t n)
{
    Tar *t = (Tar *)ud;
    while (n) {
        size_t k;
        switch (t->mode) {
        case 0:
            k = 512 - (size_t)t->hl; if (k > n) k = n;
            memcpy(t->h + t->hl, b, k); t->hl += (int)k; b += k; n -= k;
            if (t->hl == 512) { t->hl = 0; TarHeader(t); }
            break;
        case 1:
            k = n < t->remain ? n : (size_t)t->remain;
            if (t->out && fwrite(b, 1, k, t->out) != k) { Arc_Failed++; FirstErr("Disk full or write error."); fclose(t->out); t->out = NULL; Fs_Delete(t->path); }
            t->remain -= k; b += k; n -= k; t->since += k;
            if (progF) Arc_Cur = (unsigned long long)ftell(progF);
            if (t->since >= 65536) { t->since = 0; Prog(t->path); }
            if (!t->remain) { TarClose(t); t->mode = 2; t->remain = t->pad; if (!t->remain) t->mode = 0; }
            break;
        case 2:
            k = n < t->remain ? n : (size_t)t->remain;
            t->remain -= k; b += k; n -= k;
            if (!t->remain) t->mode = 0;
            break;
        case 3:
            k = n < t->remain ? n : (size_t)t->remain;
            { size_t c = k; if (t->gl + c > sizeof t->lname - 1) c = sizeof t->lname - 1 - (size_t)t->gl; memcpy(t->lname + t->gl, b, c); t->gl += (int)c; }
            t->remain -= k; b += k; n -= k;
            if (!t->remain) { t->lname[t->gl] = 0; t->haveL = 1; t->mode = 2; t->remain = t->pad; if (!t->remain) t->mode = 0; }
            break;
        default:
            k = n < t->remain ? n : (size_t)t->remain;
            { size_t c = k; if ((size_t)t->pl + c > sizeof t->pax) c = sizeof t->pax - (size_t)t->pl; memcpy(t->pax + t->pl, b, c); t->pl += (int)c; }
            t->remain -= k; b += k; n -= k;
            if (!t->remain) { TarParsePax(t); t->mode = 2; t->remain = t->pad; if (!t->remain) t->mode = 0; }
            break;
        }
    }
    return 0;
}

static int GzHeader(Inf *s)
{
    int id1 = NextByte(s), id2 = NextByte(s), cm = NextByte(s), flg = NextByte(s), i;
    for (i = 0; i < 6; i++) NextByte(s);
    if (s->err || id1 != 0x1f || id2 != 0x8b || cm != 8) return 0;
    if (flg & 4) { int xl = NextByte(s); xl |= NextByte(s) << 8; while (xl-- > 0 && !s->err) NextByte(s); }
    if (flg & 8) { while (NextByte(s) && !s->err) ; }
    if (flg & 16) { while (NextByte(s) && !s->err) ; }
    if (flg & 2) { NextByte(s); NextByte(s); }
    return !s->err;
}

static int TarExtract(const char *arc, const char *dest, int gz, char *err, int es)
{
    FILE *f = fopen(arc, "rb"); Tar *t; int ok = 1;
    if (!f) { SetErr(err, es, "Could not open the archive."); return 0; }
    t = (Tar *)calloc(1, sizeof *t);
    if (!t) { fclose(f); SetErr(err, es, "Not enough memory."); return 0; }
    t->dest = dest;
    fseek(f, 0, SEEK_END); Arc_Tot = (unsigned long long)ftell(f); fseek(f, 0, SEEK_SET); Arc_Cur = 0; progF = f;
    if (gz) {
        Inf *s = InfNew(f, -1, TarFeed, t);
        if (!s) ok = 0;
        else {
            if (!GzHeader(s)) { SetErr(err, es, "This is not a valid gzip file."); ok = 0; }
            else if (Inflate(s)) { SetErr(err, es, "The archive is damaged (data error)."); ok = 0; }
            free(s);
        }
    } else {
        au8 *buf = (au8 *)malloc(65536); size_t g;
        if (!buf) ok = 0;
        else { while ((g = fread(buf, 1, 65536, f)) > 0) { TarFeed(t, buf, g); Arc_Cur = (unsigned long long)ftell(f); Prog(Fs_FilePart(arc)); } free(buf); }
    }
    if (t->out) { fclose(t->out); t->out = NULL; Fs_Delete(t->path); Arc_Failed++; FirstErr("The archive ends too early."); }
    progF = NULL; free(t); fclose(f);
    return ok;
}
static int GzExtract(const char *arc, const char *dest, char *err, int es)
{
    FILE *f = fopen(arc, "rb"); Inf *s; OutS o; char stem[200], out[760], tmp[260]; int ok = 1;
    if (!f) { SetErr(err, es, "Could not open the archive."); return 0; }
    Arc_Stem(Fs_FilePart(arc), stem, sizeof stem);
    if (!stem[0]) strcpy(stem, "file");
    if (!strcmp(stem, Fs_FilePart(arc))) { snprintf(tmp, sizeof tmp, "%s.out", stem); strcpy(stem, tmp); }
    Fs_Join(out, sizeof out, dest, stem);
    if (Fs_Exists(out)) { fclose(f); Arc_Skipped++; return 1; }
    memset(&o, 0, sizeof o); o.name = stem;
    o.f = fopen(out, "wb");
    if (!o.f) { fclose(f); SetErr(err, es, "Could not create %s.", stem); return 0; }
    fseek(f, 0, SEEK_END); Arc_Tot = (unsigned long long)ftell(f); fseek(f, 0, SEEK_SET); Arc_Cur = 0; progF = f;
    s = InfNew(f, -1, SinkFile, &o);
    if (!s) ok = 0;
    else {
        if (!GzHeader(s)) { SetErr(err, es, "This is not a valid gzip file."); ok = 0; }
        else if (Inflate(s) || o.bad) { SetErr(err, es, "The archive is damaged (data error)."); ok = 0; }
        free(s);
    }
    progF = NULL; fclose(o.f); fclose(f);
    if (!ok) Fs_Delete(out); else Arc_Done++;
    return ok;
}

/* ------------------------------------------------------------------ helper programs (RAR, LhA, 7z ...) */
static const char *const T_RAR[]   = { "UnRAR", "unrar", "7za", "7z", "7zr", NULL };
static const char *const T_LHA[]   = { "LhA", "lha", "7za", "7z", "UnArc", "unarc", NULL };
static const char *const T_7Z[]    = { "7za", "7z", "7zr", "7zDec", "UnArc", "unarc", NULL };
static const char *const T_OTHER[] = { "UnArc", "unarc", "7za", "7z", "7zr", NULL };
static const char *const T_MKLHA[] = { "LhA", "lha", NULL };
static const char *const T_MK7Z[]  = { "7za", "7z", "7zr", NULL };
static const char *const T_MKRAR[] = { "Rar", "rar", NULL };

static int FindAny(const char *const *L, char *tool, int tsz, int *idx)
{
    int i;
    for (i = 0; L[i]; i++) if (Fs_FindTool(L[i], tool, tsz)) { *idx = i; return 1; }
    return 0;
}
int Arc_CanCreate(int fmt)
{
    char t[300]; int ix;
    if (fmt == AC_ZIP || fmt == AC_LHA) return 1;                  /* both are built in */
    if (fmt == AC_RAR) return FindAny(T_MKRAR, t, sizeof t, &ix);
    if (fmt == AC_7Z) return FindAny(T_MK7Z, t, sizeof t, &ix);
    return 0;
}
static int IsName(const char *a, const char *b) { return !strcasecmp(a, b); }
static int ExtractExternal(int kind, const char *arc, const char *dest, const char *pw, char *err, int es)
{
    char pwa[400]; int havePw = pw && pw[0];
    if (havePw && strchr(pw, '"')) { SetErr(err, es, "A password for this kind of archive can't contain a double quote."); return 0; }
    const char *const *L; char tool[300], cmd[1800], dd[760]; int idx = -1, rc; const char *nm; const char *cwd = NULL; size_t dl;
    switch (kind) { case AK_RAR: L = T_RAR; break; case AK_LHA: L = T_LHA; break; case AK_7Z: L = T_7Z; break; default: L = T_OTHER; break; }
    if (!FindAny(L, tool, sizeof tool, &idx)) {
        const char *want = kind == AK_RAR ? "UnRAR or 7za" : kind == AK_LHA ? "LhA or 7za" : kind == AK_7Z ? "7za" : "UnArc or 7za";
        SetErr(err, es, "No program for this kind of archive was found. Put %s in C: or SYS:Tools.", want);
        return 0;
    }
    nm = L[idx];
    strncpy(dd, dest, sizeof dd - 2); dd[sizeof dd - 2] = 0; dl = strlen(dd);
    if (dl && dd[dl - 1] != ':' && dd[dl - 1] != '/') strcat(dd, "/");
    if (havePw) snprintf(pwa, sizeof pwa, "\"-p%s\"", pw); else strcpy(pwa, IsName(nm, "unrar") ? "-p-" : "");
    if (IsName(nm, "unrar")) snprintf(cmd, sizeof cmd, "\"%s\" x -o- -y %s \"%s\" \"%s\"", tool, pwa, arc, dd);
    else if (IsName(nm, "lha")) snprintf(cmd, sizeof cmd, "\"%s\" -m x \"%s\" \"%s\"", tool, arc, dd);
    else if (IsName(nm, "7za") || IsName(nm, "7z") || IsName(nm, "7zr")) snprintf(cmd, sizeof cmd, "\"%s\" x -y -aos %s \"-o%s\" \"%s\"", tool, pwa, dd, arc);
    else if (IsName(nm, "7zdec")) { snprintf(cmd, sizeof cmd, "\"%s\" x \"%s\"", tool, arc); cwd = dest; }
    else snprintf(cmd, sizeof cmd, "\"%s\" \"%s\" \"%s\"", tool, arc, dd);
    Prog(Fs_FilePart(arc));
    rc = Fs_Run(cmd, cwd);
    if (rc < 0) { SetErr(err, es, "Could not start %s.", nm); return 0; }
    if (rc == 0 || (rc == 1 && (IsName(nm, "unrar") || IsName(nm, "7za") || IsName(nm, "7z") || IsName(nm, "7zr")))) { Arc_Done++; return 1; }
    if ((IsName(nm, "unrar") && (rc == 11 || rc == 10)) || ((IsName(nm, "7za") || IsName(nm, "7z") || IsName(nm, "7zr")) && rc == 2)) {
        Arc_NeedPassword = 1;
        SetErr(err, es, havePw ? "The password is wrong." : "This archive is password protected.");
        return 0;
    }
    SetErr(err, es, "%s reported an error (code %d). The archive may be damaged.", nm, rc);
    return 0;
}

/* ------------------------------------------------------------------ deflate (fixed Huffman + hash chains) for zip */
typedef struct { au8 *b; size_t n, cap; au32 acc; int nb, oom; } BW;
static void BwPut(BW *w, au32 v, int bits)
{
    w->acc |= v << w->nb; w->nb += bits;
    while (w->nb >= 8) {
        if (w->n == w->cap) { size_t nc = w->cap * 2; au8 *nb = (au8 *)realloc(w->b, nc); if (!nb) { w->oom = 1; return; } w->b = nb; w->cap = nc; }
        w->b[w->n++] = (au8)(w->acc & 255); w->acc >>= 8; w->nb -= 8;
    }
}
static au32 Rev(au32 c, int len) { au32 r = 0; int i; for (i = 0; i < len; i++) { r = (r << 1) | (c & 1); c >>= 1; } return r; }
static void PutCode(BW *w, au32 code, int len) { BwPut(w, Rev(code, len), len); }
static void PutLit(BW *w, int sym)
{
    if (sym < 144) PutCode(w, 0x30u + (au32)sym, 8);
    else if (sym < 256) PutCode(w, 0x190u + (au32)(sym - 144), 9);
    else if (sym < 280) PutCode(w, (au32)(sym - 256), 7);
    else PutCode(w, 0xC0u + (au32)(sym - 280), 8);
}
static au32 Hash3(const au8 *p) { return (((au32)p[0] << 16 | (au32)p[1] << 8 | p[2]) * 2654435761u) >> 16; }

static au8 *Deflate(const au8 *in, size_t n, size_t *outn)
{
    int *head, *prev; BW w; size_t i = 0; int k;
    head = (int *)malloc(65536 * sizeof(int)); prev = (int *)malloc(32768 * sizeof(int));
    memset(&w, 0, sizeof w);
    w.cap = n / 2 + 1024; w.b = (au8 *)malloc(w.cap);
    if (!head || !prev || !w.b) { free(head); free(prev); free(w.b); return NULL; }
    for (k = 0; k < 65536; k++) head[k] = -1;
    BwPut(&w, 1, 1); BwPut(&w, 1, 2);
#define INSERT(P) do { size_t pp_ = (P); if (pp_ + 3 <= n) { au32 h_ = Hash3(in + pp_); prev[pp_ & 32767] = head[h_]; head[h_] = (int)pp_; } } while (0)
    while (i < n && !w.oom) {
        int bl = 0, bd = 0;
        if (i + 3 <= n) {
            int cand = head[Hash3(in + i)], chain = 48; size_t maxl = n - i < 258 ? n - i : 258;
            while (cand >= 0 && chain--) {
                size_t dist = i - (size_t)cand, l = 0; int nx;
                if (dist > 32768 || !dist) break;
                while (l < maxl && in[(size_t)cand + l] == in[i + l]) l++;
                if ((int)l > bl) { bl = (int)l; bd = (int)dist; if (l >= maxl) break; }
                nx = prev[cand & 32767];
                if (nx >= cand) break;
                cand = nx;
            }
        }
        if (bl >= 3) {
            int li, di, j;
            for (li = 28; li > 0 && LENS[li] > bl; li--) ;
            PutLit(&w, 257 + li); if (LEXT[li]) BwPut(&w, (au32)(bl - LENS[li]), LEXT[li]);
            for (di = 29; di > 0 && DISTS[di] > bd; di--) ;
            PutCode(&w, (au32)di, 5); if (DEXT[di]) BwPut(&w, (au32)(bd - DISTS[di]), DEXT[di]);
            for (j = 0; j < bl; j++) INSERT(i + (size_t)j);
            i += (size_t)bl;
        } else { PutLit(&w, in[i]); INSERT(i); i++; }
    }
#undef INSERT
    PutLit(&w, 256);
    if (w.nb > 0) BwPut(&w, 0, 8 - w.nb);
    free(head); free(prev);
    if (w.oom) { free(w.b); return NULL; }
    *outn = w.n;
    return w.b;
}

/* ------------------------------------------------------------------ ZIP create */
typedef struct {
    FILE *f; au8 *cd; size_t cdl, cdc; unsigned nent; au32 pos;
    char outp[760]; int fail; unsigned dosT, dosD; int depth;
} Z;

static int Zw(Z *z, const void *b, size_t n)
{
    if (!n) return 1;
    if (fwrite(b, 1, n, z->f) != n) { z->fail = 1; return 0; }
    z->pos += (au32)n;
    return 1;
}
static int CdAdd(Z *z, const void *b, size_t n)
{
    if (z->cdl + n > z->cdc) {
        size_t nc = z->cdc ? z->cdc * 2 : 8192; au8 *nb;
        while (nc < z->cdl + n) nc *= 2;
        nb = (au8 *)realloc(z->cd, nc);
        if (!nb) { z->fail = 1; return 0; }
        z->cd = nb; z->cdc = nc;
    }
    memcpy(z->cd + z->cdl, b, n); z->cdl += n;
    return 1;
}
static void ZEntry(Z *z, const char *rel, int isdir, int method, au32 crc, au32 csize, au32 usize, int exe, int enc)     /* local header + directory record */
{
    char nm[760]; size_t nlen; au8 h[46]; au32 hoff = z->pos;
    snprintf(nm, sizeof nm, "%s%s", rel, isdir ? "/" : "");
    nlen = strlen(nm);
    memset(h, 0, sizeof h);
    Pu32(h, 0x04034b50u); Pu16(h + 4, 20); Pu16(h + 6, enc ? 1u : 0u); Pu16(h + 8, (unsigned)method); Pu16(h + 10, z->dosT); Pu16(h + 12, z->dosD);
    Pu32(h + 14, crc); Pu32(h + 18, csize); Pu32(h + 22, usize); Pu16(h + 26, (unsigned)nlen);
    Zw(z, h, 30); Zw(z, nm, nlen);
    memset(h, 0, sizeof h);
    Pu32(h, 0x02014b50u); Pu16(h + 4, 20); Pu16(h + 6, 20); Pu16(h + 8, enc ? 1u : 0u); Pu16(h + 10, (unsigned)method); Pu16(h + 12, z->dosT); Pu16(h + 14, z->dosD);
    Pu32(h + 16, crc); Pu32(h + 20, csize); Pu32(h + 24, usize); Pu16(h + 28, (unsigned)nlen);
    Pu16(h + 4, 0x0314); if (exe) Pu32(h + 38, 0x81EDu << 16); else if (isdir) Pu32(h + 38, (0x41EDu << 16) | 0x10u); else Pu32(h + 38, 0x81A4u << 16);
    Pu32(h + 42, hoff);
    CdAdd(z, h, 46); CdAdd(z, nm, nlen);
    z->nent++;
}
static unsigned long zrnd;
static void ZMakeHdr(ZK *zk, au8 *hdr, au32 crc)                   /* 12 byte encryption header, the last byte checks the password */
{
    int i; clock_t c = clock();
    if (!zrnd) zrnd = (unsigned long)time(NULL) * 2654435761ul + (unsigned long)c;
    for (i = 0; i < 11; i++) { zrnd = zrnd * 1103515245ul + 12345ul + (unsigned long)c; hdr[i] = (au8)(zrnd >> 16); }
    hdr[11] = (au8)(crc >> 24);
    ZkInit(zk, zipPw);
    for (i = 0; i < 12; i++) hdr[i] = ZkEnc(zk, hdr[i]);
}
static void ZAddFile2(Z *z, const char *full, const char *rel, int exe);
static void ZAddFile(Z *z, const char *full, const char *rel, int exe)
{
    unsigned long long b0 = Arc_Cur, sz = 0; FILE *q = fopen(full, "rb");
    if (q) { fseek(q, 0, SEEK_END); sz = (unsigned long long)ftell(q); fclose(q); }
    ZAddFile2(z, full, rel, exe);
    Arc_Cur = b0 + sz + 4096u;
}
static void ZAddFile2(Z *z, const char *full, const char *rel, int exe)
{
    FILE *in; long sz;
    if (z->nent >= 65000) { Arc_Failed++; FirstErr("Too many files for one zip (limit 65000)."); return; }
    Prog(rel);
    in = fopen(full, "rb");
    if (!in) { Arc_Failed++; FirstErr("Could not read %s", rel); return; }
    fseek(in, 0, SEEK_END); sz = ftell(in); fseek(in, 0, SEEK_SET);
    if (sz < 0 || (unsigned long)sz > 0xFFFFFF00ul) { fclose(in); Arc_Failed++; FirstErr("%s is too big for a zip file (4 GB limit).", rel); return; }
    if (sz == 0) {
        if (zipPw && zipPw[0]) { ZK zk; au8 hd[12]; ZMakeHdr(&zk, hd, 0); ZEntry(z, rel, 0, 0, 0, 12, 0, exe, 1); Zw(z, hd, 12); }
        else ZEntry(z, rel, 0, 0, 0, 0, 0, exe, 0);
        fclose(in); Arc_Done++; return;
    }
    if (sz <= 16L * 1024L * 1024L) {
        au8 *buf = (au8 *)malloc((size_t)sz);
        if (!buf) { fclose(in); Arc_Failed++; FirstErr("Not enough memory for %s", rel); return; }
        if (fread(buf, 1, (size_t)sz, in) != (size_t)sz) { free(buf); fclose(in); Arc_Failed++; FirstErr("Could not read %s", rel); return; }
        fclose(in);
        {
            au32 crc = Crc(0, buf, (size_t)sz); size_t cl = 0; au8 *comp = Deflate(buf, (size_t)sz, &cl);
            int m = comp && cl < (size_t)sz ? 8 : 0; const au8 *dat = m ? comp : buf; size_t dl = m ? cl : (size_t)sz;
            if (zipPw && zipPw[0]) {
                ZK zk; au8 hd[12]; au8 *eb = (au8 *)malloc(dl + 12); size_t q;
                if (!eb) { free(comp); free(buf); Arc_Failed++; FirstErr("Not enough memory for %s", rel); return; }
                ZMakeHdr(&zk, hd, crc); memcpy(eb, hd, 12);
                for (q = 0; q < dl; q++) eb[12 + q] = ZkEnc(&zk, dat[q]);
                ZEntry(z, rel, 0, m, crc, (au32)(dl + 12), (au32)sz, exe, 1); Zw(z, eb, dl + 12); free(eb);
            } else { ZEntry(z, rel, 0, m, crc, (au32)dl, (au32)sz, exe, 0); Zw(z, dat, dl); }
            free(comp);
        }
        free(buf); Arc_Done++;
    } else {                                           /* big file: stored, two passes, nothing kept in memory */
        au8 *buf = (au8 *)malloc(65536); au32 crc = 0; size_t g; long left = sz;
        if (!buf) { fclose(in); Arc_Failed++; FirstErr("Not enough memory for %s", rel); return; }
        while ((g = fread(buf, 1, 65536, in)) > 0) { crc = Crc(crc, buf, g); }
        fseek(in, 0, SEEK_SET);
        {   int enc = zipPw && zipPw[0]; ZK zk; au8 hd[12];
            if (enc) { ZMakeHdr(&zk, hd, crc); ZEntry(z, rel, 0, 0, crc, (au32)sz + 12, (au32)sz, exe, 1); Zw(z, hd, 12); }
            else ZEntry(z, rel, 0, 0, crc, (au32)sz, (au32)sz, exe, 0);
            while (left > 0 && !z->fail) {
                size_t want = left < 65536 ? (size_t)left : 65536, q;
                g = fread(buf, 1, want, in);
                if (g != want) { z->fail = 1; break; }
                if (enc) for (q = 0; q < g; q++) buf[q] = ZkEnc(&zk, buf[q]);
                Zw(z, buf, g); left -= (long)g; Arc_Cur += g; Prog(rel);
            }
        }
        free(buf); fclose(in); Arc_Done++;
    }
}
static void ZAddPath(Z *z, const char *full, const char *rel, int exe)
{
    if (z->fail) return;
    if (!strcasecmp(full, z->outp)) return;                    /* never put the archive inside itself */
    if (Fs_IsDir(full)) {
        FEntry *e; int n, i;
        if (z->depth > 24) { Arc_Failed++; FirstErr("Drawers are nested too deep."); return; }
        if (z->nent >= 65000) { Arc_Failed++; FirstErr("Too many files for one zip (limit 65000)."); return; }
        ZEntry(z, rel, 1, 0, 0, 0, 0, 0, 0); Arc_Done++; Arc_Cur += 4096u;
        if (Fs_List(full, &e, &n)) {
            z->depth++;
            for (i = 0; i < n && !z->fail; i++) {
                char f2[760], r2[760];
                Fs_Join(f2, sizeof f2, full, e[i].name);
                snprintf(r2, sizeof r2, "%s/%s", rel, e[i].name);
                ZAddPath(z, f2, r2, e[i].exe && !e[i].dir);
            }
            z->depth--;
            free(e);
        }
    } else ZAddFile(z, full, rel, exe);
}
static unsigned long long CountTree(const char *full, int depth)
{
    unsigned long long t = 4096u;
    if (Fs_IsDir(full)) {
        FEntry *e; int n, i;
        if (depth < 24 && Fs_List(full, &e, &n)) {
            for (i = 0; i < n; i++) { char f2[760]; Fs_Join(f2, sizeof f2, full, e[i].name); t += CountTree(f2, depth + 1); }
            free(e);
        }
    } else {
        FEntry *e; int n, i; char d[760]; strncpy(d, full, sizeof d - 1); d[sizeof d - 1] = 0;
        if (Fs_Parent(d) && Fs_List(d, &e, &n)) { for (i = 0; i < n; i++) if (!strcasecmp(e[i].name, Fs_FilePart(full))) { t += e[i].size; break; } free(e); }
    }
    return t;
}
static int ZipCreate(const char *dir, const char **names, int n, const char *out, char *err, int es)
{
    Z z; int i; time_t t; struct tm *tm; au8 e[22];
    memset(&z, 0, sizeof z);
    z.f = fopen(out, "wb");
    if (!z.f) { SetErr(err, es, "Could not create the zip file here."); return 0; }
    strncpy(z.outp, out, sizeof z.outp - 1);
    Arc_Tot = 0; Arc_Cur = 0;
    for (i = 0; i < n; i++) { char fp[760]; Fs_Join(fp, sizeof fp, dir, names[i]); Arc_Tot += CountTree(fp, 0); }
    t = time(NULL); tm = localtime(&t);
    if (tm && tm->tm_year >= 80) { z.dosT = (unsigned)((tm->tm_hour << 11) | (tm->tm_min << 5) | (tm->tm_sec / 2)); z.dosD = (unsigned)(((tm->tm_year - 80) << 9) | ((tm->tm_mon + 1) << 5) | tm->tm_mday); }
    else { z.dosT = 0; z.dosD = (unsigned)((46 << 9) | (1 << 5) | 1); }
    {   FEntry *le = NULL; int ln = 0, j; (void)j; Fs_List(dir, &le, &ln);
    for (i = 0; i < n && !z.fail; i++) {
        char full[760], info[780], ifull[780]; int k, dup = 0, exe = 0;
        for (j = 0; j < ln; j++) if (!strcasecmp(le[j].name, names[i])) { exe = le[j].exe && !le[j].dir; break; }
        Fs_Join(full, sizeof full, dir, names[i]);
        ZAddPath(&z, full, names[i], exe);
        if (!EndsWith(names[i], ".info")) {
            snprintf(info, sizeof info, "%s.info", names[i]); snprintf(ifull, sizeof ifull, "%s.info", full);
            for (k = 0; k < n; k++) if (!strcasecmp(names[k], info)) dup = 1;
            if (!dup && Fs_Exists(ifull) && !Fs_IsDir(ifull)) ZAddFile(&z, ifull, info, 0);
        }
    }
    free(le); }
    if (!z.fail) {
        au32 cdoff = z.pos;
        Zw(&z, z.cd, z.cdl);
        memset(e, 0, sizeof e);
        Pu32(e, 0x06054b50u); Pu16(e + 8, z.nent); Pu16(e + 10, z.nent); Pu32(e + 12, (au32)z.cdl); Pu32(e + 16, cdoff);
        Zw(&z, e, 22);
    }
    free(z.cd);
    if (fclose(z.f) != 0) z.fail = 1;
    if (z.fail) { Fs_Delete(out); SetErr(err, es, "The zip file could not be written (disk full or not enough memory)."); return 0; }
    if (!Arc_Done) { Fs_Delete(out); SetErr(err, es, "%s", firstErr[0] ? firstErr : "Nothing could be added."); return 0; }
    return 1;
}

static int CreateExternal(int fmt, const char *dir, const char **names, int n, const char *out, const char *pw, char *err, int es)
{
    const char *const *L = fmt == AC_RAR ? T_MKRAR : fmt == AC_LHA ? T_MKLHA : T_MK7Z; char tool[300], pwa[400]; int idx = -1, i, rc; size_t cap = 1500; char *cmd; const char *nm;
    const char *what = fmt == AC_RAR ? "Rar" : fmt == AC_LHA ? "LhA" : "7za";
    if (pw && pw[0] && strchr(pw, '"')) { SetErr(err, es, "A password can't contain a double quote."); return 0; }
    pwa[0] = 0;
    if (pw && pw[0]) snprintf(pwa, sizeof pwa, fmt == AC_RAR ? "\"-hp%s\"" : "\"-p%s\" -mhe=on", pw);
    if (!FindAny(L, tool, sizeof tool, &idx)) { SetErr(err, es, "No %s program was found. Put %s in C: or SYS:Tools.", what, what); return 0; }
    nm = L[idx];
    for (i = 0; i < n; i++) cap += strlen(names[i]) + 4;
    cmd = (char *)malloc(cap);
    if (!cmd) { SetErr(err, es, "Not enough memory."); return 0; }
    if (fmt == AC_LHA) snprintf(cmd, cap, "\"%s\" -r a \"%s\"", tool, out);
    else if (fmt == AC_RAR) snprintf(cmd, cap, "\"%s\" a -r -y %s \"%s\"", tool, pwa, out);
    else snprintf(cmd, cap, "\"%s\" a -y %s \"%s\"", tool, pwa, out);
    for (i = 0; i < n; i++) { strcat(cmd, " \""); strcat(cmd, names[i]); strcat(cmd, "\""); }
    Prog(Fs_FilePart(out));
    rc = Fs_Run(cmd, dir);
    free(cmd);
    if (rc < 0) { SetErr(err, es, "Could not start %s.", nm); return 0; }
    if (!(rc == 0 || (rc == 1 && fmt == AC_7Z)) || !Fs_Exists(out)) { if (Fs_Exists(out)) Fs_Delete(out); SetErr(err, es, "%s could not make the archive (code %d).", nm, rc); return 0; }
    Arc_Done = n;
    return 1;
}

#include "lha.inc"

/* ------------------------------------------------------------------ is a zip password protected? */
static int ZipProbe(const char *arc)
{
    FILE *f = fopen(arc, "rb"); long sz, tail, i; au8 *tb, *cd; size_t cdsz, pos = 0; unsigned nent, e; long cdoff; int enc = 0;
    if (!f) return 0;
    fseek(f, 0, SEEK_END); sz = ftell(f);
    if (sz < 22) { fclose(f); return 0; }
    tail = sz < 65557L ? sz : 65557L; tb = (au8 *)malloc((size_t)tail);
    if (!tb) { fclose(f); return 0; }
    fseek(f, sz - tail, SEEK_SET);
    if (fread(tb, 1, (size_t)tail, f) != (size_t)tail) { free(tb); fclose(f); return 0; }
    for (i = tail - 22; i >= 0; i--) if (tb[i] == 'P' && tb[i + 1] == 'K' && tb[i + 2] == 5 && tb[i + 3] == 6) break;
    if (i < 0) { free(tb); fclose(f); return 0; }
    nent = Le16(tb + i + 10); cdsz = Le32(tb + i + 12); cdoff = (long)Le32(tb + i + 16); free(tb);
    if (cdoff < 0 || cdoff + (long)cdsz > sz || cdsz > 64u * 1024u * 1024u) { fclose(f); return 0; }
    cd = (au8 *)malloc(cdsz ? cdsz : 1);
    if (!cd) { fclose(f); return 0; }
    fseek(f, cdoff, SEEK_SET);
    if (fread(cd, 1, cdsz, f) == cdsz)
        for (e = 0; e < nent && pos + 46 <= cdsz && !enc; e++) {
            const au8 *p = cd + pos;
            if (Le32(p) != 0x02014b50u) break;
            if (Le16(p + 8) & 1) enc = 1;
            pos += 46 + Le16(p + 28) + Le16(p + 30) + Le16(p + 32);
        }
    free(cd); fclose(f);
    return enc;
}
/* 1 = known to need a password, 0 = does not, -1 = can't tell (7z / RAR: ask for it anyway) */
int Arc_Probe(const char *archive)
{
    int kind = Arc_Kind(Fs_FilePart(archive));
    if (kind == AK_ZIP) return ZipProbe(archive);
    if (kind == AK_RAR || kind == AK_7Z) return -1;
    return 0;
}

/* ------------------------------------------------------------------ entry points */
int Arc_Create2(int fmt, const char *dir, const char **names, int n, const char *out, const char *pw, char *err, int errsz)
{
    int ok;
    Arc_Done = Arc_Skipped = Arc_Failed = 0; firstErr[0] = 0; Arc_Cur = Arc_Tot = 0; Arc_NeedPassword = 0;
    if (err && errsz > 0) err[0] = 0;
    if (n <= 0) { SetErr(err, errsz, "Nothing selected."); return 0; }
    if (fmt == AC_ZIP) { zipPw = pw; ok = ZipCreate(dir, names, n, out, err, errsz); zipPw = NULL; return ok; }
    if (fmt == AC_LHA) return LhaCreate(dir, names, n, out, err, errsz);
    return CreateExternal(fmt, dir, names, n, out, pw, err, errsz);
}
int Arc_Create(int fmt, const char *dir, const char **names, int n, const char *out, char *err, int errsz)
{
    return Arc_Create2(fmt, dir, names, n, out, NULL, err, errsz);
}
int Arc_Extract2(const char *archive, const char *dest, const char *pw, char *err, int errsz)
{
    int kind = Arc_Kind(Fs_FilePart(archive)), ok;
    Arc_Done = Arc_Skipped = Arc_Failed = 0; firstErr[0] = 0; Arc_Cur = Arc_Tot = 0; Arc_NeedPassword = 0; lhaUnsupported = 0;
    if (err && errsz > 0) err[0] = 0;
    switch (kind) {
    case AK_ZIP: zipPw = pw; ok = ZipExtract(archive, dest, err, errsz); zipPw = NULL; break;
    case AK_TAR: ok = TarExtract(archive, dest, 0, err, errsz); break;
    case AK_TGZ: ok = TarExtract(archive, dest, 1, err, errsz); break;
    case AK_GZ:  ok = GzExtract(archive, dest, err, errsz); break;
    case AK_LHA:
        ok = LhaExtract(archive, dest, err, errsz);
        if (lhaUnsupported && !Arc_Done) { char t[300]; int ix; if (FindAny(T_LHA, t, sizeof t, &ix)) return ExtractExternal(kind, archive, dest, pw, err, errsz); }
        break;
    case AK_NONE: SetErr(err, errsz, "This does not look like an archive."); return 0;
    default: return ExtractExternal(kind, archive, dest, pw, err, errsz);
    }
    if (ok && Arc_Failed && !Arc_Done && !Arc_Skipped) { SetErr(err, errsz, "%s", firstErr[0] ? firstErr : "Nothing could be extracted."); return 0; }
    if (ok && Arc_Failed && err && !err[0]) SetErr(err, errsz, "%s", firstErr);
    return ok;
}
int Arc_List(const char *archive, ArcEnt **out, int *n)
{
    int kind = Arc_Kind(Fs_FilePart(archive)), ok = 0; ArcList L; char err[200];
    *out = NULL; *n = 0;
    if (kind != AK_ZIP && kind != AK_LHA) return 0;
    memset(&L, 0, sizeof L);
    listCb = ArcListAdd; listUd = &L; onlyPrefix = NULL; Arc_Done = Arc_Skipped = Arc_Failed = 0; firstErr[0] = 0; err[0] = 0;
    if (kind == AK_ZIP) ok = ZipExtract(archive, "", err, sizeof err);
    else ok = LhaExtract(archive, "", err, sizeof err);
    listCb = NULL; listUd = NULL;
    *out = L.a; *n = L.n;
    return ok;
}
int Arc_ExtractOne(const char *archive, const char *inner, const char *dest, const char *pw, char *err, int errsz)
{
    int kind = Arc_Kind(Fs_FilePart(archive)), ok;
    if (kind != AK_ZIP && kind != AK_LHA) { SetErr(err, errsz, "Single files can be taken out of zip and LhA archives only."); return 0; }
    Arc_Done = Arc_Skipped = Arc_Failed = 0; firstErr[0] = 0; Arc_Cur = Arc_Tot = 0; Arc_NeedPassword = 0; lhaUnsupported = 0;
    if (err && errsz > 0) err[0] = 0;
    listCb = NULL; onlyPrefix = inner && inner[0] ? inner : NULL; zipPw = pw;
    ok = kind == AK_ZIP ? ZipExtract(archive, dest, err, errsz) : LhaExtract(archive, dest, err, errsz);
    onlyPrefix = NULL; zipPw = NULL;
    if (ok && Arc_Failed && !Arc_Done && !Arc_Skipped) { SetErr(err, errsz, "%s", firstErr[0] ? firstErr : "Nothing could be extracted."); return 0; }
    if (ok && !Arc_Done && !Arc_Skipped && !Arc_Failed) { SetErr(err, errsz, "That item was not found in the archive."); return 0; }
    return ok;
}
int Arc_Extract(const char *archive, const char *dest, char *err, int errsz)
{
    return Arc_Extract2(archive, dest, NULL, err, errsz);
}
