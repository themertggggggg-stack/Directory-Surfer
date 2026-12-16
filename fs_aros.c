/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* fs_aros.c - Directory Surfer file access on AROS DOS */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <dos/dosasl.h>
#include <dos/bptr.h>
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/workbench.h>
#include <proto/icon.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <ctype.h>
#include <dos/var.h>
#include "fsys.h"

#define WBSC "WBSHORTCUTS:"          /* virtual place: everything left out on the Workbench (the volumes .backdrop files) */
struct Library *WorkbenchBase;
struct Library *IconBase;

const char *Fs_FilePart(const char *p) { return (const char *)FilePart((CONST_STRPTR)p); }

void Fs_Join(char *dst, int size, const char *dir, const char *name)
{
    if (!strcmp(dir, WBSC)) { strncpy(dst, name, size - 1); dst[size - 1] = 0; return; }
    {   const char *c = strchr(name, ':'), *s = strchr(name, '/');            /* a full path (search results, recent files) stands on its own */
        if (c && (!s || c < s)) { strncpy(dst, name, size - 1); dst[size - 1] = 0; return; }
    }
    strncpy(dst, dir, size - 1); dst[size - 1] = 0;
    AddPart((STRPTR)dst, (CONST_STRPTR)name, size);
}

int Fs_Parent(char *path)
{
    size_t l = strlen(path);
    char *c, *sl;
    if (!l) return 0;
    if (path[l - 1] == '/') path[--l] = 0;
    if (l && path[l - 1] == ':') return 0;                     /* already a volume root */
    sl = strrchr(path, '/'); c = strchr(path, ':');
    if (sl && (!c || sl > c)) { *sl = 0; return 1; }           /* "A:b/c" -> "A:b" */
    if (c) { c[1] = 0; return 1; }                             /* "A:b"   -> "A:"  */
    return 0;
}


int Fs_Exists(const char *path)
{
    if (!strcmp(path, WBSC)) return 1;
    BPTR l = Lock((CONST_STRPTR)path, SHARED_LOCK);
    if (l) { UnLock(l); return 1; }
    return 0;
}

int Fs_IsDir(const char *path)
{
    int r = 0;
    if (!strcmp(path, WBSC)) return 1;
    BPTR l = Lock((CONST_STRPTR)path, SHARED_LOCK);
    if (l) {
        struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
        if (fib) { if (Examine(l, fib)) r = fib->fib_DirEntryType > 0; FreeDosObject(DOS_FIB, fib); }
        UnLock(l);
    }
    return r;
}

