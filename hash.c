/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* hash.c - MD5, SHA-256 and CRC-32 of a file (portable C) */
#include <stdio.h>
#include <string.h>
#include "hash.h"

typedef unsigned int u32; typedef unsigned char u8; typedef unsigned long long u64;
#define ROL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

/* ---- MD5 ---- */
typedef struct { u32 s[4]; u64 n; u8 b[64]; } Md5;
static const u32 MK[64] = {
 0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
 0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
 0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
 0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391 };
static const u8 MS[64] = { 7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22, 5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20, 4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23, 6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21 };
static void Md5Block(Md5 *m, const u8 *p)
{
    u32 a = m->s[0], b = m->s[1], c = m->s[2], d = m->s[3], w[16]; int i;
    for (i = 0; i < 16; i++) w[i] = (u32)p[i * 4] | ((u32)p[i * 4 + 1] << 8) | ((u32)p[i * 4 + 2] << 16) | ((u32)p[i * 4 + 3] << 24);
    for (i = 0; i < 64; i++) {
        u32 f, t; int g;
        if (i < 16) { f = (b & c) | (~b & d); g = i; }
        else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
        else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
        else { f = c ^ (b | ~d); g = (7 * i) & 15; }
        t = d; d = c; c = b; b = b + ROL(a + f + MK[i] + w[g], MS[i]); a = t;
    }
    m->s[0] += a; m->s[1] += b; m->s[2] += c; m->s[3] += d;
}
static void Md5Init(Md5 *m) { m->s[0] = 0x67452301; m->s[1] = 0xefcdab89; m->s[2] = 0x98badcfe; m->s[3] = 0x10325476; m->n = 0; }
static void Md5Upd(Md5 *m, const u8 *p, size_t n)
{
    size_t k = (size_t)(m->n & 63);
    m->n += n;
    if (k) { size_t t = 64 - k; if (t > n) t = n; memcpy(m->b + k, p, t); p += t; n -= t; k += t; if (k == 64) { Md5Block(m, m->b); k = 0; } else return; }
    while (n >= 64) { Md5Block(m, p); p += 64; n -= 64; }
    if (n) memcpy(m->b, p, n);
}
static void Md5Fin(Md5 *m, u8 *out)
{
    u64 bits = m->n * 8; u8 pad[72]; size_t k = (size_t)(m->n & 63), pl = (k < 56 ? 56 : 120) - k; int i;
    memset(pad, 0, sizeof pad); pad[0] = 0x80;
    for (i = 0; i < 8; i++) pad[pl + (size_t)i] = (u8)(bits >> (8 * i));
    Md5Upd(m, pad, pl + 8);
    for (i = 0; i < 16; i++) out[i] = (u8)(m->s[i / 4] >> (8 * (i % 4)));
}

