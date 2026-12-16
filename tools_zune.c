/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* tools_zune.c - the three tool windows of Directory Surfer, plain Zune (MUI) windows with ordinary layouts (no tab gadgets):
     Batch rename        rename the selected items by a rule, with a live list of old -> new
     Size and checksums  MD5 / SHA-256 / CRC-32 of a file, or where the space goes inside a drawer
     Open with           choose a program for a file, and optionally remember it for that ending
   Like the other Zune windows they live in the main task: the main loop waits on TZ_Mask() and calls TZ_Handle(). */
#include <exec/types.h>
#include <libraries/mui.h>
#include <libraries/asl.h>
#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <proto/utility.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <strings.h>
#include "fsys.h"
#include "gfx.h"
#include "ui.h"
#include "hash.h"

static IPTR xget(Object *o, ULONG a) { IPTR v = 0; GetAttr(a, o, &v); return v; }
static Object *Lbl(const char *s) { return MUI_MakeObject(MUIO_Label, (IPTR)s, 0); }
static Object *Str(const char *txt, int maxlen, const char *hint)
{
    return StringObject, StringFrame, MUIA_String_MaxLen, maxlen, MUIA_String_Contents, (IPTR)txt, MUIA_CycleChain, 1, MUIA_ShortHelp, (IPTR)hint, End;
}
static const char *SVal(Object *o) { const char *s = (const char *)xget(o, MUIA_String_Contents); return s ? s : ""; }
static Object *TextL(const char *s) { return TextObject, MUIA_Text_PreParse, (IPTR)"\033l", MUIA_Text_Contents, (IPTR)s, End; }
static void NiceSize(unsigned long long b, char *o, size_t n)
{
    if (b < 1024) snprintf(o, n, "%llu bytes", b);
    else if (b < 1024ULL * 1024) snprintf(o, n, "%.1f KB", b / 1024.0);
    else if (b < 1024ULL * 1024 * 1024) snprintf(o, n, "%.1f MB", b / 1048576.0);
    else snprintf(o, n, "%.2f GB", b / 1073741824.0);
}

/* =========================================================================================== Batch rename */
enum { B_OK = 1, B_CANCEL, B_CHANGED };
enum { M_FIND, M_NUMBER, M_FIX, M_CASE, M_EXT, NMODE };
static const char *const modeEnt[NMODE + 1] = { "Find and replace", "Number them", "Add before / after the name", "Change letter case", "Change the ending", NULL };
static const char *const caseEnt[4] = { "all small letters", "ALL CAPITAL LETTERS", "Each Word Capitalised", NULL };
static Object *bApp, *bWin, *bMode, *bCase, *bLeft, *bRight, *bNum, *bDig, *bList, *bHint, *bOK;
static Object *bCancelObj;
static Object *bLbL, *bLbR, *bLbN, *bLbD, *bLbC;
static char bDir[600]; static int bCount; static char (*bOld)[108]; static char (*bNew)[108];
static char *bText; static ULONG bMask;