static int ListShortcuts(FEntry **out, int *n)
{
    FVol v[64]; int nv = Fs_Volumes(v, 64), i, cnt = 0, cap = 0; FEntry *a = NULL;
    *out = NULL; *n = 0;
    for (i = 0; i < nv; i++) {
        char bd[300], *buf; long got, len = 0; BPTR fh; char *p, *e;
        snprintf(bd, sizeof bd, "%s.backdrop", v[i].name);
        fh = Open((CONST_STRPTR)bd, MODE_OLDFILE);
        if (!fh) continue;
        buf = (char *)malloc(65600);
        if (!buf) { Close(fh); continue; }
        while ((got = Read(fh, buf + len, 65536 - len)) > 0) len += got;
        Close(fh); buf[len] = 0;
        for (p = buf; *p; p = e) {
            char ln[400], full[460]; size_t k;
            e = strchr(p, '\n'); if (!e) e = p + strlen(p);
            k = (size_t)(e - p); if (k > 0 && p[k - 1] == '\r') k--;
            if (k > 1 && k < sizeof ln && p[0] == ':') {
                FEntry *x;
                memcpy(ln, p, k); ln[k] = 0;
                snprintf(full, sizeof full, "%s%s", v[i].name, ln + 1);
                if (cnt == cap) { FEntry *na = (FEntry *)realloc(a, sizeof(FEntry) * (cap = cap ? cap * 2 : 32)); if (!na) break; a = na; }
                x = &a[cnt++]; memset(x, 0, sizeof *x);
                strncpy(x->name, full, sizeof x->name - 1);
                x->dir = Fs_IsDir(full);
            }
            if (*e) e++;
        }
        free(buf);
    }
    *out = a; *n = cnt; return 1;
}
static int TagOfComment(const char *c)
{
    int i;
    if (strncmp(c, "[tag:", 5)) return 0;
    for (i = 1; i < 7; i++) { size_t l = strlen(FS_TAGNAMES[i]); if (!strncmp(c + 5, FS_TAGNAMES[i], l) && c[5 + l] == ']') return i; }
    return 0;
}
int Fs_SetTag(const char *path, int tag)
{
    struct FileInfoBlock *fib; BPTR l; char old[96], nw[100]; const char *rest; int ok;
    if (tag < 0 || tag > 6) return 0;
    l = Lock((CONST_STRPTR)path, SHARED_LOCK); if (!l) return 0;
    fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
    old[0] = 0;
    if (fib && Examine(l, fib)) { strncpy(old, (const char *)fib->fib_Comment, sizeof old - 1); old[sizeof old - 1] = 0; }
    if (fib) FreeDosObject(DOS_FIB, fib);
    UnLock(l);
    rest = old;
    if (TagOfComment(old)) { rest = strchr(old, ']') + 1; if (*rest == ' ') rest++; }
    if (tag) snprintf(nw, sizeof nw, "[tag:%s]%s%s", FS_TAGNAMES[tag], *rest ? " " : "", rest); else snprintf(nw, sizeof nw, "%s", rest);
    nw[79] = 0;                                                                   /* a file comment holds 79 characters */
    ok = SetComment((CONST_STRPTR)path, (CONST_STRPTR)nw) != 0;
    return ok;
}
int Fs_List(const char *path, FEntry **out, int *n)
{
    if (!strcmp(path, WBSC)) return ListShortcuts(out, n);
    struct FileInfoBlock *fib;
    BPTR l;
    FEntry *a = NULL; int cnt = 0, cap = 0;
    *out = NULL; *n = 0;
    l = Lock((CONST_STRPTR)path, SHARED_LOCK);
    if (!l) return 0;
    fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
    if (!fib) { UnLock(l); return 0; }
    if (Examine(l, fib) && fib->fib_DirEntryType > 0) {
        while (ExNext(l, fib)) {
            FEntry *e;
            if (cnt == cap) {
                FEntry *na = (FEntry *)realloc(a, sizeof(FEntry) * (cap = cap ? cap * 2 : 128));
                if (!na) break;
                a = na;
            }
            e = &a[cnt++];
            memset(e, 0, sizeof *e);
            strncpy(e->name, (const char *)fib->fib_FileName, sizeof e->name - 1);
            e->dir = fib->fib_DirEntryType > 0;
            e->exe = !(fib->fib_Protection & FIBF_EXECUTE);
            e->tag = TagOfComment((const char *)fib->fib_Comment);
            e->size = (unsigned long long)(ULONG)fib->fib_Size;
            e->days = fib->fib_Date.ds_Days; e->mins = fib->fib_Date.ds_Minute; e->ticks = fib->fib_Date.ds_Tick;
        }
    }
    FreeDosObject(DOS_FIB, fib);
    UnLock(l);
    *out = a; *n = cnt;
    return 1;
}

int Fs_Volumes(FVol *v, int max)
{
    struct DosList *dl;
    int n = 0;
    dl = LockDosList(LDF_VOLUMES | LDF_READ);
    while (n < max && (dl = NextDosEntry(dl, LDF_VOLUMES))) {
        char name[48];
        const char *s = (const char *)AROS_BSTR_ADDR(dl->dol_Name);
        int len = (int)AROS_BSTR_strlen(dl->dol_Name);
        struct InfoData *id;
        BPTR lk;
        if (len <= 0 || len > 36) continue;
        memcpy(name, s, len); name[len] = ':'; name[len + 1] = 0;
        memset(&v[n], 0, sizeof v[n]);
        strcpy(v[n].name, name);
        v[n].kind = !strcasecmp(name, "RAM Disk:") || !strcasecmp(name, "RAM:") ? 1 : 0;
        id = (struct InfoData *)AllocVec(sizeof(struct InfoData), MEMF_CLEAR);
        lk = Lock((CONST_STRPTR)name, SHARED_LOCK);
        if (lk && id && Info(lk, id)) {
            v[n].total = (unsigned long long)id->id_NumBlocks * (unsigned long long)id->id_BytesPerBlock;
            v[n].used  = (unsigned long long)id->id_NumBlocksUsed * (unsigned long long)id->id_BytesPerBlock;
        }
        if (lk) UnLock(lk);
        if (id) FreeVec(id);
        n++;
    }
    UnLockDosList(LDF_VOLUMES | LDF_READ);
    return n;
}

int Fs_MkDir(const char *path)
{
    BPTR l = CreateDir((CONST_STRPTR)path);
    if (!l) return 0;
    UnLock(l);
    return 1;
}

int Fs_Rename(const char *from, const char *to) { return Rename((CONST_STRPTR)from, (CONST_STRPTR)to) != 0; }

