/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* lha.inc - built-in LhA / LZH (-lh0- -lh4- -lh5- -lh6- -lh7-): extract and create, no helper program needed.
   Included by arc.c (it uses the helpers there).  Header levels 0, 1 and 2 are read; level 0 is written.
   -lh5- is what the Amiga LhA makes: 8 KB window, matches of 3..256 bytes, canonical Huffman codes per block. */

/* ------------------------------------------------------------------ crc16 (poly 0xA001, init 0) */
static unsigned short crc16t[256]; static int crc16ok;
static void Crc16Init(void)
{
    unsigned n, c; int k;
    for (n = 0; n < 256; n++) { c = n; for (k = 0; k < 8; k++) c = (c & 1) ? 0xA001u ^ (c >> 1) : c >> 1; crc16t[n] = (unsigned short)c; }
    crc16ok = 1;
}
static unsigned Crc16(unsigned crc, const au8 *p, size_t n)
{
    if (!crc16ok) Crc16Init();
    while (n--) crc = crc16t[(crc ^ *p++) & 255] ^ (crc >> 8);
    return crc & 0xFFFF;
}

#define LH_NC 510
#define LH_NT 19
#define LH_MAXM 256
#define LH_THR 3

/* ------------------------------------------------------------------ canonical Huffman (shared by the decoder) */
typedef struct { short cnt[17]; short sym[LH_NC]; int single; int n; } LHuff;
static void LhBuild(LHuff *h, const au8 *len, int n)
{
    int i, offs[18], l;
    memset(h->cnt, 0, sizeof h->cnt); h->single = -1; h->n = n;
    for (i = 0; i < n; i++) h->cnt[len[i]]++;
    h->cnt[0] = 0;
    offs[1] = 0; for (l = 1; l < 17; l++) offs[l + 1] = offs[l] + h->cnt[l];
    for (i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (short)i;
}

/* ------------------------------------------------------------------ decoder */
typedef struct {
    FILE *f; long left;                    /* packed bytes still to read */
    au32 acc; int cnt;                     /* MSB first bit buffer */
    int eof;
} LBits;
static unsigned LbGet(LBits *b, int n)
{
    unsigned v;
    if (n == 0) return 0;
    while (b->cnt < n) {
        int c = 0;
        if (b->left > 0) { c = fgetc(b->f); if (c == EOF) { c = 0; b->eof = 1; b->left = 0; } else b->left--; } else b->eof = 1;
        b->acc = (b->acc << 8) | (au32)c; b->cnt += 8;
    }
    v = (b->acc >> (b->cnt - n)) & ((1u << n) - 1u);
    b->cnt -= n;
    return v;
}
static int LbDec(LBits *b, const LHuff *h)
{
    int code = 0, first = 0, index = 0, l;
    if (h->single >= 0) return h->single;
    for (l = 1; l <= 16; l++) {
        int c;
        code |= (int)LbGet(b, 1);
        c = h->cnt[l];
        if (code - c < first) return h->sym[index + (code - first)];
        index += c; first += c; first <<= 1; code <<= 1;
    }
    return -1;
}

typedef struct {
    LBits b; int dicbit, pbit, np;
    LHuff tt, ct, pt;
    unsigned blocksize;
    au8 *win; unsigned wmask, wp;
    FILE *out; unsigned crc; unsigned long long done, total, since; int bad; const char *name;
    au8 obuf[16384]; int on;
} LDec;
static void LdFlush(LDec *d)
{
    if (d->on) { if (fwrite(d->obuf, 1, (size_t)d->on, d->out) != (size_t)d->on) d->bad = 1; d->crc = Crc16(d->crc, d->obuf, (size_t)d->on); d->on = 0; }
}
static void LdPut(LDec *d, au8 c)
{
    d->win[d->wp++ & d->wmask] = c;
    d->obuf[d->on++] = c; d->done++;
    if (d->on == (int)sizeof d->obuf) {
        LdFlush(d); Arc_Cur += sizeof d->obuf;
        d->since += sizeof d->obuf; if (d->since >= 65536) { d->since = 0; Prog(d->name); }
    }
}
static int LdReadPt(LDec *d, LHuff *h, int nn, int nbit, int special)
{
    au8 len[LH_NC]; int n, i, c;
    n = (int)LbGet(&d->b, nbit);
    memset(len, 0, sizeof len);
    if (n == 0) { c = (int)LbGet(&d->b, nbit); LhBuild(h, len, nn); h->single = c; return c < nn ? 0 : -1; }
    if (n > nn) return -1;
    i = 0;
    while (i < n) {
        c = (int)LbGet(&d->b, 3);
        if (c == 7) while (LbGet(&d->b, 1)) { c++; if (c > 16) return -1; }
        len[i++] = (au8)c;
        if (i == special) { c = (int)LbGet(&d->b, 2); while (c-- > 0 && i < nn) len[i++] = 0; }
    }
    LhBuild(h, len, nn);
    return 0;
}
static int LdReadC(LDec *d)
{
    au8 len[LH_NC]; int n, i, c;
    n = (int)LbGet(&d->b, 9);
    memset(len, 0, sizeof len);
    if (n == 0) { c = (int)LbGet(&d->b, 9); LhBuild(&d->ct, len, LH_NC); d->ct.single = c; return c < LH_NC ? 0 : -1; }
    if (n > LH_NC) return -1;
    i = 0;
    while (i < n) {
        c = LbDec(&d->b, &d->tt);
        if (c < 0) return -1;
        if (c <= 2) {
            if (c == 0) c = 1; else if (c == 1) c = (int)LbGet(&d->b, 4) + 3; else c = (int)LbGet(&d->b, 9) + 20;
            while (c-- > 0 && i < LH_NC) len[i++] = 0;
        } else len[i++] = (au8)(c - 2);
    }
    LhBuild(&d->ct, len, LH_NC);
    return 0;
}
/* unpack `total` bytes of -lh4/5/6/7- data; 1 = ok */
static int LhDecode(LDec *d, unsigned long long total)
{
    d->blocksize = 0;
    while (d->done < total) {
        int c;
        if (d->b.eof && d->b.cnt <= 0) return 0;
        if (d->blocksize == 0) {
            d->blocksize = LbGet(&d->b, 16);
            if (d->blocksize == 0 && d->b.eof) return 0;
            if (LdReadPt(d, &d->tt, LH_NT, 5, 3)) return 0;
            if (LdReadC(d)) return 0;
            if (LdReadPt(d, &d->pt, d->np, d->pbit, -1)) return 0;
            if (d->blocksize == 0) return 0;
        }
        d->blocksize--;
        c = LbDec(&d->b, &d->ct);
        if (c < 0) return 0;
        if (c < 256) LdPut(d, (au8)c);
        else {
            int len = c - 256 + LH_THR, j; unsigned pos, src;
            j = LbDec(&d->b, &d->pt);
            if (j < 0) return 0;
            if (j) { j--; pos = (1u << j) + LbGet(&d->b, j); } else pos = 0;
            src = d->wp - pos - 1;
            while (len-- > 0 && d->done < total) { au8 v = d->win[src++ & d->wmask]; LdPut(d, v); }
        }
    }
    return 1;
}

/* ------------------------------------------------------------------ reading an archive */
static time_t DosToUnix(unsigned t, unsigned dte)
{
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    tm.tm_sec = (int)(t & 31) * 2; tm.tm_min = (int)((t >> 5) & 63); tm.tm_hour = (int)((t >> 11) & 31);
    tm.tm_mday = (int)(dte & 31); tm.tm_mon = (int)((dte >> 5) & 15) - 1; tm.tm_year = (int)((dte >> 9) & 127) + 80; tm.tm_isdst = -1;
    return mktime(&tm);
}

static int LhaExtract(const char *arc, const char *dest, char *err, int es)
{
    FILE *f = fopen(arc, "rb"); long fsz; int fatal = 0;
    if (!f) { SetErr(err, es, "Could not open the archive."); return 0; }
    fseek(f, 0, SEEK_END); fsz = ftell(f); fseek(f, 0, SEEK_SET);
    Arc_Tot = (unsigned long long)fsz; Arc_Cur = 0;
    for (;;) {
        au8 h[21], *hb = NULL; int level, hsz, total; char name[700]; unsigned long long packed, orig; unsigned crcF = 0; int haveCrc = 0, isdir = 0;
        char method[6]; long extsum = 0, dataPos; char out[760]; size_t nl = 0; unsigned long ts = 0; int lvl = 0, skipEntry = 0;
        if (fread(h, 1, 21, f) != 21) break;
        if (h[0] == 0 && h[1] == 0) break;                                    /* end mark */
        level = h[20];
        if (level == 2) { hsz = (int)(h[0] | (h[1] << 8)); total = hsz; }
        else if (level == 0 || level == 1) { hsz = h[0]; total = hsz + 2; if (hsz == 0) break; }
        else { FirstErr("This LhA archive uses an unknown header level (%d).", level); Arc_Failed++; fatal = 1; break; }
        if (total < 22 || total > 65535) { FirstErr("The LhA headers are damaged."); Arc_Failed++; fatal = 1; break; }
        hb = (au8 *)malloc((size_t)total + 8);
        if (!hb) { FirstErr("Not enough memory."); Arc_Failed++; fatal = 1; break; }
        memset(hb, 0, (size_t)total + 8); memcpy(hb, h, 21);
        if (fread(hb + 21, 1, (size_t)total - 21, f) != (size_t)total - 21) { free(hb); FirstErr("The LhA archive is cut short."); Arc_Failed++; fatal = 1; break; }
        memcpy(method, hb + 2, 5); method[5] = 0;
        packed = Le32(hb + 7); orig = Le32(hb + 11); ts = Le32(hb + 15); lvl = level;
        name[0] = 0;
        if (level == 0 || level == 1) {
            int sum = 0, i; unsigned nlen = hb[21]; char dn1[700]; dn1[0] = 0;
            for (i = 2; i < total; i++) sum += hb[i];
            if ((sum & 255) != hb[1]) { free(hb); FirstErr("An LhA header is damaged (checksum)."); Arc_Failed++; fatal = 1; break; }
            if (21 + 1 + nlen + 2 > (unsigned)total) { free(hb); FirstErr("An LhA header is damaged."); Arc_Failed++; fatal = 1; break; }
            nl = nlen; memcpy(name, hb + 22, nlen); name[nlen] = 0;
            crcF = Le16(hb + 22 + nlen); haveCrc = 1;
            if (level == 1) {                                   /* os byte, next header size, then extension headers read from the file */
                unsigned next = Le16(hb + 22 + nlen + 3);
                while (next) {
                    au8 *eb = (au8 *)malloc(next + 4);
                    if (!eb || fread(eb, 1, next, f) != next) { free(eb); free(hb); FirstErr("The LhA archive is cut short."); Arc_Failed++; fatal = 1; goto done; }
                    extsum += (long)next;
                    if (eb[0] == 1 && next > 3) { size_t k = next - 3; if (k > sizeof name - 1) k = sizeof name - 1; memcpy(name, eb + 1, k); name[k] = 0; nl = k; }
                    else if (eb[0] == 2 && next > 3) {            /* drawer part: 0xFF separators */
                        size_t k = next - 3, q; if (k > sizeof dn1 - 2) k = sizeof dn1 - 2;
                        memcpy(dn1, eb + 1, k); dn1[k] = 0; for (q = 0; q < k; q++) if ((au8)dn1[q] == 0xFF) dn1[q] = '/';
                    }
                    next = Le16(eb + next - 2); free(eb);
                }
                if ((long long)packed >= extsum) packed -= (unsigned long long)extsum;
                if (dn1[0]) { char t2[1400]; size_t dl = strlen(dn1); snprintf(t2, sizeof t2, "%s%s%s", dn1, dn1[dl - 1] == '/' ? "" : "/", name); strncpy(name, t2, sizeof name - 1); name[sizeof name - 1] = 0; }
            }
        } else {                                                /* level 2: everything is in the extension headers */
            unsigned off = 26, next = Le16(hb + 24); char dn[700]; dn[0] = 0;
            crcF = Le16(hb + 21); haveCrc = 1;
            while (next && off + next <= (unsigned)total) {
                const au8 *eb = hb + off;
                if (eb[0] == 1 && next > 3) { size_t k = next - 3; if (k > sizeof name - 1) k = sizeof name - 1; memcpy(name, eb + 1, k); name[k] = 0; nl = k; }
                else if (eb[0] == 2 && next > 3) { size_t k = next - 3, q; if (k > sizeof dn - 2) k = sizeof dn - 2; memcpy(dn, eb + 1, k); dn[k] = 0; for (q = 0; q < k; q++) if ((au8)dn[q] == 0xFF) dn[q] = '/'; }
                off += next;
                if (off + 2 > (unsigned)total) break;
                next = Le16(eb + next - 2);
            }
            /* ext headers are [type][data][next size(2)]; the "next" read above is the size of the header that follows */
            if (dn[0]) { char t2[1400]; size_t dl = strlen(dn); snprintf(t2, sizeof t2, "%s%s%s", dn, dn[dl - 1] == '/' ? "" : "/", name); strncpy(name, t2, sizeof name - 1); name[sizeof name - 1] = 0; }
        }
        free(hb); hb = NULL;
        dataPos = ftell(f);
        isdir = !strcmp(method, "-lhd-");
        { size_t q; for (q = 0; name[q]; q++) if (name[q] == '\\') name[q] = '/'; }
        if (!isdir && name[0] && name[strlen(name) - 1] == '/') isdir = 1;
        (void)nl;
        if (listCb) {
            long mn = 0, dy = 0;
            if (lvl == 2) { dy = (long)(ts / 86400UL); mn = (long)((ts % 86400UL) / 60UL); dy -= 2922; }        /* unix time */
            else dy = DosToAmiga((unsigned)(ts >> 16), (unsigned)(ts & 0xFFFF), &mn);
            if (!(isdir && IsRootName(name))) listCb(listUd, name, isdir, orig, dy, mn);
        }
        else if (onlyPrefix) { const char *r = OnlyRel(name); if (!r) skipEntry = 1; else memmove(name, r, strlen(r) + 1); }
        Prog(name);
        if (listCb || skipEntry) {}
        else if (isdir) {
            if (name[0] && !IsRootName(name)) { if (PrepPath(dest, name, out, sizeof out) && EnsureDir(out)) Arc_Done++; else { Arc_Failed++; FirstErr("Skipped an unsafe or invalid name: %s", name); } }
        } else if (!PrepPath(dest, name, out, sizeof out)) { Arc_Failed++; FirstErr("Skipped an unsafe or invalid name: %s", name); }
        else if (Fs_Exists(out)) Arc_Skipped++;
        else {
            int lh = !strcmp(method, "-lh5-") ? 5 : !strcmp(method, "-lh6-") ? 6 : !strcmp(method, "-lh7-") ? 7 : !strcmp(method, "-lh4-") ? 4 : !strcmp(method, "-lh0-") ? 0 : -1;
            if (lh < 0) { Arc_Failed++; lhaUnsupported = 1; FirstErr("Unsupported LhA method %s in %s.", method, name); }
            else {
                LDec *d = (LDec *)calloc(1, sizeof *d); int ok = 1;
                if (!d) { Arc_Failed++; FirstErr("Not enough memory."); }
                else {
                    d->out = fopen(out, "wb");
                    if (!d->out) { Arc_Failed++; FirstErr("Could not create %s", name); free(d); }
                    else {
                        d->name = name; d->b.f = f; d->b.left = (long)packed;
                        if (lh == 0) {
                            au8 *buf = (au8 *)malloc(32768); unsigned long long left = packed;
                            if (!buf) ok = 0;
                            while (ok && left) {
                                size_t want = left < 32768 ? (size_t)left : 32768, g = fread(buf, 1, want, f);
                                if (g != want || fwrite(buf, 1, g, d->out) != g) ok = 0;
                                d->crc = Crc16(d->crc, buf, g); left -= g; Arc_Cur += g; if (g == want) Prog(name);
                            }
                            free(buf); d->done = packed;
                        } else {
                            d->dicbit = lh == 4 ? 12 : lh == 5 ? 13 : lh == 6 ? 15 : 16; d->np = d->dicbit + 1; d->pbit = (lh == 6 || lh == 7) ? 5 : 4;
                            d->wmask = (1u << d->dicbit) - 1u; d->win = (au8 *)calloc(1, (size_t)d->wmask + 1);
                            if (!d->win) ok = 0;
                            else {
                                if (!LhDecode(d, orig)) ok = 0;
                                LdFlush(d);
                            }
                            free(d->win);
                        }
                        fclose(d->out);
                        if (ok && (d->bad || d->done != orig || (haveCrc && d->crc != crcF))) ok = 0;
                        if (!ok) { Fs_Delete(out); Arc_Failed++; FirstErr("%s is damaged (checksum or data error).", name); }
                        else Arc_Done++;
                        free(d);
                    }
                }
            }
        }
        if (fseek(f, dataPos + (long)packed, SEEK_SET)) break;
        Arc_Cur = (unsigned long long)(dataPos + (long)packed);
        if (dataPos + (long)packed >= fsz) break;
    }
done:
    fclose(f);
    if (fatal && !Arc_Done) return 0;
    return 1;
}

/* ------------------------------------------------------------------ encoder */
#define LHE_BLOCK 16384
typedef struct {
    au8 *out; size_t n, cap; au32 acc; int nb; int oom;
    unsigned short *sc, *sp; int ns;                  /* symbol list of the block: c (0..509) and position code */
    unsigned *spos;                                  /* the position value (distance - 1) */
} LEnc;
static void LePutBits(LEnc *e, int n, unsigned v)
{
    if (n <= 0) return;
    e->acc = (e->acc << n) | (v & ((1u << n) - 1u)); e->nb += n;
    while (e->nb >= 8) {
        if (e->n >= e->cap) { size_t nc = e->cap ? e->cap * 2 : 65536; au8 *nb = (au8 *)realloc(e->out, nc); if (!nb) { e->oom = 1; e->nb = 0; return; } e->out = nb; e->cap = nc; }
        e->out[e->n++] = (au8)(e->acc >> (e->nb - 8)); e->nb -= 8;
    }
}
/* length limited Huffman code lengths for freq[0..n), limit bits; returns the number of used symbols */
static int LeLens(const unsigned *freq, int n, int limit, au8 *len)
{
    int used = 0, i, a, b, nn, root; static int idx[2 * LH_NC], par[2 * LH_NC]; static unsigned long long w[2 * LH_NC]; static char alive[2 * LH_NC];
    int blc[40], depth[LH_NC], overflow = 0, d; static int order[LH_NC];
    memset(len, 0, (size_t)n);
    for (i = 0; i < n; i++) if (freq[i]) { idx[used] = i; w[used] = freq[i]; par[used] = -1; alive[used] = 1; used++; }
    if (used <= 1) return used;
    nn = used;
    for (;;) {                                                  /* repeatedly join the two lightest nodes */
        a = b = -1;
        for (i = 0; i < nn; i++) if (alive[i]) {
            if (a < 0 || w[i] < w[a]) { b = a; a = i; } else if (b < 0 || w[i] < w[b]) b = i;
        }
        if (b < 0) break;
        w[nn] = w[a] + w[b]; par[nn] = -1; alive[nn] = 1; alive[a] = alive[b] = 0; par[a] = par[b] = nn; nn++;
    }
    root = nn - 1; (void)root;
    memset(blc, 0, sizeof blc);
    for (i = 0; i < used; i++) {
        d = 0; a = i; while (par[a] >= 0) { a = par[a]; d++; }
        if (d > limit) { d = limit; overflow++; }
        depth[i] = d; blc[d]++;
    }
    /* a clamped leaf pair costs room in the code: move leaves down until the code is complete again (as zlib does) */
    while (overflow > 0) {
        int bits = limit - 1;
        while (bits > 0 && blc[bits] == 0) bits--;
        blc[bits]--; blc[bits + 1] += 2; blc[limit]--; overflow -= 2;
    }
    /* rarest symbols get the longest codes */
    for (i = 0; i < used; i++) order[i] = i;
    for (i = 1; i < used; i++) { int t = order[i], j = i - 1; while (j >= 0 && (w[order[j]] > w[t] || (w[order[j]] == w[t] && idx[order[j]] < idx[t]))) { order[j + 1] = order[j]; j--; } order[j + 1] = t; }
    { int h = 0, bits, k; for (bits = limit; bits >= 1; bits--) for (k = 0; k < blc[bits] && h < used; k++) len[idx[order[h++]]] = (au8)bits; }
    return used;
}
static void LeCodes(const au8 *len, int n, unsigned *code)
{
    int cnt[18], next[18], i, l; unsigned c = 0;
    memset(cnt, 0, sizeof cnt);
    for (i = 0; i < n; i++) cnt[len[i]]++;
    cnt[0] = 0;
    for (l = 1; l <= 16; l++) { c = (c + (unsigned)cnt[l - 1]) << 1; next[l] = (int)c; }
    for (i = 0; i < n; i++) code[i] = len[i] ? (unsigned)next[len[i]]++ : 0;
}
static void LeWritePt(LEnc *e, const au8 *len, int nn, int nbit, int special, int single)
{
    int n = nn, i;
    while (n > 0 && len[n - 1] == 0) n--;
    if (single >= 0) { LePutBits(e, nbit, 0); LePutBits(e, nbit, (unsigned)single); return; }
    if (n == 0) { LePutBits(e, nbit, 0); LePutBits(e, nbit, 0); return; }
    LePutBits(e, nbit, (unsigned)n); i = 0;
    while (i < n) {
        int k = len[i++];
        if (k <= 6) LePutBits(e, 3, (unsigned)k); else LePutBits(e, k - 3, (1u << (k - 3)) - 2u);
        if (i == special) { while (i < 6 && len[i] == 0) i++; LePutBits(e, 2, (unsigned)(i - 3)); }
    }
}
static void LeFlushBlock(LEnc *e, int np, int pbit)
{
    unsigned cf[LH_NC], pf[32], tf[LH_NT], ccode[LH_NC], pcode[32], tcode[LH_NT]; au8 cl[LH_NC], pl[32], tl[LH_NT]; int i, cu, pu, tu, csingle = -1, psingle = -1, tsingle = -1;
    if (!e->ns) return;
    memset(cf, 0, sizeof cf); memset(pf, 0, sizeof pf); memset(tf, 0, sizeof tf);
    for (i = 0; i < e->ns; i++) { cf[e->sc[i]]++; if (e->sc[i] >= 256) pf[e->sp[i]]++; }
    cu = LeLens(cf, LH_NC, 16, cl);
    if (cu == 1) for (i = 0; i < LH_NC; i++) if (cf[i]) csingle = i;
    LePutBits(e, 16, (unsigned)e->ns);
    if (csingle < 0) {
        int n = LH_NC;                                          /* t tree: how often each code length (and run of zero lengths) occurs */
        while (n > 0 && cl[n - 1] == 0) n--;
        for (i = 0; i < n; ) {
            int k = cl[i++];
            if (k == 0) {
                int cnt = 1; while (i < n && cl[i] == 0) { i++; cnt++; }
                if (cnt <= 2) tf[0] += (unsigned)cnt; else if (cnt <= 18) tf[1]++; else if (cnt == 19) { tf[0]++; tf[1]++; } else tf[2]++;
            } else tf[k + 2]++;
        }
        tu = LeLens(tf, LH_NT, 7, tl);
        if (tu == 1) for (i = 0; i < LH_NT; i++) if (tf[i]) tsingle = i;
        LeCodes(tl, LH_NT, tcode);
        LeWritePt(e, tl, LH_NT, 5, 3, tsingle);
        /* c tree lengths */
        LePutBits(e, 9, (unsigned)n);
        for (i = 0; i < n; ) {
            int k = cl[i++];
            if (k == 0) {
                int cnt = 1, q; while (i < n && cl[i] == 0) { i++; cnt++; }
                if (cnt <= 2) for (q = 0; q < cnt; q++) LePutBits(e, tl[0], tcode[0]);
                else if (cnt <= 18) { LePutBits(e, tl[1], tcode[1]); LePutBits(e, 4, (unsigned)(cnt - 3)); }
                else if (cnt == 19) { LePutBits(e, tl[0], tcode[0]); LePutBits(e, tl[1], tcode[1]); LePutBits(e, 4, 15); }
                else { LePutBits(e, tl[2], tcode[2]); LePutBits(e, 9, (unsigned)(cnt - 20)); }
            } else LePutBits(e, tl[k + 2], tcode[k + 2]);
        }
    } else { LePutBits(e, 5, 0); LePutBits(e, 5, 0); LePutBits(e, 9, 0); LePutBits(e, 9, (unsigned)csingle); }
    pu = LeLens(pf, np, 16, pl);
    if (pu == 1) for (i = 0; i < np; i++) if (pf[i]) psingle = i;
    LeWritePt(e, pl, np, pbit, -1, psingle);
    LeCodes(cl, LH_NC, ccode); LeCodes(pl, np, pcode);
    for (i = 0; i < e->ns; i++) {
        int c = e->sc[i];
        if (csingle < 0) LePutBits(e, cl[c], ccode[c]);
        if (c >= 256) {
            int j = e->sp[i];
            if (psingle < 0) LePutBits(e, pl[j], pcode[j]);
            if (j > 1) LePutBits(e, j - 1, e->spos[i] & ((1u << (j - 1)) - 1u));
        }
    }
    (void)tcode;
    e->ns = 0;
}
#define LHE_WIN 8192
/* compress n bytes with -lh5-; returns the packed bytes (caller frees) and their count */
static au8 *LhCompress(const au8 *in, size_t n, size_t *outn)
{
    LEnc e; int *head, *prev; size_t i = 0; int np = 14, pbit = 4;
    memset(&e, 0, sizeof e);
    e.sc = (unsigned short *)malloc(LHE_BLOCK * sizeof *e.sc); e.sp = (unsigned short *)malloc(LHE_BLOCK * sizeof *e.sp); e.spos = (unsigned *)malloc(LHE_BLOCK * sizeof *e.spos);
    head = (int *)malloc(65536 * sizeof *head); prev = (int *)malloc((n + 1) * sizeof *prev);
    if (!e.sc || !e.sp || !e.spos || !head || !prev) { free(e.sc); free(e.sp); free(e.spos); free(head); free(prev); return NULL; }
    for (i = 0; i < 65536; i++) head[i] = -1;
    i = 0;
    while (i < n) {
        int best = 0; unsigned bestd = 0;
        if (i + 3 <= n) {
            unsigned hh = (((unsigned)in[i] << 8) ^ ((unsigned)in[i + 1] << 4) ^ in[i + 2] ^ ((unsigned)in[i + 2] << 11)) & 0xFFFF;
            int cand = head[hh], depth = 0;
            while (cand >= 0 && depth++ < 64 && i - (size_t)cand <= LHE_WIN) {
                size_t maxl = n - i < LH_MAXM ? n - i : LH_MAXM, l = 0;
                while (l < maxl && in[(size_t)cand + l] == in[i + l]) l++;
                if ((int)l > best) { best = (int)l; bestd = (unsigned)(i - (size_t)cand); if (l == maxl) break; }
                cand = prev[cand];
            }
        }
        if (best >= LH_THR) {
            unsigned p = bestd - 1; int j = 0; unsigned t = p; size_t k;
            while (t) { j++; t >>= 1; }
            e.sc[e.ns] = (unsigned short)(256 + best - LH_THR); e.sp[e.ns] = (unsigned short)j; e.spos[e.ns] = p; e.ns++;
            for (k = 0; k < (size_t)best; k++) {
                if (i + k + 3 <= n) { unsigned hh = (((unsigned)in[i + k] << 8) ^ ((unsigned)in[i + k + 1] << 4) ^ in[i + k + 2] ^ ((unsigned)in[i + k + 2] << 11)) & 0xFFFF; prev[i + k] = head[hh]; head[hh] = (int)(i + k); }
            }
            i += (size_t)best;
        } else {
            e.sc[e.ns] = in[i]; e.sp[e.ns] = 0; e.spos[e.ns] = 0; e.ns++;
            if (i + 3 <= n) { unsigned hh = (((unsigned)in[i] << 8) ^ ((unsigned)in[i + 1] << 4) ^ in[i + 2] ^ ((unsigned)in[i + 2] << 11)) & 0xFFFF; prev[i] = head[hh]; head[hh] = (int)i; }
            i++;
        }
        if (e.ns >= LHE_BLOCK) LeFlushBlock(&e, np, pbit);
    }
    LeFlushBlock(&e, np, pbit);
    if (e.nb) LePutBits(&e, 8 - e.nb, 0);
    free(e.sc); free(e.sp); free(e.spos); free(head); free(prev);
    if (e.oom) { free(e.out); return NULL; }
    *outn = e.n;
    return e.out;
}

/* ------------------------------------------------------------------ writing an archive */
typedef struct { FILE *f; char outp[760]; int fail, depth; unsigned dosT, dosD; } LW;
static unsigned DosTimeOf(time_t t, unsigned *dd)
{
    struct tm *tm = localtime(&t);
    if (!tm || tm->tm_year < 80) { *dd = (unsigned)((46 << 9) | (1 << 5) | 1); return 0; }
    *dd = (unsigned)(((tm->tm_year - 80) << 9) | ((tm->tm_mon + 1) << 5) | tm->tm_mday);
    return (unsigned)((tm->tm_hour << 11) | (tm->tm_min << 5) | (tm->tm_sec / 2));
}
static void LwEntry(LW *w, const char *rel, const char *method, const au8 *data, size_t packed, unsigned long long orig, unsigned crc)
{
    au8 h[300]; size_t nl = strlen(rel); int i, sum = 0, hsz;
    if (nl > 230) { Arc_Failed++; FirstErr("The name is too long for LhA: %s", rel); return; }
    memset(h, 0, sizeof h);
    memcpy(h + 2, method, 5); Pu32(h + 7, (au32)packed); Pu32(h + 11, (au32)orig); Pu16(h + 15, w->dosT); Pu16(h + 17, w->dosD);
    h[19] = !strcmp(method, "-lhd-") ? 0x10 : 0x20; h[20] = 0; h[21] = (au8)nl; memcpy(h + 22, rel, nl); Pu16(h + 22 + nl, crc);
    hsz = 22 + (int)nl + 2 - 2; h[0] = (au8)hsz;
    for (i = 2; i < hsz + 2; i++) sum += h[i];
    h[1] = (au8)sum;
    if (fwrite(h, 1, (size_t)hsz + 2, w->f) != (size_t)hsz + 2 || (data && packed && fwrite(data, 1, packed, w->f) != packed)) w->fail = 1;
}
static void LwAddFile(LW *w, const char *full, const char *rel)
{
    FILE *in = fopen(full, "rb"); long sz; au8 *buf; size_t pk = 0; au8 *comp = NULL; unsigned crc;
    Prog(rel);
    if (!in) { Arc_Failed++; FirstErr("Could not read %s", rel); return; }
    fseek(in, 0, SEEK_END); sz = ftell(in); fseek(in, 0, SEEK_SET);
    if (sz < 0 || (unsigned long)sz > 0x7FFFFF00ul) { fclose(in); Arc_Failed++; FirstErr("%s is too big for an LhA archive.", rel); return; }
    if (sz == 0) { fclose(in); LwEntry(w, rel, "-lh0-", NULL, 0, 0, 0); Arc_Done++; return; }
    if (sz > 48L * 1024L * 1024L) {                    /* big file: stored, nothing kept in memory */
        au8 *cb = (au8 *)malloc(65536); size_t g; unsigned c = 0; long left = sz; long hdrpos;
        if (!cb) { fclose(in); Arc_Failed++; FirstErr("Not enough memory for %s", rel); return; }
        while ((g = fread(cb, 1, 65536, in)) > 0) c = Crc16(c, cb, g);
        fseek(in, 0, SEEK_SET);
        hdrpos = ftell(w->f); (void)hdrpos;
        LwEntry(w, rel, "-lh0-", NULL, (size_t)sz, (unsigned long long)sz, c);
        while (left > 0 && !w->fail) {
            size_t want = left < 65536 ? (size_t)left : 65536; g = fread(cb, 1, want, in);
            if (g != want || fwrite(cb, 1, g, w->f) != g) { w->fail = 1; break; }
            left -= (long)g; Arc_Cur += g; Prog(rel);
        }
        free(cb); fclose(in); Arc_Done++; return;
    }
    buf = (au8 *)malloc((size_t)sz);
    if (!buf) { fclose(in); Arc_Failed++; FirstErr("Not enough memory for %s", rel); return; }
    if (fread(buf, 1, (size_t)sz, in) != (size_t)sz) { free(buf); fclose(in); Arc_Failed++; FirstErr("Could not read %s", rel); return; }
    fclose(in);
    crc = Crc16(0, buf, (size_t)sz);
    comp = LhCompress(buf, (size_t)sz, &pk);
    if (comp && pk < (size_t)sz) LwEntry(w, rel, "-lh5-", comp, pk, (unsigned long long)sz, crc);
    else LwEntry(w, rel, "-lh0-", buf, (size_t)sz, (unsigned long long)sz, crc);
    free(comp); free(buf); Arc_Done++;
}
static void LwAddFileCounted(LW *w, const char *full, const char *rel)
{
    unsigned long long b0 = Arc_Cur, sz = 0; FILE *q = fopen(full, "rb");
    if (q) { fseek(q, 0, SEEK_END); sz = (unsigned long long)ftell(q); fclose(q); }
    LwAddFile(w, full, rel);
    Arc_Cur = b0 + sz + 4096u;
}
static void LwAddPath(LW *w, const char *full, const char *rel)
{
    if (w->fail) return;
    if (!strcasecmp(full, w->outp)) return;
    if (Fs_IsDir(full)) {
        FEntry *e; int n, i;
        if (w->depth > 24) { Arc_Failed++; FirstErr("Drawers are nested too deep."); return; }
        Arc_Cur += 4096u;
        if (Fs_List(full, &e, &n)) {
            w->depth++;
            if (n == 0) { char dn[760]; snprintf(dn, sizeof dn, "%s/", rel); LwEntry(w, dn, "-lhd-", NULL, 0, 0, 0); }   /* an empty drawer is kept */
            for (i = 0; i < n && !w->fail; i++) {
                char f2[760], r2[760];
                Fs_Join(f2, sizeof f2, full, e[i].name);
                snprintf(r2, sizeof r2, "%s/%s", rel, e[i].name);
                LwAddPath(w, f2, r2);
            }
            w->depth--;
            free(e);
        }
        Arc_Done++;
    } else LwAddFileCounted(w, full, rel);
}
static int LhaCreate(const char *dir, const char **names, int n, const char *out, char *err, int es)
{
    LW w; int i; au8 z[1] = { 0 };
    memset(&w, 0, sizeof w);
    w.f = fopen(out, "wb");
    if (!w.f) { SetErr(err, es, "Could not create the LhA archive here."); return 0; }
    strncpy(w.outp, out, sizeof w.outp - 1);
    Arc_Tot = 0; Arc_Cur = 0;
    for (i = 0; i < n; i++) { char fp[760]; Fs_Join(fp, sizeof fp, dir, names[i]); Arc_Tot += CountTree(fp, 0); }
    w.dosT = DosTimeOf(time(NULL), &w.dosD);
    for (i = 0; i < n && !w.fail; i++) {
        char full[760], info[780], ifull[780]; int k, dup = 0;
        Fs_Join(full, sizeof full, dir, names[i]);
        LwAddPath(&w, full, names[i]);
        if (!EndsWith(names[i], ".info")) {                                   /* keep the icon with its file */
            snprintf(info, sizeof info, "%s.info", names[i]); snprintf(ifull, sizeof ifull, "%s.info", full);
            for (k = 0; k < n; k++) if (!strcasecmp(names[k], info)) dup = 1;
            if (!dup && Fs_Exists(ifull) && !Fs_IsDir(ifull)) LwAddFileCounted(&w, ifull, info);
        }
    }
    if (!w.fail && fwrite(z, 1, 1, w.f) != 1) w.fail = 1;
    if (fclose(w.f) != 0) w.fail = 1;
    if (w.fail) { Fs_Delete(out); SetErr(err, es, "The LhA archive could not be written (disk full or not enough memory)."); return 0; }
    if (!Arc_Done) { Fs_Delete(out); SetErr(err, es, "%s", firstErr[0] ? firstErr : "Nothing could be added."); return 0; }
    return 1;
}