/* ---- SHA-256 ---- */
typedef struct { u32 s[8]; u64 n; u8 b[64]; } Sha;
static const u32 SK[64] = {
 0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
 0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
 0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
 0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
static void ShaBlock(Sha *h, const u8 *p)
{
    u32 w[64], a, b, c, d, e, f, g, hh, t1, t2; int i;
    for (i = 0; i < 16; i++) w[i] = ((u32)p[i * 4] << 24) | ((u32)p[i * 4 + 1] << 16) | ((u32)p[i * 4 + 2] << 8) | (u32)p[i * 4 + 3];
    for (i = 16; i < 64; i++) {
        u32 s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = h->s[0]; b = h->s[1]; c = h->s[2]; d = h->s[3]; e = h->s[4]; f = h->s[5]; g = h->s[6]; hh = h->s[7];
    for (i = 0; i < 64; i++) {
        t1 = hh + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + SK[i] + w[i];
        t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    h->s[0] += a; h->s[1] += b; h->s[2] += c; h->s[3] += d; h->s[4] += e; h->s[5] += f; h->s[6] += g; h->s[7] += hh;
}
static void ShaInit(Sha *h)
{
    static const u32 iv[8] = { 0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19 };
    memcpy(h->s, iv, sizeof iv); h->n = 0;
}
static void ShaUpd(Sha *h, const u8 *p, size_t n)
{
    size_t k = (size_t)(h->n & 63);
    h->n += n;
    if (k) { size_t t = 64 - k; if (t > n) t = n; memcpy(h->b + k, p, t); p += t; n -= t; k += t; if (k == 64) { ShaBlock(h, h->b); k = 0; } else return; }
    while (n >= 64) { ShaBlock(h, p); p += 64; n -= 64; }
    if (n) memcpy(h->b, p, n);
}
static void ShaFin(Sha *h, u8 *out)
{
    u64 bits = h->n * 8; u8 pad[72]; size_t k = (size_t)(h->n & 63), pl = (k < 56 ? 56 : 120) - k; int i;
    memset(pad, 0, sizeof pad); pad[0] = 0x80;
    for (i = 0; i < 8; i++) pad[pl + (size_t)i] = (u8)(bits >> (56 - 8 * i));
    ShaUpd(h, pad, pl + 8);
    for (i = 0; i < 32; i++) out[i] = (u8)(h->s[i / 4] >> (24 - 8 * (i % 4)));
}

/* ---- CRC-32 ---- */
static u32 crct[256]; static int crcok;
static u32 Crc32(u32 c, const u8 *p, size_t n)
{
    if (!crcok) { u32 i, k, v; for (i = 0; i < 256; i++) { v = i; for (k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1; crct[i] = v; } crcok = 1; }
    c = ~c; while (n--) c = crct[(c ^ *p++) & 255] ^ (c >> 8); return ~c;
}

static void Hex(const u8 *d, int n, char *out, int sz)
{
    static const char hx[] = "0123456789abcdef"; int i;
    for (i = 0; i < n && i * 2 + 2 < sz; i++) { out[i * 2] = hx[d[i] >> 4]; out[i * 2 + 1] = hx[d[i] & 15]; }
    out[i * 2 < sz ? i * 2 : sz - 1] = 0;
}

static int HashFile(const char *path, int algo, unsigned long limit, char *hex, int hexsz, int (*prog)(unsigned long long, unsigned long long))
{
    FILE *f = fopen(path, "rb"); static u8 buf[65536]; size_t g; unsigned long long done = 0, total = 0; Md5 m; Sha s; u32 crc = 0; u8 d[32]; int stopped = 0;
    if (!f) return 0;
    if (!limit && prog) { fseek(f, 0, SEEK_END); total = (unsigned long long)ftell(f); fseek(f, 0, SEEK_SET); }
    Md5Init(&m); ShaInit(&s);
    for (;;) {
        size_t want = sizeof buf;
        if (limit && (unsigned long long)limit - done < want) want = (size_t)((unsigned long long)limit - done);
        if (!want) break;
        g = fread(buf, 1, want, f);
        if (!g) break;
        if (algo == HA_MD5) Md5Upd(&m, buf, g); else if (algo == HA_SHA256) ShaUpd(&s, buf, g); else crc = Crc32(crc, buf, g);
        done += g;
        if (prog && !prog(done, total)) { stopped = 1; break; }
    }
    if (ferror(f)) stopped = 1;
    fclose(f);
    if (stopped) return 0;
    if (algo == HA_MD5) { Md5Fin(&m, d); Hex(d, 16, hex, hexsz); }
    else if (algo == HA_SHA256) { ShaFin(&s, d); Hex(d, 32, hex, hexsz); }
    else { d[0] = (u8)(crc >> 24); d[1] = (u8)(crc >> 16); d[2] = (u8)(crc >> 8); d[3] = (u8)crc; Hex(d, 4, hex, hexsz); }
    return 1;
}
int Hash_File(const char *path, int algo, char *hex, int hexsz, int (*prog)(unsigned long long, unsigned long long)) { return HashFile(path, algo, 0, hex, hexsz, prog); }
int Hash_Head(const char *path, unsigned long n, char *hex, int hexsz) { return HashFile(path, HA_CRC32, n, hex, hexsz, NULL); }