void (*Fs_Prog)(unsigned long long units, const char *name);
void Fs_Count(const char *path, unsigned long long *weight, unsigned long *items)
{
    if (Fs_IsDir(path)) {
        FEntry *e; int n, i; char sub[512];
        *weight += 1024; (*items)++;
        if (Fs_List(path, &e, &n)) { for (i = 0; i < n; i++) { Fs_Join(sub, sizeof sub, path, e[i].name); Fs_Count(sub, weight, items); } free(e); }
    } else {
        struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL); BPTR l = Lock((CONST_STRPTR)path, SHARED_LOCK);
        *weight += 1024; (*items)++;
        if (fib && l && Examine(l, fib)) *weight += (unsigned long long)fib->fib_Size;
        if (l) UnLock(l);
        if (fib) FreeDosObject(DOS_FIB, fib);
    }
}

int Fs_Delete(const char *path)
{
    int r;
    if (Fs_IsDir(path)) {
        FEntry *e; int n, i; char sub[512];
        if (Fs_List(path, &e, &n)) {
            for (i = 0; i < n; i++) { Fs_Join(sub, sizeof sub, path, e[i].name); Fs_Delete(sub); }
            free(e);
        }
    }
    SetProtection((CONST_STRPTR)path, 0);
    r = DeleteFile((CONST_STRPTR)path) != 0;
    if (Fs_Prog) Fs_Prog(1, Fs_FilePart(path));
    return r;
}

static int CopyFile(const char *from, const char *to)
{
    BPTR in, out; LONG got; int ok = 1;
    char *buf = (char *)AllocVec(65536, MEMF_ANY);
    if (!buf) return 0;
    if (Fs_Prog) Fs_Prog(1024, Fs_FilePart(from));
    in = Open((CONST_STRPTR)from, MODE_OLDFILE);
    out = in ? Open((CONST_STRPTR)to, MODE_NEWFILE) : 0;
    if (!in || !out) ok = 0;
    while (ok && (got = Read(in, buf, 65536)) > 0)
        { if (Write(out, buf, got) != got) ok = 0; else if (Fs_Prog) Fs_Prog((unsigned long long)got, NULL); }
    if (in) Close(in); if (out) Close(out);
    FreeVec(buf);
    if (ok) {                                    /* keep the protection bits and the comment/date */
        struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
        BPTR l = Lock((CONST_STRPTR)from, SHARED_LOCK);
        if (fib && l && Examine(l, fib)) { SetProtection((CONST_STRPTR)to, fib->fib_Protection & ~FIBF_ARCHIVE); SetFileDate((CONST_STRPTR)to, &fib->fib_Date); }
        if (l) UnLock(l);
        if (fib) FreeDosObject(DOS_FIB, fib);
    } else DeleteFile((CONST_STRPTR)to);
    return ok;
}

int Fs_Copy(const char *from, const char *to)
{
    if (Fs_IsDir(from)) {
        FEntry *e; int n, i, ok = 1; char a[512], b[512];
        if (!Fs_MkDir(to) && !Fs_IsDir(to)) return 0;
        if (!Fs_List(from, &e, &n)) return 0;
        for (i = 0; i < n && ok; i++) {
            Fs_Join(a, sizeof a, from, e[i].name); Fs_Join(b, sizeof b, to, e[i].name);
            ok = Fs_Copy(a, b);
        }
        free(e);
        return ok;
    }
    return CopyFile(from, to);
}

int Fs_Move(const char *from, const char *to)
{
    if (Fs_Rename(from, to)) return 1;
    if (!Fs_Copy(from, to)) return 0;
    return Fs_Delete(from);
}

void Fs_Open(const char *path)
{
    if (!WorkbenchBase) WorkbenchBase = OpenLibrary((CONST_STRPTR)"workbench.library", 0);
    if (WorkbenchBase) {
        if (OpenWorkbenchObject((CONST_STRPTR)path, TAG_DONE)) return;
    }
    {   char cmd[600];                           /* fallback: ask the shell */
        snprintf(cmd, sizeof cmd, "Run >NIL: \"%s\"", path);
        SystemTags((CONST_STRPTR)cmd, SYS_Input, 0, SYS_Output, 0, TAG_DONE);
    }
}

unsigned long Fs_Ms(void)
{
    ULONG s, m;
    CurrentTime(&s, &m);
    return (s % 1000000UL) * 1000UL + m / 1000UL;
}

const char *Fs_HomePath(void) { return "SYS:"; }