static void SplitExt(const char *n, char *base, size_t bsz, char *ext, size_t esz)
{
    const char *d = strrchr(n, '.');
    if (!d || d == n || !d[1] || strlen(d) > 8) { snprintf(base, bsz, "%s", n); ext[0] = 0; }
    else { snprintf(base, bsz, "%.*s", (int)(d - n), n); snprintf(ext, esz, "%s", d); }
}
static void ReplaceAll(const char *s, const char *f, const char *r, char *o, size_t osz)
{
    size_t fl = strlen(f), n = 0; o[0] = 0;
    if (!fl) { snprintf(o, osz, "%s", s); return; }
    while (*s && n + 1 < osz) {
        if (!strncasecmp(s, f, fl)) { size_t rl = strlen(r); if (n + rl >= osz) break; memcpy(o + n, r, rl); n += rl; s += fl; }
        else o[n++] = *s++;
    }
    o[n] = 0;
}
static void MakeNames(void)                                  /* new names from the rule and the fields */
{
    int mode = (int)xget(bMode, MUIA_Cycle_Active), i, cs = (int)xget(bCase, MUIA_Cycle_Active);
    const char *L = SVal(bLeft), *R = SVal(bRight); int start = atoi(SVal(bNum)), dig = atoi(SVal(bDig));
    if (dig < 1) dig = 1; if (dig > 8) dig = 8;
    for (i = 0; i < bCount; i++) {
        char base[108], ext[16], t[300]; SplitExt(bOld[i], base, sizeof base, ext, sizeof ext);
        switch (mode) {
        case M_FIND: ReplaceAll(bOld[i], L, R, t, sizeof t); break;
        case M_NUMBER: snprintf(t, sizeof t, "%s %0*d%s", L[0] ? L : base, dig, start + i, ext); break;
        case M_FIX: snprintf(t, sizeof t, "%s%s%s%s", L, base, R, ext); break;
        case M_CASE: {
            int k, up = 1; snprintf(t, sizeof t, "%s", base);
            for (k = 0; t[k]; k++) {
                if (cs == 0) t[k] = (char)tolower((unsigned char)t[k]);
                else if (cs == 1) t[k] = (char)toupper((unsigned char)t[k]);
                else { t[k] = up ? (char)toupper((unsigned char)t[k]) : (char)tolower((unsigned char)t[k]); }
                up = (t[k] == ' ' || t[k] == '_' || t[k] == '-' || t[k] == '.');
            }
            strncat(t, ext, sizeof t - strlen(t) - 1); break; }
        default: { const char *e = L; while (*e == '.') e++; snprintf(t, sizeof t, "%s%s%s", base, e[0] ? "." : "", e); break; }
        }
        snprintf(bNew[i], sizeof bNew[i], "%.100s", t);
    }
}
static void BClose(void)
{
    if (!bApp) return;
    set(bWin, MUIA_Window_Open, FALSE); MUI_DisposeObject(bApp);
    bApp = bWin = NULL; bMask = 0; free(bOld); free(bNew); free(bText); bOld = bNew = NULL; bText = NULL;
}
static void BRefresh(void)
{
    int mode = (int)xget(bMode, MUIA_Cycle_Active), i, changed = 0, bad = 0; size_t n = 0, cap = (size_t)bCount * 230 + 16; char *nt;
    static char hint[200];
    if (!bApp) return;
    set(bLbL, MUIA_ShowMe, mode != M_CASE); set(bLeft, MUIA_ShowMe, mode != M_CASE);
    set(bLbR, MUIA_ShowMe, mode == M_FIND || mode == M_FIX); set(bRight, MUIA_ShowMe, mode == M_FIND || mode == M_FIX);
    set(bLbN, MUIA_ShowMe, mode == M_NUMBER); set(bNum, MUIA_ShowMe, mode == M_NUMBER);
    set(bLbD, MUIA_ShowMe, mode == M_NUMBER); set(bDig, MUIA_ShowMe, mode == M_NUMBER);
    set(bLbC, MUIA_ShowMe, mode == M_CASE); set(bCase, MUIA_ShowMe, mode == M_CASE);
    MakeNames();
    nt = (char *)malloc(cap); if (!nt) return; nt[0] = 0;
    for (i = 0; i < bCount; i++) {
        int j, same = !strcmp(bOld[i], bNew[i]); if (!same) changed++;
        if (!bNew[i][0] || strpbrk(bNew[i], "/:")) bad = 1;
        for (j = i + 1; j < bCount; j++) if (!strcasecmp(bNew[i], bNew[j])) bad = 1;
        n += (size_t)snprintf(nt + n, cap - n, "%s%s  ->  %s\n", same ? "" : "\033b", bOld[i], bNew[i]);
        if (n + 240 > cap) break;
    }
    set(bList, MUIA_Floattext_Text, (IPTR)nt); free(bText); bText = nt;
    if (bad) snprintf(hint, sizeof hint, "Two items would get the same name, or a name is empty or has / or : in it.");
    else if (!changed) snprintf(hint, sizeof hint, "Nothing would change yet.");
    else snprintf(hint, sizeof hint, "%d of %d items will be renamed. You can undo it with Ctrl+Z.", changed, bCount);
    set(bHint, MUIA_Text_Contents, (IPTR)hint);
    set(bOK, MUIA_Disabled, (bad || !changed) ? TRUE : FALSE);
}
static void BOpen(const UIBatchInfo *info)
{
    Object *grp; int i;
    BClose();
    bCount = info->count; if (bCount < 1) return;
    snprintf(bDir, sizeof bDir, "%s", info->dir);
    bOld = (char (*)[108])calloc((size_t)bCount, 108); bNew = (char (*)[108])calloc((size_t)bCount, 108);
    if (!bOld || !bNew) { BClose(); return; }
    for (i = 0; i < bCount; i++) snprintf(bOld[i], 108, "%s", info->names[i]);
    bMode = CycleObject, MUIA_Cycle_Entries, (IPTR)modeEnt, MUIA_CycleChain, 1, End;
    bCase = CycleObject, MUIA_Cycle_Entries, (IPTR)caseEnt, MUIA_CycleChain, 1, End;
    bLeft = Str("", 100, "Text to find, or the name to put in front, depending on the rule"); bRight = Str("", 100, "What to put instead, or after the name");
    bNum = Str("1", 8, "The first number"); bDig = Str("2", 2, "How many digits the number has (2 gives 01, 02, ...)");
    bLbL = Lbl("Text"); bLbR = Lbl("Replace with"); bLbN = Lbl("Start at"); bLbD = Lbl("Digits"); bLbC = Lbl("Make it");
    bList = FloattextObject, MUIA_Floattext_Text, (IPTR)"", End;
    bHint = TextL(""); bOK = SimpleButton("Rename"); bCancelObj = SimpleButton("Cancel");
    grp = ColGroup(2), Child, Lbl("Rule"), Child, bMode, Child, bLbL, Child, bLeft, Child, bLbR, Child, bRight,
        Child, bLbN, Child, bNum, Child, bLbD, Child, bDig, Child, bLbC, Child, bCase, End;
    bApp = ApplicationObject,
        MUIA_Application_Title, (IPTR)"Directory Surfer Batch rename", MUIA_Application_Version, (IPTR)"$VER: DirectorySurferBatch 1.0",
        MUIA_Application_Description, (IPTR)"Rename many items", MUIA_Application_Copyright, (IPTR)"SanpOS",
        SubWindow, bWin = WindowObject,
            MUIA_Window_Title, (IPTR)"Batch rename", MUIA_Window_NoMenus, TRUE,
            MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered, MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered,
            WindowContents, VGroup,
                Child, grp,
                Child, VSpace(4),
                Child, ListviewObject, MUIA_Listview_Input, FALSE, MUIA_Listview_List, bList, End,
                Child, bHint,
                Child, HGroup, Child, HSpace(0), Child, bCancelObj, Child, bOK, End,
            End,
        End,
    End;
    if (!bApp) { bWin = NULL; BClose(); return; }
    DoMethod(bWin, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (IPTR)bApp, 2, MUIM_Application_ReturnID, B_CANCEL);
    DoMethod(bOK, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)bApp, 2, MUIM_Application_ReturnID, B_OK);
    DoMethod(bCancelObj, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)bApp, 2, MUIM_Application_ReturnID, B_CANCEL);
    DoMethod(bMode, MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime, (IPTR)bApp, 2, MUIM_Application_ReturnID, B_CHANGED);
    DoMethod(bCase, MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime, (IPTR)bApp, 2, MUIM_Application_ReturnID, B_CHANGED);
    DoMethod(bLeft, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (IPTR)bApp, 2, MUIM_Application_ReturnID, B_CHANGED);
    DoMethod(bRight, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (IPTR)bApp, 2, MUIM_Application_ReturnID, B_CHANGED);
    DoMethod(bNum, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (IPTR)bApp, 2, MUIM_Application_ReturnID, B_CHANGED);
    DoMethod(bDig, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (IPTR)bApp, 2, MUIM_Application_ReturnID, B_CHANGED);
    BRefresh();
    set(bWin, MUIA_Window_Open, TRUE);
    if (!xget(bWin, MUIA_Window_Open)) { BClose(); return; }
    DoMethod(bApp, MUIM_Application_NewInput, (IPTR)&bMask);
}
static void BHandle(void)
{
    ULONG s = 0; LONG id;
    while (bApp && (id = (LONG)DoMethod(bApp, MUIM_Application_NewInput, (IPTR)&s)) != 0) {
        if (id == (LONG)MUIV_Application_ReturnID_Quit || id == B_CANCEL) { BClose(); return; }
        if (id == B_CHANGED) BRefresh();
        if (id == B_OK && !xget(bOK, MUIA_Disabled)) {
            const char **nn = (const char **)calloc((size_t)bCount + 1, sizeof(char *)); int i, r;
            if (nn) {
                for (i = 0; i < bCount; i++) nn[i] = bNew[i];
                set(bWin, MUIA_Window_Sleep, TRUE);
                r = UI_BatchRun(nn); free(nn);
                set(bWin, MUIA_Window_Sleep, FALSE);
                if (r < 0) { set(bHint, MUIA_Text_Contents, (IPTR)"A name is already taken in this drawer. Nothing was renamed."); }
                else { BClose(); return; }
            }
        }
    }
    if (bApp) bMask = s;
}

