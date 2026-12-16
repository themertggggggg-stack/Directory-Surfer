/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* fsys.h - file system access for Directory Surfer (AROS DOS in fs_aros.c, POSIX mock in fs_host.c) */
#ifndef FSYS_H
#define FSYS_H
typedef struct {
    char name[108];
    int  dir;                 /* 1 = folder */
    int  exe;                 /* has the executable bit */
    unsigned long long size;
    long days, mins, ticks;   /* AmigaDOS DateStamp */
    int  tag;                 /* colour tag 0..6 (kept in the file comment as "[tag:red]") */
} FEntry;
static const char *const FS_TAGNAMES[7] = { "", "red", "orange", "yellow", "green", "blue", "purple" };

typedef struct {
    char name[40];            /* "Work:" */
    unsigned long long total, used;   /* bytes; 0 if unknown */
    int  kind;                /* 0 disk, 1 ram, 2 optical */
} FVol;

int   Fs_List(const char *path, FEntry **out, int *n);     /* caller frees *out; 0 on error */
int   Fs_Volumes(FVol *v, int max);                         /* returns count */
int   Fs_Exists(const char *path);
int   Fs_IsDir(const char *path);
int   Fs_MkDir(const char *path);
int   Fs_Rename(const char *from, const char *to);
int   Fs_Delete(const char *path);                          /* recursive */
int   Fs_Copy(const char *from, const char *to);            /* recursive */
extern void (*Fs_Prog)(unsigned long long units, const char *name);   /* called while copying (units = bytes + 1024 per file) and deleting (1 per item) */
void  Fs_Count(const char *path, unsigned long long *weight, unsigned long *items);   /* size of a tree for the progress bar: weight = bytes + 1024 per file/drawer */
int   Fs_Move(const char *from, const char *to);            /* rename, or copy+delete across volumes */
void  Fs_Open(const char *path);                            /* launch with the default tool */
void  Fs_OpenWith(const char *prog, const char *path);      /* run prog "path" */                            /* launch with the default tool */
void  Fs_Join(char *dst, int size, const char *dir, const char *name);
int   Fs_Parent(char *path);                                /* "SYS:Tools/X" -> "SYS:Tools"; 0 if already a volume root */
const char *Fs_FilePart(const char *path);
int   Fs_LeaveOut(const char *path);                       /* Workbench "Leave Out": 1 done, 2 already, 0 failed */
int   Fs_PutAway(const char *path);                         /* take it off Volume:.backdrop: 1 removed, 2 was not listed, 0 failed */
int   Fs_WallPalette(unsigned int *out, int max, unsigned int fallback);   /* colours of the Workbench wallpaper (hue order); a ring around `fallback` if it can't be read; count, 0 = none */
/* pins: kind 0 = top bar Programs menu, 1 = SanpOS Bar (launcher), 2 = SanpOS sidebar (side launcher), 3 = Quick Search index.
   dry = 1 only asks.  Returns 1 added, 2 already there, 3 menu full, 0 failed / not set up */
int   Fs_Pin(int kind, const char *path, const char *label, int dry);
int   Fs_SideEnabled(void);                                  /* 1 if the side launcher is switched on */
int   Fs_IsSystemPath(const char *path);                   /* 1 = inside an AROS / SanpOS system drawer (C, S, Libs, Devs, System, Tools, Prefs, Storage, ...) or the boot volume's root */
int   Fs_IconInfo(const char *path, int *type, char *deftool, int dtsize);   /* read path.info: type = WBTOOL(3)/WBPROJECT(4)/...; deftool = a project's default tool; 0 if no icon */
#define FS_TT_MAX 16
typedef struct { char comment[88]; char tt[FS_TT_MAX][100]; int ntt; unsigned long stack; int hasIcon; } FsProgInfo;
int   Fs_GetProgInfo(const char *path, FsProgInfo *pi);     /* the file comment, the icon's switches (tool types) and stack size; 1 ok */
int   Fs_SetProgInfo(const char *path, const FsProgInfo *pi);   /* write them back (creates the icon if there is none); 1 ok */
int   Fs_SetTag(const char *path, int tag);                  /* colour tag 0..6 stored in the file comment; 1 ok, 0 if the disk can't keep comments */
int   Fs_Snapshot(const char *path);                        /* save the icon (.info) with its position: 1 ok */
int   Fs_OpenCLine(const char *dir);                        /* CLine terminal in dir: 1 CLine, 2 plain Shell, 0 failed */
int   Fs_SetEnv(const char *name, const char *val);         /* ENV: + ENVARC: */
int   Fs_Link(const char *target, const char *link);     /* soft link (shortcut) */
int   Fs_GetVar(const char *name, char *out, int size);     /* ENV: variable */
unsigned long Fs_Ms(void);                                  /* millisecond clock for double-click timing */
int   Fs_SystemMode(void);   /* SanpOS/mode: 1 dark, 0 light, -1 not set */
int   Fs_ReadSetting(const char *key, char *val, int size);
void  Fs_WriteSetting(const char *key, const char *val);
const char *Fs_HomePath(void);
int   Fs_Run(const char *cmd, const char *dir);             /* run a program and wait (dir = its current drawer or NULL): return code, -1 if it could not start */
int   Fs_FindTool(const char *name, char *out, int size);   /* look for a program in C:, SYS:Tools ... : 1 and its full path */
void  Fs_SetExec(const char *path);                         /* give a file the executable (E) protection bit */
#endif