int Fs_ReadSetting(const char *key, char *val, int size)
{
    char p[96]; FILE *f; 
    snprintf(p, sizeof p, "ENVARC:SanpOS/Surfer.%s", key);
    f = fopen(p, "r");
    if (!f) return 0;
    if (!fgets(val, size, f)) { fclose(f); return 0; }
    fclose(f);
    val[strcspn(val, "\r\n")] = 0;
    return 1;
}

void Fs_WriteSetting(const char *key, const char *val)
{
    char p[96]; FILE *f;
    BPTR d = CreateDir((CONST_STRPTR)"ENVARC:SanpOS"); if (d) UnLock(d);
    snprintf(p, sizeof p, "ENVARC:SanpOS/Surfer.%s", key);
    f = fopen(p, "w");
    if (f) { fprintf(f, "%s\n", val); fclose(f); }
}

void Fs_OpenWith(const char *prog, const char *path)
{
    char cmd[1100];
    snprintf(cmd, sizeof cmd, "\"%s\" \"%s\"", prog, path);
    SystemTags((CONST_STRPTR)cmd, SYS_Asynch, TRUE, SYS_Input, (IPTR)Open((CONST_STRPTR)"NIL:", MODE_OLDFILE),
               SYS_Output, (IPTR)Open((CONST_STRPTR)"NIL:", MODE_NEWFILE), NP_StackSize, 65536, TAG_DONE);
}

int Fs_Link(const char *target, const char *link)
{
    return MakeLink((CONST_STRPTR)link, (SIPTR)target, TRUE) ? 1 : 0;
}
int Fs_GetVar(const char *name, char *out, int size)
{
    return GetVar((CONST_STRPTR)name, (STRPTR)out, size, 0) > 0;
}

int Fs_LeaveOut(const char *path)          /* appends ":path/relative/to/volume" to Volume:.backdrop (the Workbench Leave Out list) */
{
    const char *c = strchr(path, ':');
    char bd[300], line[400];
    char *buf; long n = 0, got; BPTR fh; int found = 0;
    char *p, *e;
    if (!c || strlen(path) > 380) return 0;
    { size_t vl = (size_t)(c - path) + 1; memcpy(bd, path, vl); strcpy(bd + vl, ".backdrop"); }
    snprintf(line, sizeof line, ":%s", c + 1);
    buf = (char *)malloc(70000);
    if (!buf) return 0;
    fh = Open((CONST_STRPTR)bd, MODE_OLDFILE);
    if (fh) { while ((got = Read(fh, buf + n, 65536 - n)) > 0) n += got; Close(fh); }
    buf[n] = 0;
    for (p = buf; *p; p = e) {
        char ln[400]; size_t k;
        e = strchr(p, '\n'); if (!e) e = p + strlen(p); k = (size_t)(e - p);
        if (k > 0 && p[k - 1] == '\r') k--;
        if (k < sizeof ln) { memcpy(ln, p, k); ln[k] = 0; if (!strcasecmp(ln, line)) found = 1; }
        if (*e) e++;
    }
    if (found) { free(buf); return 2; }
    if (n > 0 && buf[n - 1] != '\n') buf[n++] = '\n';
    memcpy(buf + n, line, strlen(line)); n += (long)strlen(line); buf[n++] = '\n';
    fh = Open((CONST_STRPTR)bd, MODE_NEWFILE);
    if (!fh) { free(buf); return 0; }
    Write(fh, buf, n); Close(fh); free(buf);
    return 1;
}
int Fs_SetEnv(const char *name, const char *val)
{
    static const char *roots[] = { "ENV:", "ENVARC:" };
    int r, ok = 0;
    for (r = 0; r < 2; r++) {
        char p[300]; int i; BPTR fh;
        snprintf(p, sizeof p, "%s%s", roots[r], name);
        for (i = (int)strlen(roots[r]); p[i]; i++) if (p[i] == '/') { p[i] = 0; { BPTR l = CreateDir((CONST_STRPTR)p); if (l) UnLock(l); } p[i] = '/'; }
        fh = Open((CONST_STRPTR)p, MODE_NEWFILE);
        if (fh) { Write(fh, (APTR)val, (LONG)strlen(val)); Close(fh); ok = 1; }
    }
    return ok;
}

