/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* arc.h - archives for Directory Surfer.
 * Built in (no extra programs needed): ZIP create + extract (with password), LhA / LZH create + extract, TAR / TGZ / GZ extract.
 * With a helper program installed (found in C:, SYS:Tools, SYS:Utilities ...): RAR, LhA/LZH/LZX, 7z and
 *  other formats extract through UnRAR / 7za / UnArc; 7z and RAR (with a password too) can be created when 7za / Rar is installed. */
#ifndef ARC_H
#define ARC_H
enum { AK_NONE = 0, AK_ZIP, AK_TAR, AK_TGZ, AK_GZ, AK_RAR, AK_LHA, AK_7Z, AK_OTHER };
enum { AC_ZIP = 1, AC_LHA, AC_7Z, AC_RAR };

extern void (*Arc_Progress)(const char *what);     /* called now and then with the name being worked on */

int         Arc_Kind(const char *name);            /* AK_* from the file name; AK_NONE if not an archive */
int         Arc_CanCreate(int fmt);                /* AC_ZIP always; AC_LHA / AC_7Z when a helper program exists */
const char *Arc_CreateExt(int fmt);                /* ".zip" ".lha" ".7z" */
void        Arc_Stem(const char *name, char *out, int size);   /* "pics.tar.gz" -> "pics" */
/* dir = drawer holding the items, names = item names inside it, out = full path of the archive to make */
int         Arc_CanPassword(int fmt);              /* 1 for zip, 7z and rar */
extern int  Arc_NeedPassword;                      /* set when an extract failed because the password is missing or wrong */
int         Arc_Probe(const char *archive);        /* 1 = needs a password, 0 = does not, -1 = can't tell */
/* pw may be NULL / empty for none */
int         Arc_Create2(int fmt, const char *dir, const char **names, int n, const char *out, const char *pw, char *err, int errsz);
int         Arc_Extract2(const char *archive, const char *dest, const char *pw, char *err, int errsz);
int         Arc_Create(int fmt, const char *dir, const char **names, int n, const char *out, char *err, int errsz);
/* unpack into the drawer dest (must exist); 1 = all ok, 0 = failed (err says why) */
int         Arc_Extract(const char *archive, const char *dest, char *err, int errsz);
/* what happened in the last Arc_Extract / Arc_Create (for the status line) */
extern int  Arc_Done, Arc_Skipped, Arc_Failed;
/* progress of the current job: Arc_Cur of Arc_Tot units done (Arc_Tot 0 = no percentage available, e.g. helper programs) */
extern unsigned long long Arc_Cur, Arc_Tot;
/* browse an archive without unpacking it: zip and LhA.  Arc_List returns every entry (drawers have dir = 1), the caller frees *out. */
typedef struct { char name[200]; int dir; unsigned long long size; long days, mins; } ArcEnt;
int         Arc_List(const char *archive, ArcEnt **out, int *n);
/* unpack one entry ("docs/readme.txt") or one drawer and what is in it ("docs") into the drawer dest; pw may be NULL */
int         Arc_ExtractOne(const char *archive, const char *inner, const char *dest, const char *pw, char *err, int errsz);
#endif