/* =========================================================================================== Size and checksums */
enum { U_CLOSE = 1, U_CALC, U_CHANGED, U_STOP };
static Object *uApp, *uWin, *uMd5, *uSha, *uCrc, *uCmp, *uVerdict, *uCalc, *uTitle, *uSize;
static char uPath[600], uTitleBuf[140], uSizeBuf[160], uVerdictBuf[160]; static int uIsDir; static ULONG uMask;
static char uH[3][72]; static int uHave;
typedef struct { char name[108]; unsigned long long size; int dir; } Part;
static Part *uParts; static int uNParts;
static unsigned long long uTotal, uFiles, uDirs;

static unsigned long long WalkSize(const char *dir, int depth, unsigned long long *files, unsigned long long *dirs)
{
    FEntry *l; int n, i; unsigned long long tot = 0;
    if (depth > 24 || !Fs_List(dir, &l, &n)) return 0;
    for (i = 0; i < n; i++) {
        if (l[i].dir) { char p[700]; Fs_Join(p, sizeof p, dir, l[i].name); (*dirs)++; tot += WalkSize(p, depth + 1, files, dirs); }
        else { tot += l[i].size; (*files)++; }
    }
    free(l); return tot;
}
static int PartCmp(const void *a, const void *b) { const Part *x = (const Part *)a, *y = (const Part *)b; return x->size < y->size ? 1 : x->size > y->size ? -1 : 0; }
static void UClose(void)
{
    if (!uApp) return;
    set(uWin, MUIA_Window_Open, FALSE); MUI_DisposeObject(uApp); uApp = uWin = NULL; uMask = 0; free(uParts); uParts = NULL; uNParts = 0;
}
static void UVerdict(void)
{
    const char *c = SVal(uCmp); char t[80]; int i, n = 0, k;
    if (!uApp || uIsDir) return;
    for (i = 0; c[i] && n < 70; i++) if (isxdigit((unsigned char)c[i])) t[n++] = (char)tolower((unsigned char)c[i]);
    t[n] = 0;
    if (!n) uVerdictBuf[0] = 0;
    else if (!uHave) snprintf(uVerdictBuf, sizeof uVerdictBuf, "Press Calculate first.");
    else {
        const char *nm[3] = { "MD5", "SHA-256", "CRC-32" }; int hit = -1;
        for (k = 0; k < 3; k++) if (!strcmp(t, uH[k])) hit = k;
        if (hit >= 0) snprintf(uVerdictBuf, sizeof uVerdictBuf, "It matches: this file's %s is the same.", nm[hit]);
        else snprintf(uVerdictBuf, sizeof uVerdictBuf, "It does NOT match. The file is different from the one the number came from.");
    }
    set(uVerdict, MUIA_Text_Contents, (IPTR)uVerdictBuf);
}
static int UProg(unsigned long long d, unsigned long long t) { (void)d; (void)t; return 1; }
static void UCalc(void)
{
    int k; static const int al[3] = { HA_MD5, HA_SHA256, HA_CRC32 }; Object *o[3];
    o[0] = uMd5; o[1] = uSha; o[2] = uCrc;
    set(uWin, MUIA_Window_Sleep, TRUE); G_Busy(1);
    uHave = 1;
    for (k = 0; k < 3; k++) {
        if (!Hash_File(uPath, al[k], uH[k], sizeof uH[k], UProg)) { snprintf(uH[k], sizeof uH[k], "(can't be read)"); uHave = 0; }
        set(o[k], MUIA_String_Contents, (IPTR)uH[k]);
    }
    G_Busy(0); set(uWin, MUIA_Window_Sleep, FALSE);
    UVerdict();
}
static void UOpen(const char *path, int isDir)
{
    Object *body, *close; char sz[40];
    UClose();
    snprintf(uPath, sizeof uPath, "%s", path); uIsDir = isDir; uHave = 0; memset(uH, 0, sizeof uH);
    snprintf(uTitleBuf, sizeof uTitleBuf, "%s", Fs_FilePart(path));
    if (!isDir) {
        FEntry *l; int n, i; char dir[600]; unsigned long long size = 0;
        snprintf(dir, sizeof dir, "%s", path); Fs_Parent(dir);
        if (Fs_List(dir, &l, &n)) { for (i = 0; i < n; i++) if (!strcmp(l[i].name, Fs_FilePart(path))) size = l[i].size; free(l); }
        NiceSize(size, sz, sizeof sz); snprintf(uSizeBuf, sizeof uSizeBuf, "%s  (%llu bytes)", sz, size);
        uTitle = TextObject, MUIA_Font, MUIV_Font_Big, MUIA_Text_PreParse, (IPTR)"\033l\033b", MUIA_Text_Contents, (IPTR)uTitleBuf, End;
        uSize = TextL(uSizeBuf);
        uMd5 = Str("", 40, "MD5"); uSha = Str("", 72, "SHA-256"); uCrc = Str("", 10, "CRC-32");
        uCmp = Str("", 72, "Paste the checksum the download page gave you"); uVerdict = TextL(""); uCalc = SimpleButton("Calculate");
        set(uMd5, MUIA_String_Contents, (IPTR)""); 
        body = VGroup, Child, uTitle, Child, uSize, Child, VSpace(4),
            Child, ColGroup(2), Child, Lbl("MD5"), Child, uMd5, Child, Lbl("SHA-256"), Child, uSha, Child, Lbl("CRC-32"), Child, uCrc, Child, Lbl("Compare with"), Child, uCmp, End,
            Child, uVerdict, Child, HGroup, Child, HSpace(0), Child, uCalc, End, End;
    } else {
        int i, shown; Object *rows; FEntry *l; int n; char p[700];
        G_Busy(1);
        uTotal = uFiles = uDirs = 0;
        if (Fs_List(path, &l, &n)) {
            uParts = (Part *)calloc((size_t)n + 1, sizeof(Part)); uNParts = 0;
            for (i = 0; i < n && uParts; i++) {
                Part *q = &uParts[uNParts++]; snprintf(q->name, sizeof q->name, "%s", l[i].name); q->dir = l[i].dir;
                if (l[i].dir) { Fs_Join(p, sizeof p, path, l[i].name); uDirs++; q->size = WalkSize(p, 1, &uFiles, &uDirs); }
                else { q->size = l[i].size; uFiles++; }
                uTotal += q->size;
            }
            free(l);
        }
        G_Busy(0);
        if (uParts) qsort(uParts, (size_t)uNParts, sizeof(Part), PartCmp);
        NiceSize(uTotal, sz, sizeof sz);
        snprintf(uSizeBuf, sizeof uSizeBuf, "%s in %llu file%s and %llu drawer%s", sz, uFiles, uFiles == 1 ? "" : "s", uDirs, uDirs == 1 ? "" : "s");
        uTitle = TextObject, MUIA_Font, MUIV_Font_Big, MUIA_Text_PreParse, (IPTR)"\033l\033b", MUIA_Text_Contents, (IPTR)uTitleBuf, End;
        uSize = TextL(uSizeBuf);
        rows = ColGroup(3), End;
        shown = uNParts < 14 ? uNParts : 14;
        for (i = 0; i < shown; i++) {
            static char lbl[14][140], sb[14][40]; int pc = uTotal ? (int)((uParts[i].size * 100ULL) / uTotal) : 0;
            snprintf(lbl[i], sizeof lbl[i], "%s%s", uParts[i].name, uParts[i].dir ? " /" : ""); NiceSize(uParts[i].size, sb[i], sizeof sb[i]);
            DoMethod(rows, OM_ADDMEMBER, (IPTR)TextL(lbl[i]));
            DoMethod(rows, OM_ADDMEMBER, (IPTR)(GaugeObject, GaugeFrame, MUIA_Gauge_Horiz, TRUE, MUIA_Gauge_Max, 100, MUIA_Gauge_Current, pc, MUIA_FixWidth, 160, End));
            DoMethod(rows, OM_ADDMEMBER, (IPTR)TextL(sb[i]));
        }
        body = VGroup, Child, uTitle, Child, uSize, Child, VSpace(4), Child, rows, End;
        if (uNParts > shown) { static char more[60]; snprintf(more, sizeof more, "... and %d smaller items", uNParts - shown); DoMethod(body, OM_ADDMEMBER, (IPTR)TextL(more)); }
    }
    close = SimpleButton("Close");
    uApp = ApplicationObject,
        MUIA_Application_Title, (IPTR)"Directory Surfer Size and checksums", MUIA_Application_Version, (IPTR)"$VER: DirectorySurferUsage 1.0",
        MUIA_Application_Description, (IPTR)"Size and checksums", MUIA_Application_Copyright, (IPTR)"SanpOS",
        SubWindow, uWin = WindowObject,
            MUIA_Window_Title, (IPTR)(isDir ? "Where the space goes" : "Size and checksums"), MUIA_Window_NoMenus, TRUE,
            MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered, MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered,
            WindowContents, VGroup, Child, body, Child, VSpace(6), Child, HGroup, Child, HSpace(0), Child, close, End, End,
        End,
    End;
    if (!uApp) { uWin = NULL; return; }
    DoMethod(uWin, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (IPTR)uApp, 2, MUIM_Application_ReturnID, U_CLOSE);
    DoMethod(close, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)uApp, 2, MUIM_Application_ReturnID, U_CLOSE);
    if (!isDir) {
        DoMethod(uCalc, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)uApp, 2, MUIM_Application_ReturnID, U_CALC);
        DoMethod(uCmp, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (IPTR)uApp, 2, MUIM_Application_ReturnID, U_CHANGED);
    }
    set(uWin, MUIA_Window_Open, TRUE);
    if (!xget(uWin, MUIA_Window_Open)) { UClose(); return; }
    DoMethod(uApp, MUIM_Application_NewInput, (IPTR)&uMask);
}
static void UHandle(void)
{
    ULONG s = 0; LONG id;
    while (uApp && (id = (LONG)DoMethod(uApp, MUIM_Application_NewInput, (IPTR)&s)) != 0) {
        if (id == (LONG)MUIV_Application_ReturnID_Quit || id == U_CLOSE) { UClose(); return; }
        if (id == U_CALC) UCalc();
        if (id == U_CHANGED) UVerdict();
    }
    if (uApp) uMask = s;
}