int Fs_PutAway(const char *path)           /* removes ":path/relative/to/volume" from Volume:.backdrop */
{
    const char *c = strchr(path, ':');
    char bd[300], line[400];
    char *buf, *out; long n = 0, on = 0, got; BPTR fh; int found = 0;
    char *p, *e;
    if (!c || strlen(path) > 380) return 0;
    { size_t vl = (size_t)(c - path) + 1; memcpy(bd, path, vl); strcpy(bd + vl, ".backdrop"); }
    snprintf(line, sizeof line, ":%s", c + 1);
    buf = (char *)malloc(70000); out = (char *)malloc(70000);
    if (!buf || !out) { if (buf) free(buf); if (out) free(out); return 0; }
    fh = Open((CONST_STRPTR)bd, MODE_OLDFILE);
    if (!fh) { free(buf); free(out); return 2; }
    while ((got = Read(fh, buf + n, 65536 - n)) > 0) n += got;
    Close(fh); buf[n] = 0;
    for (p = buf; *p; p = e) {
        char ln[400]; size_t k; int drop = 0;
        e = strchr(p, '\n'); if (!e) e = p + strlen(p); k = (size_t)(e - p);
        if (k > 0 && p[k - 1] == '\r') k--;
        if (k < sizeof ln) { memcpy(ln, p, k); ln[k] = 0; if (!strcasecmp(ln, line)) { drop = 1; found = 1; } }
        if (!drop) { size_t full = (size_t)(e - p); memcpy(out + on, p, full); on += (long)full; if (*e) out[on++] = '\n'; }
        if (*e) e++;
    }
    if (!found) { free(buf); free(out); return 2; }
    fh = Open((CONST_STRPTR)bd, MODE_NEWFILE);
    if (!fh) { free(buf); free(out); return 0; }
    if (on > 0) Write(fh, out, on);
    Close(fh); free(buf); free(out);
    return 1;
}

int Fs_GetProgInfo(const char *path, FsProgInfo *pi)
{
    BPTR l; struct FileInfoBlock *fib; struct DiskObject *o; int i;
    memset(pi, 0, sizeof *pi);
    l = Lock((CONST_STRPTR)path, ACCESS_READ);
    if (!l) return 0;
    fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
    if (fib) { if (Examine(l, fib)) { strncpy(pi->comment, (const char *)fib->fib_Comment, sizeof pi->comment - 1); } FreeDosObject(DOS_FIB, fib); }
    UnLock(l);
    if (!IconBase) IconBase = OpenLibrary((CONST_STRPTR)"icon.library", 0);
    if (!IconBase) return 1;
    o = GetDiskObject((CONST_STRPTR)path);
    if (o) {
        pi->hasIcon = 1; pi->stack = (unsigned long)o->do_StackSize;
        if (o->do_ToolTypes) for (i = 0; o->do_ToolTypes[i] && pi->ntt < FS_TT_MAX; i++) {
            strncpy(pi->tt[pi->ntt], (const char *)o->do_ToolTypes[i], sizeof pi->tt[0] - 1); pi->tt[pi->ntt][sizeof pi->tt[0] - 1] = 0; pi->ntt++;
        }
        FreeDiskObject(o);
    }
    return 1;
}
int Fs_SetProgInfo(const char *path, const FsProgInfo *pi)
{
    struct DiskObject *o; STRPTR arr[FS_TT_MAX + 1]; STRPTR *saved; int i, n = 0, ok = 1;
    if (!SetComment((CONST_STRPTR)path, (CONST_STRPTR)pi->comment)) ok = 0;
    if (!IconBase) IconBase = OpenLibrary((CONST_STRPTR)"icon.library", 0);
    if (!IconBase) return 0;
    o = GetDiskObject((CONST_STRPTR)path);
    if (!o) o = GetDiskObjectNew((CONST_STRPTR)path);          /* no icon yet: make one so the switches have somewhere to live */
    if (!o) return 0;
    for (i = 0; i < pi->ntt && i < FS_TT_MAX; i++) if (pi->tt[i][0]) arr[n++] = (STRPTR)pi->tt[i];
    arr[n] = NULL;
    saved = o->do_ToolTypes; o->do_ToolTypes = arr;
    if (pi->stack >= 4096) o->do_StackSize = (ULONG)pi->stack;
    if (!PutDiskObject((CONST_STRPTR)path, o)) ok = 0;
    o->do_ToolTypes = saved;
    FreeDiskObject(o);
    return ok;
}
int Fs_IconInfo(const char *path, int *type, char *deftool, int dtsize)
{
    struct DiskObject *o; int ok = 0;
    if (type) *type = 0;
    if (deftool && dtsize > 0) deftool[0] = 0;
    if (!IconBase) IconBase = OpenLibrary((CONST_STRPTR)"icon.library", 0);
    if (!IconBase) return 0;
    o = GetDiskObject((CONST_STRPTR)path);             /* the icon file only; never a made-up default */
    if (o) {
        ok = 1;
        if (type) *type = (int)o->do_Type;
        if (deftool && dtsize > 0 && o->do_DefaultTool) { strncpy(deftool, (const char *)o->do_DefaultTool, dtsize - 1); deftool[dtsize - 1] = 0; }
        FreeDiskObject(o);
    }
    return ok;
}


