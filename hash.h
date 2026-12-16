/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* hash.h - checksums for Directory Surfer (portable C: stdio only) */
#ifndef HASH_H
#define HASH_H
enum { HA_MD5 = 1, HA_SHA256, HA_CRC32 };
/* hash a file; hex receives the digest as lower-case hex (at least 65 bytes).  prog(done, total) is called now and then; return 0 from it to stop.
   Returns 1 ok, 0 if the file can't be read or the job was stopped. */
int Hash_File(const char *path, int algo, char *hex, int hexsz, int (*prog)(unsigned long long done, unsigned long long total));
/* hash of the first n bytes only (used to find duplicates quickly) */
int Hash_Head(const char *path, unsigned long n, char *hex, int hexsz);
#endif