/* =========================================================================================== Open with */
enum { O_CANCEL = 1, O_OPEN, O_FORGET, O_PICK };
#define MAXCAND 16
static Object *oApp, *oWin, *oList, *oPath, *oAlways, *oOpen, *oForget;
static char oFile[600], oExt[24], oSaved[200], oAlwaysLbl[80]; static ULONG oMask;
static char oNames[MAXCAND][80]; static char oPaths[MAXCAND][200]; static const char *oEnt[MAXCAND + 2]; static int oN;
static void OClose(void)
{
    if (!oApp) return;
    set(oWin, MUIA_Window_Open, FALSE); MUI_DisposeObject(oApp); oApp = oWin = NULL; oMask = 0;
}
static void OOpen(const char *path, const char *ext, const char *saved)
{
    Object *cancel, *pop; int k, cnt;
    OClose();
    snprintf(oFile, sizeof oFile, "%s", path); snprintf(oExt, sizeof oExt, "%s", ext ? ext : ""); snprintf(oSaved, sizeof oSaved, "%s", saved ? saved : "");
    oN = 0; cnt = UI_AppCount();
    for (k = 0; k < cnt && oN < MAXCAND; k++) {
        const char *p = UI_AppPath(k); if (!p || !p[0] || !Fs_Exists(p)) continue;
        snprintf(oNames[oN], sizeof oNames[oN], "%s", UI_AppName(k)); snprintf(oPaths[oN], sizeof oPaths[oN], "%s", p); oEnt[oN] = oNames[oN]; oN++;
    }
    oEnt[oN] = NULL;
    snprintf(oAlwaysLbl, sizeof oAlwaysLbl, oExt[0] ? "Always open .%s files with this program" : "Remember this program", oExt);
    oList = ListObject, InputListFrame, MUIA_List_SourceArray, (IPTR)oEnt, End;
    oPath = StringObject, StringFrame, MUIA_String_MaxLen, 190, MUIA_String_Contents, (IPTR)oSaved, MUIA_CycleChain, 1, End;
    pop = PopaslObject, MUIA_Popasl_Type, ASL_FileRequest, MUIA_Popstring_String, (IPTR)oPath, MUIA_Popstring_Button, (IPTR)PopButton(MUII_PopFile), End;
    oAlways = ImageObject, ImageButtonFrame, MUIA_Image_Spec, MUII_CheckMark, MUIA_Image_FreeVert, TRUE, MUIA_Selected, FALSE, MUIA_Background, MUII_ButtonBack, MUIA_ShowSelState, FALSE, MUIA_InputMode, MUIV_InputMode_Toggle, MUIA_CycleChain, 1, End; oOpen = SimpleButton("Open"); oForget = SimpleButton("Forget the saved program"); cancel = SimpleButton("Cancel");
    oApp = ApplicationObject,
        MUIA_Application_Title, (IPTR)"Directory Surfer Open with", MUIA_Application_Version, (IPTR)"$VER: DirectorySurferOpenWith 1.0",
        MUIA_Application_Description, (IPTR)"Open with", MUIA_Application_Copyright, (IPTR)"SanpOS",
        SubWindow, oWin = WindowObject,
            MUIA_Window_Title, (IPTR)"Open with", MUIA_Window_NoMenus, TRUE,
            MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered, MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered,
            WindowContents, VGroup,
                Child, TextObject, MUIA_Font, MUIV_Font_Big, MUIA_Text_PreParse, (IPTR)"\033l\033b", MUIA_Text_Contents, (IPTR)Fs_FilePart(oFile), End,
                Child, TextL("Choose a program, or pick one with the button on the right."),
                Child, ListviewObject, MUIA_Listview_List, oList, End,
                Child, HGroup, Child, Lbl("Program"), Child, pop, End,
                Child, HGroup, Child, oAlways, Child, TextL(oAlwaysLbl), Child, HSpace(0), End,
                Child, VSpace(4),
                Child, HGroup, Child, oForget, Child, HSpace(0), Child, cancel, Child, oOpen, End,
            End,
        End,
    End;
    if (!oApp) { oWin = NULL; return; }
    if (!oSaved[0]) set(oForget, MUIA_Disabled, TRUE);
    if (!oExt[0]) set(oAlways, MUIA_Disabled, TRUE);
    DoMethod(oWin, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (IPTR)oApp, 2, MUIM_Application_ReturnID, O_CANCEL);
    DoMethod(cancel, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)oApp, 2, MUIM_Application_ReturnID, O_CANCEL);
    DoMethod(oOpen, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)oApp, 2, MUIM_Application_ReturnID, O_OPEN);
    DoMethod(oForget, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)oApp, 2, MUIM_Application_ReturnID, O_FORGET);
    DoMethod(oList, MUIM_Notify, MUIA_List_Active, MUIV_EveryTime, (IPTR)oApp, 2, MUIM_Application_ReturnID, O_PICK);
    DoMethod(oList, MUIM_Notify, MUIA_Listview_DoubleClick, TRUE, (IPTR)oApp, 2, MUIM_Application_ReturnID, O_OPEN);
    set(oWin, MUIA_Window_Open, TRUE);
    if (!xget(oWin, MUIA_Window_Open)) { OClose(); return; }
    DoMethod(oApp, MUIM_Application_NewInput, (IPTR)&oMask);
}
static void OHandle(void)
{
    ULONG s = 0; LONG id;
    while (oApp && (id = (LONG)DoMethod(oApp, MUIM_Application_NewInput, (IPTR)&s)) != 0) {
        if (id == (LONG)MUIV_Application_ReturnID_Quit || id == O_CANCEL) { OClose(); return; }
        if (id == O_PICK) { int a = (int)xget(oList, MUIA_List_Active); if (a >= 0 && a < oN) set(oPath, MUIA_String_Contents, (IPTR)oPaths[a]); }
        if (id == O_FORGET) { char f[600]; snprintf(f, sizeof f, "%s", oFile); OClose(); UI_OpenWithRun(f, "", 1); return; }
        if (id == O_OPEN) {
            char prog[220], f[600]; int always = xget(oAlways, MUIA_Selected) ? 1 : 0;
            snprintf(prog, sizeof prog, "%s", SVal(oPath));
            if (!prog[0]) { int a = (int)xget(oList, MUIA_List_Active); if (a >= 0 && a < oN) snprintf(prog, sizeof prog, "%s", oPaths[a]); }
            if (!prog[0]) continue;
            snprintf(f, sizeof f, "%s", oFile); OClose(); UI_OpenWithRun(f, prog, always); return;
        }
    }
    if (oApp) oMask = s;
}

/* =========================================================================================== common entry points */
void TZ_BatchOpen(const UIBatchInfo *i) { BOpen(i); }
void TZ_UsageOpen(const char *p, int d) { UOpen(p, d); }
void TZ_OpenWithOpen(const char *p, const char *e, const char *s) { OOpen(p, e, s); }
ULONG TZ_Mask(void) { return (bApp ? bMask : 0) | (uApp ? uMask : 0) | (oApp ? oMask : 0); }
void TZ_Handle(void) { if (bApp) BHandle(); if (uApp) UHandle(); if (oApp) OHandle(); }
void TZ_Dispose(void) { BClose(); UClose(); OClose(); }