/* AROS / SanpOS system drawers: the start-file highlight (and anything that guesses at programs) leaves them alone */
static int SysCanon(const char *path, char *out, int n)
{
    BPTR l = Lock((CONST_STRPTR)path, ACCESS_READ); int ok;
    if (!l) return 0;
    ok = NameFromLock(l, (STRPTR)out, n) != 0;
    UnLock(l);
    if (ok) { int i, e = (int)strlen(out); for (i = 0; i < e; i++) out[i] = (char)tolower((unsigned char)out[i]); while (e > 0 && out[e - 1] == '/') out[--e] = 0; }
    return ok;
}
int Fs_IsSystemPath(const char *path)
{
    static const char *const sys[] = { "SYS:C", "SYS:S", "SYS:L", "SYS:Libs", "SYS:Devs", "SYS:Fonts", "SYS:Classes", "SYS:Storage", "SYS:WBStartup", "SYS:Locale",
        "SYS:Rexxc", "SYS:Prefs", "SYS:System", "SYS:Tools", "SYS:Utilities", "SYS:Development", "SYS:Expansion", "SYS:Keymaps", "SYS:Presets", "SYS:Themes",
        "SYS:Env-Archive", "SYS:Docs", "ENVARC:", "ENV:", "C:", "S:", "L:", "LIBS:", "DEVS:", "FONTS:", "CLASSES:", NULL };
    static char canon[40][160], rootc[160]; static int ncanon = -1;
    char here[300]; int i;
    if (!path || !path[0]) return 0;
    if (ncanon < 0) {                                          /* resolve the assigns once (SYS: may be called anything on the boot volume) */
        ncanon = 0; rootc[0] = 0;
        for (i = 0; sys[i] && ncanon < 38; i++) if (SysCanon(sys[i], canon[ncanon], sizeof canon[0])) ncanon++;
        SysCanon("SYS:", rootc, sizeof rootc);
    }
    if (!SysCanon(path, here, sizeof here)) return 0;
    if (rootc[0] && !strcmp(here, rootc)) return 1;                                           /* the boot volume's root itself, not everything under it */
    for (i = 0; i < ncanon; i++) {
        size_t n = strlen(canon[i]);
        if (!n) continue;
        if (!strncmp(here, canon[i], n) && (here[n] == 0 || here[n] == '/')) return 1;
        if (canon[i][n - 1] == ':' && !strncmp(here, canon[i], n)) return 1;                  /* an assign that is a whole volume */
    }
    return 0;
}


/* ------------------------------------------------------------------ pins: menu, SanpOS Bar, SanpOS sidebar, Quick Search index
 * All four are plain text files that the SanpOS programs already read:
 *   0  ENVARC:SanpOS/TopMenu.cfg      "Label|command"            (top bar Programs menu, max 32)
 *   1  ENV:/ENVARC:Iconbar.prefs      "path;label"               (SanpOS Bar, inserted before the first ;page line)
 *   2  ENV:/ENVARC:Iconbar2.prefs     "path;label"               (SanpOS sidebar)
 *   3  ENVARC:SanpOS/Quick.programs   "path;label"               (programs Quick Search should find by name)  */
#define PIN_BUF 60000
static char *PinRead(const char *name, long *n)
{
    BPTR fh = Open((CONST_STRPTR)name, MODE_OLDFILE); char *b; long got, len = 0;
    if (!fh) return NULL;
    b = (char *)malloc(PIN_BUF + 4);
    if (!b) { Close(fh); return NULL; }
    while ((got = Read(fh, b + len, PIN_BUF - len)) > 0) len += got;
    Close(fh); b[len] = 0; *n = len;
    return b;
}
static int PinWrite(const char *name, const char *b, long n)
{
    BPTR fh; long w = 0; int i;
    for (i = (int)(strchr(name, ':') ? strchr(name, ':') - name + 1 : 0); name[i]; i++)     /* make ENVARC:SanpOS/ if it is not there */
        if (name[i] == '/') { char d[300]; strncpy(d, name, (size_t)i); d[i] = 0; { BPTR l = CreateDir((CONST_STRPTR)d); if (l) UnLock(l); } }
    fh = Open((CONST_STRPTR)name, MODE_NEWFILE);
    if (!fh) return 0;
    if (n > 0) w = Write(fh, (APTR)b, n); else w = 0;
    Close(fh);
    return w == n;
}
static int PinSame(int kind, const char *line, const char *key)            /* does this line already name `key`? */
{
    char v[600]; char *p; size_t k;
    strncpy(v, line, sizeof v - 1); v[sizeof v - 1] = 0;
    k = strlen(v); while (k && (v[k - 1] == '\r' || v[k - 1] == ' ')) v[--k] = 0;
    if (!v[0] || v[0] == '@') return 0;
    if (kind == 0) {
        p = strchr(v, '|'); if (!p) return 0;
        p++; if (*p == '"') { p++; k = strlen(p); if (k && p[k - 1] == '"') p[k - 1] = 0; }
        return strcasecmp(p, key) == 0;
    }
    p = strchr(v, ';'); if (p) *p = 0;
    return strcasecmp(v, key) == 0;
}
int Fs_Pin(int kind, const char *path, const char *label, int dry)
{
    static const char *envn[4] = { NULL, "ENV:Iconbar.prefs", "ENV:Iconbar2.prefs", NULL };
    static const char *arcn[4] = { "ENVARC:SanpOS/TopMenu.cfg", "ENVARC:Iconbar.prefs", "ENVARC:Iconbar2.prefs", "ENVARC:SanpOS/Quick.programs" };
    char *buf = NULL, *out; long n = 0, at, i; char line[700], lab[48]; const char *fp; int found = 0, count = 0, ok = 0, r;
    if (kind < 0 || kind > 3 || !path || !path[0] || strlen(path) > 250) return 0;
    fp = path; { const char *c = strrchr(path, '/'); if (!c) c = strrchr(path, ':'); if (c) fp = c + 1; }
    strncpy(lab, label && label[0] ? label : fp, sizeof lab - 1); lab[sizeof lab - 1] = 0;
    for (i = 0; lab[i]; i++) if (lab[i] == '|' || lab[i] == ';' || lab[i] == '\n') lab[i] = ' ';
    if (envn[kind]) buf = PinRead(envn[kind], &n);
    if (!buf) buf = PinRead(arcn[kind], &n);
    if (!buf) {                                                     /* nothing there yet */
        if (kind == 1) return 0;                                    /* the SanpOS Bar has no prefs file: it is not set up */
        buf = (char *)malloc(PIN_BUF + 4); if (!buf) return 0;
        strcpy(buf, kind == 0 ? "@SIZE=1\n" : kind == 2 ? "BOING_PREFS\n@ENABLED=0\n" : ""); n = (long)strlen(buf);
    }
    { char *p = buf;
      while (*p) {                                                  /* look for it, and count the menu entries */
          char *e = strchr(p, '\n'); size_t k = e ? (size_t)(e - p) : strlen(p);
          if (k < sizeof line) { memcpy(line, p, k); line[k] = 0; if (PinSame(kind, line, path)) found = 1; if (kind == 0 && strchr(line, '|')) count++; }
          if (!e) break; p = e + 1;
      } }
    if (found) { free(buf); return 2; }
    if (dry) { free(buf); return 0; }
    if (kind == 0 && count >= 32) { free(buf); return 3; }
    if (kind == 0) snprintf(line, sizeof line, strchr(path, ' ') ? "%s|\"%s\"\n" : "%s|%s\n", lab, path);
    else if (kind == 3 || strcmp(lab, fp) != 0) snprintf(line, sizeof line, "%s;%s\n", path, lab);
    else snprintf(line, sizeof line, "%s\n", path);
    at = n;                                                         /* kind 1: programs of the first page come before the first ;page line */
    if (kind == 1) { char *p = buf; while (*p) { if (*p == ';' && (p == buf || p[-1] == '\n')) { at = (long)(p - buf); break; } p = strchr(p, '\n'); if (!p) break; p++; } }
    if (at == n && n > 0 && buf[n - 1] != '\n') { buf[n++] = '\n'; at = n; }
    out = (char *)malloc((size_t)n + strlen(line) + 8);
    if (!out) { free(buf); return 0; }
    memcpy(out, buf, (size_t)at); memcpy(out + at, line, strlen(line)); memcpy(out + at + strlen(line), buf + at, (size_t)(n - at));
    n += (long)strlen(line);
    if (envn[kind]) ok = PinWrite(envn[kind], out, n);
    r = PinWrite(arcn[kind], out, n);
    free(out); free(buf);
    return ok || r ? 1 : 0;
}
int Fs_SideEnabled(void)
{
    long n = 0; char *b = PinRead("ENV:Iconbar2.prefs", &n), *p; int on = 0;
    if (!b) b = PinRead("ENVARC:Iconbar2.prefs", &n);
    if (!b) return 0;
    p = strstr(b, "@ENABLED="); if (p) on = atoi(p + 9) != 0;
    free(b);
    return on;
}

int Fs_Snapshot(const char *path)
{
    struct DiskObject *o; int ok = 0;
    if (!IconBase) IconBase = OpenLibrary((CONST_STRPTR)"icon.library", 0);
    if (!IconBase) return 0;
    o = GetDiskObjectNew((CONST_STRPTR)path);          /* the icon it has, or the default one for its type */
    if (o) { ok = PutDiskObject((CONST_STRPTR)path, o) != 0; FreeDiskObject(o); }
    return ok;
}

int Fs_OpenCLine(const char *dir)
{
    static const char *cand[] = { "SanpOS:Programs/CLine", "SYS:Programs/CLine", "SYS:Tools/CLine", NULL };
    const char *cmd = "NewShell \"CON:0/20/700/350/Shell/CLOSE\"";
    int i, res = 2;
    BPTR dl, nin, nout;
    for (i = 0; cand[i]; i++) { BPTR l = Lock((CONST_STRPTR)cand[i], SHARED_LOCK); if (l) { UnLock(l); cmd = cand[i]; res = 1; break; } }
    dl = Lock((CONST_STRPTR)dir, SHARED_LOCK);
    if (!dl) return 0;
    nin = Open((CONST_STRPTR)"NIL:", MODE_OLDFILE); nout = Open((CONST_STRPTR)"NIL:", MODE_NEWFILE);
    if (SystemTags((CONST_STRPTR)cmd, SYS_Asynch, TRUE, SYS_Input, (IPTR)nin, SYS_Output, (IPTR)nout,
                   NP_CurrentDir, (IPTR)dl, NP_StackSize, 65536, TAG_DONE) == -1) {
        UnLock(dl); if (nin) Close(nin); if (nout) Close(nout); return 0;
    }
    return res;
}

int Fs_SystemMode(void)
{
    char b[16];
    if (GetVar((STRPTR)"SanpOS/mode", (STRPTR)b, sizeof b, GVF_GLOBAL_ONLY) < 0) return -1;
    return strncmp(b, "dark", 4) == 0 ? 1 : 0;
}


/* ------------------------------------------------------------------ helpers for archives and shortcuts */
int Fs_Run(const char *cmd, const char *dir)
{
    BPTR dl = 0, nin, nout; LONG rc;
    if (dir && *dir) { dl = Lock((CONST_STRPTR)dir, SHARED_LOCK); if (!dl) return -1; }
    nin = Open((CONST_STRPTR)"NIL:", MODE_OLDFILE); nout = Open((CONST_STRPTR)"NIL:", MODE_NEWFILE);
    if (dl) rc = SystemTags((CONST_STRPTR)cmd, SYS_Input, (IPTR)nin, SYS_Output, (IPTR)nout, NP_CurrentDir, (IPTR)dl, NP_StackSize, 131072, TAG_DONE);
    else    rc = SystemTags((CONST_STRPTR)cmd, SYS_Input, (IPTR)nin, SYS_Output, (IPTR)nout, NP_StackSize, 131072, TAG_DONE);
    if (rc == -1 && dl) UnLock(dl);                      /* the new process only owns the drawer lock if it started */
    if (nin) Close(nin);
    if (nout) Close(nout);
    return (int)rc;
}

int Fs_FindTool(const char *name, char *out, int size)
{
    static const char *pre[] = { "C:", "SYS:C/", "SYS:Tools/", "SYS:Utilities/", "SYS:Utilities/Archivers/", "SYS:Tools/Archivers/",
                                 "SYS:Programs/", "SanpOS:Programs/", "SYS:Extras/Utilities/", NULL };
    int i;
    for (i = 0; pre[i]; i++) {
        char p[300];
        snprintf(p, sizeof p, "%s%s", pre[i], name);
        if (Fs_Exists(p) && !Fs_IsDir(p)) { strncpy(out, p, (size_t)size - 1); out[size - 1] = 0; return 1; }
    }
    return 0;
}

void Fs_SetExec(const char *path)
{
    struct FileInfoBlock *fib = (struct FileInfoBlock *)AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock((CONST_STRPTR)path, SHARED_LOCK);
    if (fib && l && Examine(l, fib)) {
        ULONG prot = fib->fib_Protection & ~FIBF_EXECUTE;       /* AROS: the bit set means "may not execute" */
        UnLock(l); l = 0;
        SetProtection((CONST_STRPTR)path, prot);
    }
    if (l) UnLock(l);
    if (fib) FreeDosObject(DOS_FIB, fib);
}
