/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* ui.c - Directory Surfer: a Windows 11 Explorer style file manager, native AROS (portable core) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <math.h>
#include "gfx.h"
#include "fsys.h"
#include "ui.h"
#include "cats.h"
#include "arc.h"
#include "hash.h"
#include "imgdec.h"
#include "wb_icon.h"
#include "builtin_drawer.h"     /* the SanpOS default drawer icon, built in */
#include "builtin_tag.h"        /* the SanpOS .info (tag) icon, built in */

void (*UI_RedrawHook)(void);
int (*UI_ExtDropHook)(char **paths, int n);

/* ------------------------------------------------------------------ theme */
typedef struct { u32 bg, panel, text, text2, accent, accentText, hover, sel, selHover, line, field, fieldLine, folder, folder2, shadowA; } Theme;
static const Theme LIGHT = { RGB(243,243,243), RGB(255,255,255), RGB(27,27,27), RGB(96,96,96), RGB(0,103,192), RGB(255,255,255),
                             RGB(232,232,232), RGB(204,228,247), RGB(190,220,244), RGB(229,229,229), RGB(251,251,251), RGB(219,219,219),
                             RGB(255,203,74), RGB(228,163,38), 40 };
static const Theme DARK  = { RGB(32,32,32), RGB(39,39,39), RGB(255,255,255), RGB(172,172,172), RGB(96,205,255), RGB(0,0,0),
                             RGB(58,58,58), RGB(54,66,78), RGB(62,78,92), RGB(58,58,58), RGB(45,45,45), RGB(70,70,70),
                             RGB(255,203,74), RGB(214,152,32), 110 };
static Theme CUR;
static const Theme *T = &CUR;
static int fontIdx = 1;      /* 0 = theme default, 1.. = swatch */
#define NSW 9
static const u32 SW[NSW] = { 0, RGB(79,172,254), RGB(30,110,255), RGB(0,196,218), RGB(60,190,110), RGB(255,150,50), RGB(240,100,170), RGB(165,115,240), RGB(235,75,75) };
static const char *SWN[NSW] = { "Default", "Light blue", "SanpOS blue", "Cyan", "Green", "Orange", "Pink", "Purple", "Red" };
static int dark;
/* shadows: light mode has none, dark mode a soft, lighter one */
static void UI_Shadow(int x, int y, int w, int h, int r, int spread, int alpha)
{
    if (!dark) return;
    G_Shadow(x, y, w, h, r, spread, alpha * 5 / 11);
}
#define G_Shadow UI_Shadow
static int lastSys = -1;

/* ------------------------------------------------------------------ state */
#define MAXHIST 40
#define MAXVOL 24
#define MAXCLIP 512
#define SBW 220          /* sidebar width */
#define NAVH 52          /* back/forward/address/search row */
#define CMDH 46          /* command bar */
#define STATH 30
#define SCH 72           /* classic mode: shortcut bar under the command bar */
static int classic;       /* Classic mode: shortcuts in a top bar instead of the sidebar (layout only, colours untouched) */
#define ISZ (classic ? 72 : 56)
#define TXY (classic ? 92 : 74)
#define HDRH 34

typedef struct { int x, y, w, h; } Rect;
static int inR(const Rect *r, int x, int y) { return x >= r->x && y >= r->y && x < r->x + r->w && y < r->y + r->h; }

static int W, H, fh;
static char cwd[512];                  /* "" = Computer */
static char hist[MAXHIST][512]; static int nhist, hpos;
static FEntry *ents; static int nents;
static int *vis; static int nvis;       /* indexes of visible (filtered, sorted) entries */
static char *selF; static int nsel;     /* selection flags per entry */
static int anchor = -1, focus = -1;     /* positions in vis[] */
static int scroll, scrollMax;
static int sortKey, sortDesc;           /* 0 name 1 date 2 type 3 size */
static int viewIcons, showInfo;
static FVol vols[MAXVOL]; static int nvols;
static char filter[128];
static char status[200];
static int dirty = 1, quit, tickN;
static char title[600];

typedef struct { int on, kind; char buf[300]; int len, cur, selAll; int entry; } Edit;     /* kind 0 address 1 search 2 rename */
static Edit ed;

static char *clipPaths[MAXCLIP]; static int nclip, clipCut;

/* hover / press state */
static int mx = -1, my = -1, hoverBtn = -1, hoverRow = -1, hoverSide = -1;
static int dragSB, dragOff;
/* drag & drop: dropKind 1 = folder in the list, 2 = place in the sidebar, 3 = My Workspace tile, 4 = Workbench tile (shortcut) */
static int dragPress, dragging, dragX0, dragY0, collapseRow = -1, dropKind, dropIdx = -1;
static char wsPath[512], deskPath[512];
static Rect rDock, rTileWs, rTileDesk, rProg; static int progHover;
#define DOCKH 108
#define PROGH 62
static int startEnt;
/* SETTINGS_V1 */
#define NGRP 5
static const struct { const char *label, *exts; } GRP[NGRP] = {
    { "Text files", "txt md log ini c h" }, { "Rich text documents", "rtf" }, { "Pictures", "png jpg jpeg gif bmp" },
    { "Videos", "mp4 mkv avi webm mov" }, { "Music", "mp3 wav ogg flac" } };
static const char *APPS[][2] = { { "Quillwork", "SYS:Tools/Quillwork" }, { "SanpPad (Editor)", "SYS:Tools/Editor" }, { "SanpNote", "SYS:Utilities/SanpNote" }, { "SanpOS Media Player", "SYS:Utilities/SanpOSMediaPlayer" },
                                 { "MultiView", "SYS:Utilities/MultiView" }, { "Directory Surfer", "SYS:Tools/DirectorySurfer" } };
#define NAPPS 6
static void SpSave(void);
static char grpProg[NGRP][160];
static int showRam = 1, defBrowser;
static int showSys = 0;                    /* show the important system drawers and .orig files */
/* ---- v22 state: tabs, results (search / recent / duplicates / tags), preview, undo, tags ---- */
#define MAXTABS 8
#define TABH 36
typedef struct { char cwd[512]; char (*hist)[512]; int nhist, hpos, scroll; } Tab;
static Tab tabs[MAXTABS]; static int ntabs = 1, curTab, hoverTab = -1, hoverTabX = -1, tabMenuIdx = -1;
static int viewMode;                       /* 0 = a drawer, 1 = results (search, recent files, duplicates, tagged items) */
static int resKeepOrder;                   /* results keep the order they were built in (duplicates are grouped) */
static char resTitle[200];
#define TAGN 6
static const u32 TAGCOL[TAGN + 1] = { 0, RGB(235,70,70), RGB(245,150,50), RGB(240,200,40), RGB(70,190,100), RGB(60,140,245), RGB(160,100,230) };
static const char *const TAGLBL[TAGN + 1] = { "No tag", "Red", "Orange", "Yellow", "Green", "Blue", "Purple" };
static int delPerm;                        /* the erase dialog is for a permanent erase */
enum { U_RENAME = 1, U_MOVE, U_COPY, U_TRASH, U_MKDIR };
typedef struct { int type, grp; char *a, *b; } UEnt;
static UEnt *und; static int nund, capund, undGrp; static char undLabel[64][64];
static struct { int on, kind, nlines, scroll, iw, ih, pos; char path[560], name[108], meta[220]; char (*ln)[140]; unsigned char *rgb; FEntry fe; } pv;
/* forward declarations of the v22 functions */
static int  IsArcPath(const char *p);
static int  InArc(void);
static void Reload(void);
static void UBegin(const char *label);
static void UPush(int type, const char *a, const char *b);
static int  TrashMove(const char *path, char *out, int osz);
static int  InTrash(const char *p);
static void RecentAdd(const char *path);
static int  ArcCopyOut(const char *vpath, const char *destDir);
static int  ArcTemp(const char *vpath, char *out, int osz);
static void OpenFile(const char *p, const char *name, int track);
static void ResPrune(void);
static void PvClose(void);
static void TabsClear(void);
static void ResolvePaths(void)
{
    char v[512];
    wsPath[0] = deskPath[0] = 0;
    if (Fs_GetVar("SanpOS/Workspace", v, sizeof v) && Fs_IsDir(v)) strcpy(wsPath, v);
    else if (Fs_IsDir("SYS:My Workspace")) strcpy(wsPath, "SYS:My Workspace");
    else if (Fs_IsDir("SYS:Desktop/My Workspace")) strcpy(wsPath, "SYS:Desktop/My Workspace");
    else { strcpy(wsPath, "SYS:My Workspace"); Fs_MkDir(wsPath); }
    if (Fs_GetVar("SanpOS/Desktop", v, sizeof v) && Fs_IsDir(v)) strcpy(deskPath, v);
    else { strcpy(deskPath, wsPath); Fs_Parent(deskPath); }       /* the Desktop is where the My Workspace drawer lives */
}
static int lmb, marq, pressXc, pressYc, pressQual, curXc, curYc;     /* rubber-band selection (content coordinates) */
static char *baseSel;
static unsigned long lastClickMs; static int lastClickRow = -1;

/* menu and dialog overlays */
typedef struct { const char *label; int id; int enabled; int sep; int checked; } MItem;
static struct { int on, x, y, w, h, n, hover, tx; MItem it[24]; } menu;
#define MROW 36          /* glass menu geometry (same as the Workbench right-click menu) */
#define MSEP 13
#define MPADY 12
#define MPADX 22
static struct { int on, kind; char l1[300], l2[300], l3[300], l4[300]; int hover, canEdit; char path[560]; } dlg;
static struct { int on, closing, hover; unsigned long t0, tc; int done[4]; char msg[160]; char name[108], path[512], size[40]; } lc;     /* the launch card of the start file */
static unsigned long busyUntil;
static void BusyFor(unsigned long ms) { G_Busy(1); busyUntil = Fs_Ms() + ms; if (!busyUntil) busyUntil = 1; }     /* busy pointer while it starts */
static void LcOpen(int pos);     /* kind 1 delete 2 props 3 message */

enum { C_BACK = 1, C_FWD, C_UP, C_REFRESH, C_NEW, C_CUT, C_COPY, C_PASTE, C_RENAME, C_DELETE, C_SORT, C_VIEW, C_THEME, C_INFO,
       C_OPEN, C_PROPS, C_SORTN, C_SORTD, C_SORTT, C_SORTS, C_ASC, C_DESC, C_SELALL, C_COLOR, C_OPENWITH, C_OWOTHER, C_OW0, C_NEWFOLDER = C_NEW };

enum { C_SETTINGS = 200, C_APP0 = 210 };
enum { C_CLINE = 300, C_LEAVEOUT, C_PUTAWAY, C_SNAP, C_CLINEHERE };
enum { C_ARCHIVE = 320, C_AEXHERE, C_AEXNEW, C_AZIP, C_ALHA, C_A7Z };
enum { C_TOOLS = 340, C_PREVIEW, C_TABNEW, C_TABDUP, C_TABCLOSE, C_TABOTHERS, C_TABOPEN, C_SEARCHALL, C_RECENT, C_DUPES, C_UNDO, C_BATCH, C_USAGE, C_DELPERM, C_TAGMENU, C_TAGFIND, C_AXSEL, C_AXALL, C_SHOWDIR,
       C_TAG0 = 360, C_TAGF1 = 370 };

/* ------------------------------------------------------------------ helpers */
static void Status(const char *s) { strncpy(status, s, sizeof status - 1); status[sizeof status - 1] = 0; dirty = 1; }
static void Redraw(void) { dirty = 1; if (UI_RedrawHook) UI_RedrawHook(); }
static int Mini(int a, int b) { return a < b ? a : b; }
static int Maxi(int a, int b) { return a > b ? a : b; }

static void FmtSize(unsigned long long s, char *o, int n)
{
    if (s >= 1073741824ULL) snprintf(o, n, "%.1f GB", s / 1073741824.0);
    else if (s >= 1048576ULL) snprintf(o, n, "%.1f MB", s / 1048576.0);
    else if (s >= 1024ULL) snprintf(o, n, "%llu KB", (s + 1023) / 1024);
    else snprintf(o, n, "%llu bytes", s);
}

static void FmtDate(const FEntry *e, char *o, int n)
{
    long z = e->days + 2922 + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
    int hh = (int)(e->mins / 60), mm = (int)(e->mins % 60);
    if (m <= 2) y++;
    snprintf(o, n, "%ld/%ld/%ld %d:%02d %s", m, d, y, hh % 12 ? hh % 12 : 12, mm, hh < 12 ? "AM" : "PM");
}

static const char *Ext(const char *name)
{
    const char *d = strrchr(name, '.');
    return d && d != name ? d + 1 : "";
}
static int ExtIs(const char *e, const char *list)           /* list: "png jpg gif" */
{
    size_t l = strlen(e);
    const char *p = list;
    if (!l) return 0;
    while (*p) {
        const char *q = strchr(p, ' '); size_t n = q ? (size_t)(q - p) : strlen(p);
        if (n == l && !strncasecmp(p, e, l)) return 1;
        if (!q) break; p = q + 1;
    }
    return 0;
}

enum { IK_FOLDER, IK_FILE, IK_IMAGE, IK_TEXT, IK_AUDIO, IK_ARCHIVE, IK_APP, IK_INFO, IK_DRIVE, IK_RAM, IK_DISC, IK_HOME, IK_DOCS, IK_TOOLS, IK_PREFS, IK_CODE, IK_WB };

static int KindOf(const FEntry *e)
{
    const char *x = Ext(e->name);
    if (e->dir) return IK_FOLDER;
    if (ExtIs(x, "info")) return IK_INFO;
    if (ExtIs(x, "png jpg jpeg gif bmp ilbm iff tga webp ico")) return IK_IMAGE;
    if (ExtIs(x, "txt md readme doc guide rtf log ini cfg")) return IK_TEXT;
    if (ExtIs(x, "c h cpp s asm py rs sh rexx js json xml html css")) return IK_CODE;
    if (ExtIs(x, "wav mp3 ogg 8svx flac aiff mod")) return IK_AUDIO;
    if (ExtIs(x, "lha lzx zip tar gz bz2 7z xz dms adf")) return IK_ARCHIVE;
    if (e->exe) return IK_APP;
    return IK_FILE;
}

static void TypeName(const FEntry *e, char *o, int n)
{
    const char *x = Ext(e->name);
    if (e->dir) { strncpy(o, "Drawer", n); return; }
    switch (KindOf(e)) {
    case IK_INFO: strncpy(o, "Icon file", n); return;
    case IK_IMAGE: snprintf(o, n, "%s image", x); break;
    case IK_TEXT: strncpy(o, "Text document", n); return;
    case IK_CODE: snprintf(o, n, "%s source", x); break;
    case IK_AUDIO: snprintf(o, n, "%s audio", x); break;
    case IK_ARCHIVE: snprintf(o, n, "%s archive", x); break;
    case IK_APP: strncpy(o, "Application", n); return;
    default: if (*x) snprintf(o, n, "%s file", x); else strncpy(o, "File", n);
    }
    o[n - 1] = 0;
    {   char *p; for (p = o; *p && *p != ' '; p++) *p = (char)toupper((unsigned char)*p); }
}

/* ------------------------------------------------------------------ layout */
static Rect rBack, rFwd, rUp, rRef, rAddr, rSearch, rSide, rHdr, rList, rStat, rCmd, rTabs, rArc;
static u32 ArcCol(void) { return dark ? RGB(246,156,52) : RGB(214,106,6); }   /* the colour of everything archive-related: warm orange */
#define ARCH (fh * 2 + 40)
static int InArc(void);
static int IsSysVolRoot(const char *path);
static char lockPath[512]; static int lockVal = -1;
static int PathLocked(const char *dir)                             /* the root of the boot volume (SanpOS:) can't be changed */
{
    size_t n = dir ? strlen(dir) : 0;
    if (!n || dir[n - 1] != ':') return 0;
    return IsSysVolRoot(dir);
}
static int RootLocked(void)                                        /* the page on screen is that locked root */
{
    if (viewMode || !cwd[0]) return 0;
    if (lockVal < 0 || strcmp(lockPath, cwd)) { snprintf(lockPath, sizeof lockPath, "%s", cwd); lockVal = PathLocked(cwd); }
    return lockVal;
}
#define LOCKED_MSG "SanpOS: is locked: nothing can be added to it, moved, renamed or erased here"
typedef struct { int id; Rect r; const char *label; int sepBefore; } Btn;
static Btn btns[16]; static int nbtn;
static int colName, colDate, colType, colSize;      /* x offsets inside the list */
static int rowH, cellW, cellH, cellCols;

static void Layout(void)
{
    int x, i;
    fh = G_TextH();
    rowH = Maxi(34, fh + 18);
    rBack = (Rect){ 10, 8, 36, 36 }; rFwd = (Rect){ 48, 8, 36, 36 }; rUp = (Rect){ 86, 8, 36, 36 }; rRef = (Rect){ 124, 8, 36, 36 };
    rSearch = (Rect){ W - 270, 9, 258, 34 };
    rAddr = (Rect){ 168, 9, Maxi(120, rSearch.x - 168 - 10), 34 };
    rCmd = (Rect){ 0, NAVH, W, CMDH };
    { int sbw = classic ? 0 : SBW, top = NAVH + CMDH + (classic ? SCH : 0), tabsH = ntabs > 1 ? TABH : 0;
    rTabs = (Rect){ sbw, top, W - sbw, tabsH }; top += tabsH;
    rArc = (Rect){ sbw, top, W - sbw, InArc() ? ARCH : 0 }; top += rArc.h;
    rSide = classic ? (Rect){ 0, NAVH + CMDH, W, SCH } : (Rect){ 0, NAVH + CMDH, SBW, H - NAVH - CMDH - STATH };
    rStat = (Rect){ 0, H - STATH, W, STATH };
    rHdr = (Rect){ sbw, top, W - sbw, (viewIcons || !cwd[0]) ? 0 : HDRH };
    rList = (Rect){ sbw, top + rHdr.h, W - sbw, H - top - rHdr.h - STATH };
    rDock = (Rect){ 0, 0, 0, 0 }; rTileWs = rTileDesk = rDock;
    if (H >= 560 && !classic) {                       /* the big drop tiles at the bottom (classic mode has them in the top bar) */
        int g = 14, tw;
        rDock = (Rect){ SBW, H - STATH - DOCKH, W - SBW, DOCKH }; rList.h -= DOCKH;
        tw = (rDock.w - g * 3) / 2;
        rTileWs = (Rect){ rDock.x + g, rDock.y + 8, tw, DOCKH - 16 };
        rTileDesk = (Rect){ rDock.x + g * 2 + tw, rDock.y + 8, tw, DOCKH - 16 };
    }
    {   int lw = rList.w - 14;
        colSize = lw - 100; colType = colSize - 150; colDate = colType - 190; colName = 0;
        if (colDate < 260) { colDate = Maxi(200, lw - 420); colType = colDate + 150; colSize = colType + 140; }
    }
    rProg = (Rect){ 0, 0, 0, 0 };
    if (startEnt >= 0 && cwd[0] && rList.h > PROGH * 3) {          /* a drawer that holds a program: a segment at the bottom of the page */
        rProg = (Rect){ rList.x, rList.y + rList.h - PROGH, rList.w, PROGH }; rList.h -= PROGH;
    }
    cellW = Maxi(classic ? 126 : 112, fh * 6 + 16); cellH = Maxi(classic ? 140 : 116, (classic ? 92 : 74) + fh + 16); cellCols = Maxi(1, (rList.w - 24) / cellW);
    }
    /* command bar buttons */
    nbtn = 0; x = 12;
    {   static const struct { int id; const char *l; int sep; } defs[] = {
            { C_NEW, "New", 0 }, { C_CUT, "", 1 }, { C_COPY, "", 0 }, { C_PASTE, "", 0 }, { C_RENAME, "", 0 }, { C_DELETE, "", 0 },
            { C_SORT, "Sort", 1 }, { C_VIEW, "View", 0 }, { C_INFO, ".info", 1 }, { C_SETTINGS, "", 0 }, { C_COLOR, "", 0 }, { C_TOOLS, "Tools", 1 } };
        for (i = 0; i < (int)(sizeof defs / sizeof defs[0]); i++) {
            int bw = defs[i].l[0] ? 52 + G_TextW(defs[i].l, (int)strlen(defs[i].l)) - 8 : 40;
            if (defs[i].sep) x += 14;
            btns[nbtn].id = defs[i].id; btns[nbtn].label = defs[i].l; btns[nbtn].sepBefore = defs[i].sep;
            btns[nbtn].r = (Rect){ x, NAVH + 5, bw, 36 }; x += bw + 2; nbtn++;
        }
    }
}

/* ------------------------------------------------------------------ icons */
static void __attribute__((unused)) IconFolder(int x, int y, int s, int open)
{
    float u = s / 32.0f;
    G_RRect(x + (int)(1 * u), y + (int)(4 * u), (int)(13 * u), (int)(8 * u), (int)(2 * u + .5f), T->folder2, 255);
    G_RRect(x + (int)(1 * u), y + (int)(8 * u), (int)(30 * u), (int)(21 * u), (int)(3 * u + .5f), T->folder, 255);
    G_Fill(x + (int)(3 * u), y + (int)(9 * u), (int)(26 * u), Maxi(1, (int)(1.2f * u)), 0xFFFFFF, 90);
    (void)open;
}
static void IconPage(int x, int y, int s, u32 accent, int kind)
{
    float u = s / 32.0f;
    int px = x + (int)(5 * u), py = y + (int)(2 * u), pw = (int)(22 * u), ph = (int)(28 * u), i;
    G_Shadow(px, py, pw, ph, (int)(2 * u), Maxi(2, (int)(2 * u)), 40);
    G_RRect(px, py, pw, ph, (int)(2 * u + .5f), RGB(255, 255, 255), 255);
    G_RStroke(px, py, pw, ph, (int)(2 * u + .5f), RGB(190,194,202), 255);
    G_Tri(px + pw - 7 * u, py, px + pw, py + 7 * u, px + pw - 7 * u, py + 7 * u, RGB(222,226,234), 255);
    switch (kind) {
    case IK_TEXT: for (i = 0; i < 5; i++) G_Fill(px + (int)(4 * u), py + (int)((9 + i * 4) * u), (int)((i == 4 ? 9 : 14) * u), Maxi(1, (int)(1.5f * u)), RGB(150,158,176), 255); break;
    case IK_CODE: G_Line(px + 7 * u, py + 14 * u, px + 4 * u, py + 18 * u, 1.8f * u, accent, 255); G_Line(px + 4 * u, py + 18 * u, px + 7 * u, py + 22 * u, 1.8f * u, accent, 255);
                  G_Line(px + 15 * u, py + 14 * u, px + 18 * u, py + 18 * u, 1.8f * u, accent, 255); G_Line(px + 18 * u, py + 18 * u, px + 15 * u, py + 22 * u, 1.8f * u, accent, 255); break;
    case IK_IMAGE: G_RRect(px + (int)(3 * u), py + (int)(10 * u), (int)(16 * u), (int)(14 * u), (int)u, RGB(120,190,250), 255);
                   G_Tri(px + 3 * u, py + 24 * u, px + 9 * u, py + 15 * u, px + 15 * u, py + 24 * u, RGB(88,170,120), 255); G_Tri(px + 10 * u, py + 24 * u, px + 15 * u, py + 18 * u, px + 19 * u, py + 24 * u, RGB(64,150,100), 255);
                   G_Circle(px + (int)(15 * u), py + (int)(14 * u), Maxi(1, (int)(2 * u)), RGB(255,222,110), 255); break;
    case IK_AUDIO: G_Circle(px + (int)(8 * u), py + (int)(21 * u), Maxi(2, (int)(3 * u)), accent, 255); G_Line(px + 11 * u, py + 21 * u, px + 11 * u, py + 10 * u, 1.6f * u, accent, 255); G_Line(px + 11 * u, py + 10 * u, px + 17 * u, py + 12 * u, 1.6f * u, accent, 255); break;
    case IK_ARCHIVE: for (i = 0; i < 6; i++) G_Fill(px + (int)((i % 2 ? 11 : 8) * u), py + (int)((8 + i * 3) * u), (int)(3 * u), Maxi(1, (int)(2 * u)), accent, 255); break;
    case IK_APP: G_RRect(px + (int)(3 * u), py + (int)(11 * u), (int)(16 * u), (int)(12 * u), (int)u, RGB(234,238,246), 255); G_Fill(px + (int)(3 * u), py + (int)(11 * u), (int)(16 * u), Maxi(2, (int)(3 * u)), accent, 255); break;
    default: break;
    }
}
static void Icon(int kind, int x, int y, int s)
{
    float u = s / 32.0f;
    switch (kind) {
    case IK_FOLDER: G_Sprite(x, y, s, s, builtin_drawer_argb, BUILTIN_DRAWER_W, BUILTIN_DRAWER_H); break;      /* built-in default drawer icon */
    case IK_FILE: IconPage(x, y, s, RGB(120,130,150), IK_FILE); break;
    case IK_TEXT: IconPage(x, y, s, RGB(120,130,150), IK_TEXT); break;
    case IK_CODE: IconPage(x, y, s, RGB(45,160,110), IK_CODE); break;
    case IK_IMAGE: IconPage(x, y, s, RGB(80,150,240), IK_IMAGE); break;
    case IK_AUDIO: IconPage(x, y, s, RGB(228,70,130), IK_AUDIO); break;
    case IK_ARCHIVE: IconPage(x, y, s, RGB(236,170,30), IK_ARCHIVE); break;
    case IK_APP: IconPage(x, y, s, RGB(0,120,215), IK_APP); break;
    case IK_INFO: G_Sprite(x, y, s, s, builtin_tag_argb, BUILTIN_TAG_W, BUILTIN_TAG_H); break;              /* built-in .info (tag) icon */
    case IK_DRIVE:
        G_Shadow(x + (int)(2 * u), y + (int)(10 * u), (int)(28 * u), (int)(14 * u), (int)(3 * u), Maxi(2, (int)(2 * u)), 50);
        G_RRect(x + (int)(2 * u), y + (int)(10 * u), (int)(28 * u), (int)(14 * u), (int)(3 * u + .5f), RGB(176,184,198), 255);
        G_RRect(x + (int)(2 * u), y + (int)(10 * u), (int)(28 * u), (int)(8 * u), (int)(3 * u + .5f), RGB(222,226,234), 255);
        G_Fill(x + (int)(5 * u), y + (int)(20 * u), (int)(14 * u), Maxi(1, (int)(2 * u)), RGB(110,118,134), 255);
        G_Circle(x + (int)(25 * u), y + (int)(21 * u), Maxi(1, (int)(1.5f * u)), RGB(70,200,120), 255); break;
    case IK_RAM:
        G_RRect(x + (int)(3 * u), y + (int)(8 * u), (int)(26 * u), (int)(16 * u), (int)(2 * u), RGB(46,160,110), 255);
        for (int i = 0; i < 4; i++) G_Fill(x + (int)((6 + i * 6) * u), y + (int)(11 * u), (int)(4 * u), (int)(7 * u), RGB(26,40,36), 255);
        for (int i = 0; i < 9; i++) G_Fill(x + (int)((5 + i * 2.7f) * u), y + (int)(24 * u), Maxi(1, (int)(1.4f * u)), (int)(3 * u), RGB(236,200,90), 255);
        break;
    case IK_DISC:
        G_Circle(x + (int)(16 * u), y + (int)(16 * u), (int)(13 * u), RGB(214,222,236), 255);
        G_Circle(x + (int)(16 * u), y + (int)(16 * u), (int)(9 * u), RGB(168,196,240), 255);
        G_Circle(x + (int)(16 * u), y + (int)(16 * u), Maxi(1, (int)(3.5f * u)), RGB(243,243,243), 255); break;
    case IK_HOME:
        G_Tri(x + 3 * u, y + 15 * u, x + 16 * u, y + 3 * u, x + 29 * u, y + 15 * u, RGB(232,84,70), 255);
        G_Fill(x + (int)(7 * u), y + (int)(15 * u), (int)(18 * u), (int)(13 * u), RGB(246,236,220), 255);
        G_Fill(x + (int)(14 * u), y + (int)(20 * u), (int)(5 * u), (int)(8 * u), RGB(90,140,220), 255); break;
    case IK_WB: G_Sprite(x, y, s, s, wb_icon_argb, WB_ICON_W, WB_ICON_H); break;           /* Workbench: the rendered SanpOS monitor with the shortcut badge */
    case IK_DOCS: IconPage(x, y, s, RGB(80,150,240), IK_TEXT); break;
    case IK_TOOLS:
        G_Circle(x + (int)(16 * u), y + (int)(16 * u), (int)(11 * u), RGB(150,160,180), 255);
        for (int i = 0; i < 8; i++) { float a = i * 0.785398f; G_Line(x + (16 + cosf(a) * 11) * u, y + (16 + sinf(a) * 11) * u, x + (16 + cosf(a) * 14) * u, y + (16 + sinf(a) * 14) * u, 4 * u, RGB(150,160,180), 255); }
        G_Circle(x + (int)(16 * u), y + (int)(16 * u), (int)(4 * u), T->panel, 255); break;
    case IK_PREFS:
        for (int i = 0; i < 3; i++) { G_RRect(x + (int)(4 * u), y + (int)((7 + i * 8) * u), (int)(24 * u), Maxi(2, (int)(2.4f * u)), 1, RGB(160,168,186), 255); G_Circle(x + (int)((10 + i * 6) * u), y + (int)((8 + i * 8) * u), Maxi(2, (int)(3 * u)), RGB(0,120,215), 255); }
        break;
    }
}

static void IconP(const char *path, int kind, int x, int y, int s)    /* real system icon if there is one */
{
    if (kind != IK_INFO && path && path[0] && G_Icon(path, x, y, s)) return;   /* an icon file always shows the built-in tag icon */
    Icon(kind, x, y, s);                                                         /* drawers with no icon of their own (e.g. inside an archive) get the built-in drawer icon */
}

/* ------------------------------------------------------------------ glyphs for buttons (stroke icons in the text colour) */
static void Glyph(int id, int cx, int cy, u32 c)
{
    float w = 1.6f;
    switch (id) {
    case C_SETTINGS: { int i; for (i = 0; i < 8; i++) { float a = i * 0.785398f; G_Line(cx + cosf(a) * 5.5f, cy + sinf(a) * 5.5f, cx + cosf(a) * 8.2f, cy + sinf(a) * 8.2f, 2.6f, c, 255); } G_Circle(cx, cy, 6, c, 255); G_Circle(cx, cy, 3, T->panel, 255); } break;
    case C_BACK:    G_Line(cx + 6, cy, cx - 6, cy, w, c, 255); G_Line(cx - 6, cy, cx - 1, cy - 5, w, c, 255); G_Line(cx - 6, cy, cx - 1, cy + 5, w, c, 255); break;
    case C_FWD:     G_Line(cx - 6, cy, cx + 6, cy, w, c, 255); G_Line(cx + 6, cy, cx + 1, cy - 5, w, c, 255); G_Line(cx + 6, cy, cx + 1, cy + 5, w, c, 255); break;
    case C_UP:      G_Line(cx, cy + 6, cx, cy - 6, w, c, 255); G_Line(cx, cy - 6, cx - 5, cy - 1, w, c, 255); G_Line(cx, cy - 6, cx + 5, cy - 1, w, c, 255); break;
    case C_REFRESH: {                                   /* a true circle arc with a centred arrow head at its end */
        const float R = 6.5f, t0 = -0.55f, t1 = t0 + 6.2831853f - 1.15f; int i, steps = 28;
        float px = cx + R * cosf(t0), py = cy + R * sinf(t0);
        for (i = 1; i <= steps; i++) {
            float th = t0 + (t1 - t0) * (float)i / (float)steps, qx = cx + R * cosf(th), qy = cy + R * sinf(th);
            G_Line(px, py, qx, qy, w, c, 255); px = qx; py = qy;
        }
        {   float tx = -sinf(t1), ty = cosf(t1), nx = -ty, ny = tx, bx = cx + R * cosf(t1), by = cy + R * sinf(t1);
            G_Tri(bx + tx * 4.5f, by + ty * 4.5f, bx - tx * 1.5f + nx * 3.8f, by - ty * 1.5f + ny * 3.8f, bx - tx * 1.5f - nx * 3.8f, by - ty * 1.5f - ny * 3.8f, c, 255); }
        } break;
    case C_NEW:     G_RRect(cx - 7, cy - 8, 14, 16, 2, RGB(0,120,215), 255); G_Line(cx, cy - 4, cx, cy + 4, 1.8f, 0xFFFFFF, 255); G_Line(cx - 4, cy, cx + 4, cy, 1.8f, 0xFFFFFF, 255); break;
    case C_CUT:     G_Circle(cx - 4, cy + 5, 3, c, 255); G_Circle(cx + 4, cy + 5, 3, c, 255); G_Circle(cx - 4, cy + 5, 1, T->panel, 255); G_Circle(cx + 4, cy + 5, 1, T->panel, 255);
                    G_Line(cx - 4, cy + 3, cx + 3, cy - 8, w, c, 255); G_Line(cx + 4, cy + 3, cx - 3, cy - 8, w, c, 255); break;
    case C_COPY:    G_RStroke(cx - 6, cy - 7, 10, 12, 2, c, 255); G_RStroke(cx - 2, cy - 3, 10, 12, 2, c, 255); break;
    case C_PASTE:   G_RStroke(cx - 7, cy - 7, 14, 16, 2, c, 255); G_RRect(cx - 3, cy - 9, 6, 4, 1, c, 255); G_Line(cx - 3, cy - 1, cx + 3, cy - 1, 1.2f, c, 255); G_Line(cx - 3, cy + 3, cx + 3, cy + 3, 1.2f, c, 255); break;
    case C_RENAME:  G_Line(cx - 6, cy + 6, cx + 5, cy - 5, 3.2f, c, 255); G_Tri(cx - 7, cy + 7, cx - 7, cy + 3, cx - 3, cy + 7, c, 255); break;
    case C_DELETE:  G_Line(cx - 6, cy - 5, cx + 6, cy - 5, w, c, 255); G_Line(cx - 2, cy - 7, cx + 2, cy - 7, w, c, 255);
                    G_Line(cx - 5, cy - 4, cx - 4, cy + 7, w, c, 255); G_Line(cx + 5, cy - 4, cx + 4, cy + 7, w, c, 255); G_Line(cx - 4, cy + 7, cx + 4, cy + 7, w, c, 255);
                    G_Line(cx - 1.5f, cy - 2, cx - 1.5f, cy + 4, 1.2f, c, 255); G_Line(cx + 1.5f, cy - 2, cx + 1.5f, cy + 4, 1.2f, c, 255); break;
    case C_SORT:    G_Line(cx - 4, cy - 6, cx - 4, cy + 6, w, c, 255); G_Line(cx - 4, cy + 6, cx - 7, cy + 3, w, c, 255); G_Line(cx - 4, cy + 6, cx - 1, cy + 3, w, c, 255);
                    G_Line(cx + 4, cy + 6, cx + 4, cy - 6, w, c, 255); G_Line(cx + 4, cy - 6, cx + 1, cy - 3, w, c, 255); G_Line(cx + 4, cy - 6, cx + 7, cy - 3, w, c, 255); break;
    case C_VIEW:    if (viewIcons) { int i; for (i = 0; i < 3; i++) { G_Line(cx - 7, cy - 5 + i * 5, cx - 5, cy - 5 + i * 5, w, c, 255); G_Line(cx - 2, cy - 5 + i * 5, cx + 7, cy - 5 + i * 5, w, c, 255); } }
                    else { G_RStroke(cx - 7, cy - 6, 6, 5, 1, c, 255); G_RStroke(cx + 1, cy - 6, 6, 5, 1, c, 255); G_RStroke(cx - 7, cy + 1, 6, 5, 1, c, 255); G_RStroke(cx + 1, cy + 1, 6, 5, 1, c, 255); } break;
    case C_THEME:   if (dark) { int i; G_Circle(cx, cy, 3, c, 255); for (i = 0; i < 8; i++) { float a = i * 0.785398f; G_Line(cx + cosf(a) * 5.5f, cy + sinf(a) * 5.5f, cx + cosf(a) * 7.5f, cy + sinf(a) * 7.5f, 1.3f, c, 255); } }
                    else { G_Circle(cx, cy, 7, c, 255); G_Circle(cx + 3, cy - 3, 6, T->panel, 255); } break;
    case C_INFO:    G_RStroke(cx - 7, cy - 7, 14, 14, 3, c, 255); break;
    case C_COLOR:   G_Circle(cx, cy, 8, T->text2, 255); G_Circle(cx, cy, 7, fontIdx ? SW[fontIdx] : T->text, 255); break;
    }
}

/* ------------------------------------------------------------------ data */
static int cmpKey;
static int RootRank(const char *n)           /* the order of the drawers at the root of SanpOS:, from the least system-like to the most */
{
    static const char *const R[] = { "My Workspace", "", "Locale", "Prefs", "System", "Tools", "Utilities", NULL };   /* "" = everything else (the user's own drawers) */
    int i; if (!strcasecmp(n, "SanpTrash")) return 90;
    for (i = 0; R[i]; i++) if (R[i][0] && !strcasecmp(n, R[i])) return i == 0 ? 0 : 10 + i * 10;
    return 10;
}
static int Cmp(const void *a, const void *b);
static int CmpRoot(const void *a, const void *b)
{
    const FEntry *x = &ents[*(const int *)a], *y = &ents[*(const int *)b]; int rx, ry;
    if (x->dir != y->dir) return y->dir - x->dir;
    if (x->dir) { rx = RootRank(x->name); ry = RootRank(y->name); if (rx != ry) return rx - ry; }
    return strcasecmp(x->name, y->name);
}
static int Cmp(const void *a, const void *b)
{
    const FEntry *x = &ents[*(const int *)a], *y = &ents[*(const int *)b];
    int r = 0;
    char tx[40], ty[40];
    if (x->dir != y->dir) return y->dir - x->dir;                /* folders first, whatever the order */
    switch (cmpKey) {
    case 1: r = x->days != y->days ? (x->days > y->days ? 1 : -1) : x->mins != y->mins ? (x->mins > y->mins ? 1 : -1) : 0; break;
    case 2: TypeName(x, tx, sizeof tx); TypeName(y, ty, sizeof ty); r = strcasecmp(tx, ty); break;
    case 3: r = x->size == y->size ? 0 : (x->size > y->size ? 1 : -1); break;
    }
    if (!r) r = strcasecmp(x->name, y->name);
    return sortDesc ? -r : r;
}

/* ---- hidden unless "Show important system drawers" is on: .orig files, and the boot drawers at the root of the system volume ---- */
static const char *const SYSDRAWERS[] = { "WBStartup", "Storage", "SanpTrash", "SanpOS_System", "SanpBackup", "S", "Rexxc", "Programs", "Libs", "L",
                                          "Fonts", "Extras", "Devs", "Development", "Classes", "C", "boot",
                                          "Meridien_trace.txt", "Meridien_theme.txt", "AROS.boot", ".backdrop", NULL };
static int IsSystemRoot(void)                 /* the root of the boot volume: it holds the C, Libs and Devs drawers */
{
    size_t n = strlen(cwd); int i, c = 0, l = 0, d = 0;
    if (!n || cwd[n - 1] != ':') return 0;
    for (i = 0; i < nents; i++) if (ents[i].dir) {
        if (!strcasecmp(ents[i].name, "C")) c = 1; else if (!strcasecmp(ents[i].name, "Libs")) l = 1; else if (!strcasecmp(ents[i].name, "Devs")) d = 1;
    }
    return c && l && d;
}
static int SystemHidden(const FEntry *e, int sysroot)
{
    char b[140]; size_t n = strlen(e->name); int k;
    if (n > 5 && !strcasecmp(e->name + n - 5, ".orig")) return 1;
    if (!sysroot) return 0;
    strncpy(b, e->name, sizeof b - 1); b[sizeof b - 1] = 0;
    if (!e->dir && n > 5 && !strcasecmp(b + n - 5, ".info")) { b[n - 5] = 0; }       /* the drawer's icon file goes with it */
    for (k = 0; SYSDRAWERS[k]; k++) if (!strcasecmp(b, SYSDRAWERS[k])) return 1;               /* drawers and the loose system files */
    return 0;
}

static void Rebuild(void)                    /* filter + sort ents into vis[] */
{
    int i, sysroot = !showSys && IsSystemRoot();
    free(vis); vis = (int *)malloc(sizeof(int) * (nents + 1)); nvis = 0;
    for (i = 0; i < nents; i++) {
        if (!showInfo && !strcasecmp(Ext(ents[i].name), "info") && !ents[i].dir) continue;
        if (!showSys && SystemHidden(&ents[i], sysroot)) continue;
        if (filter[0]) {
            char a[128], b[128]; int k;
            for (k = 0; ents[i].name[k] && k < 127; k++) a[k] = (char)tolower((unsigned char)ents[i].name[k]); a[k] = 0;
            for (k = 0; filter[k] && k < 127; k++) b[k] = (char)tolower((unsigned char)filter[k]); b[k] = 0;
            if (!strstr(a, b)) continue;
        }
        vis[nvis++] = i;
    }
    cmpKey = sortKey;
    if (!resKeepOrder) qsort(vis, nvis, sizeof(int), (!viewMode && !sortKey && IsSystemRoot()) ? CmpRoot : Cmp);
}

static void ClearSel(void) { if (selF) memset(selF, 0, nents); nsel = 0; }
static void CountSel(void) { int i; nsel = 0; for (i = 0; i < nents; i++) if (selF[i]) nsel++; }

static void LoadVols(void)
{
    int i, k = 0;
    nvols = Fs_Volumes(vols, MAXVOL);
    if (!showRam) { for (i = 0; i < nvols; i++) if (vols[i].kind != 1) vols[k++] = vols[i]; nvols = k; }
}

static void SetTitle(void) { snprintf(title, sizeof title, "%s - Directory Surfer", viewMode ? resTitle : cwd[0] ? cwd : "Computer"); }

static void EnsureVisible(int pos);
/* ---- the start file of a program drawer: the file that launches the program, highlighted when the drawer opens ---- */
static int startEnt = -1;                                   /* index into ents[], -1 = none */
static void LoadRing(void);
static int HasInfo(const char *name)
{
    char w[140]; int i; snprintf(w, sizeof w, "%s.info", name);
    for (i = 0; i < nents; i++) if (!strcasecmp(ents[i].name, w)) return 1;
    return 0;
}
static int FindEntry(const char *name)                       /* index of a file in this drawer, -1 if none (the name may carry a path) */
{
    const char *fp = Fs_FilePart(name); int i;
    for (i = 0; i < nents; i++) if (!ents[i].dir && !strcasecmp(ents[i].name, fp)) return i;
    return -1;
}
/* Which file starts the program.  The icons decide, as Workbench does:
     - a file whose icon is a Tool (WBTOOL) is a program meant to be started,
     - a document icon's default tool names the program that opens it,
   then the name (Foo/Foo, Start, Run ...) and the execute bit settle ties and drawers without icons. */
/* a file with an extension is data, not a program (programs here have no extension), unless the extension is a script type that can be run.
   A purely numeric tail ("Tool v1.2") or a long one is part of the name, not an extension. Files with a Tool icon are still programs. */
static int IsDataFile(const char *name)
{
    static const char *const runnable[] = { "rexx", "script", "sh", "bat", "cmd", "run", "exe", NULL };
    const char *dot = strrchr(name, '.'), *x; size_t n; int k, alpha = 0;
    if (!dot || dot == name) return 0;
    x = dot + 1; n = strlen(x);
    if (n < 1 || n > 6) return 0;
    for (k = 0; k < (int)n; k++) {
        if (!isalnum((unsigned char)x[k])) return 0;
        if (isalpha((unsigned char)x[k])) alpha = 1;
    }
    if (!alpha) return 0;
    for (k = 0; runnable[k]; k++) if (!strcasecmp(x, runnable[k])) return 0;
    return 1;
}
static int FindStart(void)
{
    char dn[108], full[560], dt[256]; const char *fp; size_t dl; int i, k, best = -1, bestScore = 0, nexe = 0, only = -1, ntool = 0, toolOnly = -1;
    int sc[600]; unsigned char isTool[600];
    static const char *const startNames[] = { "start", "run", "launch", "launcher", "play", "go", "main", "open", NULL };
    if (!cwd[0] || nents <= 0 || nents > 600) return -1;
    if (Fs_IsSystemPath(cwd) || IsArcPath(cwd) || viewMode) return -1;                       /* AROS / SanpOS system drawers are left alone */
    fp = Fs_FilePart(cwd); snprintf(dn, sizeof dn, "%s", fp ? fp : "");
    dl = strlen(dn); while (dl && (dn[dl - 1] == '/' || dn[dl - 1] == ':')) dn[--dl] = 0;
    memset(sc, 0, sizeof(int) * nents); memset(isTool, 0, nents);
    for (i = 0; i < nents; i++) {                           /* pass 1: read the icons */
        FEntry *e = &ents[i]; size_t nl = strlen(e->name); int ty = 0;
        if (e->dir || (nl > 5 && !strcasecmp(e->name + nl - 5, ".info"))) continue;
        if (!HasInfo(e->name)) continue;
        snprintf(full, sizeof full, "%s%s%s", cwd, (cwd[strlen(cwd) - 1] == ':' || cwd[strlen(cwd) - 1] == '/') ? "" : "/", e->name);
        dt[0] = 0;
        if (Fs_IconInfo(full, &ty, dt, sizeof dt)) {
            if (ty == 3) { isTool[i] = 1; sc[i] += 120; ntool++; toolOnly = i; }            /* WBTOOL: a program */
            else if (ty == 4 && dt[0] && (k = FindEntry(dt)) >= 0) sc[k] += 80;            /* WBPROJECT: its default tool is here */
        }
    }
    for (i = 0; i < nents; i++) {                           /* pass 2: names and the execute bit */
        FEntry *e = &ents[i]; size_t nl = strlen(e->name);
        if (e->dir || (nl > 5 && !strcasecmp(e->name + nl - 5, ".info"))) continue;
        if (IsDataFile(e->name) && !isTool[i]) continue;                                   /* html, js, lha, png ...: never a program */
        if (!e->exe && !isTool[i] && sc[i] < 80) continue;                                   /* not a program at all */
        nexe++; only = i;
        if (dl && !strcasecmp(e->name, dn)) sc[i] += 100;                                    /* Foo/Foo */
        else if (dl && nl >= 3 && dl >= 3 && (!strncasecmp(e->name, dn, nl < dl ? nl : dl))) sc[i] += 60;   /* Foo/FooStart, FooPro/Foo */
        for (k = 0; startNames[k]; k++) if (!strcasecmp(e->name, startNames[k])) { sc[i] += 55; break; }
        if (!strncasecmp(e->name, "install", 7) || !strncasecmp(e->name, "uninstall", 9)) sc[i] -= 90;   /* an installer is rarely the program */
        if (sc[i] > bestScore) { bestScore = sc[i]; best = i; }
    }
    if (ntool == 1 && sc[toolOnly] > 0) return toolOnly;                                     /* exactly one Tool icon: that is it */
    if (best >= 0 && bestScore >= 50) return best;
    return nexe == 1 ? only : -1;
}

static int ArcSplit(const char *path, char *arc, int asz, const char **inner);
static int ArcListDir(const char *arc, const char *inner, FEntry **out, int *n);
static char arcErr[220];
static void Load(const char *path)
{
    char arcP[560]; const char *arcIn;
    G_Busy(1); PvClose();
    viewMode = 0; resKeepOrder = 0;
    free(ents); ents = NULL; nents = 0; free(selF); selF = NULL;
    if (path[0] && ArcSplit(path, arcP, sizeof arcP, &arcIn)) { if (!ArcListDir(arcP, arcIn, &ents, &nents)) { Status(arcErr); ents = NULL; nents = 0; } }
    else if (path[0] && !Fs_List(path, &ents, &nents)) { Status("Can't open this folder"); ents = NULL; nents = 0; }
    G_Busy(0);
    selF = (char *)calloc(nents + 1, 1);
    nsel = 0; anchor = focus = -1; scroll = 0; filter[0] = 0;
    Rebuild();
    startEnt = FindStart();
    LoadRing();
    Layout();
    if (startEnt >= 0) { int p; for (p = 0; p < nvis; p++) if (vis[p] == startEnt) { if (rList.h > 0) EnsureVisible(p); break; } }
    SetTitle();
    {   char s[120];
        if (!path[0]) snprintf(s, sizeof s, "%d drives", nvols); else if (startEnt >= 0) snprintf(s, sizeof s, "%d items - Execute Program: %.60s (double-click or right-click it)", nvis, ents[startEnt].name); else snprintf(s, sizeof s, "%d items", nvis);
        Status(s);
    }
}

static void GoTo(const char *path, int push)
{
    char p[512];
    strncpy(p, path, sizeof p - 1); p[sizeof p - 1] = 0;
    if (p[0] && !IsArcPath(p) && !Fs_IsDir(p)) { Status("That folder does not exist"); return; }
    if (!p[0]) LoadVols();
    if (push) {
        if (hpos + 1 < nhist) nhist = hpos + 1;
        if (nhist == MAXHIST) { memmove(hist[0], hist[1], sizeof(hist[0]) * (MAXHIST - 1)); nhist--; }
        strcpy(hist[nhist++], p); hpos = nhist - 1;
    }
    strcpy(cwd, p);
    ed.on = 0;
    Load(cwd);
}
static void ArcCacheClear(void);
static void Refresh(void) { ArcCacheClear(); G_IconFlush(); ResolvePaths(); LoadVols(); G_Busy(1); LoadRing(); G_Busy(0); Load(cwd); }
static void GoBack(void) { if (hpos > 0) { hpos--; GoTo(hist[hpos], 0); } }
static void GoFwd(void)  { if (hpos + 1 < nhist) { hpos++; GoTo(hist[hpos], 0); } }
static void GoUp(void)
{
    char p[512];
    if (!cwd[0]) return;
    strcpy(p, cwd);
    if (viewMode) { GoTo(cwd, 0); return; }
    { size_t pl = strlen(p); if (pl && p[pl - 1] == '>') p[pl - 1] = 0; }                 /* the top of an archive: up to the drawer it is in */
    if (Fs_Parent(p)) GoTo(p, 1); else GoTo("", 1);              /* volume root -> This PC */
}

static void EnsureVisible(int pos)
{
    int top, bot;
    if (pos < 0) return;
    if (viewIcons) { top = (pos / cellCols) * cellH; bot = top + cellH; }
    else { top = pos * rowH; bot = top + rowH; }
    if (top < scroll) scroll = top;
    if (bot > scroll + rList.h) scroll = bot - rList.h;
    if (scroll < 0) scroll = 0;
}

static void SelectPos(int pos, int add, int range)
{
    int i;
    if (pos < 0 || pos >= nvis) return;
    if (range && anchor >= 0) {
        int a = Mini(anchor, pos), b = Maxi(anchor, pos);
        if (!add) memset(selF, 0, nents);
        for (i = a; i <= b; i++) selF[vis[i]] = 1;
    } else {
        if (!add) memset(selF, 0, nents);
        if (add) selF[vis[pos]] = !selF[vis[pos]]; else selF[vis[pos]] = 1;
        anchor = pos;
    }
    focus = pos; CountSel(); EnsureVisible(pos); dirty = 1;
}

static int OwLookup(const char *name, char *prog, int psz);
#define MEDIA_PLAYER "SYS:Utilities/SanpOSMediaPlayer"
#define MEDIA_EXTS "png jpg jpeg jpe gif bmp webp tga tif tiff pcx ppm pgm pbm pnm ico xpm lbm iff mp4 mkv avi mov webm wmv flv mpg mpeg m4v ogv ts 3gp vob m2ts mts asf divx mp3 flac ogg oga opus wav m4a aac wma mka aif aiff mod ape"
static void OpenFile(const char *p, const char *name, int track)
{
    int g; char ow[200];
    if (track) RecentAdd(p);
    if (OwLookup(name, ow, sizeof ow)) { Fs_OpenWith(ow, p); Status("Opening..."); return; }                       /* "Always open these with..." */
    for (g = 0; g < NGRP; g++)
        if (grpProg[g][0] && ExtIs(Ext(name), GRP[g].exts) && Fs_Exists(grpProg[g])) { Fs_OpenWith(grpProg[g], p); Status("Opening..."); return; }
    if (ExtIs(Ext(name), MEDIA_EXTS) && Fs_Exists(MEDIA_PLAYER)) { Fs_OpenWith(MEDIA_PLAYER, p); Status("Opening..."); return; }   /* pictures, videos, music: SanpOS Media Player */
    Fs_Open(p); Status("Opening...");
}
static void OpenPos(int pos)
{
    char p[512];
    FEntry *e;
    if (pos < 0 || pos >= nvis) return;
    e = &ents[vis[pos]];
    if (vis[pos] == startEnt && !e->dir) { LcOpen(pos); return; }                  /* the start file: the launch card */
    Fs_Join(p, sizeof p, cwd, e->name);
    if (e->dir) { GoTo(p, 1); return; }
    if (IsArcPath(p)) {                                                              /* a file inside an archive: unpack it to the temporary drawer, then open that */
        char t[600];
        if (ArcTemp(p, t, sizeof t)) OpenFile(t, e->name, 0); else Status(arcErr);
        return;
    }
    { int k = Arc_Kind(e->name); if ((k == AK_ZIP || k == AK_LHA) && !(e->size == 0)) { char v[560]; snprintf(v, sizeof v, "%s>", p); GoTo(v, 1); return; } }      /* zip and LhA open like drawers */
    OpenFile(p, e->name, 1);
}

/* ------------------------------------------------------------------ clipboard + operations */
static void ClipClear(void) { int i; for (i = 0; i < nclip; i++) free(clipPaths[i]); nclip = 0; }
static void ClipSet(int cut)
{
    int i;
    if (!cwd[0] || !nsel) return;
    if (cut && RootLocked()) { Status(LOCKED_MSG); return; }
    ClipClear(); clipCut = cut;
    for (i = 0; i < nents && nclip < MAXCLIP; i++) if (selF[i]) {
        char p[512]; Fs_Join(p, sizeof p, cwd, ents[i].name); clipPaths[nclip++] = strdup(p);
    }
    { char s[80]; snprintf(s, sizeof s, "%d item%s %s", nclip, nclip == 1 ? "" : "s", cut ? "cut" : "copied"); Status(s); }
}

static void UniqueName(const char *dir, const char *name, char *out, int size, const char *suffix)
{
    char base[120], ext[40], cand[512]; int n = 2;
    const char *dot = strrchr(name, '.');
    if (dot && dot != name) { strncpy(base, name, Mini((int)(dot - name), 119)); base[Mini((int)(dot - name), 119)] = 0; strncpy(ext, dot, 39); ext[39] = 0; }
    else { strncpy(base, name, 119); base[119] = 0; ext[0] = 0; }
    Fs_Join(cand, sizeof cand, dir, name);
    if (!Fs_Exists(cand)) { strncpy(out, cand, size - 1); out[size - 1] = 0; return; }
    for (;; n++) {
        char nm[260];
        if (n == 2 && suffix[0]) snprintf(nm, sizeof nm, "%s - %s%s", base, suffix, ext);
        else snprintf(nm, sizeof nm, "%s (%d)%s", base, n, ext);
        Fs_Join(cand, sizeof cand, dir, nm);
        if (!Fs_Exists(cand)) { strncpy(out, cand, size - 1); out[size - 1] = 0; return; }
    }
}

/* ------------------------------------------------------------------ progress bar (copy / move / delete / zip / unzip) */
static struct { int on, indet; char title[120], name[260]; unsigned long long cur, tot; unsigned long last; } pg;
static void PgPoke(int force)
{
    unsigned long t = Fs_Ms();
    if (!force && t - pg.last < 60) return;
    pg.last = t; Redraw();
}
static void PgBegin(const char *title, unsigned long long tot)
{
    memset(&pg, 0, sizeof pg); pg.on = 1; pg.tot = tot; pg.indet = tot == 0;
    snprintf(pg.title, sizeof pg.title, "%s", title);
    PgPoke(1);
}
static void PgEnd(void) { pg.on = 0; dirty = 1; }
static void PgHook(unsigned long long units, const char *name)       /* from Fs_Copy / Fs_Delete */
{
    if (!pg.on) return;
    pg.cur += units;
    if (name) snprintf(pg.name, sizeof pg.name, "%s", name);
    PgPoke(0);
}
static unsigned long long PgWeight(const char *p, int del)
{
    unsigned long long w = 0; unsigned long it = 0;
    Fs_Count(p, &w, &it);
    return del ? (unsigned long long)it : w;
}

/* a drawer/program and its .info icon travel together (like Workbench) */
static int IsInfoName(const char *p) { size_t n = strlen(p); return n > 5 && !strcasecmp(p + n - 5, ".info"); }
static int InfoOf(const char *p, char *out, size_t n) { if (IsInfoName(p)) return 0; snprintf(out, n, "%s.info", p); return Fs_Exists(out); }
static int CopyI(const char *a, const char *b) { char ia[560], ib[560]; int r = Fs_Copy(a, b); if (r && InfoOf(a, ia, sizeof ia)) { snprintf(ib, sizeof ib, "%s.info", b); if (!Fs_Exists(ib)) Fs_Copy(ia, ib); } return r; }
static int MoveI(const char *a, const char *b) { char ia[560], ib[560]; int r = Fs_Move(a, b); if (r && InfoOf(a, ia, sizeof ia)) { snprintf(ib, sizeof ib, "%s.info", b); if (!Fs_Exists(ib)) Fs_Move(ia, ib); } return r; }
static int DeleteI(const char *a) { char ia[560]; int r = Fs_Delete(a); if (r && InfoOf(a, ia, sizeof ia)) Fs_Delete(ia); return r; }
static int RenameI(const char *a, const char *b) { char ia[560], ib[560]; int r = Fs_Rename(a, b); if (r && InfoOf(a, ia, sizeof ia)) { snprintf(ib, sizeof ib, "%s.info", b); Fs_Rename(ia, ib); } return r; }

static int IsInside(const char *dest, const char *src); static int CiEq(const char *a, const char *b);
static void DoPaste(void)
{
    int i, ok = 0, bad = 0; unsigned long long tot = 0;
    if (!cwd[0] || !nclip) return;
    if (InArc() || viewMode) { Status(viewMode ? "Open the drawer you want to paste into" : "An archive is read-only here: use Extract instead"); return; }
    if (RootLocked()) { Status(LOCKED_MSG); return; }
    G_Busy(1); UBegin(clipCut ? "Move" : "Paste");
    if (!clipCut) for (i = 0; i < nclip; i++) tot += PgWeight(clipPaths[i], 0);
    else for (i = 0; i < nclip; i++) tot += 1024;
    { char t[60]; snprintf(t, sizeof t, "%s", clipCut ? "Moving" : "Copying"); PgBegin(t, tot ? tot : 1); }
    Fs_Prog = PgHook;
    for (i = 0; i < nclip; i++) {
        char dst[512]; char msg[200]; unsigned long long base = pg.cur, w = clipCut ? 1024 : PgWeight(clipPaths[i], 0);
        snprintf(msg, sizeof msg, "%s %d of %d", clipCut ? "Moving" : "Copying", i + 1, nclip);
        snprintf(pg.title, sizeof pg.title, "%s", msg);
        snprintf(pg.name, sizeof pg.name, "%s", Fs_FilePart(clipPaths[i])); PgPoke(1);
        if (IsArcPath(clipPaths[i])) { if (ArcCopyOut(clipPaths[i], cwd)) ok++; else bad++; pg.cur = base + w; continue; }          /* from inside an archive: unpack it here */
        if (IsInside(cwd, clipPaths[i])) { bad++; pg.cur = base + w; continue; }                    /* a drawer can't go into itself */
        if (clipCut) { char par[600]; snprintf(par, sizeof par, "%s", clipPaths[i]); Fs_Parent(par); if (CiEq(par, cwd)) { pg.cur = base + w; continue; } }   /* cut + paste in the same drawer: nothing to do */
        UniqueName(cwd, Fs_FilePart(clipPaths[i]), dst, sizeof dst, "Copy");
        if (!strcmp(clipPaths[i], dst)) continue;
        if (clipCut ? MoveI(clipPaths[i], dst) : CopyI(clipPaths[i], dst)) { ok++; if (clipCut) UPush(U_MOVE, clipPaths[i], dst); else UPush(U_COPY, "", dst); } else bad++;
        pg.cur = base + w;
    }
    Fs_Prog = NULL; PgEnd();
    G_Busy(0);
    if (clipCut) ClipClear();
    Load(cwd);
    { char s[200]; if (bad && arcErr[0] && IsArcPath(nclip ? clipPaths[0] : "")) snprintf(s, sizeof s, "%s", arcErr); else if (bad) snprintf(s, sizeof s, "%d done, %d failed", ok, bad); else snprintf(s, sizeof s, "%d item%s pasted", ok, ok == 1 ? "" : "s"); Status(s); }
}

static void DoDelete(void)
{
    int i, ok = 0, k = 0, cnt = 0, perm = delPerm || InTrash(cwd), bad = 0; unsigned long long tot = 0;
    if (InArc() || !nsel || !cwd[0]) return;
    if (RootLocked()) { Status(LOCKED_MSG); return; }
    G_Busy(1);
    if (!perm) {                                                                       /* into SanpTrash: Ctrl+Z brings it back */
        UBegin("Erase");
        for (i = 0; i < nents; i++) if (selF[i]) {
            char p[600], tr[600];
            Fs_Join(p, sizeof p, cwd, ents[i].name);
            if (p[0] && p[strlen(p) - 1] == ':') { bad++; continue; }
            if (TrashMove(p, tr, sizeof tr)) { UPush(U_TRASH, p, tr); ok++; } else bad++;
        }
        G_Busy(0); Reload();
        { char s[120]; if (bad) snprintf(s, sizeof s, "%d moved to SanpTrash, %d could not be", ok, bad); else snprintf(s, sizeof s, "%d item%s moved to SanpTrash (Ctrl+Z brings %s back)", ok, ok == 1 ? "" : "s", ok == 1 ? "it" : "them"); Status(s); }
        return;
    }
    for (i = 0; i < nents; i++) if (selF[i]) { char p[512]; Fs_Join(p, sizeof p, cwd, ents[i].name); tot += PgWeight(p, 1); cnt++; }
    PgBegin("Deleting", tot ? tot : 1);
    Fs_Prog = PgHook;
    for (i = 0; i < nents; i++) if (selF[i]) {
        char p[512]; unsigned long long base = pg.cur, w; Fs_Join(p, sizeof p, cwd, ents[i].name);
        w = PgWeight(p, 1); k++;
        snprintf(pg.title, sizeof pg.title, "Deleting %d of %d", k, cnt);
        snprintf(pg.name, sizeof pg.name, "%s", ents[i].name); PgPoke(1);
        if (DeleteI(p)) ok++;
        pg.cur = base + w;
    }
    Fs_Prog = NULL; PgEnd();
    G_Busy(0);
    Reload();
    { char s[80]; snprintf(s, sizeof s, "%d item%s erased", ok, ok == 1 ? "" : "s"); Status(s); }
}

static void RunWith(const char *prog);
static void EditStart(int kind, const char *text, int entry)
{
    if (kind == 1 && (!cwd[0])) kind = 1;
    ed.on = 1; ed.kind = kind; ed.entry = entry;
    strncpy(ed.buf, text, sizeof ed.buf - 1); ed.buf[sizeof ed.buf - 1] = 0;
    ed.len = (int)strlen(ed.buf); ed.cur = ed.len; ed.selAll = 1; dirty = 1;
}

static void DoRenameStart(void)
{
    if (focus < 0 || focus >= nvis || !nsel) return;
    if (viewMode || InArc()) { Status(viewMode ? "Open the drawer itself to rename this item" : "An archive is read-only here"); return; }
    if (RootLocked()) { Status(LOCKED_MSG); return; }
    EditStart(2, ents[vis[focus]].name, vis[focus]);
    {   const char *dot = strrchr(ed.buf, '.');
        if (dot && dot != ed.buf) { ed.selAll = 0; ed.cur = (int)(dot - ed.buf); }       /* keep the extension out of the way */
    }
}

static void DoNewFolder(void)
{
    char p[512], nm[120]; int i;
    if (!cwd[0]) return;
    if (viewMode || InArc()) { Status(viewMode ? "Open a drawer first" : "An archive is read-only here"); return; }
    if (RootLocked()) { Status(LOCKED_MSG); return; }
    UniqueName(cwd, "New drawer", p, sizeof p, "");
    if (!Fs_MkDir(p)) { Status("Couldn't create the folder"); return; }
    UBegin("New drawer"); UPush(U_MKDIR, "", p);
    Load(cwd);
    strncpy(nm, Fs_FilePart(p), sizeof nm - 1); nm[sizeof nm - 1] = 0;
    for (i = 0; i < nvis; i++) if (!strcmp(ents[vis[i]].name, nm)) { memset(selF, 0, nents); selF[vis[i]] = 1; focus = anchor = i; CountSel(); EnsureVisible(i); break; }
    DoRenameStart();
}

static int EggTry(const char *typed);
static void EditCommit(void)
{
    if (!ed.on) return;
    if (ed.kind == 0) { ed.on = 0; if (!EggTry(ed.buf)) GoTo(ed.buf, 1); }
    else if (ed.kind == 3) { char pr[300]; strncpy(pr, ed.buf, sizeof pr - 1); pr[sizeof pr - 1] = 0; ed.on = 0; if (pr[0]) RunWith(pr); }
    else if (ed.kind == 1) { ed.on = 0; }
    else {
        char a[512], b[512]; FEntry *e = &ents[ed.entry];
        ed.on = 0;
        if (ed.buf[0] && strcmp(ed.buf, e->name) && !strpbrk(ed.buf, "/:")) {
            Fs_Join(a, sizeof a, cwd, e->name); Fs_Join(b, sizeof b, cwd, ed.buf);
            if (Fs_Exists(b)) Status("That name is already in use");
            else if (RenameI(a, b)) { char keep[120]; UBegin("Rename"); UPush(U_RENAME, a, b); strncpy(keep, ed.buf, sizeof keep - 1); keep[sizeof keep - 1] = 0; Load(cwd);
                { int i; for (i = 0; i < nvis; i++) if (!strcmp(ents[vis[i]].name, keep)) { selF[vis[i]] = 1; focus = anchor = i; CountSel(); EnsureVisible(i); } } }
            else Status("Couldn't rename");
        }
    }
    dirty = 1;
}

static void ShowProps(void)
{
    char s[40], d[40], t[40];
    int i, cnt = 0; unsigned long long tot = 0; FEntry *e = NULL;
    for (i = 0; i < nents; i++) if (selF[i]) { cnt++; tot += ents[i].size; e = &ents[i]; }
    memset(&dlg, 0, sizeof dlg); dlg.on = 1; dlg.kind = 2;
    if (cnt == 1 && e) {
        FmtSize(e->size, s, sizeof s); FmtDate(e, d, sizeof d); TypeName(e, t, sizeof t);
        snprintf(dlg.l1, sizeof dlg.l1, "%s", e->name);
        if (!e->dir && UI_ProgInfoHook) { dlg.canEdit = 1; Fs_Join(dlg.path, sizeof dlg.path, cwd, e->name); }       /* every file: its comment and switches */
        snprintf(dlg.l2, sizeof dlg.l2, "Type: %s", t);
        snprintf(dlg.l3, sizeof dlg.l3, "Location: %s", cwd);
        snprintf(dlg.l4, sizeof dlg.l4, "%s%s     Modified: %s", e->dir ? "" : "Size: ", e->dir ? "" : s, d);
    } else {
        FmtSize(tot, s, sizeof s);
        snprintf(dlg.l1, sizeof dlg.l1, "%d items selected", cnt);
        snprintf(dlg.l2, sizeof dlg.l2, "Total size: %s", s);
        snprintf(dlg.l3, sizeof dlg.l3, "Location: %s", cwd);
    }
    dirty = 1;
}

static void SaveSettings(void)
{
    Fs_WriteSetting("dark", dark ? "1" : "0"); Fs_WriteSetting("icons", viewIcons ? "1" : "0"); Fs_WriteSetting("info", showInfo ? "1" : "0"); Fs_WriteSetting("classic", classic ? "1" : "0");
    { char b[16]; snprintf(b, sizeof b, "%d", sortKey); Fs_WriteSetting("sort", b); Fs_WriteSetting("desc", sortDesc ? "1" : "0"); }
}

static void SetTheme(int d)
{
    dark = d; CUR = d ? DARK : LIGHT; G_IconShadow(d); LoadRing();
    if (fontIdx > 0 && fontIdx < NSW) {
        u32 c = SW[fontIdx]; int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
        if (!d) { r = r * 80 / 100; g = g * 80 / 100; b = b * 80 / 100; }       /* a bit deeper on the light theme so it stays readable */
        CUR.text = RGB(r, g, b);
    }
    dirty = 1;
}
static struct { int on, x, y; } pal;
static void SetFontIdx(int i) { fontIdx = i; SetTheme(dark); { char b[8]; snprintf(b, sizeof b, "%d", i); Fs_WriteSetting("fontcol", b); } }

/* ------------------------------------------------------------------ commands, menus */
static void Menu_Open(int x, int y, const MItem *it, int n)
{
    int i, wmax = 220, chk = 0;
    memset(&menu, 0, sizeof menu);
    for (i = 0; i < n; i++) if (!it[i].sep && it[i].checked) chk = 1;
    menu.tx = MPADX + (chk ? 20 : 0);
    for (i = 0; i < n; i++) { menu.it[i] = it[i]; if (!it[i].sep) wmax = Maxi(wmax, G_OSW(it[i].label, (int)strlen(it[i].label)) + menu.tx + MPADX + 12); }
    menu.n = n; menu.w = wmax; menu.h = 2 * MPADY;
    for (i = 0; i < n; i++) menu.h += it[i].sep ? MSEP : MROW;
    menu.x = Mini(x, W - menu.w - 6); menu.y = Mini(y, H - menu.h - 6); if (menu.x < 4) menu.x = 4; if (menu.y < 4) menu.y = 4;
    menu.on = 1; menu.hover = -1; dirty = 1;
}
static int MenuItemAt(int x, int y)
{
    int i, cy = menu.y + MPADY;
    if (x < menu.x || x >= menu.x + menu.w) return -1;
    for (i = 0; i < menu.n; i++) {
        int h = menu.it[i].sep ? MSEP : MROW;
        if (y >= cy && y < cy + h) return menu.it[i].sep ? -1 : i;
        cy += h;
    }
    return -1;
}

static void Command(int id);
static void DoSelAction(int id);
static char owProg[8][160]; static int nowp;
static void OpenWithMenu(int x, int y)
{
    static const char *cands[][2] = { { "Text editor", "SYS:Tools/Editor" }, { "MultiView (viewer)", "SYS:Utilities/MultiView" }, { "Text viewer", "SYS:Utilities/More" },
                                      { "Shell editor", "C:Ed" }, { "Directory Surfer", "SYS:Tools/DirectorySurfer" } };
    MItem it[10]; int n = 0, i; static char lbl[8][64];
    nowp = 0;
    for (i = 0; i < 5 && nowp < 7; i++) if (Fs_Exists(cands[i][1])) {
        strncpy(owProg[nowp], cands[i][1], 159); strncpy(lbl[nowp], cands[i][0], 63);
        it[n++] = (MItem){ lbl[nowp], C_OW0 + nowp, 1, 0, 0 }; nowp++;
    }
    if (n) it[n++] = (MItem){ "", 0, 0, 1, 0 };
    it[n++] = (MItem){ "Choose program...", C_OWOTHER, 1, 0, 0 };
    Menu_Open(x, y, it, n);
}
static void RunWith(const char *prog)
{
    char p[512];
    if (focus < 0 || focus >= nvis) return;
    Fs_Join(p, sizeof p, cwd, ents[vis[focus]].name);
    Fs_OpenWith(prog, p); Status("Opening...");
}

/* ---- Compress / Decompress is switched off for the important system drawers and everything in them ---- */
static const char *SysDrawerPart(const char *path, char *vol, int vsz)        /* "DH0:Libs/x" -> vol "DH0:", returns "Libs" if it names a system drawer of a boot volume */
{
    static char first[108]; const char *c = strchr(path, ':'), *r; size_t n, k = 0; char t[300]; int i;
    if (!c) return NULL;
    n = (size_t)(c - path) + 1; if (n >= (size_t)vsz) return NULL;
    memcpy(vol, path, n); vol[n] = 0;
    for (r = c + 1; *r && *r != '/' && k < sizeof first - 1; r++) first[k++] = *r;
    first[k] = 0;
    if (!first[0]) return NULL;
    for (i = 0; SYSDRAWERS[i]; i++) if (!strcasecmp(first, SYSDRAWERS[i])) break;
    if (!SYSDRAWERS[i]) return NULL;
    snprintf(t, sizeof t, "%sC", vol); if (!Fs_IsDir(t)) return NULL;                    /* only the boot volume: it holds C, Libs and Devs */
    snprintf(t, sizeof t, "%sLibs", vol); if (!Fs_IsDir(t)) return NULL;
    snprintf(t, sizeof t, "%sDevs", vol); if (!Fs_IsDir(t)) return NULL;
    return first;
}
static int SysPathProtected(const char *path, int allowRoot)
{
    char vol[64], d[600];
    if (SysDrawerPart(path, vol, sizeof vol)) return 1;
    strncpy(d, path, sizeof d - 1); d[sizeof d - 1] = 0;
    if (allowRoot && !Fs_Parent(d)) return 0;                                  /* the root of a volume holds the user's own files too */
    return Fs_IsSystemPath(path);
}
static int ArcProtected(void)
{
    char p[600]; int i;
    if (!cwd[0] || InArc() || RootLocked()) return 1;
    if (SysPathProtected(cwd, 1)) return 1;
    for (i = 0; i < nents; i++) if (selF[i]) { Fs_Join(p, sizeof p, cwd, ents[i].name); if (SysPathProtected(p, 0)) return 1; }
    return 0;
}
static int ArcSelAllArchives(void)
{
    int i, sel = 0, arcs = 0;
    for (i = 0; i < nents; i++) if (selF[i]) { sel++; if (!ents[i].dir && Arc_Kind(ents[i].name)) arcs++; }
    return sel && arcs == sel;
}

static void ContextMenu(int x, int y, int onItem)
{
    MItem it[24]; int n = 0;
    if (!cwd[0]) return;
    if (onItem && nsel) {
        int one = nsel == 1 && focus >= 0 && focus < nvis, isDir = one && ents[vis[focus]].dir;
        if (InArc()) {
            it[n++] = (MItem){ "Open", C_OPEN, one, 0, 0 };
            it[n++] = (MItem){ "Preview", C_PREVIEW, one, 0, 0 };
            it[n++] = (MItem){ "", 0, 0, 1, 0 };
            it[n++] = (MItem){ "Extract here", C_AXSEL, 1, 0, 0 };
            it[n++] = (MItem){ "Extract everything here", C_AXALL, 1, 0, 0 };
            it[n++] = (MItem){ "Copy", C_COPY, 1, 0, 0 };
            Menu_Open(x, y, it, n); return;
        }
        it[n++] = (MItem){ viewMode ? "Open" : "Execute", C_OPEN, one && !isDir, 0, 0 };
        it[n++] = (MItem){ "Preview", C_PREVIEW, one, 0, 0 };
        if (viewMode) it[n++] = (MItem){ "Show in its drawer", C_SHOWDIR, one, 0, 0 };
        it[n++] = (MItem){ "Open in new tab", C_TABOPEN, isDir, 0, 0 };
        it[n++] = (MItem){ "Execute with...", C_OPENWITH, one && !isDir, 0, 0 };
        it[n++] = (MItem){ "Open in CLine", C_CLINE, isDir, 0, 0 };
        it[n++] = (MItem){ "", 0, 0, 1, 0 };
        it[n++] = (MItem){ "Cut", C_CUT, 1, 0, 0 };
        it[n++] = (MItem){ "Copy", C_COPY, 1, 0, 0 };
        it[n++] = (MItem){ "Paste", C_PASTE, nclip > 0, 0, 0 };
        it[n++] = (MItem){ ArcSelAllArchives() ? "Decompress" : "Compress", C_ARCHIVE, !ArcProtected(), 0, 0 };
        it[n++] = (MItem){ "", 0, 0, 1, 0 };
        it[n++] = (MItem){ "Put shortcut on Workbench", C_LEAVEOUT, 1, 0, 0 };
        it[n++] = (MItem){ "Remove shortcut from Workbench", C_PUTAWAY, 1, 0, 0 };
        it[n++] = (MItem){ "", 0, 0, 1, 0 };
        it[n++] = (MItem){ "Info", C_PROPS, 1, 0, 0 };
        it[n++] = (MItem){ "Size and checksums...", C_USAGE, one, 0, 0 };
        it[n++] = (MItem){ "Tag...", C_TAGMENU, 1, 0, 0 };
        it[n++] = (MItem){ "Snapshot", C_SNAP, 1, 0, 0 };
        it[n++] = (MItem){ "Rename", C_RENAME, nsel == 1 && !viewMode, 0, 0 };
        it[n++] = (MItem){ "Erase", C_DELETE, 1, 0, 0 };
        it[n++] = (MItem){ "Erase permanently", C_DELPERM, 1, 0, 0 };
    } else {
        if (InArc()) {
            it[n++] = (MItem){ "Extract everything here", C_AXALL, 1, 0, 0 };
            it[n++] = (MItem){ "Select all", C_SELALL, 1, 0, 0 };
            it[n++] = (MItem){ "", 0, 0, 1, 0 };
            it[n++] = (MItem){ "Refresh", C_REFRESH, 1, 0, 0 };
            Menu_Open(x, y, it, n); return;
        }
        it[n++] = (MItem){ "New drawer", C_NEW, !viewMode, 0, 0 };
        it[n++] = (MItem){ "New tab", C_TABNEW, ntabs < MAXTABS, 0, 0 };
        it[n++] = (MItem){ "Open CLine here", C_CLINEHERE, 1, 0, 0 };
        it[n++] = (MItem){ "Paste", C_PASTE, nclip > 0 && !viewMode, 0, 0 };
        it[n++] = (MItem){ "Select all", C_SELALL, 1, 0, 0 };
        it[n++] = (MItem){ "", 0, 0, 1, 0 };
        it[n++] = (MItem){ "Sort by", C_SORT, 1, 0, 0 };
        it[n++] = (MItem){ viewIcons ? "Details view" : "Icons view", C_VIEW, 1, 0, 0 };
        it[n++] = (MItem){ "Refresh", C_REFRESH, 1, 0, 0 };
    }
    Menu_Open(x, y, it, n);
}

static void SortMenu(int x, int y)
{
    MItem it[8] = {
        { "Name", C_SORTN, 1, 0, 0 }, { "Date modified", C_SORTD, 1, 0, 0 }, { "Type", C_SORTT, 1, 0, 0 }, { "Size", C_SORTS, 1, 0, 0 },
        { "", 0, 0, 1, 0 }, { "Ascending", C_ASC, 1, 0, 0 }, { "Descending", C_DESC, 1, 0, 0 } };
    it[sortKey].checked = 1; it[sortDesc ? 6 : 5].checked = 1;
    Menu_Open(x, y, it, 7);
}


/* ------------------------------------------------------------------ archives (right-click > Compress / Decompress) */
static const char *arcVerb = "Working";
static char arcMsg[320];
static unsigned long arcLast;
static void ArcProg(const char *what)                 /* progress from arc.c: keeps the window alive during long jobs */
{
    unsigned long t = Fs_Ms();
    if (t - arcLast < 60) return;
    arcLast = t;
    if (what) snprintf(pg.name, sizeof pg.name, "%s", what);
    pg.tot = Arc_Tot; pg.indet = Arc_Tot == 0; pg.cur = Arc_Cur;
    Redraw();
}
static void ShowMsg(const char *title, const char *msg)       /* message box, text wrapped over up to three lines */
{
    char *ln[3]; int li = 0, maxw = 312; const char *p = msg;
    memset(&dlg, 0, sizeof dlg); dlg.on = 1; dlg.kind = 3; dlg.hover = -1;
    snprintf(dlg.l1, sizeof dlg.l1, "%s", title);
    ln[0] = dlg.l2; ln[1] = dlg.l3; ln[2] = dlg.l4;
    while (*p && li < 3) {
        char w[200]; int wl = 0; size_t cur = strlen(ln[li]);
        while (*p == ' ') p++;
        while (*p && *p != ' ' && wl < 150) w[wl++] = *p++;
        w[wl] = 0;
        if (!wl) break;
        if (cur && G_TextW(ln[li], (int)cur) + G_TextW(" ", 1) + G_TextW(w, wl) > maxw) { li++; cur = 0; if (li >= 3) break; }
        if (cur) { ln[li][cur++] = ' '; ln[li][cur] = 0; }
        if (cur + (size_t)wl < 290) { memcpy(ln[li] + cur, w, (size_t)wl); ln[li][cur + (size_t)wl] = 0; }
    }
    dirty = 1;
}
static char arcDir[600]; static char arcNames[256][108]; static int arcN, arcMode; static UIArcInfo arcInfo;
void (*UI_ArcHook)(const UIArcInfo *info);
static void ArchiveOpen(const char *note)                  /* right-click > Compress / Decompress: the Zune window asks how */
{
    int i, arcs = 0; char p[600], sz[40]; const FEntry *fe = NULL;
    if (!cwd[0] || !nsel) return;
    if (ArcProtected()) { Status("Compress and Decompress are switched off for the important system drawers"); return; }
    if (!UI_ArcHook) { Status("The Compress / Decompress window is not available"); return; }
    memset(&arcInfo, 0, sizeof arcInfo); arcN = 0;
    strncpy(arcDir, cwd, sizeof arcDir - 1); arcDir[sizeof arcDir - 1] = 0;
    for (i = 0; i < nents && arcN < 256; i++) if (selF[i]) {
        if (!arcN) { fe = &ents[i]; Fs_Join(p, sizeof p, cwd, ents[i].name); FmtSize(ents[i].size, sz, sizeof sz); }
        strncpy(arcNames[arcN], ents[i].name, 107); arcNames[arcN][107] = 0; arcN++;
        if (!ents[i].dir && Arc_Kind(ents[i].name)) arcs++;
    }
    arcMode = arcs == arcN ? 1 : 0;
    arcInfo.mode = arcMode; arcInfo.count = arcN;
    if (arcMode) {
        int k, enc = 0;
        for (k = 0; k < arcN; k++) { char q[600]; int e; Fs_Join(q, sizeof q, arcDir, arcNames[k]); e = Arc_Probe(q); if (e > enc || (e < 0 && enc == 0)) enc = e; }
        arcInfo.encrypted = enc; arcInfo.kind = Arc_Kind(arcNames[0]);
        Arc_Stem(arcNames[0], arcInfo.stem, sizeof arcInfo.stem); if (!arcInfo.stem[0]) strcpy(arcInfo.stem, "Extracted");
        if (arcN == 1 && fe) { char t[60]; TypeName(fe, t, sizeof t); snprintf(arcInfo.summary, sizeof arcInfo.summary, "%s    %s    %s", arcNames[0], t, sz); }
        else snprintf(arcInfo.summary, sizeof arcInfo.summary, "%d archives", arcN);
    } else {
        if (arcN == 1) { if (Fs_IsDir(p)) snprintf(arcInfo.stem, sizeof arcInfo.stem, "%s", arcNames[0]); else Arc_Stem(arcNames[0], arcInfo.stem, sizeof arcInfo.stem); }
        if (!arcInfo.stem[0]) snprintf(arcInfo.stem, sizeof arcInfo.stem, "Archive");
        if (arcN == 1) snprintf(arcInfo.summary, sizeof arcInfo.summary, "%s", arcNames[0]);
        else snprintf(arcInfo.summary, sizeof arcInfo.summary, "%d items", arcN);
    }
    if (note) snprintf(arcInfo.note, sizeof arcInfo.note, "%s", note);
    snprintf(arcInfo.where, sizeof arcInfo.where, "%s", arcDir);
    UI_ArcHook(&arcInfo);
}
static void ArcRunImpl(const UIArcOpts *o, int *needPw)
{
    char err[300], first[300], msg[320], ap[600], dest[600], out[600]; int i, ok = 0, bad = 0, tot = 0, skipped = 0, failed = 0;
    const char *pw = o->password[0] ? o->password : NULL;
    err[0] = first[0] = 0; arcLast = 0; Arc_Progress = ArcProg; *needPw = 0;
    PgBegin("Working", 0);
    if (arcMode == 1) {
        arcVerb = "Extracting"; snprintf(pg.title, sizeof pg.title, "Decompressing");
        for (i = 0; i < arcN; i++) {
            Fs_Join(ap, sizeof ap, arcDir, arcNames[i]);
            snprintf(pg.name, sizeof pg.name, "%s", arcNames[i]); pg.cur = 0; pg.tot = 0; pg.indet = 1; PgPoke(1);
            if (!Fs_Exists(ap)) { bad++; if (!first[0]) strcpy(first, "The archive is no longer there."); continue; }
            if (o->toNewDrawer) {
                char stem[120];
                Arc_Stem(arcNames[i], stem, sizeof stem); if (!stem[0]) strcpy(stem, "Extracted");
                UniqueName(arcDir, stem, dest, sizeof dest, "");
                if (!Fs_MkDir(dest)) { bad++; if (!first[0]) strcpy(first, "Could not make the new drawer here."); continue; }
            } else { strncpy(dest, arcDir, sizeof dest - 1); dest[sizeof dest - 1] = 0; }
            err[0] = 0;
            if (Arc_Extract2(ap, dest, pw, err, sizeof err)) { ok++; tot += Arc_Done; skipped += Arc_Skipped; failed += Arc_Failed; if (err[0] && !first[0]) strcpy(first, err); }
            else {
                bad++; if (Arc_NeedPassword) *needPw = 1;
                if (!first[0]) strcpy(first, err[0] ? err : "Could not extract this archive.");
                if (o->toNewDrawer) { FEntry *le; int ln; if (Fs_List(dest, &le, &ln)) { if (!ln) Fs_Delete(dest); free(le); } }
            }
        }
        if (bad && !*needPw) ShowMsg(ok ? "Some archives were not decompressed" : "Could not decompress", first);
        else if (!bad && failed && first[0]) ShowMsg("Decompressed, with problems", first);
        if (bad) snprintf(msg, sizeof msg, *needPw ? "The password is missing or wrong" : "Decompress failed");
        else if (tot || skipped) snprintf(msg, sizeof msg, "Decompressed %d item%s%s", tot, tot == 1 ? "" : "s", skipped ? ", skipped files that already exist" : "");
        else snprintf(msg, sizeof msg, "Decompressed");
    } else {
        const char *names[256]; int n = 0, fmt = o->fmt ? o->fmt : AC_LHA; char base[160], nm[260]; size_t bl;
        arcVerb = "Adding"; snprintf(pg.title, sizeof pg.title, "Compressing");
        for (i = 0; i < arcN; i++) { Fs_Join(ap, sizeof ap, arcDir, arcNames[i]); if (Fs_Exists(ap)) names[n++] = arcNames[i]; }
        snprintf(base, sizeof base, "%s", o->name[0] ? o->name : "Archive");
        for (i = 0; base[i]; i++) if (base[i] == '/' || base[i] == ':') base[i] = '_';
        bl = strlen(base); { const char *ex = Arc_CreateExt(fmt); size_t el = strlen(ex); if (bl > el && !strcasecmp(base + bl - el, ex)) base[bl - el] = 0; }
        if (!base[0]) snprintf(base, sizeof base, "Archive");
        snprintf(nm, sizeof nm, "%s%s", base, Arc_CreateExt(fmt)); UniqueName(arcDir, nm, out, sizeof out, "");
        snprintf(pg.name, sizeof pg.name, "%s", Fs_FilePart(out)); PgPoke(1);
        if (!n) { snprintf(msg, sizeof msg, "Could not make the archive"); ShowMsg("Could not make the archive", "The items are no longer there."); }
        else if (Arc_Create2(fmt, arcDir, names, n, out, pw, err, sizeof err)) {
            snprintf(msg, sizeof msg, "Made %s", Fs_FilePart(out));
            if (Arc_Failed) { snprintf(first, sizeof first, "%d item%s could not be added. %s", Arc_Failed, Arc_Failed == 1 ? "" : "s", err[0] ? err : ""); ShowMsg("Archive made, with problems", first); }
        } else { snprintf(msg, sizeof msg, "Could not make the archive"); ShowMsg("Could not make the archive", err[0] ? err : "Unknown error."); }
    }
    Arc_Progress = NULL; PgEnd();
    strncpy(arcMsg, msg, sizeof arcMsg - 1); arcMsg[sizeof arcMsg - 1] = 0;
}
void UI_ArcRun(const UIArcOpts *o)                       /* called by the Zune window when the button is pressed */
{
    int needPw = 0;
    if (!arcN) return;
    G_Busy(1);                                           /* zZ pointer while compressing / decompressing */
    ArcRunImpl(o, &needPw);
    G_Busy(0);
    Load(cwd);
    Status(arcMsg);                                      /* after Load, which would overwrite it */
    if (needPw && UI_ArcHook) { UIArcInfo again = arcInfo; again.encrypted = 1; snprintf(again.note, sizeof again.note, "%s", o->password[0] ? "That password is wrong. Try again." : "This archive is password protected."); UI_ArcHook(&again); }
}
/* ================================================================== v22 */
static int CiHas(const char *h, const char *n)
{
    size_t i, hl = strlen(h), nl = strlen(n);
    if (!nl) return 1;
    for (i = 0; i + nl <= hl; i++) { size_t k; for (k = 0; k < nl; k++) if (tolower((unsigned char)h[i + k]) != tolower((unsigned char)n[k])) break; if (k == nl) return 1; }
    return 0;
}
static int IsSysVolRoot(const char *path)          /* the root of the boot volume: it holds the C, Libs and Devs drawers */
{
    size_t n = strlen(path); char t[600];
    if (!n || path[n - 1] != ':') return 0;
    snprintf(t, sizeof t, "%sC", path); if (!Fs_IsDir(t)) return 0;
    snprintf(t, sizeof t, "%sLibs", path); if (!Fs_IsDir(t)) return 0;
    snprintf(t, sizeof t, "%sDevs", path); return Fs_IsDir(t);
}

/* ---------------------------------------------------------------- trash + undo */
static int InTrash(const char *p) { return CiHas(p, "SanpTrash"); }
static int TrashMove(const char *path, char *out, int osz)          /* the item (and its icon) goes into <volume>:SanpTrash; 1 ok */
{
    char root[300], dir[320]; const char *c = strchr(path, ':'); size_t n;
    if (!c) return 0;
    n = (size_t)(c - path) + 1; if (n >= sizeof root) return 0;
    memcpy(root, path, n); root[n] = 0;
    snprintf(dir, sizeof dir, "%sSanpTrash", root);
    if (!Fs_IsDir(dir) && !Fs_MkDir(dir)) return 0;
    UniqueName(dir, Fs_FilePart(path), out, osz, "Deleted");
    return MoveI(path, out);
}
static void UTrim(void)
{
    while (nund > 400) {
        int g = und[0].grp, k = 0;
        while (k < nund && und[k].grp == g) { free(und[k].a); free(und[k].b); k++; }
        memmove(und, und + k, sizeof(UEnt) * (size_t)(nund - k)); nund -= k;
    }
}
static void UBegin(const char *label) { undGrp++; snprintf(undLabel[undGrp & 63], 64, "%s", label); }
static void UPush(int type, const char *a, const char *b)
{
    if (nund == capund) { UEnt *nu = (UEnt *)realloc(und, sizeof(UEnt) * (size_t)(capund ? capund * 2 : 64)); if (!nu) return; und = nu; capund = capund ? capund * 2 : 64; }
    und[nund].type = type; und[nund].grp = undGrp; und[nund].a = strdup(a ? a : ""); und[nund].b = strdup(b ? b : ""); nund++;
    UTrim();
}
static void DoUndo(void)
{
    int g, ok = 0, bad = 0; char lab[64], s[160];
    if (!nund) { Status("Nothing to undo"); return; }
    g = und[nund - 1].grp; snprintf(lab, sizeof lab, "%s", undLabel[g & 63]);
    G_Busy(1);
    { int first = nund, nr = 0, k;                       /* several renames in one step (batch rename): go through temporary names so shifts and swaps can't clash */
      while (first > 0 && und[first - 1].grp == g) first--;
      for (k = first; k < nund; k++) if (und[k].type == U_RENAME) nr++;
      if (nr > 1) {
          static int useq;
          char tmpn[600]; useq++;
          for (k = first; k < nund; k++) if (und[k].type == U_RENAME && Fs_Exists(und[k].b)) {
              char d[560], t[80]; snprintf(d, sizeof d, "%s", und[k].b); Fs_Parent(d); snprintf(t, sizeof t, ".sbu%d_%d", useq, k);
              Fs_Join(tmpn, sizeof tmpn, d, t);
              if (RenameI(und[k].b, tmpn)) { free(und[k].b); und[k].b = strdup(tmpn); }
          }
      }
    }
    while (nund && und[nund - 1].grp == g) {
        UEnt *u = &und[--nund]; char dst[560], dir[560], t[560];
        switch (u->type) {
        case U_RENAME: case U_MOVE: case U_TRASH:
            if (!Fs_Exists(u->b)) { bad++; break; }
            if (Fs_Exists(u->a)) { snprintf(dir, sizeof dir, "%s", u->a); Fs_Parent(dir); UniqueName(dir, Fs_FilePart(u->a), dst, sizeof dst, "Restored"); }
            else snprintf(dst, sizeof dst, "%s", u->a);
            if (MoveI(u->b, dst)) ok++; else bad++;
            break;
        case U_COPY:
            if (Fs_Exists(u->b) && TrashMove(u->b, t, sizeof t)) ok++; else bad++;
            break;
        case U_MKDIR: {
            FEntry *e = NULL; int n = 0;
            if (Fs_IsDir(u->b) && Fs_List(u->b, &e, &n) && n == 0) { DeleteI(u->b); ok++; } else bad++;
            free(e);
        } break;
        }
        free(u->a); free(u->b);
    }
    G_Busy(0);
    Reload();
    if (bad) snprintf(s, sizeof s, "Undid \"%s\": %d done, %d could not be undone", lab, ok, bad); else snprintf(s, sizeof s, "Undid \"%s\"", lab);
    Status(s);
}

/* ---------------------------------------------------------------- colour tags */
static void DoTag(int tag)
{
    int i, ok = 0, bad = 0; char p[600], s[120];
    if (!nsel || !cwd[0] || InArc()) return;
    if (RootLocked()) { Status(LOCKED_MSG); return; }
    G_Busy(1);
    for (i = 0; i < nents; i++) if (selF[i]) {
        Fs_Join(p, sizeof p, cwd, ents[i].name);
        if (Fs_SetTag(p, tag)) { ents[i].tag = tag; ok++; } else bad++;
    }
    G_Busy(0);
    if (bad && !ok) Status("This disk can't keep tags (it has no file comments)");
    else { snprintf(s, sizeof s, tag ? "%d item%s tagged %s" : "%d item%s: tag removed", ok, ok == 1 ? "" : "s", TAGLBL[tag]); Status(s); }
    dirty = 1;
}
static void TagMenu(int x, int y, int find)
{
    MItem it[8]; int n = 0, k;
    for (k = find ? 1 : 0; k <= TAGN; k++) {
        int all = 0;
        if (!find && nsel) { int i; all = 1; for (i = 0; i < nents; i++) if (selF[i] && ents[i].tag != k) all = 0; }
        it[n++] = (MItem){ TAGLBL[k], (find ? C_TAGF1 + k - 1 : C_TAG0 + k), 1, 0, all };
    }
    Menu_Open(x, y, it, n);
}

/* ---------------------------------------------------------------- results: search, recent files, duplicates */
static FEntry *ra; static int rn, rcap, rStop; static unsigned long rScanned;
static void ResStart(void) { free(ra); ra = NULL; rn = rcap = 0; rStop = 0; rScanned = 0; }
static int rLong;                                                   /* results left out because their path is too long to list */
static void ResAdd(const char *name, const FEntry *src)
{
    if (strlen(name) >= sizeof ra[0].name) { rLong++; return; }
    if (rn == rcap) { FEntry *na = (FEntry *)realloc(ra, sizeof(FEntry) * (size_t)(rcap ? rcap * 2 : 256)); if (!na) { rStop = 1; return; } ra = na; rcap = rcap ? rcap * 2 : 256; }
    ra[rn] = *src; snprintf(ra[rn].name, sizeof ra[rn].name, "%s", name); rn++;
}
static void ResFinish(int keepOrder, const char *msg)
{
    free(ents); ents = ra; nents = rn; ra = NULL; rn = rcap = 0;
    free(selF); selF = (char *)calloc((size_t)nents + 1, 1);
    nsel = 0; anchor = focus = -1; scroll = 0; filter[0] = 0;
    viewMode = 1; resKeepOrder = keepOrder; startEnt = -1;
    Rebuild(); Layout(); SetTitle(); Status(msg);
}
static void ResPrune(void)                          /* after erasing or moving: drop the entries that are gone */
{
    int i, k = 0; char p[600];
    for (i = 0; i < nents; i++) { Fs_Join(p, sizeof p, cwd, ents[i].name); if (Fs_Exists(p)) ents[k++] = ents[i]; }
    nents = k; free(selF); selF = (char *)calloc((size_t)nents + 1, 1); nsel = 0; anchor = focus = -1;
    Rebuild(); { char s[80]; snprintf(s, sizeof s, "%d items", nvis); Status(s); }
}
static void Reload(void) { if (viewMode) ResPrune(); else Load(cwd); }

typedef struct { char w[6][48]; int nw, kind, hasMin, hasMax, tag; unsigned long long mn, mx; char ext[12]; } Query;
static unsigned long long ParseSize(const char *s)
{
    char *e; double v = strtod(s, &e);
    if (!strncasecmp(e, "k", 1)) v *= 1024.0; else if (!strncasecmp(e, "m", 1)) v *= 1048576.0; else if (!strncasecmp(e, "g", 1)) v *= 1073741824.0;
    return v < 0 ? 0 : (unsigned long long)v;
}
static void ParseQuery(const char *s, Query *q)
{
    char tok[80]; int n;
    memset(q, 0, sizeof *q);
    while (*s) {
        n = 0; while (*s == ' ') s++;
        while (*s && *s != ' ' && n < 79) tok[n++] = *s++;
        tok[n] = 0; if (!n) break;
        if (!strncasecmp(tok, "kind:", 5)) {
            static const char *const kn[] = { "", "image", "text", "audio", "video", "archive", "code", "app", "folder", "file" }; int k;
            for (k = 1; k < 10; k++) if (!strcasecmp(tok + 5, kn[k]) || (k == 8 && !strcasecmp(tok + 5, "drawer"))) q->kind = k;
        } else if (!strncasecmp(tok, "size:", 5) && (tok[5] == '>' || tok[5] == '<')) {
            const char *v = tok + 6; if (*v == '=') v++;
            if (tok[5] == '>') { q->hasMin = 1; q->mn = ParseSize(v); } else { q->hasMax = 1; q->mx = ParseSize(v); }
        } else if (!strncasecmp(tok, "tag:", 4)) {
            int k; q->tag = -1;
            for (k = 1; k <= TAGN; k++) if (!strcasecmp(tok + 4, FS_TAGNAMES[k])) q->tag = k;
            if (!strcasecmp(tok + 4, "any")) q->tag = 99;
        } else if (!strncasecmp(tok, "ext:", 4)) {
            const char *x = tok + 4; if (*x == '.') x++; snprintf(q->ext, sizeof q->ext, "%s", x);
        } else if (q->nw < 6) snprintf(q->w[q->nw++], sizeof q->w[0], "%s", tok);
    }
}
static int KindMatch(int k, const FEntry *e)
{
    int ik = KindOf(e);
    switch (k) {
    case 1: return ik == IK_IMAGE; case 2: return ik == IK_TEXT; case 3: return ik == IK_AUDIO;
    case 4: return !e->dir && ExtIs(Ext(e->name), "mp4 mkv avi webm mov wmv flv mpg mpeg m4v ogv");
    case 5: return ik == IK_ARCHIVE; case 6: return ik == IK_CODE; case 7: return !e->dir && e->exe && ik == IK_APP;
    case 8: return e->dir; case 9: return !e->dir;
    }
    return 1;
}
static int QMatch(const Query *q, const FEntry *e)
{
    int i;
    if (q->kind && !KindMatch(q->kind, e)) return 0;
    if (q->hasMin && (e->dir || e->size < q->mn)) return 0;
    if (q->hasMax && (e->dir || e->size > q->mx)) return 0;
    if (q->tag == -1) return 0;
    if (q->tag == 99 && !e->tag) return 0;
    if (q->tag > 0 && q->tag < 99 && e->tag != q->tag) return 0;
    if (q->ext[0] && (e->dir || strcasecmp(Ext(e->name), q->ext))) return 0;
    for (i = 0; i < q->nw; i++) if (!CiHas(e->name, q->w[i])) return 0;
    return 1;
}
static void SearchWalk(const char *dir, const char *rel, const Query *q, int depth, int sysroot)
{
    FEntry *l = NULL; int n = 0, i;
    if (rStop || depth > 14 || !Fs_List(dir, &l, &n)) return;
    for (i = 0; i < n && !rStop; i++) {
        FEntry *e = &l[i]; char r2[560], sub[600];
        if (!showInfo && !e->dir && IsInfoName(e->name)) continue;
        if (!showSys && SystemHidden(e, depth == 0 && sysroot)) continue;
        if (rel[0]) snprintf(r2, sizeof r2, "%s/%s", rel, e->name); else snprintf(r2, sizeof r2, "%s", e->name);
        if (QMatch(q, e)) { ResAdd(r2, e); if (rn >= 5000) rStop = 1; }
        if (e->dir && !rStop) { Fs_Join(sub, sizeof sub, dir, e->name); SearchWalk(sub, r2, q, depth + 1, sysroot); }
        if ((++rScanned & 127) == 0) { snprintf(pg.name, sizeof pg.name, "%s", dir); PgPoke(0); }
    }
    free(l);
}
static void DoSearch(const char *text)
{
    Query q; char msg[200];
    if (!cwd[0]) { Status("Open a drawer first, then search in it"); return; }
    if (InArc()) { Status("Searching inside an archive is not possible: extract it first"); return; }
    if (!text[0]) { Status("Type what to search for. You can add kind:image, size:>1mb, ext:png, tag:red"); return; }
    ParseQuery(text, &q);
    ResStart(); rLong = 0; G_Busy(1); PgBegin("Searching", 0);
    SearchWalk(cwd, "", &q, 0, IsSysVolRoot(cwd));
    PgEnd(); G_Busy(0);
    snprintf(resTitle, sizeof resTitle, "Search \"%.60s\" in %.100s", text, cwd);
    if (!rn) snprintf(msg, sizeof msg, "Nothing found for \"%.60s\"", text);
    else snprintf(msg, sizeof msg, "%d items found%s - click the address bar to go back", rn, rStop ? " (stopped at the first 5000)" : "");
    if (rLong && rn) { size_t L = strlen(msg); snprintf(msg + L, sizeof msg - L, "; %d with very long paths left out", rLong); }
    ResFinish(0, msg);
}

static int StatPath(const char *path, FEntry *out)     /* the listing data of one item, via its parent drawer */
{
    char par[600]; FEntry *l = NULL; int n = 0, i, found = 0;
    snprintf(par, sizeof par, "%s", path); if (!Fs_Parent(par)) return 0;
    if (!Fs_List(par, &l, &n)) return 0;
    for (i = 0; i < n; i++) if (!strcasecmp(l[i].name, Fs_FilePart(path))) { *out = l[i]; found = 1; break; }
    free(l); return found;
}
static void RecentAdd(const char *path)
{
    static char buf[4200]; char nb[4200]; char *p, *q; int cnt = 1;
    if (!path[0] || strchr(path, '|') || CiHas(path, "SurferView") || IsArcPath(path)) return;
    buf[0] = 0; Fs_ReadSetting("recent", buf, sizeof buf - 1);
    snprintf(nb, sizeof nb, "%s", path);
    for (p = buf; *p && cnt < 30; ) {
        size_t l; q = strchr(p, '|'); l = q ? (size_t)(q - p) : strlen(p);
        if (l && (l != strlen(path) || strncasecmp(p, path, l))) {
            if (strlen(nb) + l + 2 < sizeof nb) { strcat(nb, "|"); strncat(nb, p, l); cnt++; }
        }
        if (!q) break; p = q + 1;
    }
    Fs_WriteSetting("recent", nb);
}
static void ShowRecent(void)
{
    static char buf[4200]; char *p, *q; char t[600]; FEntry e; char msg[100];
    if (!cwd[0]) GoTo(wsPath, 1);
    buf[0] = 0; Fs_ReadSetting("recent", buf, sizeof buf - 1);
    ResStart();
    for (p = buf; *p; ) {
        size_t l; q = strchr(p, '|'); l = q ? (size_t)(q - p) : strlen(p);
        if (l && l < sizeof t) { memcpy(t, p, l); t[l] = 0; if (StatPath(t, &e)) ResAdd(t, &e); }
        if (!q) break; p = q + 1;
    }
    snprintf(resTitle, sizeof resTitle, "Recent files");
    snprintf(msg, sizeof msg, rn ? "%d recent files, newest first" : "No recent files yet: files you open from here show up in this list", rn);
    ResFinish(1, msg);
}

typedef struct { FEntry e; char key[72]; } DupF;
static DupF *dupa; static int dupn, dupcap; static int dupStop;
static void DupWalk(const char *dir, const char *rel, int depth, int sysroot)
{
    FEntry *l = NULL; int n = 0, i;
    if (dupStop || depth > 14 || !Fs_List(dir, &l, &n)) return;
    for (i = 0; i < n && !dupStop; i++) {
        FEntry *e = &l[i]; char r2[560], sub[600];
        if (IsInfoName(e->name) && !e->dir) continue;
        if (!showSys && SystemHidden(e, depth == 0 && sysroot)) continue;
        if (rel[0]) snprintf(r2, sizeof r2, "%s/%s", rel, e->name); else snprintf(r2, sizeof r2, "%s", e->name);
        if (!e->dir && e->size > 0 && strlen(r2) < sizeof e->name) {
            if (dupn == dupcap) { DupF *nd = (DupF *)realloc(dupa, sizeof(DupF) * (size_t)(dupcap ? dupcap * 2 : 512)); if (!nd) { dupStop = 1; break; } dupa = nd; dupcap = dupcap ? dupcap * 2 : 512; }
            dupa[dupn].e = *e; snprintf(dupa[dupn].e.name, sizeof dupa[dupn].e.name, "%s", r2); dupa[dupn].key[0] = 0; dupn++;
            if (dupn >= 40000) dupStop = 1;
        }
        if (e->dir && !dupStop) { Fs_Join(sub, sizeof sub, dir, e->name); DupWalk(sub, r2, depth + 1, sysroot); }
        if ((++rScanned & 127) == 0) { snprintf(pg.name, sizeof pg.name, "%s", dir); PgPoke(0); }
    }
    free(l);
}
static int DupBySize(const void *a, const void *b) { const DupF *x = (const DupF *)a, *y = (const DupF *)b; return x->e.size < y->e.size ? 1 : x->e.size > y->e.size ? -1 : strcmp(x->key, y->key) ? strcmp(x->key, y->key) : strcasecmp(x->e.name, y->e.name); }
static int HashProg(unsigned long long done, unsigned long long total) { (void)done; (void)total; PgPoke(0); return 1; }
static void DoDuplicates(void)
{
    int i, j, groups = 0, kept = 0; unsigned long long wasted = 0; char msg[160];
    if (!cwd[0] || InArc()) { Status("Open a drawer first, then look for duplicates in it"); return; }
    dupn = 0; dupStop = 0; rScanned = 0;
    G_Busy(1); PgBegin("Looking for duplicate files", 0);
    DupWalk(cwd, "", 0, IsSysVolRoot(cwd));
    qsort(dupa, (size_t)dupn, sizeof(DupF), DupBySize);          /* biggest first; equal sizes are next to each other */
    for (i = 0; i < dupn; ) {                                     /* 1: same size -> compare the first 64 KB */
        for (j = i; j < dupn && dupa[j].e.size == dupa[i].e.size; j++) ;
        if (j - i > 1) for (; i < j; i++) { char p[600], h[24]; Fs_Join(p, sizeof p, cwd, dupa[i].e.name); snprintf(pg.name, sizeof pg.name, "%s", dupa[i].e.name); PgPoke(0);
            if (Hash_Head(p, 65536, h, sizeof h)) snprintf(dupa[i].key, sizeof dupa[i].key, "%s", h); else snprintf(dupa[i].key, sizeof dupa[i].key, "!%d", i); }
        else { dupa[i].key[0] = '!'; dupa[i].key[1] = 0; i = j; }
    }
    qsort(dupa, (size_t)dupn, sizeof(DupF), DupBySize);
    for (i = 0; i < dupn; ) {                                     /* 2: same size + same start -> the whole file */
        for (j = i; j < dupn && dupa[j].e.size == dupa[i].e.size && !strcmp(dupa[j].key, dupa[i].key); j++) ;
        if (j - i > 1 && dupa[i].key[0] != '!') {
            if (dupa[i].e.size > 65536) for (; i < j; i++) { char p[600], h[72]; Fs_Join(p, sizeof p, cwd, dupa[i].e.name); snprintf(pg.name, sizeof pg.name, "%s", dupa[i].e.name); PgPoke(0);
                if (Hash_File(p, HA_SHA256, h, sizeof h, HashProg)) snprintf(dupa[i].key, sizeof dupa[i].key, "%s", h); else snprintf(dupa[i].key, sizeof dupa[i].key, "!x%d", i); }
            else i = j;
        } else i = j;
    }
    qsort(dupa, (size_t)dupn, sizeof(DupF), DupBySize);
    ResStart();
    for (i = 0; i < dupn; ) {                                     /* collect the groups of two or more */
        for (j = i; j < dupn && dupa[j].e.size == dupa[i].e.size && !strcmp(dupa[j].key, dupa[i].key); j++) ;
        if (j - i > 1 && dupa[i].key[0] != '!') { int k; groups++; wasted += dupa[i].e.size * (unsigned long long)(j - i - 1); for (k = i; k < j; k++) { ResAdd(dupa[k].e.name, &dupa[k].e); kept++; } }
        i = j;
    }
    PgEnd(); G_Busy(0);
    free(dupa); dupa = NULL; dupn = dupcap = 0;
    snprintf(resTitle, sizeof resTitle, "Duplicate files in %.150s", cwd);
    if (!kept) snprintf(msg, sizeof msg, "No duplicate files found");
    else { char sz[40]; FmtSize(wasted, sz, sizeof sz); snprintf(msg, sizeof msg, "%d files in %d groups are identical: erasing all but one of each frees %s", kept, groups, sz); }
    ResFinish(1, msg);
}

/* ---------------------------------------------------------------- tabs (drawn by Directory Surfer itself, no Zune tab gadgets) */
static void TabStore(int i)
{
    Tab *t = &tabs[i];
    snprintf(t->cwd, sizeof t->cwd, "%s", cwd);
    if (!t->hist) t->hist = (char (*)[512])malloc(sizeof(char[MAXHIST][512]));
    if (t->hist) memcpy(t->hist, hist, sizeof(char[MAXHIST][512]));
    t->nhist = nhist; t->hpos = hpos; t->scroll = scroll;
}
static void TabRestore(int i)
{
    Tab *t = &tabs[i];
    if (t->hist) memcpy(hist, t->hist, sizeof(char[MAXHIST][512]));
    nhist = t->nhist; hpos = t->hpos;
    snprintf(cwd, sizeof cwd, "%s", t->cwd);
    ed.on = 0; if (!cwd[0]) LoadVols();
    if (cwd[0] && !IsArcPath(cwd) && !Fs_IsDir(cwd)) { cwd[0] = 0; LoadVols(); }
    Load(cwd); scroll = Mini(t->scroll, scrollMax > 0 ? scrollMax : t->scroll); dirty = 1;
}
static void TabSwitch(int i)
{
    if (i < 0 || i >= ntabs || i == curTab) return;
    TabStore(curTab); curTab = i; TabRestore(i);
}
static void TabNew(const char *path)
{
    if (ntabs >= MAXTABS) { Status("That is the most tabs a window can have"); return; }
    TabStore(curTab);
    memset(&tabs[ntabs], 0, sizeof tabs[ntabs]); ntabs++; curTab = ntabs - 1;
    nhist = 0; hpos = 0; GoTo(path, 1);
    Layout(); dirty = 1;
}
static void TabClose(int i)
{
    if (ntabs <= 1 || i < 0 || i >= ntabs) return;
    free(tabs[i].hist);
    memmove(&tabs[i], &tabs[i + 1], sizeof(Tab) * (size_t)(ntabs - i - 1));
    ntabs--; memset(&tabs[ntabs], 0, sizeof tabs[ntabs]);
    if (i == curTab) { if (curTab >= ntabs) curTab = ntabs - 1; TabRestore(curTab); }
    else if (i < curTab) curTab--;
    Layout(); dirty = 1;
}
static void TabsClear(void) { int i; for (i = 0; i < MAXTABS; i++) { free(tabs[i].hist); tabs[i].hist = NULL; } }
static void TabCloseOthers(int keep)
{
    Tab kept; int i, wasCur = keep == curTab;
    if (wasCur) TabStore(curTab);
    kept = tabs[keep];
    for (i = 0; i < ntabs; i++) if (i != keep) free(tabs[i].hist);
    memset(tabs, 0, sizeof tabs); tabs[0] = kept; ntabs = 1;
    if (wasCur) curTab = 0; else { curTab = 0; TabRestore(0); }
    Layout(); dirty = 1;
}
static void TabTitle(int i, char *o, int n)
{
    const char *p = i == curTab ? cwd : tabs[i].cwd;
    if (i == curTab && viewMode) { snprintf(o, (size_t)n, "%s", resTitle); return; }
    if (!p[0]) { snprintf(o, (size_t)n, "Computer"); return; }
    { char t[600]; size_t l; snprintf(t, sizeof t, "%s", p); l = strlen(t); if (l && t[l - 1] == '>') t[--l] = 0;
      if (l && t[l - 1] == ':') snprintf(o, (size_t)n, "%s", t); else snprintf(o, (size_t)n, "%s", Fs_FilePart(t)); }
}
static int TabW(void) { int w = (rTabs.w - 56) / (ntabs ? ntabs : 1); return w > 210 ? 210 : w < 90 ? 90 : w; }
static Rect TabRect(int i) { int tw = TabW(); return (Rect){ rTabs.x + 8 + i * tw, rTabs.y + 4, tw - 4, rTabs.h - 4 }; }
static Rect TabPlus(void) { int tw = TabW(); return (Rect){ rTabs.x + 8 + ntabs * tw, rTabs.y + 7, 30, rTabs.h - 10 }; }
static Rect TabX(int i) { Rect r = TabRect(i); return (Rect){ r.x + r.w - 26, r.y + (r.h - 18) / 2 + 1, 18, 18 }; }
static int TabAt(int x, int y, int *onX)
{
    int i; if (onX) *onX = 0;
    if (rTabs.h <= 0 || !inR(&rTabs, x, y)) return -1;
    for (i = 0; i < ntabs; i++) { Rect r = TabRect(i), c = TabX(i); if (inR(&r, x, y)) { if (onX && ntabs > 1 && inR(&c, x, y)) *onX = 1; return i; } }
    return -1;
}
static void DrawTabs(void)
{
    int i; Rect pl;
    if (rTabs.h <= 0) return;
    G_Fill(rTabs.x, rTabs.y, rTabs.w, rTabs.h, T->bg, 255);
    for (i = 0; i < ntabs; i++) {
        Rect r = TabRect(i), c = TabX(i); int cur = i == curTab, hot = i == hoverTab; char t[200];
        if (cur) { G_RRect(r.x, r.y, r.w, r.h + 6, 8, T->panel, 255); G_RStroke(r.x, r.y, r.w, r.h + 6, 8, T->line, 255); G_Fill(r.x + 8, r.y, r.w - 16, 2, T->accent, 255); G_Fill(r.x + 1, r.y + r.h - 1, r.w - 2, 8, T->panel, 255); }
        else if (hot) G_RRect(r.x, r.y + 3, r.w, r.h - 3, 7, T->hover, 255);
        if (dragging && dropKind == 5 && dropIdx == i) G_RStroke(r.x, r.y, r.w, r.h, 8, T->accent, 255);
        TabTitle(i, t, sizeof t);
        IconP(i == curTab ? (viewMode ? NULL : cwd[0] ? cwd : NULL) : (tabs[i].cwd[0] && !IsArcPath(tabs[i].cwd) ? tabs[i].cwd : NULL), tabs[i].cwd[0] || (i == curTab && cwd[0]) ? IK_FOLDER : IK_DRIVE, r.x + 10, r.y + (r.h - 16) / 2 + 1, 16);
        G_Text(r.x + 32, r.y + (r.h - fh) / 2, t, cur ? T->text : T->text2, r.w - 32 - (ntabs > 1 ? 30 : 10), 1);
        if (ntabs > 1 && (cur || hot)) {
            int cx = c.x + c.w / 2, cy = c.y + c.h / 2;
            if (hoverTabX == i) G_RRect(c.x, c.y, c.w, c.h, 4, T->selHover, 255);
            G_Line((float)cx - 4, (float)cy - 4, (float)cx + 4, (float)cy + 4, 1.4f, T->text2, 255); G_Line((float)cx - 4, (float)cy + 4, (float)cx + 4, (float)cy - 4, 1.4f, T->text2, 255);
        }
    }
    pl = TabPlus();
    if (ntabs < MAXTABS) { int cx = pl.x + pl.w / 2, cy = pl.y + pl.h / 2; if (hoverTab == -2) G_RRect(pl.x, pl.y, pl.w, pl.h, 6, T->hover, 255); G_Line((float)cx - 5, (float)cy, (float)cx + 5, (float)cy, 1.5f, T->text2, 255); G_Line((float)cx, (float)cy - 5, (float)cx, (float)cy + 5, 1.5f, T->text2, 255); }
}
static void TabMenu(int x, int y, int idx)
{
    MItem it[5]; int n = 0; tabMenuIdx = idx;
    it[n++] = (MItem){ "New tab", C_TABNEW, ntabs < MAXTABS, 0, 0 };
    it[n++] = (MItem){ "Duplicate tab", C_TABDUP, ntabs < MAXTABS, 0, 0 };
    it[n++] = (MItem){ "", 0, 0, 1, 0 };
    it[n++] = (MItem){ "Close tab", C_TABCLOSE, ntabs > 1, 0, 0 };
    it[n++] = (MItem){ "Close the other tabs", C_TABOTHERS, ntabs > 1, 0, 0 };
    Menu_Open(x, y, it, n);
}
static void TabClick(int x, int y, int button)
{
    int onX, i = TabAt(x, y, &onX); Rect pl = TabPlus();
    if (i >= 0) {
        if (button == 1) { TabMenu(x, y, i); return; }
        if (onX) TabClose(i); else TabSwitch(i);
    } else if (inR(&pl, x, y) && button == 0) TabNew(cwd);
    else if (button == 1) TabMenu(x, y, curTab);
    dirty = 1;
}

/* ---------------------------------------------------------------- archives opened like drawers ("Work:Files.zip>/docs") */
static ArcEnt *acache; static int acn; static char acpath[560]; static int ArcSplit(const char *path, char *arc, int asz, const char **inner)
{
    const char *g;
    for (g = strchr(path, '>'); g; g = strchr(g + 1, '>')) {
        size_t n = (size_t)(g - path);
        if (g[1] && g[1] != '/') continue;
        if (n == 0 || n >= (size_t)asz) continue;
        memcpy(arc, path, n); arc[n] = 0;
        { int k = Arc_Kind(Fs_FilePart(arc)); if (k != AK_ZIP && k != AK_LHA) continue; }
        *inner = g[1] ? g + 2 : g + 1; return 1;
    }
    return 0;
}
static int IsArcPath(const char *p) { char a[560]; const char *in; return ArcSplit(p, a, sizeof a, &in); }
static int InArc(void) { return viewMode == 0 && IsArcPath(cwd); }
static void ArcCacheClear(void) { free(acache); acache = NULL; acn = 0; acpath[0] = 0; }
static int ArcCacheLoad(const char *arc)
{
    if (acache && !strcmp(acpath, arc)) return 1;
    ArcCacheClear(); G_Busy(1);
    Arc_List(arc, &acache, &acn);
    G_Busy(0);
    if (!acache) { snprintf(arcErr, sizeof arcErr, "This archive could not be read."); return 0; }
    snprintf(acpath, sizeof acpath, "%s", arc); return 1;
}
static int ArcNameCmp(const void *a, const void *b) { const FEntry *x = (const FEntry *)a, *y = (const FEntry *)b; int r = strcasecmp(x->name, y->name); return r ? r : y->dir - x->dir; }
static int ArcListDir(const char *arc, const char *inner, FEntry **out, int *n)
{
    size_t il = strlen(inner); FEntry *a = NULL; int cnt = 0, cap = 0, i, k = 0;
    *out = NULL; *n = 0;
    if (!ArcCacheLoad(arc)) return 0;
    for (i = 0; i < acn; i++) {
        const ArcEnt *e = &acache[i]; const char *nm = e->name, *sl; FEntry fe;
        if (il) { if (strncmp(nm, inner, il) || nm[il] != '/') continue; nm += il + 1; }
        if (!*nm) continue;
        memset(&fe, 0, sizeof fe); sl = strchr(nm, '/');
        if (sl) { size_t m = (size_t)(sl - nm); if (m >= sizeof fe.name) continue; memcpy(fe.name, nm, m); fe.dir = 1; }
        else { if (strlen(nm) >= sizeof fe.name) continue; strcpy(fe.name, nm); fe.dir = e->dir; fe.size = e->dir ? 0 : e->size; }
        fe.days = e->days; fe.mins = e->mins;
        if (cnt == cap) { FEntry *na = (FEntry *)realloc(a, sizeof(FEntry) * (size_t)(cap = cap ? cap * 2 : 128)); if (!na) break; a = na; }
        a[cnt++] = fe;
    }
    qsort(a, (size_t)cnt, sizeof(FEntry), ArcNameCmp);
    for (i = 0; i < cnt; i++) if (!k || strcasecmp(a[k - 1].name, a[i].name)) a[k++] = a[i];       /* one entry per name (drawers made up from file paths) */
    *out = a; *n = k; return 1;
}
static const char *TmpBase(void) { return Fs_IsDir("T:") ? "T:SurferView" : "RAM:SurferView"; }
static int ArcTemp(const char *vpath, char *out, int osz)           /* a file from inside an archive, unpacked to the temporary drawer; 1 ok */
{
    char arc[560], base[300], sub[400]; const char *inner; static int seq; char er[200];
    if (!ArcSplit(vpath, arc, sizeof arc, &inner) || !inner[0]) return 0;
    snprintf(base, sizeof base, "%s", TmpBase()); if (!Fs_IsDir(base)) Fs_MkDir(base);
    snprintf(sub, sizeof sub, "%s/%d_%lu", base, ++seq, Fs_Ms() % 100000UL); Fs_MkDir(sub);
    G_Busy(1);
    if (!Arc_ExtractOne(arc, inner, sub, NULL, er, sizeof er)) {
        G_Busy(0);
        snprintf(arcErr, sizeof arcErr, "%s", Arc_NeedPassword ? "This archive is password protected: use Decompress to unpack it" : er[0] ? er : "Could not unpack that file");
        return 0;
    }
    G_Busy(0);
    Fs_Join(out, osz, sub, Fs_FilePart(inner)); return Fs_Exists(out);
}
static int ArcCopyOut(const char *vpath, const char *destDir)       /* unpack an item (file or drawer) from an archive into destDir; 1 ok */
{
    char arc[560], er[200]; const char *inner;
    if (!ArcSplit(vpath, arc, sizeof arc, &inner) || !inner[0]) return 0;
    if (!Arc_ExtractOne(arc, inner, destDir, NULL, er, sizeof er)) { snprintf(arcErr, sizeof arcErr, "%s", Arc_NeedPassword ? "This archive is password protected: use Decompress to unpack it" : er[0] ? er : "Could not unpack that item"); return 0; }
    return 1;
}
static void ArcExtract(int all)                                      /* "Extract selected here" / "Extract all here": into the drawer that holds the archive */
{
    char arc[560], dest[560], er[200], msg[200]; const char *inner; int i, ok = 0, bad = 0;
    if (!ArcSplit(cwd, arc, sizeof arc, &inner)) return;
    snprintf(dest, sizeof dest, "%s", arc); Fs_Parent(dest);
    if (PathLocked(dest)) { Status(LOCKED_MSG); return; }
    G_Busy(1); PgBegin("Extracting", 0); Arc_Progress = ArcProg;
    if (all) {
        char stem[120], nd[600]; Arc_Stem(Fs_FilePart(arc), stem, sizeof stem);
        UniqueName(dest, stem, nd, sizeof nd, "");
        if (Fs_MkDir(nd)) { UBegin("Extract"); UPush(U_MKDIR, "", nd); ok = Arc_Extract2(arc, nd, NULL, er, sizeof er); if (!ok) { bad = 1; snprintf(arcErr, sizeof arcErr, "%s", Arc_NeedPassword ? "This archive is password protected: use Decompress to unpack it" : er); } }
        else { bad = 1; snprintf(arcErr, sizeof arcErr, "Could not create the drawer"); }
    } else {
        for (i = 0; i < nents; i++) if (selF[i]) {
            char ip[600]; if (inner[0]) snprintf(ip, sizeof ip, "%s/%s", inner, ents[i].name); else snprintf(ip, sizeof ip, "%s", ents[i].name);
            if (Arc_ExtractOne(arc, ip, dest, NULL, er, sizeof er)) ok++; else { bad++; snprintf(arcErr, sizeof arcErr, "%s", Arc_NeedPassword ? "This archive is password protected: use Decompress to unpack it" : er); }
        }
    }
    Arc_Progress = NULL; PgEnd(); G_Busy(0);
    if (bad) snprintf(msg, sizeof msg, "%s", arcErr); else snprintf(msg, sizeof msg, all ? "Everything was unpacked into a new drawer next to the archive" : "%d item%s unpacked next to the archive", ok, ok == 1 ? "" : "s");
    Status(msg);
}

/* ---------------------------------------------------------------- preview (Space) */
static void PvFree(void) { free(pv.ln); free(pv.rgb); pv.ln = NULL; pv.rgb = NULL; pv.nlines = 0; pv.iw = pv.ih = 0; }
static void PvClose(void) { if (pv.on) { PvFree(); pv.on = 0; dirty = 1; } }
static void PvAddLine(const char *s, int n)
{
    if (pv.nlines >= 600) return;
    if (!pv.ln) { pv.ln = (char (*)[140])malloc(sizeof(char[140]) * 600); if (!pv.ln) return; }
    if (n > 138) n = 138;
    memcpy(pv.ln[pv.nlines], s, (size_t)n); pv.ln[pv.nlines][n] = 0; pv.nlines++;
}
static void PvLoad(int pos)
{
    FEntry *e; char p[600], tp[600]; const char *x; char t[40], sz[40], d[40];
    PvFree(); pv.scroll = 0; pv.kind = 0; pv.pos = pos;
    if (pos < 0 || pos >= nvis) return;
    e = &ents[vis[pos]]; pv.fe = *e;
    snprintf(pv.name, sizeof pv.name, "%s", e->name);
    Fs_Join(p, sizeof p, cwd, e->name);
    snprintf(pv.path, sizeof pv.path, "%s", p);
    TypeName(e, t, sizeof t); FmtSize(e->size, sz, sizeof sz); FmtDate(e, d, sizeof d);
    if (e->dir) snprintf(pv.meta, sizeof pv.meta, "Drawer  -  %s", d); else snprintf(pv.meta, sizeof pv.meta, "%s  -  %s  -  %s", t, sz, d);
    x = Ext(e->name);
    if (e->dir) {
        FEntry *l = NULL; int n = 0, i; char s[200];
        pv.kind = 4;
        if (!IsArcPath(p) && Fs_List(p, &l, &n)) {
            snprintf(s, sizeof s, "%d item%s in this drawer", n, n == 1 ? "" : "s"); PvAddLine(s, (int)strlen(s)); PvAddLine("", 0);
            for (i = 0; i < n && i < 120; i++) { char sz2[40]; FmtSize(l[i].size, sz2, sizeof sz2); if (l[i].dir) snprintf(s, sizeof s, "[drawer]   %s", l[i].name); else snprintf(s, sizeof s, "%s   (%s)", l[i].name, sz2); PvAddLine(s, (int)strlen(s)); }
            free(l);
        } else PvAddLine("A drawer inside the archive.", 28);
        return;
    }
    if (IsArcPath(p)) {
        if (e->size > 8UL * 1024 * 1024) { pv.kind = 0; return; }
        if (!ArcTemp(p, tp, sizeof tp)) { pv.kind = 6; PvAddLine(arcErr, (int)strlen(arcErr)); return; }
    } else snprintf(tp, sizeof tp, "%s", p);
    if (Arc_Kind(e->name) == AK_ZIP || Arc_Kind(e->name) == AK_LHA) {
        ArcEnt *ae = NULL; int an = 0, i; char s[260];
        if (Arc_List(tp, &ae, &an) || an) {
            snprintf(s, sizeof s, "%d item%s inside - press Enter to open it like a drawer", an, an == 1 ? "" : "s"); PvAddLine(s, (int)strlen(s)); PvAddLine("", 0);
            for (i = 0; i < an && i < 300; i++) { char sz2[40]; FmtSize(ae[i].size, sz2, sizeof sz2); if (ae[i].dir) snprintf(s, sizeof s, "[drawer]   %s", ae[i].name); else snprintf(s, sizeof s, "%s   (%s)", ae[i].name, sz2); PvAddLine(s, (int)strlen(s)); }
            free(ae); pv.kind = 3; return;
        }
        free(ae);
    }
    if (ExtIs(x, "png jpg jpeg jpe gif bmp") && e->size < 64UL * 1024 * 1024) {
        G_Busy(1); pv.rgb = Img_Load(tp, &pv.iw, &pv.ih); G_Busy(0);
        if (pv.rgb) { pv.kind = 2; return; }
    }
    if (e->size > 0) {
        FILE *f = fopen(tp, "rb");
        if (f) {
            static unsigned char buf[65536]; size_t n = fread(buf, 1, sizeof buf, f), i; int bin = 0, odd = 0;
            fclose(f);
            for (i = 0; i < n && i < 4096; i++) { if (buf[i] == 0) bin = 1; else if (buf[i] < 9 || (buf[i] > 13 && buf[i] < 32)) odd++; }
            if (odd * 12 > (int)(n < 4096 ? n : 4096)) bin = 1;
            if (n && !bin) {
                char s[140]; int sl = 0; pv.kind = 1;
                for (i = 0; i < n && pv.nlines < 600; i++) {
                    unsigned char c = buf[i];
                    if (c == '\r') continue;
                    if (c == '\n') { PvAddLine(s, sl); sl = 0; continue; }
                    if (c == '\t') { int k; for (k = 0; k < 4 && sl < 118; k++) s[sl++] = ' '; }
                    else s[sl++] = c >= 32 && c < 127 ? (char)c : (c >= 128 ? '?' : ' ');
                    if (sl >= 118) { PvAddLine(s, sl); sl = 0; }
                }
                if (sl && pv.nlines < 600) PvAddLine(s, sl);
                return;
            }
            if (n) {
                size_t k; pv.kind = 5;
                for (k = 0; k < n && k < 1024; k += 12) {
                    char s[140]; int o = snprintf(s, sizeof s, "%06lx  ", (unsigned long)k); size_t m;
                    for (m = 0; m < 12; m++) { if (k + m < n) o += snprintf(s + o, sizeof s - (size_t)o, "%02x ", buf[k + m]); else o += snprintf(s + o, sizeof s - (size_t)o, "   "); }
                    o += snprintf(s + o, sizeof s - (size_t)o, " ");
                    for (m = 0; m < 12 && k + m < n; m++) s[o++] = buf[k + m] >= 32 && buf[k + m] < 127 ? (char)buf[k + m] : '.';
                    PvAddLine(s, o);
                }
                return;
            }
        }
    }
}
static void PvOpen(int pos) { if (pos < 0 || pos >= nvis) return; pv.on = 1; PvLoad(pos); dirty = 1; }
static Rect PvCard(void) { int w = Mini(W - 60, 980), h = Mini(H - 60, 700); return (Rect){ (W - w) / 2, (H - h) / 2, w, h }; }
static void DrawPreview(void)
{
    Rect c = PvCard(), a; int i, y, lh = fh + 3, vis2; char s[200];
    G_Fill(0, 0, W, H, 0x000000, 110);
    G_Shadow(c.x, c.y, c.w, c.h, 12, 28, T->shadowA + 60);
    G_RRect(c.x, c.y, c.w, c.h, 12, T->panel, 255); G_RStroke(c.x, c.y, c.w, c.h, 12, T->line, 255);
    IconP(pv.path, KindOf(&pv.fe), c.x + 20, c.y + 16, 44);
    G_Text(c.x + 76, c.y + 18, pv.name, T->text, c.w - 100, 1);
    G_Text(c.x + 76, c.y + 18 + fh + 4, pv.meta, T->text2, c.w - 100, 1);
    G_Fill(c.x + 16, c.y + 72, c.w - 32, 1, T->line, 255);
    a = (Rect){ c.x + 16, c.y + 82, c.w - 32, c.h - 82 - 44 };
    G_Clip(a.x, a.y, a.w, a.h);
    if (pv.kind == 2 && pv.rgb) {
        float sc = (float)a.w / (float)pv.iw, s2 = (float)a.h / (float)pv.ih; int dw, dh;
        if (s2 < sc) sc = s2; if (sc > 1.0f) sc = 1.0f;
        dw = (int)(pv.iw * sc); dh = (int)(pv.ih * sc); if (dw < 1) dw = 1; if (dh < 1) dh = 1;
        G_Image(a.x + (a.w - dw) / 2, a.y + (a.h - dh) / 2, dw, dh, pv.rgb, pv.iw, pv.ih, 6);
        snprintf(s, sizeof s, "%d x %d pixels", pv.iw, pv.ih); G_Text(a.x + 4, a.y + a.h - fh - 2, s, T->text2, 300, 0);
    } else if (pv.nlines) {
        vis2 = a.h / lh; if (pv.scroll > pv.nlines - vis2) pv.scroll = pv.nlines - vis2; if (pv.scroll < 0) pv.scroll = 0;
        for (i = 0, y = a.y; i < vis2 && pv.scroll + i < pv.nlines; i++, y += lh) G_Text(a.x + 4, y, pv.ln[pv.scroll + i], pv.kind == 6 ? T->accent : T->text, a.w - 20, 0);
        if (pv.nlines > vis2) { int th = Maxi(24, a.h * vis2 / pv.nlines), ty = a.y + (a.h - th) * pv.scroll / Maxi(1, pv.nlines - vis2); G_RRect(a.x + a.w - 6, ty, 4, th, 2, T->line, 255); }
    } else {
        IconP(pv.path, KindOf(&pv.fe), a.x + a.w / 2 - 48, a.y + a.h / 2 - 70, 96);
        G_Text(a.x + 20, a.y + a.h / 2 + 50, pv.fe.size > 8UL * 1024 * 1024 && IsArcPath(pv.path) ? "Too big to preview from inside an archive." : "No preview for this kind of file.", T->text2, a.w - 40, 0);
    }
    G_ClipReset();
    snprintf(s, sizeof s, "Space or Esc: close     Up / Down: previous / next     Enter: open     %d of %d", pv.pos + 1, nvis);
    G_Text(c.x + 20, c.y + c.h - 30, s, T->text2, c.w - 40, 1);
}
static void PvKey(int code, int ch, int qual)
{
    int lh = fh + 3, page = Maxi(1, (PvCard().h - 130) / lh);
    (void)qual;
    if (code == K_ESC || ch == ' ') { PvClose(); return; }
    if (code == K_ENTER) { int p = pv.pos; PvClose(); OpenPos(p); return; }
    if (code == K_UP || code == K_LEFT) { if (pv.pos > 0) { SelectPos(pv.pos - 1, 0, 0); PvLoad(pv.pos - 1); } dirty = 1; return; }
    if (code == K_DOWN || code == K_RIGHT) { if (pv.pos + 1 < nvis) { SelectPos(pv.pos + 1, 0, 0); PvLoad(pv.pos + 1); } dirty = 1; return; }
    if (code == K_PGDN) pv.scroll += page; else if (code == K_PGUP) pv.scroll -= page; else if (code == K_HOME) pv.scroll = 0; else if (code == K_END) pv.scroll = 100000;
    if (pv.scroll < 0) pv.scroll = 0;
    dirty = 1;
}
static void DoPreview(void)
{
    if (!cwd[0] || focus < 0 || focus >= nvis) { Status("Select an item first, then press Space"); return; }
    if (!nsel) SelectPos(focus, 0, 0);
    PvOpen(focus);
}

/* ---------------------------------------------------------------- batch rename, size + checksums, open with (Zune windows in tools_zune.c) */
void (*UI_BatchHook)(const UIBatchInfo *info);
void (*UI_UsageHook)(const char *path, int isDir);
void (*UI_OpenWithHook)(const char *path, const char *ext, const char *saved);
static const char **batchNames; static int batchN; static char batchOld[600][108];
static void DoBatch(void)
{
    UIBatchInfo bi; int i, k = 0;
    if (!cwd[0] || !nsel || InArc() || viewMode) { Status(viewMode ? "Open the drawer itself to rename items" : "Select the items to rename first"); return; }
    if (RootLocked()) { Status(LOCKED_MSG); return; }
    if (!UI_BatchHook) { Status("The batch rename window is not available"); return; }
    free(batchNames); batchNames = (const char **)calloc((size_t)nvis + 1, sizeof(char *));
    for (i = 0; i < nvis && k < 600; i++) if (selF[vis[i]]) { snprintf(batchOld[k], sizeof batchOld[k], "%s", ents[vis[i]].name); batchNames[k] = batchOld[k]; k++; }
    batchN = k; bi.dir = cwd; bi.count = k; bi.names = batchNames;
    UI_BatchHook(&bi);
}
int UI_BatchRun(const char **nn)
{
    int i, j, ren = 0; char a[600], b[600], tmp[600]; static int seq;
    for (i = 0; i < batchN; i++) {
        if (!nn[i] || !nn[i][0] || strpbrk(nn[i], "/:") || strlen(nn[i]) > 100) return -1;
        for (j = i + 1; j < batchN; j++) if (!strcasecmp(nn[i], nn[j])) return -1;
        if (strcmp(nn[i], batchOld[i])) {
            int sel = 0; for (j = 0; j < batchN; j++) if (!strcasecmp(nn[i], batchOld[j])) sel = 1;
            Fs_Join(b, sizeof b, cwd, nn[i]); if (!sel && Fs_Exists(b)) return -1;
        }
    }
    G_Busy(1); UBegin("Batch rename"); seq++;
    for (i = 0; i < batchN; i++) if (strcmp(nn[i], batchOld[i])) {               /* first every item to a temporary name, so swaps and shifts can't clash */
        char t[120]; snprintf(t, sizeof t, ".sbr%d_%d", seq, i);
        Fs_Join(a, sizeof a, cwd, batchOld[i]); Fs_Join(tmp, sizeof tmp, cwd, t); if (!RenameI(a, tmp)) { /* leave this one alone */ }
    }
    for (i = 0; i < batchN; i++) if (strcmp(nn[i], batchOld[i])) {
        char t[120]; snprintf(t, sizeof t, ".sbr%d_%d", seq, i);
        Fs_Join(a, sizeof a, cwd, batchOld[i]); Fs_Join(tmp, sizeof tmp, cwd, t); Fs_Join(b, sizeof b, cwd, nn[i]);
        if (Fs_Exists(tmp)) { if (RenameI(tmp, b)) { UPush(U_RENAME, a, b); ren++; } else RenameI(tmp, a); }
    }
    G_Busy(0);
    Load(cwd);
    for (i = 0; i < nvis; i++) { int k; for (k = 0; k < batchN; k++) if (!strcmp(ents[vis[i]].name, nn[k])) selF[vis[i]] = 1; }
    CountSel(); { char s[80]; snprintf(s, sizeof s, "%d item%s renamed (Ctrl+Z undoes it)", ren, ren == 1 ? "" : "s"); Status(s); }
    return ren;
}
static void DoUsage(void)
{
    char p[600];
    if (!cwd[0] || nsel != 1 || focus < 0 || focus >= nvis) { Status("Select one item first"); return; }
    if (InArc()) { Status("Unpack it first: sizes and checksums are for files on a disk"); return; }
    if (!UI_UsageHook) { Status("The size and checksums window is not available"); return; }
    Fs_Join(p, sizeof p, cwd, ents[vis[focus]].name);
    UI_UsageHook(p, ents[vis[focus]].dir);
}
static void OwKey(const char *ext, char *key, int ksz)
{
    int i, n = 0; snprintf(key, (size_t)ksz, "ow_");
    for (i = 0; ext[i] && n < 12; i++) if (isalnum((unsigned char)ext[i])) { key[3 + n++] = (char)tolower((unsigned char)ext[i]); }
    key[3 + n] = 0;
}
static int OwLookup(const char *name, char *prog, int psz)
{
    const char *x = Ext(name); char key[24];
    if (!*x) return 0;
    OwKey(x, key, sizeof key); prog[0] = 0;
    return Fs_ReadSetting(key, prog, psz) && prog[0] && Fs_Exists(prog);
}
void UI_OpenWithRun(const char *path, const char *prog, int always)
{
    const char *x = Ext(Fs_FilePart(path)); char key[24];
    if (always && *x) { OwKey(x, key, sizeof key); Fs_WriteSetting(key, prog ? prog : ""); }
    if (prog && prog[0]) { Fs_OpenWith(prog, path); RecentAdd(path); Status("Opening..."); dirty = 1; }
}
static void DoOpenWith(void)
{
    char p[600], saved[160]; FEntry *e;
    if (focus < 0 || focus >= nvis) return;
    e = &ents[vis[focus]]; Fs_Join(p, sizeof p, cwd, e->name);
    if (InArc()) { if (!ArcTemp(p, saved, sizeof saved)) { Status(arcErr); return; } snprintf(p, sizeof p, "%s", saved); }
    if (UI_OpenWithHook) { saved[0] = 0; OwLookup(e->name, saved, sizeof saved); UI_OpenWithHook(p, Ext(e->name), saved); }
    else OpenWithMenu(menu.x, menu.y);
}

/* ---------------------------------------------------------------- the Tools menu */
static char undMenuLbl[100];
static void ToolsMenu(int x, int y)
{
    MItem it[20]; int n = 0, sel = nsel > 0 && cwd[0];
    tabMenuIdx = -1;
    it[n++] = (MItem){ "Preview  (Space)", C_PREVIEW, sel, 0, 0 };
    it[n++] = (MItem){ "New tab  (Ctrl+T)", C_TABNEW, ntabs < MAXTABS, 0, 0 };
    it[n++] = (MItem){ "Close tab  (Ctrl+W)", C_TABCLOSE, ntabs > 1, 0, 0 };
    it[n++] = (MItem){ "", 0, 0, 1, 0 };
    it[n++] = (MItem){ "Search all drawers here...", C_SEARCHALL, cwd[0] != 0 && !InArc(), 0, 0 };
    it[n++] = (MItem){ "Recent files", C_RECENT, 1, 0, 0 };
    it[n++] = (MItem){ "Find duplicate files here", C_DUPES, cwd[0] != 0 && !InArc(), 0, 0 };
    it[n++] = (MItem){ "Find tagged items...", C_TAGFIND, cwd[0] != 0 && !InArc(), 0, 0 };
    it[n++] = (MItem){ "", 0, 0, 1, 0 };
    if (nund) snprintf(undMenuLbl, sizeof undMenuLbl, "Undo %s  (Ctrl+Z)", undLabel[und[nund - 1].grp & 63]); else snprintf(undMenuLbl, sizeof undMenuLbl, "Undo  (Ctrl+Z)");
    it[n++] = (MItem){ undMenuLbl, C_UNDO, nund > 0, 0, 0 };
    it[n++] = (MItem){ "Batch rename...", C_BATCH, sel && !InArc() && !viewMode, 0, 0 };
    it[n++] = (MItem){ "Size and checksums...", C_USAGE, nsel == 1 && cwd[0] && !InArc(), 0, 0 };
    it[n++] = (MItem){ "Tag...", C_TAGMENU, sel && !InArc(), 0, 0 };
    Menu_Open(x, y, it, n);
}

static void Command(int id)
{
    switch (id) {
    case C_BACK: GoBack(); break;
    case C_FWD: GoFwd(); break;
    case C_UP: GoUp(); break;
    case C_REFRESH: Refresh(); break;
    case C_NEW: DoNewFolder(); break;
    case C_CUT: ClipSet(1); break;
    case C_COPY: ClipSet(0); break;
    case C_PASTE: DoPaste(); break;
    case C_RENAME: DoRenameStart(); break;
    case C_DELETE: case C_DELPERM:
        delPerm = id == C_DELPERM;
        if (InArc()) { Status("An archive is read-only here"); break; }
        if (!cwd[0]) { Status("Open a drawer first"); break; }
        if (RootLocked()) { Status(LOCKED_MSG); break; }
        if (nsel) { memset(&dlg, 0, sizeof dlg); dlg.on = 1; dlg.kind = 1; dlg.hover = -1;
            if (nsel == 1) snprintf(dlg.l1, sizeof dlg.l1, "Erase \"%s\"?", ents[vis[focus >= 0 ? focus : 0]].name);
            else snprintf(dlg.l1, sizeof dlg.l1, "Erase these %d items?", nsel);
            if (delPerm || InTrash(cwd)) snprintf(dlg.l2, sizeof dlg.l2, "This can't be undone."); else snprintf(dlg.l2, sizeof dlg.l2, "It goes to SanpTrash. Ctrl+Z brings it back.");
            dirty = 1; }
        break;
    case C_SORT: SortMenu(btns[6].r.x, btns[6].r.y + btns[6].r.h + 2); break;
    case C_VIEW: viewIcons = !viewIcons; scroll = 0; Layout(); SaveSettings(); dirty = 1; break;
    case C_COLOR: pal.on = 1; pal.x = btns[nbtn - 2].r.x; pal.y = btns[nbtn - 2].r.y + btns[nbtn - 2].r.h + 4; if (pal.x + 340 > W) pal.x = W - 346; dirty = 1; break;
    case C_INFO: showInfo = !showInfo; Rebuild(); ClearSel(); focus = anchor = -1; SaveSettings(); { char s[60]; snprintf(s, sizeof s, "%d items", nvis); Status(s); } break;
    case C_OPEN: if (focus >= 0) OpenPos(focus); break;
    case C_PROPS: ShowProps(); break;
    case C_LEAVEOUT: case C_PUTAWAY: case C_SNAP: DoSelAction(id); break;
    case C_ARCHIVE: ArchiveOpen(NULL); break;
    case C_TOOLS: ToolsMenu(btns[nbtn - 1].r.x, btns[nbtn - 1].r.y + btns[nbtn - 1].r.h + 2); break;
    case C_PREVIEW: DoPreview(); break;
    case C_TABNEW: TabNew(cwd); break;
    case C_TABDUP: TabNew(tabMenuIdx >= 0 && tabMenuIdx < ntabs && tabMenuIdx != curTab ? tabs[tabMenuIdx].cwd : cwd); break;
    case C_TABCLOSE: TabClose(tabMenuIdx >= 0 && tabMenuIdx < ntabs ? tabMenuIdx : curTab); break;
    case C_TABOTHERS: TabCloseOthers(tabMenuIdx >= 0 && tabMenuIdx < ntabs ? tabMenuIdx : curTab); break;
    case C_TABOPEN: if (nsel == 1 && focus >= 0 && focus < nvis && ents[vis[focus]].dir) { char p[600]; Fs_Join(p, sizeof p, cwd, ents[vis[focus]].name); TabNew(p); } break;
    case C_SEARCHALL: if (cwd[0]) { EditStart(4, "", 0); ed.selAll = 0; Status("Type what to look for in this drawer and everything inside it, then press Enter. Try kind:image size:>1mb ext:png tag:red"); } break;
    case C_RECENT: ShowRecent(); break;
    case C_DUPES: DoDuplicates(); break;
    case C_UNDO: DoUndo(); break;
    case C_BATCH: DoBatch(); break;
    case C_USAGE: DoUsage(); break;
    case C_TAGMENU: TagMenu(menu.on ? menu.x : btns[nbtn - 1].r.x, menu.on ? menu.y : btns[nbtn - 1].r.y + 40, 0); break;
    case C_TAGFIND: TagMenu(menu.x, menu.y, 1); break;
    case C_AXSEL: ArcExtract(0); break;
    case C_AXALL: ArcExtract(1); break;
    case C_SHOWDIR: if (focus >= 0 && focus < nvis && viewMode) { char p[600], d[600], nm[120]; Fs_Join(p, sizeof p, cwd, ents[vis[focus]].name); snprintf(nm, sizeof nm, "%s", Fs_FilePart(p)); snprintf(d, sizeof d, "%s", p); Fs_Parent(d); GoTo(d, 1);
                      { int i; for (i = 0; i < nvis; i++) if (!strcmp(ents[vis[i]].name, nm)) { SelectPos(i, 0, 0); break; } } } break;
    case C_CLINEHERE:
        if (cwd[0]) { int r = Fs_OpenCLine(cwd); Status(r == 1 ? "Opening CLine..." : r == 2 ? "CLine was not found - opened a Shell instead" : "Could not open the terminal"); }
        break;
    case C_CLINE:
        if (nsel == 1 && focus >= 0 && focus < nvis && ents[vis[focus]].dir) {
            char p[512]; int r; Fs_Join(p, sizeof p, cwd, ents[vis[focus]].name);
            r = Fs_OpenCLine(p); Status(r == 1 ? "Opening CLine..." : r == 2 ? "CLine was not found - opened a Shell instead" : "Could not open the terminal");
        }
        break;
    case C_OPENWITH: DoOpenWith(); break;
    case C_OWOTHER: EditStart(3, "SYS:Utilities/MultiView", 0); Status("Type the program path, then press Enter"); break;
    case C_SORTN: sortKey = 0; Rebuild(); SaveSettings(); dirty = 1; break;
    case C_SORTD: sortKey = 1; Rebuild(); SaveSettings(); dirty = 1; break;
    case C_SORTT: sortKey = 2; Rebuild(); SaveSettings(); dirty = 1; break;
    case C_SORTS: sortKey = 3; Rebuild(); SaveSettings(); dirty = 1; break;
    case C_ASC: sortDesc = 0; Rebuild(); SaveSettings(); dirty = 1; break;
    case C_DESC: sortDesc = 1; Rebuild(); SaveSettings(); dirty = 1; break;
    case C_SETTINGS: if (UI_SettingsHook) UI_SettingsHook(); else Status("The settings window is not available"); break;
    default:
        if (id >= C_TAG0 && id <= C_TAG0 + TAGN) DoTag(id - C_TAG0);
        else if (id >= C_TAGF1 && id < C_TAGF1 + TAGN) { char q[40]; snprintf(q, sizeof q, "tag:%s", FS_TAGNAMES[id - C_TAGF1 + 1]); DoSearch(q); }
        else if (id >= C_OW0 && id < C_OW0 + 8 && id - C_OW0 < nowp) RunWith(owProg[id - C_OW0]);
        break;
    case C_SELALL: { int i; for (i = 0; i < nvis; i++) selF[vis[i]] = 1; CountSel(); dirty = 1; } break;
    }
}

/* ------------------------------------------------------------------ sidebar model */
typedef struct { const char *label; const char *path; int icon; int header; char lbl2[48]; int vol; } SItem;
static SItem side[64]; static int nside;
static void BuildSide(void)
{
    static const struct { const char *l, *p; int ic; } q[] = {
        { "System", "SYS:", IK_HOME }, { "Documents", "SYS:Documents", IK_DOCS }, { "Downloads", "SYS:Downloads", IK_FOLDER }, { "RAM Disk", "RAM:", IK_RAM } };
    int i;
    nside = 0;
    side[nside++] = (SItem){ "Fast access", NULL, 0, 1, "", -1 };
    side[nside++] = (SItem){ "Workbench", "WBSHORTCUTS:", IK_WB, 0, "", -1 };
    if (wsPath[0] && nside < 60) side[nside++] = (SItem){ "My Workspace", wsPath, IK_HOME, 0, "", -1 };
    for (i = 0; i < (int)(sizeof q / sizeof q[0]); i++) if (Fs_Exists(q[i].p) && nside < 60 && (showRam || q[i].ic != IK_RAM)) side[nside++] = (SItem){ q[i].l, q[i].p, q[i].ic, 0, "", -1 };
    side[nside++] = (SItem){ "Computer", "", IK_DRIVE, 1, "", -1 };
    for (i = 0; i < nvols && nside < 62; i++) {
        SItem *s = &side[nside++];
        memset(s, 0, sizeof *s);
        strncpy(s->lbl2, vols[i].name, sizeof s->lbl2 - 1);
        s->label = s->lbl2; s->path = vols[i].name; s->icon = vols[i].kind == 1 ? IK_RAM : vols[i].kind == 2 ? IK_DISC : IK_DRIVE; s->vol = i;
    }
}
static Rect SideRect(int i)
{
    if (classic) {                                   /* small square buttons in one row */
        int x = 8, k;
        for (k = 0; k < i; k++) x += side[k].header ? (k ? 16 : 0) : 66;
        if (side[i].header) return (Rect){ x, rSide.y + 4, 0, 0 };
        return (Rect){ x, rSide.y + 4, 64, 64 };
    }
    int y = rSide.y + 8, k;
    for (k = 0; k < i; k++) y += side[k].header ? (k ? 40 : 34) : 34;
    return (Rect){ 8, y + (side[i].header ? (i ? 8 : 2) : 0), SBW - 16, side[i].header ? 28 : 32 };
}

/* ------------------------------------------------------------------ drawing */
static void TextC(int x, int cy, const char *s, u32 c, int maxw) { G_Text(x, cy - fh / 2 - 1, s, c, maxw, 1); }

/* ---- the start file: a curved outline in colours taken from the Workbench wallpaper; the colours turn, the shape stays */
static u32 ring[8]; static int nring; static float ringPhase;
static void LoadRing(void)       /* the two colours of the outline come from the program's own icon (a little deeper in dark mode); the accent if the icon is grey */
{
    unsigned int pal[2]; int n = 0, k; char ip[560];
    if (startEnt >= 0 && cwd[0]) { Fs_Join(ip, sizeof ip, cwd, ents[startEnt].name); n = G_IconPalette(ip, pal, 2); }
    if (n < 1) { pal[0] = T->accent; n = 1; }
    if (n < 2) { int r = (pal[0] >> 16) & 255, g = (pal[0] >> 8) & 255, b = pal[0] & 255;       /* one colour: its lighter sibling */
        pal[1] = RGB(r + (255 - r) / 3, g + (255 - g) / 3, b + (255 - b) / 3); n = 2; }
    for (k = 0; k < 2; k++) {
        int r = (pal[k] >> 16) & 255, g = (pal[k] >> 8) & 255, b = pal[k] & 255;
        if (dark) { r = r * 80 / 100; g = g * 80 / 100; b = b * 80 / 100; }
        ring[k] = RGB(r, g, b);
    }
    nring = 2;
}
static int slideOn;                                          /* set while a name is sliding, so the tick keeps redrawing */
static void TextSlide(int x, int y, const char *s, u32 col, int maxw)     /* a name that does not fit slides through, to show all of it */
{
    int len = (int)strlen(s), tw = G_TextW(s, len), over, cx0, cy0, cx1, cy1, ox, oy, ow, oh;
    unsigned long mv, cyc, t;
    if (tw <= maxw) { G_Text(x, y, s, col, maxw, 1); return; }
    over = tw - maxw + 10; mv = (unsigned long)over * 1000UL / 45UL; cyc = 2 * (900UL + mv);      /* rest, slide to the end, rest, slide back */
    t = Fs_Ms() % cyc;
    if (t < 900) ox = 0; else if (t < 900 + mv) ox = (int)((t - 900) * (unsigned long)over / mv);
    else if (t < 1800 + mv) ox = over; else ox = over - (int)((t - 1800 - mv) * (unsigned long)over / mv);
    G_GetClip(&cx0, &cy0, &cx1, &cy1);
    oy = y - 1; oh = G_TextH() + 2; ow = maxw;
    { int x0 = x > cx0 ? x : cx0, y0 = oy > cy0 ? oy : cy0, x1 = (x + ow) < cx1 ? (x + ow) : cx1, y1 = (oy + oh) < cy1 ? (oy + oh) : cy1;
      if (x1 > x0 && y1 > y0) { G_Clip(x0, y0, x1 - x0, y1 - y0); G_Text(x - ox, y, s, col, tw + 8, 0); } }
    G_Clip(cx0, cy0, cx1 - cx0, cy1 - cy0);
    slideOn = 1;
}
static void StartRing(int x, int y, int w, int h, int r, float thick) { G_RStrokeRing(x, y, w, h, r, thick, ring, nring, ringPhase, 255); }
#define STAG "Execute Program"
static float TagScale(int maxw) { float sc = 0.40f; int w = G_OSWS(STAG, (int)strlen(STAG), 1.0f); if (maxw > 0 && w * sc + 14 > maxw) sc = (maxw - 14) / (float)w; return sc < 0.2f ? 0.2f : sc; }
static int TagW(int maxw) { return G_OSWS(STAG, (int)strlen(STAG), TagScale(maxw)) + 14; }
static void StartTag(int x, int cy, int maxw)
{
    float sc = TagScale(maxw); int pw = TagW(maxw), ph = (int)(G_OSH() * sc) + 5;
    G_Tint(x, cy - ph / 2, pw, ph, ph / 2, dark ? 0xFFFFFF : 0x000000, 0.09f);
    StartRing(x, cy - ph / 2, pw, ph, ph / 2, 1.3f);
    G_OSTextS(x + 7, cy - (int)(G_OSH() * sc / 2), STAG, T->text, sc);
}

static void Button(const Btn *b, int enabled)
{
    int hot = hoverBtn == b->id;
    u32 fg = enabled ? T->text : T->text2;
    int cx = b->r.x + (b->label[0] ? 22 : b->r.w / 2), cy = b->r.y + b->r.h / 2;
    if (hot && enabled) G_RRect(b->r.x, b->r.y, b->r.w, b->r.h, 6, T->hover, 255);
    Glyph(b->id, cx, cy, enabled ? fg : (dark ? RGB(110,110,110) : RGB(180,180,180)));
    if (b->id == C_INFO && showInfo) { G_RRect(cx - 6, cy - 6, 12, 12, 3, T->accent, 255); }
    if (b->label[0]) TextC(b->r.x + 38, cy, b->label, fg, b->r.w - 40);
}

static void DrawBreadcrumb(void)
{
    int x = rAddr.x + 12, cy = rAddr.y + rAddr.h / 2;
    G_RRect(rAddr.x, rAddr.y, rAddr.w, rAddr.h, 6, T->field, 255); G_RStroke(rAddr.x, rAddr.y, rAddr.w, rAddr.h, 6, T->fieldLine, 255);
    if (ed.on && (ed.kind == 0 || ed.kind == 3)) {
        int cw;
        G_RStroke(rAddr.x, rAddr.y, rAddr.w, rAddr.h, 6, T->accent, 255);
        if (ed.selAll) G_RRect(x - 2, cy - fh / 2 - 2, G_TextW(ed.buf, ed.len) + 4, fh + 4, 3, T->accent, 255);
        G_Text(x, cy - fh / 2 - 1, ed.buf, ed.selAll ? T->accentText : T->text, rAddr.w - 24, 0);
        cw = G_TextW(ed.buf, ed.cur);
        if (!ed.selAll && (tickN / 5) % 2 == 0) G_Fill(x + cw, cy - fh / 2 - 1, 1, fh + 2, T->text, 255);
        return;
    }
    if (InArc()) { char a[560]; const char *in; if (ArcSplit(cwd, a, sizeof a, &in)) IconP(a, IK_ARCHIVE, x - 2, cy - 9, 18); else Icon(IK_ARCHIVE, x - 2, cy - 9, 18); G_RStroke(rAddr.x, rAddr.y, rAddr.w, rAddr.h, 6, ArcCol(), 255); G_Tint(rAddr.x, rAddr.y, rAddr.w, rAddr.h, 6, ArcCol(), 0.10f); }
    else IconP(cwd[0] ? cwd : NULL, !cwd[0] ? IK_DRIVE : IK_FOLDER, x - 2, cy - 9, 18);
    x += 24;
    if (!cwd[0]) { TextC(x, cy, "Computer", T->text, rAddr.w - 60); return; }
    if (viewMode) { TextC(x, cy, resTitle, T->accent, rAddr.w - 70); return; }
    {   /* segments */
        char seg[40][100]; int ns = 0, i; const char *p = cwd, *c = strchr(cwd, ':');
        if (c) { int l = (int)(c - cwd) + 1; strncpy(seg[ns], cwd, Mini(l, 99)); seg[ns][Mini(l, 99)] = 0; ns++; p = c + 1; }
        while (*p && ns < 39) {
            const char *q = strchr(p, '/'); int l = q ? (int)(q - p) : (int)strlen(p);
            if (l > 0) { strncpy(seg[ns], p, Mini(l, 99)); seg[ns][Mini(l, 99)] = 0; ns++; }
            if (!q) break; p = q + 1;
        }
        {   int total = 0, first = 0, wseg[40];
            for (i = 0; i < ns; i++) { wseg[i] = G_TextW(seg[i], (int)strlen(seg[i])) + 14; total += wseg[i] + 14; }
            while (total > rAddr.w - 60 && first < ns - 1) { total -= wseg[first] + 14; first++; }
            if (first > 0) { TextC(x, cy, "...", T->text2, 30); x += 28; }
            for (i = first; i < ns; i++) {
                Rect r = { x - 4, rAddr.y + 4, wseg[i], rAddr.h - 8 };
                if (inR(&r, mx, my)) G_RRect(r.x, r.y, r.w, r.h, 5, T->hover, 255);
                TextC(x + 3, cy, seg[i], T->text, wseg[i]);
                x += wseg[i];
                G_Line((float)x + 2, (float)cy - 4, (float)x + 6, (float)cy, 1.3f, T->text2, 255); G_Line((float)x + 6, (float)cy, (float)x + 2, (float)cy + 4, 1.3f, T->text2, 255);
                x += 12;
            }
        }
    }
}

static int SegmentAt(int mxp, char *out, int size)           /* path of the clicked breadcrumb segment, or 0 */
{
    char seg[40][100]; int ns = 0, i, x = rAddr.x + 36; const char *p = cwd, *c = strchr(cwd, ':');
    int total = 0, first = 0, wseg[40];
    if (!cwd[0]) return 0;
    if (c) { int l = (int)(c - cwd) + 1; strncpy(seg[ns], cwd, Mini(l, 99)); seg[ns][Mini(l, 99)] = 0; ns++; p = c + 1; }
    while (*p && ns < 39) {
        const char *q = strchr(p, '/'); int l = q ? (int)(q - p) : (int)strlen(p);
        if (l > 0) { strncpy(seg[ns], p, Mini(l, 99)); seg[ns][Mini(l, 99)] = 0; ns++; }
        if (!q) break; p = q + 1;
    }
    for (i = 0; i < ns; i++) { wseg[i] = G_TextW(seg[i], (int)strlen(seg[i])) + 14; total += wseg[i] + 14; }
    while (total > rAddr.w - 60 && first < ns - 1) { total -= wseg[first] + 14; first++; }
    if (first > 0) x += 28;
    for (i = first; i < ns; i++) {
        if (mxp >= x - 4 && mxp < x - 4 + wseg[i]) {
            int k; out[0] = 0;
            for (k = 0; k <= i; k++) { if (k == 0) strncpy(out, seg[0], size - 1); else { if (out[strlen(out) - 1] != ':') strncat(out, "/", size - strlen(out) - 1); strncat(out, seg[k], size - strlen(out) - 1); } }
            out[size - 1] = 0;
            return 1;
        }
        x += wseg[i] + 12;
    }
    return 0;
}

static void DrawSearch(void)
{
    int cy = rSearch.y + rSearch.h / 2, x = rSearch.x + 12;
    G_RRect(rSearch.x, rSearch.y, rSearch.w, rSearch.h, 6, T->field, 255); G_RStroke(rSearch.x, rSearch.y, rSearch.w, rSearch.h, 6, (ed.on && (ed.kind == 1 || ed.kind == 4)) ? T->accent : T->fieldLine, 255);
    G_Circle(x + 6, cy - 1, 6, T->text2, 255); G_Circle(x + 6, cy - 1, 4, T->field, 255); G_Line((float)x + 11, (float)cy + 4, (float)x + 15, (float)cy + 8, 1.6f, T->text2, 255);
    if (ed.on && (ed.kind == 1 || ed.kind == 4)) {
        G_Text(x + 26, cy - fh / 2 - 1, ed.buf, T->text, rSearch.w - 60, 0);
        if ((tickN / 5) % 2 == 0) G_Fill(x + 26 + G_TextW(ed.buf, ed.cur), cy - fh / 2 - 1, 1, fh + 2, T->text, 255);
    } else if (filter[0]) G_Text(x + 26, cy - fh / 2 - 1, filter, T->text, rSearch.w - 60, 0);
    else { char s[80]; snprintf(s, sizeof s, "Search %s", cwd[0] ? Fs_FilePart(cwd[strlen(cwd) - 1] == ':' ? cwd : cwd) : "Computer"); if (cwd[0] && cwd[strlen(cwd) - 1] == ':') snprintf(s, sizeof s, "Search %s", cwd); G_Text(x + 26, cy - fh / 2 - 1, s, T->text2, rSearch.w - 60, 1); }
}

static void DrawSide(void)
{
    int i;
    G_Clip(rSide.x, rSide.y, rSide.w, rSide.h);
    if (classic) G_Fill(rSide.x, rSide.y, rSide.w, rSide.h, T->bg, 255);
    for (i = 0; i < nside; i++) {
        Rect r = SideRect(i);
        if (classic) {
            int cur, hot, dt, tw; const char *lb;
            if (side[i].header) { if (i) G_Fill(r.x + 4, rSide.y + 8, 1, SCH - 16, T->line, 255); continue; }
            if (r.x + r.w > rSide.w) continue;
            cur = side[i].path && !strcmp(side[i].path, cwd) && (side[i].vol >= 0 || cwd[0]);
            hot = hoverSide == i; dt = dragging && dropKind == 2 && dropIdx == i;
            G_RRect(r.x, r.y, r.w, r.h, 6, cur ? T->sel : T->panel, 255);
            G_RStroke(r.x, r.y, r.w, r.h, 6, cur ? T->accent : T->line, 255);
            if (hot && !cur) G_RRect(r.x, r.y, r.w, r.h, 6, T->hover, 200);
            if (dt) { G_RRect(r.x, r.y, r.w, r.h, 6, T->selHover, 255); G_RStroke(r.x, r.y, r.w, r.h, 6, T->accent, 255); }
            IconP(side[i].path && side[i].path[0] ? side[i].path : NULL, side[i].icon, r.x + (r.w - 28) / 2, r.y + 7, 28);
            lb = side[i].label;
            if (!strcmp(lb, "My Workspace")) lb = "Workspace"; else if (!strcmp(lb, "Documents")) lb = "Docs"; else if (!strcmp(lb, "Downloads")) lb = "Downl."; else if (!strcmp(lb, "RAM Disk")) lb = "RAM";
            tw = G_TextW(lb, (int)strlen(lb));
            G_Text(r.x + (tw < r.w - 4 ? (r.w - tw) / 2 : 2), r.y + r.h - fh - 5, lb, T->text, r.w - 4, 1);
            continue;
        }
        if (side[i].header) { TextC(r.x + 8, r.y + r.h / 2, side[i].label, T->text2, r.w - 16); continue; }
        {   int cur = side[i].path && !strcmp(side[i].path, cwd) && (side[i].vol >= 0 || cwd[0]);
            int hot = hoverSide == i, dt = dragging && dropKind == 2 && dropIdx == i;
            if (cur) { G_RRect(r.x, r.y, r.w, r.h, 6, T->hover, 255); G_RRect(r.x, r.y + 7, 3, r.h - 14, 1, T->accent, 255); }
            else if (hot) G_RRect(r.x, r.y, r.w, r.h, 6, T->hover, 160);
            if (dt) { G_RRect(r.x, r.y, r.w, r.h, 6, T->selHover, 255); G_RStroke(r.x, r.y, r.w, r.h, 6, T->accent, 255); }
            IconP(side[i].path && side[i].path[0] ? side[i].path : NULL, side[i].icon, r.x + 10, r.y + (r.h - 20) / 2, 20);
            TextC(r.x + 40, r.y + r.h / 2, side[i].label, T->text, r.w - 48);
        }
    }
    G_ClipReset();
}

static void DrawHeader(void)
{
    static const char *names[4] = { "Name", "Date modified", "Type", "Size" };
    int cols[4], i;
    if (viewIcons) return;
    G_Fill(rHdr.x, rHdr.y, rHdr.w, rHdr.h, T->panel, 255);
    G_Fill(rHdr.x, rHdr.y + rHdr.h - 1, rHdr.w, 1, T->line, 255);
    cols[0] = rHdr.x + 44; cols[1] = rHdr.x + colDate; cols[2] = rHdr.x + colType; cols[3] = rHdr.x + colSize;
    for (i = 0; i < 4; i++) {
        int next = i < 3 ? cols[i + 1] - 8 : rHdr.x + rHdr.w - 8, tx = cols[i] + (i == 3 ? 0 : 0);
        u32 c = sortKey == i ? T->text : T->text2;
        if (i == 3) { tx = next - 12 - G_TextW(names[i], (int)strlen(names[i])); }
        TextC(tx, rHdr.y + rHdr.h / 2, names[i], c, next - tx);
        if (sortKey == i) {
            int ax = (i == 3) ? next - 5 : cols[i] + G_TextW(names[i], (int)strlen(names[i])) + 12, ay = rHdr.y + rHdr.h / 2;
            if (sortDesc) { G_Line((float)ax - 3, (float)ay - 1, (float)ax, (float)ay + 2, 1.3f, c, 255); G_Line((float)ax, (float)ay + 2, (float)ax + 3, (float)ay - 1, 1.3f, c, 255); }
            else { G_Line((float)ax - 3, (float)ay + 2, (float)ax, (float)ay - 1, 1.3f, c, 255); G_Line((float)ax, (float)ay - 1, (float)ax + 3, (float)ay + 2, 1.3f, c, 255); }
        }
    }
}

static void DrawDriveCards(void)
{
    int i, cw = 318, ch = 84, gap = 14, per = Maxi(1, (rList.w - 24 + gap) / (cw + gap)), x0 = rList.x + 16, y0 = rList.y + 16;
    TextC(x0, y0 + 6, "Devices and drives", T->text2, 300);
    y0 += 28;
    for (i = 0; i < nvols; i++) {
        int cx = x0 + (i % per) * (cw + gap), cy = y0 + (i / per) * (ch + gap);
        Rect r = { cx, cy, cw, ch };
        int hot = inR(&r, mx, my), s = vols[i].kind == 1 ? IK_RAM : vols[i].kind == 2 ? IK_DISC : IK_DRIVE;
        char l[100], f[40], t[40];
        G_RRect(cx, cy, cw, ch, 8, hot ? T->hover : T->panel, 255); G_RStroke(cx, cy, cw, ch, 8, T->line, 255);
        IconP(vols[i].name, s, cx + 12, cy + 18, 44);
        TextC(cx + 68, cy + 20, vols[i].name, T->text, cw - 80);
        if (vols[i].total) {
            float used = (float)vols[i].used / (float)vols[i].total;
            FmtSize(vols[i].total - vols[i].used, f, sizeof f); FmtSize(vols[i].total, t, sizeof t);
            snprintf(l, sizeof l, "%s free of %s", f, t);
            G_RRect(cx + 68, cy + 38, cw - 84, 8, 4, T->line, 255);
            G_RRect(cx + 68, cy + 38, Maxi(8, (int)((cw - 84) * used)), 8, 4, (used > 0.9f && vols[i].kind != 2) ? RGB(196,43,28) : T->accent, 255);
            TextC(cx + 68, cy + 62, l, T->text2, cw - 84);
        } else TextC(cx + 68, cy + 50, "Ready", T->text2, cw - 84);
    }
}

static void DrawScrollbar(int contentH)
{
    int track = rList.h - 8, th, ty;
    if (contentH <= rList.h) return;
    th = Maxi(36, track * rList.h / contentH);
    ty = rList.y + 4 + (scrollMax ? (track - th) * scroll / scrollMax : 0);
    G_RRect(rList.x + rList.w - 11, ty, dragSB ? 7 : 5, th, 3, T->text2, dragSB ? 200 : 110);
}

static void CenterMsg(const char *m)                              /* a message in the middle of an empty page: Open Sans Bold, large */
{
    float sc = 0.95f; int len = (int)strlen(m), tw = G_OSWS(m, len, sc);
    if (tw > rList.w - 40) { sc = sc * (float)(rList.w - 40) / (float)tw; tw = G_OSWS(m, len, sc); }
    G_OSTextS(rList.x + (rList.w - tw) / 2, rList.y + 44, m, T->text2, sc);
}
static void DrawList(void)
{
    int i, contentH;
    G_Fill(rList.x, rList.y, rList.w, rList.h, T->panel, 255);
    G_Clip(rList.x, rList.y, rList.w, rList.h);
    if (!cwd[0]) { DrawDriveCards(); G_ClipReset(); return; }
    if (viewIcons) {
        int rows = (nvis + cellCols - 1) / cellCols; contentH = rows * cellH + 64;
        scrollMax = Maxi(0, contentH - rList.h); if (scroll > scrollMax) scroll = scrollMax;
        for (i = 0; i < nvis; i++) {
            int cx = rList.x + 12 + (i % cellCols) * cellW, cy = rList.y + 8 + (i / cellCols) * cellH - scroll;
            FEntry *e = &ents[vis[i]]; int s = selF[vis[i]], hot = hoverRow == i;
            if (cy + cellH < rList.y || cy > rList.y + rList.h) continue;
            if (s) { G_RRect(cx + 2, cy, cellW - 4, cellH - 4, 6, hot ? T->selHover : T->sel, 255); G_RStroke(cx + 2, cy, cellW - 4, cellH - 4, 6, T->accent, 120); }
            else if (hot) G_RRect(cx + 2, cy, cellW - 4, cellH - 4, 6, T->hover, 255);
            if (vis[i] == startEnt) { StartRing(cx + 2, cy, cellW - 4, cellH - 4, 14, 2.0f); StartTag(cx + (cellW - TagW(cellW - 22)) / 2, cy + 6 + ((int)(G_OSH() * TagScale(cellW - 22)) + 5) / 2, cellW - 22); }
            if (dragging && dropKind == 1 && dropIdx == i) { G_RRect(cx + 2, cy, cellW - 4, cellH - 4, 6, T->selHover, 255); G_RStroke(cx + 2, cy, cellW - 4, cellH - 4, 6, T->accent, 255); }
            { char ip[512]; int is = vis[i] == startEnt ? ISZ - 10 : ISZ, iy = vis[i] == startEnt ? cy + 6 + (int)(G_OSH() * TagScale(cellW - 22)) + 10 : cy + 10; Fs_Join(ip, sizeof ip, cwd, e->name); IconP(ip, KindOf(e), cx + (cellW - is) / 2, iy, is);
              if (e->tag) { int dx = cx + (cellW + is) / 2 - 9, dy = iy + is - 9; G_Circle(dx, dy, 8, T->panel, 255); G_Circle(dx, dy, 6, TAGCOL[e->tag], 255); } }
            if (ed.on && ed.kind == 2 && ed.entry == vis[i]) {
                G_RRect(cx + 4, cy + TXY, cellW - 8, fh + 10, 4, T->field, 255); G_RStroke(cx + 4, cy + TXY, cellW - 8, fh + 10, 4, T->accent, 255);
                G_Text(cx + 8, cy + TXY + 5, ed.buf, T->text, cellW - 16, 0);
            } else {
                int tw = G_TextW(e->name, (int)strlen(e->name));
                if (vis[i] == startEnt) TextSlide(cx + 6 + (tw < cellW - 12 ? (cellW - 12 - tw) / 2 : 0), cy + TXY, e->name, T->text, cellW - 12);
                else G_Text(cx + 6 + (tw < cellW - 12 ? (cellW - 12 - tw) / 2 : 0), cy + TXY, e->name, T->text, cellW - 12, 1);
            }
        }
        if (nvis == 0) CenterMsg("This drawer is empty.");
    } else {
        contentH = nvis * rowH + 64;                 /* blank strip below the last item so there is always empty space to right-click */
        scrollMax = Maxi(0, contentH - rList.h); if (scroll > scrollMax) scroll = scrollMax;
        for (i = 0; i < nvis; i++) {
            int y = rList.y + i * rowH - scroll;
            FEntry *e;
            char d[40], t[40], s[40]; int sel, hot, cy;
            if (y + rowH < rList.y) continue;
            if (y > rList.y + rList.h) break;
            e = &ents[vis[i]]; sel = selF[vis[i]]; hot = hoverRow == i; cy = y + rowH / 2;
            if (sel || hot) G_RRect(rList.x + 6, y + 2, rList.w - 86, rowH - 4, 5, sel ? (hot ? T->selHover : T->sel) : T->hover, sel ? 255 : 200);
            if (vis[i] == startEnt) StartRing(rList.x + 6, y + 2, rList.w - 86, rowH - 4, (rowH - 4) / 2, 2.0f);       /* the start file */
            if (sel) G_RRect(rList.x + 6, y + 10, 3, rowH - 20, 1, T->accent, 255);
            if (dragging && dropKind == 1 && dropIdx == i) { G_RRect(rList.x + 6, y + 2, rList.w - 86, rowH - 4, 5, T->selHover, 255); G_RStroke(rList.x + 6, y + 2, rList.w - 86, rowH - 4, 5, T->accent, 255); }
            if (i == focus && sel == 0 && 0) G_RStroke(rList.x + 6, y + 2, rList.w - 86, rowH - 4, 5, T->accent, 255);
            { char ip[512]; Fs_Join(ip, sizeof ip, cwd, e->name); IconP(ip, KindOf(e), rList.x + 16, cy - 11, 22);
              if (e->tag) { G_Circle(rList.x + 36, cy + 8, 7, T->panel, 255); G_Circle(rList.x + 36, cy + 8, 5, TAGCOL[e->tag], 255); } }
            if (ed.on && ed.kind == 2 && ed.entry == vis[i]) {
                int ex = rList.x + 44;
                G_RRect(ex - 4, y + 4, Mini(360, colDate - 52), rowH - 8, 4, T->field, 255); G_RStroke(ex - 4, y + 4, Mini(360, colDate - 52), rowH - 8, 4, T->accent, 255);
                if (ed.selAll) G_RRect(ex, cy - fh / 2 - 2, G_TextW(ed.buf, ed.len) + 2, fh + 4, 2, T->accent, 255);
                G_Text(ex, cy - fh / 2 - 1, ed.buf, ed.selAll ? T->accentText : T->text, colDate - 60, 0);
                if (!ed.selAll && (tickN / 5) % 2 == 0) G_Fill(ex + G_TextW(ed.buf, ed.cur), cy - fh / 2 - 1, 1, fh + 2, T->text, 255);
            } else {
                int isStart = vis[i] == startEnt;
                if (isStart) TextSlide(rList.x + 44, cy - fh / 2 - 1, e->name, T->text, colDate - (TagW(0) + 66)); else TextC(rList.x + 44, cy, e->name, T->text, colDate - 52);
                if (isStart) StartTag(rList.x + colDate - TagW(0) - 14, cy, 0);   /* this file launches the program */
            }
            FmtDate(e, d, sizeof d); TypeName(e, t, sizeof t);
            TextC(rList.x + colDate, cy, d, T->text2, colType - colDate - 8);
            TextC(rList.x + colType, cy, t, T->text2, colSize - colType - 8);
            if (!e->dir) { int sw; FmtSize(e->size, s, sizeof s); sw = G_TextW(s, (int)strlen(s)); TextC(rList.x + rList.w - 92 - sw, cy, s, T->text2, sw + 4); }
        }
        if (nvis == 0) CenterMsg(filter[0] ? "No items match your search." : viewMode ? "Nothing here." : "This drawer is empty.");
    }
    if (marq) {
        int x0 = rList.x + Mini(pressXc, curXc), x1 = rList.x + Maxi(pressXc, curXc), y0 = rList.y + Mini(pressYc, curYc) - scroll, y1 = rList.y + Maxi(pressYc, curYc) - scroll;
        G_RRect(x0, y0, Maxi(1, x1 - x0), Maxi(1, y1 - y0), 2, T->accent, 55); G_RStroke(x0, y0, Maxi(1, x1 - x0), Maxi(1, y1 - y0), 2, T->accent, 230);
    }
    DrawScrollbar(contentH);
    G_ClipReset();
}

static void DrawStatus(void)
{
    char s[160];
    G_Fill(rStat.x, rStat.y, rStat.w, rStat.h, T->bg, 255);
    G_Fill(rStat.x, rStat.y, rStat.w, 1, T->line, 255);
    if (cwd[0] && nsel) {
        unsigned long long tot = 0; int i; char z[40];
        for (i = 0; i < nents; i++) if (selF[i] && !ents[i].dir) tot += ents[i].size;
        FmtSize(tot, z, sizeof z);
        snprintf(s, sizeof s, "%d of %d items selected%s%s", nsel, nvis, tot ? "   " : "", tot ? z : "");
    } else if (cwd[0]) snprintf(s, sizeof s, "%d item%s", nvis, nvis == 1 ? "" : "s");
    else snprintf(s, sizeof s, "%d drives", nvols);
    TextC(rStat.x + 16, rStat.y + rStat.h / 2, s, T->text2, rStat.w / 2);
    if (status[0] && strcmp(status, s)) TextC(rStat.x + rStat.w / 2, rStat.y + rStat.h / 2, status, T->text2, rStat.w / 2 - 16);
}

static void DrawMenu(void)          /* the Workbench right-click look: blurred glass card, 21px curves, Open Sans Bold, pill highlight */
{
    const u32 tx = dark ? 0xF4F4F7 : 0x1A1A1A, off = dark ? 0x80808A : 0xA0A0A8, ink = dark ? 0xFFFFFF : 0x000000;
    int i, cy = menu.y + MPADY;
    G_Glass(menu.x, menu.y, menu.w, menu.h, 21, dark ? 0x282828 : 0xFFFFFF, 0.10f, 0.22f, dark ? 0.20f : 0.55f);      /* same barely-there veil as the Workbench menu: no tint */
    for (i = 0; i < menu.n; i++) {
        MItem *m = &menu.it[i];
        if (m->sep) { G_Tint(menu.x + 16, cy + MSEP / 2, menu.w - 32, 1, 0, ink, dark ? 0.16f : 0.13f); cy += MSEP; continue; }
        if (menu.hover == i && m->enabled) G_Tint(menu.x + 8, cy + 1, menu.w - 16, MROW - 2, 11, ink, dark ? 0.16f : 0.10f);
        if (m->checked) { G_Line((float)menu.x + 20, (float)cy + 18, (float)menu.x + 24, (float)cy + 22, 2.0f, tx, 255); G_Line((float)menu.x + 24, (float)cy + 22, (float)menu.x + 31, (float)cy + 13, 2.0f, tx, 255); }
        G_OSText(menu.x + menu.tx, cy + (MROW - G_OSH()) / 2 - 1, m->label, m->enabled ? tx : off, menu.w - menu.tx - MPADX, 1);
        cy += MROW;
    }
}

static void DrawPalette(void)
{
    int i, pw = 10 + NSW * 36 + 4, ph = 82;
    G_Shadow(pal.x, pal.y, pw, ph, 8, 14, T->shadowA + 30);
    G_RRect(pal.x, pal.y, pw, ph, 8, T->panel, 255); G_RStroke(pal.x, pal.y, pw, ph, 8, T->line, 255);
    TextC(pal.x + 12, pal.y + 16, "Text color", T->text2, pw - 20);
    for (i = 0; i < NSW; i++) {
        int cx = pal.x + 24 + i * 36, cy = pal.y + 50;
        if (i == fontIdx) G_Circle(cx, cy, 16, T->accent, 255);
        G_Circle(cx, cy, 14, T->line, 255);
        if (i == 0) { G_Circle(cx, cy, 13, LIGHT.text, 255); G_Tri((float)cx, (float)cy - 13, (float)cx + 13, (float)cy, (float)cx, (float)cy + 13, DARK.text, 255); }
        else G_Circle(cx, cy, 13, SW[i], 255);
    }
}
static int PalAt(int x, int y)
{
    int i;
    for (i = 0; i < NSW; i++) { int cx = pal.x + 24 + i * 36, cy = pal.y + 50; if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= 16 * 16) return i; }
    return -1;
}

static int DlgH(void) { return (dlg.kind == 2 || (dlg.kind == 3 && dlg.l4[0])) ? 214 : 168; }
static void DlgButtons(int *bx, int *by, int *bw, int *bh) { *bw = 110; *bh = 34; *bx = W / 2 - 160 + 320 - 24 - 110 * 2 - 10; *by = H / 2 + 54; }
static void DrawDialog(void)
{
    int dw = 360, dh = DlgH(), x = (W - dw) / 2, y = (H - dh) / 2, bx, by, bw, bh;
    G_Fill(0, 0, W, H, 0x000000, 90);
    G_Shadow(x, y, dw, dh, 10, 26, T->shadowA + 60);
    G_RRect(x, y, dw, dh, 10, T->panel, 255); G_RStroke(x, y, dw, dh, 10, T->line, 255);
    G_Text(x + 24, y + 22, dlg.l1, T->text, dw - 48, 1);
    G_Text(x + 24, y + 56, dlg.l2, T->text2, dw - 48, 1);
    if (dlg.l3[0]) G_Text(x + 24, y + 84, dlg.l3, T->text2, dw - 48, 1);
    if (dlg.l4[0]) G_Text(x + 24, y + 112, dlg.l4, T->text2, dw - 48, 1);
    bw = 110; bh = 34; by = y + dh - bh - 20;
    if (dlg.kind == 1) {
        const char *lab = "Erase";
        bx = x + dw - 24 - bw * 2 - 10;
        G_RRect(bx, by, bw, bh, 6, RGB(196,43,28), 255); TextC(bx + (bw - G_TextW(lab, (int)strlen(lab))) / 2, by + bh / 2, lab, 0xFFFFFF, bw);
        G_RRect(bx + bw + 10, by, bw, bh, 6, dlg.hover == 1 ? T->hover : T->field, 255); G_RStroke(bx + bw + 10, by, bw, bh, 6, T->fieldLine, 255); TextC(bx + bw + 10 + 30, by + bh / 2, "Cancel", T->text, bw);
    } else {
        bx = x + dw - 24 - bw;
        G_RRect(bx, by, bw, bh, 6, T->accent, 255); TextC(bx + 40, by + bh / 2, "OK", T->accentText, bw);
        if (dlg.kind == 2 && dlg.canEdit) {                         /* the comment and the switches (tool types) of any file */
            const char *lab = "Edit information..."; int ew = Mini(dw - 48 - bw - 12, G_TextW(lab, (int)strlen(lab)) + 32);
            G_RRect(x + 24, by, ew, bh, 6, dlg.hover == 2 ? T->hover : T->field, 255); G_RStroke(x + 24, by, ew, bh, 6, T->fieldLine, 255);
            TextC(x + 24 + 16, by + bh / 2, lab, T->text, ew - 24);
        }
    }
    (void)bx; (void)DlgButtons;
}

static void DrawProgress(void)
{
    int dw = 420, dh = 128, x = (W - dw) / 2, y = (H - dh) / 2, bx = x + 24, bw = dw - 48, by = y + 78, bh = 14, fill;
    char pc[16];
    G_Fill(0, 0, W, H, 0x000000, 90);
    G_Shadow(x, y, dw, dh, 10, 26, T->shadowA + 60);
    G_RRect(x, y, dw, dh, 10, T->panel, 255); G_RStroke(x, y, dw, dh, 10, T->line, 255);
    G_Text(x + 24, y + 20, pg.title, T->text, dw - 48, 1);
    G_Text(x + 24, y + 48, pg.name, T->text2, dw - 48, 1);
    G_RRect(bx, by, bw, bh, 7, T->field, 255); G_RStroke(bx, by, bw, bh, 7, T->fieldLine, 255);
    if (pg.indet || !pg.tot) {                                       /* no percentage: a sliding block */
        int seg = bw / 4, pos = (int)((Fs_Ms() / 6) % (unsigned long)(bw + seg)) - seg;
        int x0 = bx + (pos < 0 ? 0 : pos), x1 = bx + (pos + seg > bw ? bw : pos + seg);
        if (x1 > x0 + 4) G_RRect(x0, by + 1, x1 - x0, bh - 2, 6, T->accent, 255);
        G_Text(x + 24, by + bh + 8, "Working...", T->text2, 200, 3);
    } else {
        unsigned long long c = pg.cur > pg.tot ? pg.tot : pg.cur; int pct = (int)(c * 100 / pg.tot);
        fill = (int)((unsigned long long)bw * c / pg.tot);
        if (fill >= 14) G_RRect(bx, by, fill, bh, 7, T->accent, 255); else if (fill > 0) G_RRect(bx, by, 14, bh, 7, T->accent, 255);
        snprintf(pc, sizeof pc, "%d%%", pct);
        G_Text(x + dw - 24 - G_TextW(pc, (int)strlen(pc)), by + bh + 8, pc, T->text2, 80, 3);
    }
}

/* ------------------------------------------------------------------ drop tiles + drag ghost */
static void DrawWsIcon(int x, int y, int s)
{
    if (wsPath[0] && G_Icon(wsPath, x, y, s)) return;
    {   float r = s * 0.27f, cx = x + s * 0.74f, cy = y + s * 0.72f;
        G_Sprite(x, y, s, s, builtin_drawer_argb, BUILTIN_DRAWER_W, BUILTIN_DRAWER_H);
        G_Circle((int)cx, (int)cy, (int)r + 2, RGB(255,255,255), 255);
        G_Circle((int)cx, (int)cy, (int)r - 1, RGB(255,181,38), 255);
        G_Tri(cx - r * 0.60f, cy - r * 0.02f, cx, cy - r * 0.62f, cx + r * 0.60f, cy - r * 0.02f, RGB(255,255,255), 255);
        G_Fill((int)(cx - r * 0.38f), (int)(cy - r * 0.02f), (int)(r * 0.76f), (int)(r * 0.56f), RGB(255,255,255), 255);
    }
}
static void DrawDeskIcon(int x, int y, int s) { G_Sprite(x, y, s, s, wb_icon_argb, WB_ICON_W, WB_ICON_H); }       /* the Workbench tile: same rendered style as the SanpOS icons */
static void DrawTile(const Rect *r, int desk)
{
    int hot = dragging && dropKind == (desk ? 4 : 3), inv = dragging && !hot, pulse = (tickN / 4) % 2, s = r->h - 24, tx = r->x + s + 34, i;
    u32 acc = desk ? RGB(60,150,240) : RGB(255,160,30);
    char t2[100];
    G_Shadow(r->x, r->y, r->w, r->h, 12, 8, dark ? 90 : 45);
    G_RRect(r->x, r->y, r->w, r->h, 12, hot ? T->selHover : T->panel, 255);
    if (hot) { for (i = 0; i < 3; i++) G_RStroke(r->x + i, r->y + i, r->w - 2 * i, r->h - 2 * i, 12 - i, acc, 255); }
    else if (inv) { for (i = 0; i < 2; i++) G_RStroke(r->x + i, r->y + i, r->w - 2 * i, r->h - 2 * i, 12 - i, acc, pulse ? 255 : 140); }
    else G_RStroke(r->x, r->y, r->w, r->h, 12, T->line, 255);
    G_RRect(r->x + 1, r->y + 14, 4, r->h - 28, 2, acc, 255);
    if (desk) DrawDeskIcon(r->x + 16, r->y + 12, s); else DrawWsIcon(r->x + 16, r->y + 12, s);
    G_Text(tx, r->y + r->h / 2 - fh - 3, desk ? "Workbench" : "My Workspace", T->text, r->w - (tx - r->x) - 10, 1);
    G_Text(tx + 1, r->y + r->h / 2 - fh - 3, desk ? "Workbench" : "My Workspace", T->text, r->w - (tx - r->x) - 10, 1);
    if (hot) snprintf(t2, sizeof t2, desk ? "Release to put %d shortcut%s on the Workbench" : "Release to move %d item%s here", nsel, nsel == 1 ? "" : "s");
    else snprintf(t2, sizeof t2, "%s", desk ? "Drag files here to put a shortcut on the Workbench" : "Drag files here to move them to My Workspace");
    G_Text(tx, r->y + r->h / 2 + 5, t2, hot ? acc : T->text2, r->w - (tx - r->x) - 10, 3);
}
static void DrawDock(void)
{
    if (rDock.w <= 0) return;
    G_Fill(rDock.x, rDock.y, rDock.w, rDock.h, T->bg, 255);
    DrawTile(&rTileWs, 0); DrawTile(&rTileDesk, 1);
}
static Rect ProgBtn(void)
{
    const char *l = "Execute Program"; int bw = G_TextW(l, (int)strlen(l)) + 76, bh = 38;
    if (bw > rProg.w / 2) bw = rProg.w / 2;
    return (Rect){ rProg.x + rProg.w - 20 - bw, rProg.y + (rProg.h - bh) / 2, bw, bh };
}
static Rect ArcBtn(int k)                                        /* 0 = Extract everything, 1 = Leave the archive */
{
    static const char *const L[2] = { "Extract everything here", "Leave archive" }; int bh = 32, bw = G_TextW(L[k], (int)strlen(L[k])) + 28, x = rArc.x + rArc.w - 16, top = (rArc.h - 16 - bh) / 2;
    if (k == 1) return (Rect){ x - bw, rArc.y + top, bw, bh };
    { int w1 = G_TextW(L[1], (int)strlen(L[1])) + 28; return (Rect){ x - w1 - 10 - bw, rArc.y + top, bw, bh }; }
}
static int arcHover = -1;
static void ZipRow(int x0, int x1, int y, u32 col)                 /* a row of zipper teeth: two interlocking rows */
{
    int x, i = 0;
    for (x = x0; x + 3 <= x1; x += 4, i++) G_Fill(x, y + ((i & 1) ? 0 : 3), 3, 3, col, 210);
}
static void DrawStitches(void)                                     /* inside an archive the page is "stitched shut": a dashed orange seam along its edges */
{
    int x, y, x0, x1, y0, y1; u32 c;
    if (rArc.h <= 0) return;
    c = ArcCol(); x0 = rList.x + 3; x1 = rList.x + rList.w - 5; y0 = rHdr.y + 3; y1 = rList.y + rList.h - 4;
    G_Clip(rList.x, rHdr.y, rList.w, rList.h + rHdr.h);
    for (y = y0 + 2; y + 6 < y1; y += 11) { G_Fill(x0, y, 2, 6, c, 130); G_Fill(x1, y, 2, 6, c, 130); }
    for (x = x0 + 2; x + 6 < x1; x += 11) G_Fill(x, y1, 6, 2, c, 130);
    G_ClipReset();
}
static void DrawArcBar(void)
{
    char a[560], t[300]; const char *in; int k, tw, ty; u32 c = ArcCol();
    if (rArc.h <= 0) return;
    G_Fill(rArc.x, rArc.y, rArc.w, rArc.h, T->bg, 255);
    G_Tint(rArc.x, rArc.y, rArc.w, rArc.h, 0, c, dark ? 0.17f : 0.14f);
    {   /* the zipper along the bottom of the bar: closed teeth, and the slider with its pull tab where it was opened */
        int zy = rArc.y + rArc.h - 15, px = rArc.x + 16, x, i = 0;
        for (x = px + 30; x + 4 <= rArc.x + rArc.w - 3; x += 5, i++) { G_Fill(x, zy + ((i & 1) ? 0 : 4), 4, 4, c, 230); G_Fill(x + 1, zy + ((i & 1) ? 3 : 0), 2, 1, c, 120); }
        G_RRect(px, zy - 3, 26, 14, 4, c, 255);                                            /* the slider */
        G_RRect(px + 4, zy + 1, 12, 6, 2, T->bg, 255);                                     /* its window */
        G_RRect(px - 11, zy, 12, 8, 4, c, 255); G_RRect(px - 8, zy + 2, 6, 4, 2, T->bg, 255);   /* the pull tab with its hole */
        G_Fill(rArc.x, rArc.y + rArc.h - 1, rArc.w, 1, c, 255);
    }
    if (!ArcSplit(cwd, a, sizeof a, &in)) return;
    IconP(a, IK_ARCHIVE, rArc.x + 14, rArc.y + (rArc.h - 16 - 30) / 2, 30);
    tw = ArcBtn(0).x - (rArc.x + 56) - 12;
    snprintf(t, sizeof t, "Packed: %s", Fs_FilePart(a));
    ty = rArc.y + 7;
    G_OSTextS(rArc.x + 54, ty, t, c, 0.62f);
    G_Text(rArc.x + 54, ty + G_OSH() * 62 / 100 + 3, "Read-only: copy items out, or extract all", T->text2, tw, 1);
    for (k = 0; k < 2; k++) {
        static const char *const L[2] = { "Extract everything here", "Leave archive" }; Rect b = ArcBtn(k);
        G_RRect(b.x, b.y, b.w, b.h, b.h / 2, k == 0 ? (arcHover == k ? c : c) : (arcHover == k ? T->hover : T->field), 255);
        if (k == 0 && arcHover != 0) G_Tint(b.x, b.y, b.w, b.h, b.h / 2, T->bg, dark ? 0.55f : 0.70f);
        G_RStroke(b.x, b.y, b.w, b.h, b.h / 2, k == 0 ? c : T->fieldLine, 255);
        G_Text(b.x + 14, b.y + b.h / 2 - fh / 2 - 1, L[k], (k == 0 && arcHover == 0) ? (dark ? RGB(30,20,8) : RGB(255,255,255)) : T->text, b.w - 20, 0);
    }
}
static int ArcBarClick(int x, int y)                              /* 1 if the click was on the archive bar */
{
    int k; if (rArc.h <= 0 || !inR(&rArc, x, y)) return 0;
    for (k = 0; k < 2; k++) { Rect b = ArcBtn(k); if (inR(&b, x, y)) {
        if (k == 0) ArcExtract(1);
        else { char a[560], par[560]; const char *in; if (ArcSplit(cwd, a, sizeof a, &in)) { snprintf(par, sizeof par, "%s", a); if (Fs_Parent(par)) GoTo(par, 1); } }
        return 1; } }
    return 1;
}
static void DrawProg(void)
{
    Rect b; const char *l = "Execute Program", *t = "This drawer contains a program."; int lw, lx, tw;
    if (rProg.w <= 0 || startEnt < 0) return;
    G_Fill(rProg.x, rProg.y, rProg.w, rProg.h, T->bg, 255);
    G_Fill(rProg.x, rProg.y, rProg.w, 1, T->line, 255);
    b = ProgBtn(); tw = b.x - rProg.x - 40;
    G_Text(rProg.x + 20, rProg.y + rProg.h / 2 - fh - 1, t, T->text, tw, 1);
    TextSlide(rProg.x + 20, rProg.y + rProg.h / 2 + 3, ents[startEnt].name, T->text2, tw);
    G_RRect(b.x, b.y, b.w, b.h, b.h / 2, progHover ? T->hover : T->field, 255);
    StartRing(b.x, b.y, b.w, b.h, b.h / 2, 2.2f);
    lw = G_TextW(l, (int)strlen(l)); lx = b.x + (b.w - lw) / 2 + 12;
    G_Tri((float)lx - 24, (float)b.y + 12, (float)lx - 24, (float)b.y + b.h - 12, (float)lx - 9, (float)b.y + b.h / 2, T->text, 255);
    G_Text(lx, b.y + b.h / 2 - fh / 2 - 1, l, T->text, b.w - 40, 0);
}
static void ProgRun(void)
{
    char p[560], s[200];
    if (startEnt < 0) return;
    Fs_Join(p, sizeof p, cwd, ents[startEnt].name);
    G_Busy(1); Fs_Open(p); BusyFor(2500);
    snprintf(s, sizeof s, "Starting %s...", ents[startEnt].name); Status(s);
}
static void DrawGhost(void)
{
    int i, first = -1, w, x = mx + 16, y = my + 12;
    char lbl[300];
    for (i = 0; i < nents; i++) if (selF[i]) { first = i; break; }
    if (first < 0) return;
    if (nsel > 1) snprintf(lbl, sizeof lbl, "%d items", nsel); else snprintf(lbl, sizeof lbl, "%s", ents[first].name);
    w = Mini(G_TextW(lbl, (int)strlen(lbl)) + 58, 330);
    if (x + w > W - 4) x = W - 4 - w;
    if (y + 40 > H) y = H - 44;
    if (nsel > 1) G_RRect(x + 5, y + 5, w, 36, 8, T->panel, 200);
    G_Shadow(x, y, w, 36, 8, 8, 100);
    G_RRect(x, y, w, 36, 8, T->panel, 248); G_RStroke(x, y, w, 36, 8, T->accent, 255);
    { char ip[512]; Fs_Join(ip, sizeof ip, cwd, ents[first].name); IconP(ip, KindOf(&ents[first]), x + 8, y + 7, 22); }
    G_Text(x + 40, y + 18 - fh / 2 - 1, lbl, T->text, w - 48, 1);
}

/* ------------------------------------------------------------------ the launch card (the start file: Execute Program + pin it) */
static u32 Mix(u32 a, u32 b, int t)               /* a toward b, t = 0..255 */
{
    int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255, br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
    if (t < 0) t = 0; if (t > 255) t = 255;
    return RGB(ar + (br - ar) * t / 255, ag + (bg - ag) * t / 255, ab + (bb - ab) * t / 255);
}
static float Cl01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static float EaseOut(float t) { float u = 1 - t; return 1 - u * u * u; }
static float EaseBack(float t) { float u = t - 1; return 1 + 2.5f * u * u * u + 1.5f * u * u; }       /* overshoots a little, then settles */
static const char *LC_L[5] = { "Pin to menu", "Pin to SanpOS Bar", "Pin to SanpOS sidebar", "Put shortcut on the Workbench", "Open with CLine" };
static const char *LC_D[4] = { "Pinned to the menu", "Pinned to the SanpOS Bar", "Pinned to the SanpOS sidebar", "Shortcut is on the Workbench" };
typedef struct { int x, y, w, h, bigY, secY, secH; } LcG;
static void LcGeom(LcG *g)
{
    int hdr;
    g->secH = H >= 560 ? 40 : H >= 480 ? 34 : 28;
    {   int need = 440, k, lw;                                      /* wide enough for the longest label and the path, whatever the font size */
        for (k = 0; k < 5; k++) { lw = G_TextW(LC_L[k], (int)strlen(LC_L[k])) + 48 + 56 + 8; if (lw > need) need = lw; }
        for (k = 0; k < 4; k++) { lw = G_TextW(LC_D[k], (int)strlen(LC_D[k])) + 48 + 56 + 8; if (lw > need) need = lw; }
        lw = G_TextW(cwd, (int)strlen(cwd)) + 104 + 24; if (lw > need) need = lw;
        lw = G_TextW(lc.name, (int)strlen(lc.name)) + 104 + 24; if (lw > need) need = lw;
        { const char *lk = "Edit more information about the program"; lw = G_TextW(lk, (int)strlen(lk)) + 48 + 8; if (lw > need) need = lw; }
        g->w = Mini(need, W - 24); }
    hdr = Maxi(24 + 64 + 22, 26 + 3 * (fh + 4) + 14);                  /* the three header lines always end above the big button */
    g->h = hdr + 56 + 18 + 5 * g->secH + 4 * 6 + 12 + (fh + 12) + fh + 22;
    g->x = (W - g->w) / 2; g->y = (H - g->h) / 2; if (g->y < 4) g->y = 4;
    g->bigY = g->y + hdr; g->secY = g->bigY + 56 + 18;
}

static void LcOpen(int pos)
{
    FEntry *e = &ents[vis[pos]]; int k;
    memset(&lc, 0, sizeof lc);
    strncpy(lc.name, e->name, sizeof lc.name - 1);
    Fs_Join(lc.path, sizeof lc.path, cwd, e->name);
    FmtSize(e->size, lc.size, sizeof lc.size);
    for (k = 0; k < 3; k++) lc.done[k] = Fs_Pin(k, lc.path, NULL, 1) == 2;
    lc.on = 1; lc.hover = -2; lc.t0 = Fs_Ms();
    ed.on = 0; dirty = 1;
}
static void LcClose(void) { if (lc.on && !lc.closing) { lc.closing = 1; lc.tc = Fs_Ms(); dirty = 1; } }
static void LcMsg(const char *s) { strncpy(lc.msg, s, sizeof lc.msg - 1); lc.msg[sizeof lc.msg - 1] = 0; dirty = 1; }
static void LcExecute(void)
{
    char s[200];
    G_Busy(1); Fs_Open(lc.path); BusyFor(2500);
    snprintf(s, sizeof s, "Starting %s...", lc.name); Status(s);
    LcClose();
}
static void LcClick(int i)                 /* 0 = Execute program, 1..5 = the small buttons */
{
    int r;
    if (i == 0) { LcExecute(); return; }
    G_Busy(1);
    switch (i) {
    case 1: r = Fs_Pin(0, lc.path, NULL, 0);
        LcMsg(r == 1 ? "Added to the menu. Right-click the top bar > Reload bar to show it." : r == 2 ? "It is already in the menu." : r == 3 ? "The menu is full (32 programs)." : "Could not save the menu.");
        if (r == 1 || r == 2) lc.done[0] = 1; break;
    case 2: r = Fs_Pin(1, lc.path, NULL, 0);
        LcMsg(r == 1 ? "Pinned to the SanpOS Bar." : r == 2 ? "It is already on the SanpOS Bar." : "The SanpOS Bar is not set up yet (no Iconbar.prefs).");
        if (r == 1 || r == 2) lc.done[1] = 1; break;
    case 3: r = Fs_Pin(2, lc.path, NULL, 0);
        LcMsg(r == 1 ? (Fs_SideEnabled() ? "Pinned to the SanpOS sidebar." : "Pinned. Switch the sidebar on: right-click the top bar > Side launcher.") : r == 2 ? "It is already on the SanpOS sidebar." : "Could not save the sidebar.");
        if (r == 1 || r == 2) lc.done[2] = 1; break;
    case 4: r = Fs_LeaveOut(lc.path);
        LcMsg(r == 1 ? "Shortcut put on the Workbench (it shows when the Workbench refreshes)." : r == 2 ? "It is already on the Workbench." : "Could not put it on the Workbench.");
        if (r == 1 || r == 2) lc.done[3] = 1; break;
    case 6: if (UI_ProgInfoHook) { G_Busy(0); UI_ProgInfoHook(lc.path); LcClose(); return; } LcMsg("The information window is not available."); break;
    case 5: r = cwd[0] ? Fs_OpenCLine(cwd) : 0;
        LcMsg(r == 1 ? "Opening CLine in this drawer..." : r == 2 ? "CLine was not found - opened a Shell instead." : "Could not open the terminal."); break;
    }
    G_Busy(0);
}
static int LcAt(int x, int y)              /* 9 outside the card, -1 on the card, 0 big button, 1..5 small buttons, 6 the quiet "edit more information" link */
{
    LcG g; int i;
    LcGeom(&g);
    if (x < g.x || y < g.y || x >= g.x + g.w || y >= g.y + g.h) return 9;
    if (x >= g.x + 24 && x < g.x + g.w - 24 && y >= g.bigY && y < g.bigY + 56) return 0;
    for (i = 0; i < 5; i++) { int by = g.secY + i * (g.secH + 6); if (x >= g.x + 24 && x < g.x + g.w - 24 && y >= by && y < by + g.secH) return i + 1; }
    { int ly = g.secY + 5 * g.secH + 4 * 6 + 8; if (x >= g.x + 24 && x < g.x + g.w - 24 && y >= ly && y < ly + fh + 10) return 6; }
    return -1;
}
static float LcElem(unsigned long now, int delay, int dur)      /* 0..1 for one piece of the card, started `delay` ms after it opened */
{
    if (lc.closing) return 1;
    return EaseOut(Cl01((float)((long)(now - lc.t0) - delay) / (float)dur));
}
static void DrawLaunch(void)
{
    LcG g; unsigned long now = Fs_Ms(); float t, a, off, pop, eb; int i, oy, ia, isz, bx, by, bw;
    u32 panel = T->panel;
    LcGeom(&g);
    if (lc.closing) { t = Cl01((float)(now - lc.tc) / 150.f); a = 1 - t; off = t * t * 18; pop = 1; }
    else { t = Cl01((float)(now - lc.t0) / 280.f); a = Cl01(t * 2.2f); off = (1 - EaseBack(t)) * 34; pop = EaseBack(Cl01((float)((long)(now - lc.t0) - 40) / 300.f)); }
    ia = (int)(a * 255); oy = (int)off;
    G_Fill(0, 0, W, H, 0x000000, (int)(a * 120));
    G_Shadow(g.x, g.y + oy, g.w, g.h, 14, 30, (int)((T->shadowA + 70) * a));
    G_RRect(g.x, g.y + oy, g.w, g.h, 14, panel, ia);
    G_RStroke(g.x, g.y + oy, g.w, g.h, 14, T->line, ia);
    /* header: icon pops in, then name, kind and drawer */
    isz = (int)(64 * (0.55f + 0.45f * pop)); if (isz < 8) isz = 8;
    IconP(lc.path, IK_APP, g.x + 24 + (64 - isz) / 2, g.y + oy + 24 + (64 - isz) / 2, isz);
    { int tx = g.x + 104, tw = g.w - 128, ty = g.y + oy + 26;
      TextSlide(tx, ty, lc.name, Mix(panel, T->text, ia), tw);
      { char s[80]; snprintf(s, sizeof s, "Application  -  %s", lc.size); G_Text(tx, ty + fh + 4, s, Mix(panel, T->text2, ia), tw, 1); }
      G_Text(tx, ty + 2 * (fh + 4), cwd, Mix(panel, T->text2, ia), tw, 1); }
    /* the big, obvious button: a neutral face with the same turning colour ring as the start file */
    eb = LcElem(now, 40, 240); { int sh = (int)((1 - eb) * 18); int aa = (int)(ia * eb);
      bx = g.x + 24; by = g.bigY + oy + sh; bw = g.w - 48;
      if (lc.hover == 0) G_Shadow(bx, by, bw, 56, 28, 14, (int)(60 * eb * a));
      G_RRect(bx, by, bw, 56, 28, lc.hover == 0 ? T->hover : T->field, aa);
      if (eb > 0.6f) StartRing(bx, by, bw, 56, 28, 2.5f);
      if (eb > 0.5f) { const char *l = "Execute Program"; int lw = G_TextW(l, (int)strlen(l)), lx = bx + (bw - lw) / 2 + 12;
        G_Tri((float)lx - 26, (float)by + 18, (float)lx - 26, (float)by + 38, (float)lx - 9, (float)by + 28, T->text, (int)(255 * eb * a));
        G_Text(lx, by + 28 - fh / 2 - 1, l, T->text, bw - 40, 0); } }
    /* the smaller ones, one after the other */
    for (i = 0; i < 5; i++) {
        float e = LcElem(now, 90 + i * 45, 220); int sh = (int)((1 - e) * 14), aa = (int)(ia * e), dn = i < 4 && lc.done[i];
        u32 fg = Mix(panel, dn ? T->text2 : T->text, aa);
        bx = g.x + 24; by = g.secY + i * (g.secH + 6) + oy + sh; bw = g.w - 48;
        G_RRect(bx, by, bw, g.secH, 8, lc.hover == i + 1 ? T->hover : T->field, aa);
        G_RStroke(bx, by, bw, g.secH, 8, T->fieldLine, aa);
        G_Text(bx + 16, by + g.secH / 2 - fh / 2 - 1, dn ? LC_D[i] : LC_L[i], fg, bw - 56, 1);
        if (dn) { int cx = bx + bw - 22, cy = by + g.secH / 2; u32 ac = Mix(panel, T->accent, aa);
            G_Line((float)cx - 5, (float)cy, (float)cx - 1, (float)cy + 4, 2.0f, ac, 255); G_Line((float)cx - 1, (float)cy + 4, (float)cx + 6, (float)cy - 5, 2.0f, ac, 255); }
    }
    {   const char *lk = "Edit more information about the program"; int ly = g.secY + 5 * g.secH + 4 * 6 + 12 + oy, lw = G_TextW(lk, (int)strlen(lk)), hot = lc.hover == 6;     /* quiet: looks like a note until the pointer is on it */
        if (lw > g.w - 48) lw = g.w - 48;
        G_Text(g.x + 24, ly, lk, Mix(panel, hot ? T->text : T->text2, ia * (hot ? 255 : 170) / 255), g.w - 48, 1);
        if (hot) G_Fill(g.x + 24, ly + fh + 1, lw, 1, Mix(panel, T->text, ia), 255);
    }
    G_Text(g.x + 24, g.secY + 5 * g.secH + 4 * 6 + 12 + (fh + 12) + oy, lc.msg[0] ? lc.msg : "Esc closes this card", Mix(panel, T->text2, ia), g.w - 48, 1);
}

/* ------------------------------------------------------------------ Easter egg: type a cat's name instead of a path */
static const struct { const char *name; const unsigned char *img; } CATS[5] = {
    { "Bengi", cat_bengi }, { "Arif", cat_arif }, { "Duman", cat_duman }, { "Tiggie", cat_tiggie }, { "Marchie", cat_marchie } };
static struct { int on, cat; unsigned long t0; } egg;
static int EggTry(const char *typed)
{
    char b[64]; int n = 0, k;
    while (*typed == ' ') typed++;
    while (*typed && n < 60) b[n++] = *typed++;
    while (n > 0 && (b[n - 1] == ' ' || b[n - 1] == ':' || b[n - 1] == '/')) n--;
    b[n] = 0;
    if (!n || strpbrk(b, ":/") || Fs_Exists(b)) return 0;                 /* a real path always wins */
    for (k = 0; k < 5; k++) if (!strcasecmp(b, CATS[k].name)) { egg.on = 1; egg.cat = k; egg.t0 = Fs_Ms(); dirty = 1; return 1; }
    return 0;
}
static void EggRosette(int cx, int cy)
{
    int k; G_Circle(cx, cy, 15, 0x8A5A0F, 255); G_Circle(cx, cy, 13, 0xFFE08A, 255); G_Circle(cx, cy, 10, 0xC98A1A, 255);
    for (k = 0; k < 8; k++) { float a = k * 0.785398f; G_Circle(cx + (int)(cosf(a) * 7.0f), cy + (int)(sinf(a) * 7.0f), 2, 0xFFE9A8, 255); }
    G_Circle(cx, cy, 4, 0xFFF0C0, 255); G_Circle(cx - 1, cy - 1, 1, 0xFFFFFF, 255);
}
static void EggBlocks(int x, int y, int len, int horiz)             /* little carved blocks along the inner edge of the frame */
{
    int i; for (i = 0; i + 8 <= len; i += 14) { if (horiz) G_RRect(x + i, y, 8, 6, 2, 0x9A6410, 255); else G_RRect(x, y + i, 6, 8, 2, 0x9A6410, 255); }
}
static void DrawEgg(void)
{
    float t = Cl01((Fs_Ms() - egg.t0) / 450.0f), e = EaseBack(t);
    int P = Mini(288, Mini(H - 230, W - 130)), band = 26, plateH = 52, fw, fh, x, y, dy, px0, py0, tw, pw, plx, ply, cx;
    const char *nm = CATS[egg.cat].name;
    if (P < 96) P = 96;
    fw = fh = P + 2 * band;
    dy = (int)((1.0f - e) * -(H / 2));
    x = (W - fw) / 2; y = (H - (fh + plateH)) / 2 + dy; if (y < 20 && dy == 0) y = 20;
    G_Fill(0, 0, W, H, 0x000000, (int)(150 * Cl01(t * 2.2f)));
    G_Shadow(x, y, fw, fh + plateH - 6, 20, 34, 150);
    /* a grand gallery frame: layered gold, carved blocks, rosettes in the corners */
    G_RRect(x, y, fw, fh, 14, 0x7A4E0C, 255);
    G_RRect(x + 2, y + 2, fw - 4, fh - 4, 12, 0xE8B94A, 255);
    G_RRect(x + 6, y + 6, fw - 12, fh - 12, 10, 0xFFE08A, 255);
    G_RRect(x + 10, y + 10, fw - 20, fh - 20, 8, 0xB87A14, 255);
    G_RRect(x + 13, y + 13, fw - 26, fh - 26, 6, 0xD9A12C, 255);
    EggBlocks(x + 30, y + 15, fw - 60, 1); EggBlocks(x + 30, y + fh - 21, fw - 60, 1);
    EggBlocks(x + 15, y + 30, fh - 60, 0); EggBlocks(x + fw - 21, y + 30, fh - 60, 0);
    px0 = x + band; py0 = y + band;
    G_RRect(px0 - 3, py0 - 3, P + 6, P + 6, 6, 0x4A2E06, 255);
    G_Image(px0, py0, P, P, CATS[egg.cat].img, 288, 288, 3);
    G_RStroke(px0, py0, P, P, 3, 0xFFFFFF, 70);
    EggRosette(x + 17, y + 17); EggRosette(x + fw - 17, y + 17); EggRosette(x + 17, y + fh - 17); EggRosette(x + fw - 17, y + fh - 17);
    EggRosette(x + fw / 2, y + 13); EggRosette(x + fw / 2, y + fh - 13);
    cx = x + fw / 2;
    /* a brass museum plaque with the name */
    tw = G_OSW(nm, (int)strlen(nm)); pw = Maxi(fw * 6 / 10, tw + 80); plx = x + (fw - pw) / 2; ply = y + fh + 6;
    G_RRect(plx, ply, pw, plateH - 8, 6, 0x6B4A0C, 255);
    G_RRect(plx + 2, ply + 2, pw - 4, plateH - 12, 5, 0xE3C26A, 255);
    G_RRect(plx + 5, ply + 5, pw - 10, plateH - 18, 3, 0xF2D98A, 255);
    G_Circle(plx + 12, ply + (plateH - 8) / 2, 3, 0x8A6A1A, 255); G_Circle(plx + pw - 12, ply + (plateH - 8) / 2, 3, 0x8A6A1A, 255);
    G_OSText(plx + (pw - tw) / 2, ply + (plateH - 8 - G_OSH()) / 2, nm, 0x3A2A08, pw, 0);
}
void UI_AnimStep(void) { if (egg.on) dirty = 1; if (!lc.on) return; if (lc.closing && Fs_Ms() - lc.tc >= 150) lc.on = 0; dirty = 1; }
int UI_Animating(void) { if (egg.on && Fs_Ms() - egg.t0 < 520) return 1; if (!lc.on) return 0; return lc.closing ? 1 : (Fs_Ms() - lc.t0 < 520); }

void UI_Draw(void)
{
    int i;
    slideOn = 0;
    Layout();
    if (W != G_W() || H != G_H()) G_Init(W, H);
    G_ClipReset();
    G_Fill(0, 0, W, H, T->bg, 255);                                    /* mica-like background */
    /* nav row */
    {   const Rect *rr[4] = { &rBack, &rFwd, &rUp, &rRef }; static const int id[4] = { C_BACK, C_FWD, C_UP, C_REFRESH };
        for (i = 0; i < 4; i++) {
            int on = id[i] == C_BACK ? hpos > 0 : id[i] == C_FWD ? hpos + 1 < nhist : id[i] == C_UP ? cwd[0] != 0 : 1;
            if (hoverBtn == id[i] && on) G_RRect(rr[i]->x, rr[i]->y, rr[i]->w, rr[i]->h, 6, T->hover, 255);
            Glyph(id[i], rr[i]->x + rr[i]->w / 2, rr[i]->y + rr[i]->h / 2, on ? T->text : (dark ? RGB(100,100,100) : RGB(185,185,185)));
        }
    }
    DrawBreadcrumb(); DrawSearch();
    /* command bar */
    for (i = 0; i < nbtn; i++) {
        int en = 1, id = btns[i].id;
        if (id == C_CUT || id == C_COPY || id == C_DELETE || id == C_RENAME) en = nsel > 0 && cwd[0] && (id != C_RENAME || nsel == 1);
        if (id == C_PASTE) en = nclip > 0 && cwd[0];
        if (id == C_NEW) en = cwd[0] != 0;
        if (RootLocked() && (id == C_CUT || id == C_DELETE || id == C_RENAME || id == C_PASTE || id == C_NEW)) en = 0;
        if (rArc.h > 0 && (id == C_CUT || id == C_DELETE || id == C_RENAME || id == C_PASTE || id == C_NEW)) en = 0;     /* an archive is read-only */
        if (btns[i].sepBefore) G_Fill(btns[i].r.x - 9, rCmd.y + 11, 1, 24, T->line, 255);
        Button(&btns[i], en);
    }
    G_Fill(0, NAVH + CMDH - 1, W, 0, T->line, 255);
    if (classic) G_Fill(0, NAVH + CMDH + SCH - 1, W, 1, T->line, 255);
    BuildSide(); DrawSide(); DrawTabs(); DrawArcBar();
    /* content panel with rounded top-left like Win11 */
    G_RRect(rList.x, rHdr.y, rList.w, rHdr.h + rList.h, 0, T->panel, 255);
    if (rArc.h > 0) G_Tint(rList.x, rHdr.y, rList.w, rHdr.h + rList.h, 0, ArcCol(), dark ? 0.05f : 0.05f);          /* a warm wash over the page while you are inside an archive */
    G_RStroke(rHdr.x, rHdr.y, rHdr.w + 8, rHdr.h + rList.h + 8, 8, T->line, 255);
    G_Clip(0, rHdr.y, W, H - rHdr.y - STATH);
    DrawHeader(); DrawList();
    G_ClipReset();
    DrawStitches();
    DrawProg();
    DrawStatus();
    DrawDock();
    if (dragging) DrawGhost();
    G_Present(pv.on || menu.on || dlg.on || pal.on || pg.on || lc.on || egg.on);
    if (pv.on) { DrawPreview(); G_Present(menu.on || dlg.on || pal.on || pg.on || lc.on || egg.on); }
    if (menu.on) { DrawMenu(); G_Present(dlg.on || pg.on || lc.on || egg.on); }
    if (pal.on) { DrawPalette(); G_Present(dlg.on || pg.on || lc.on || egg.on); }
    if (dlg.on) { DrawDialog(); G_Present(pg.on || lc.on || egg.on); }
    if (pg.on) { DrawProgress(); G_Present(lc.on || egg.on); }
    if (lc.on) { DrawLaunch(); G_Present(egg.on); }
    if (egg.on) { DrawEgg(); G_Present(0); }
    dirty = 0;
}

/* ------------------------------------------------------------------ input */
static int RowAt(int x, int y)                       /* position in vis[] under the pointer, or -1 */
{
    if (!inR(&rList, x, y) || !cwd[0]) return -1;
    if (viewIcons) {
        int c = (x - rList.x - 12) / cellW, r = (y - rList.y - 8 + scroll) / cellH, i;
        if (x < rList.x + 12 || c >= cellCols || y < rList.y + 8) return -1;
        i = r * cellCols + c;
        return (i >= 0 && i < nvis) ? i : -1;
    } else {
        int i = (y - rList.y + scroll) / rowH;
        if (x >= rList.x + rList.w - 80) return -1;      /* blank strip at the right end: start a rubber-band selection there */
        return (i >= 0 && i < nvis) ? i : -1;
    }
}

static int BtnAt(int x, int y)
{
    int i;
    if (inR(&rBack, x, y)) return C_BACK; if (inR(&rFwd, x, y)) return C_FWD;
    if (inR(&rUp, x, y)) return C_UP; if (inR(&rRef, x, y)) return C_REFRESH;
    for (i = 0; i < nbtn; i++) if (inR(&btns[i].r, x, y)) return btns[i].id;
    return -1;
}
static int SideAt(int x, int y)
{
    int i;
    if (!inR(&rSide, x, y)) return -1;
    for (i = 0; i < nside; i++) { Rect r = SideRect(i); if (!side[i].header && inR(&r, x, y)) return i; }
    return -1;
}

void UI_Init(int w, int h, const char *startPath)
{
    char v[32];
    W = w; H = h; G_Init(w, h);
    if (Fs_ReadSetting("dark", v, sizeof v)) dark = v[0] == '1';
    if (Fs_ReadSetting("icons", v, sizeof v)) viewIcons = v[0] == '1';
    if (Fs_ReadSetting("info", v, sizeof v)) showInfo = v[0] == '1';
    if (Fs_ReadSetting("sort", v, sizeof v)) sortKey = atoi(v) & 3;
    if (Fs_ReadSetting("desc", v, sizeof v)) sortDesc = v[0] == '1';
    if (Fs_ReadSetting("fontcol", v, sizeof v)) { fontIdx = atoi(v); if (fontIdx < 0 || fontIdx >= NSW) fontIdx = 1; }
    if (Fs_ReadSetting("classic", v, sizeof v)) classic = v[0] == '1';
    if (Fs_ReadSetting("showram", v, sizeof v)) showRam = v[0] != '0';
    if (Fs_ReadSetting("showsys", v, sizeof v)) showSys = v[0] == '1';
    if (Fs_ReadSetting("defbrowser", v, sizeof v)) defBrowser = v[0] == '1';
    { int g; for (g = 0; g < NGRP; g++) { char k[16]; snprintf(k, sizeof k, "app%d", g); if (!Fs_ReadSetting(k, grpProg[g], sizeof grpProg[g])) grpProg[g][0] = 0; } }
    {   /* text files and rich text documents open in Quillwork unless you chose something else (done once, as soon as Quillwork is installed) */
        char fl[8]; const char *qw = UI_AppPath(0);
        if (!Fs_ReadSetting("qwdefault", fl, sizeof fl) && Fs_Exists(qw)) {
            if (!grpProg[0][0]) snprintf(grpProg[0], sizeof grpProg[0], "%s", qw);
            if (!grpProg[1][0]) snprintf(grpProg[1], sizeof grpProg[1], "%s", qw);
            Fs_WriteSetting("qwdefault", "1"); SpSave();
        }
    }
    { int m = Fs_SystemMode(); if (m >= 0) { dark = m; lastSys = m; } }
    SetTheme(dark);
    ResolvePaths(); LoadVols(); Layout(); BuildSide();
    LoadRing();
    nhist = 0; hpos = 0;
    GoTo(startPath && startPath[0] && Fs_IsDir(startPath) ? startPath : "", 1);
}
void UI_Resize(int w, int h) { W = w; H = h; G_Init(w, h); Layout(); dirty = 1; }
int  UI_Dirty(void) { int d = dirty; return d; }
const char *UI_Title(void) { return title; }
int  UI_WantsQuit(void) { return quit; }
void UI_Shutdown(void) { SaveSettings(); PvFree(); TabsClear(); ArcCacheClear(); if (Fs_IsDir(TmpBase())) Fs_Delete(TmpBase()); }

void UI_PollMode(void)          /* called about twice a second (timer), also when the window is not active */
{
    int m = Fs_SystemMode();
    if (busyUntil && Fs_Ms() > busyUntil) { G_Busy(0); busyUntil = 0; }
    if (m >= 0 && m != lastSys) { lastSys = m; if (m != dark) { SetTheme(m); SaveSettings(); } dirty = 1; }
}
static int StartShown(void)
{
    int p, top;
    if (startEnt < 0) return 0;
    for (p = 0; p < nvis; p++) if (vis[p] == startEnt) break;
    if (p >= nvis) return 0;
    top = viewIcons ? (p / cellCols) * cellH : p * rowH;
    return top + (viewIcons ? cellH : rowH) > scroll && top < scroll + rList.h;
}
void UI_Tick(void)
{
    tickN++;
    if (ed.on && tickN % 5 == 0) dirty = 1;
    if (dragging && tickN % 4 == 0) dirty = 1;
    if (busyUntil && Fs_Ms() > busyUntil) { G_Busy(0); busyUntil = 0; }
    if (slideOn && tickN % 2 == 0) dirty = 1;                                 /* a long program name is sliding */
    if (lc.on && nring >= 2 && tickN % 2 == 0) { ringPhase = (tickN % 120) / 120.0f; dirty = 1; }
    else if (startEnt >= 0 && nring >= 2 && tickN % 2 == 0 && (rProg.w > 0 || StartShown())) { ringPhase = (tickN % 120) / 120.0f; dirty = 1; }     /* the outline colours turn (one round in about 12 s) */
}

/* ------------------------------------------------------------------ drag & drop logic */
static int CiEq(const char *a, const char *b)
{
    while (*a && *b) { if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0; a++; b++; }
    return *a == *b;
}
static int IsInside(const char *dest, const char *src)          /* dest is src itself, or inside it */
{
    size_t i, n = strlen(src);
    for (i = 0; i < n; i++) if (tolower((unsigned char)dest[i]) != tolower((unsigned char)src[i])) return 0;
    return dest[n] == 0 || dest[n] == '/';
}
static void UpdateDropTarget(int x, int y)
{
    int s, r;
    dropKind = 0; dropIdx = -1;
    if (RootLocked()) return;                                         /* nothing can be dragged out of or into the locked root */
    { int tb = TabAt(x, y, NULL); if (tb >= 0 && tb != curTab && tabs[tb].cwd[0] && !IsArcPath(tabs[tb].cwd)) { dropKind = 5; dropIdx = tb; return; } }
    if (inR(&rTileWs, x, y)) dropKind = 3;
    else if (inR(&rTileDesk, x, y)) dropKind = 4;
    else if ((s = SideAt(x, y)) >= 0 && side[s].path && side[s].path[0] && !CiEq(side[s].path, cwd)) { dropKind = 2; dropIdx = s; }
    else if ((r = RowAt(x, y)) >= 0 && ents[vis[r]].dir && !selF[vis[r]]) { dropKind = 1; dropIdx = r; }
    if (x >= rList.x && x < rList.x + rList.w) {                   /* scroll while dragging near the edges */
        if (y < rList.y + 18 && y >= rList.y - 40) { scroll -= 22; if (scroll < 0) scroll = 0; }
        else if (y > rList.y + rList.h - 18 && y < rList.y + rList.h + 4) { scroll += 22; if (scroll > scrollMax) scroll = scrollMax; }
    }
}
static int EnsureIcon(const char *src, int isdir, int exe)       /* make sure src has an .info (copy the default one); 1 if it has one */
{
    char inf[560], dinf[560];
    static const char *pre[] = { "ENV:Sys/", "ENVARC:Sys/", "SYS:Prefs/Env-Archive/Sys/" };
    int k;
    snprintf(dinf, sizeof dinf, "%s.info", src);
    if (!Fs_Exists(dinf)) {                                          /* every Workbench item needs an icon */
        for (k = 0; k < 3; k++) {
            snprintf(inf, sizeof inf, "%sdef_%s.info", pre[k], isdir ? "Drawer" : exe ? "Tool" : "Project");
            if (Fs_Exists(inf)) { Fs_Copy(inf, dinf); break; }
        }
    }
    return Fs_Exists(dinf);
}
static int LeaveOutItem(const char *src, int isdir, int exe)     /* Workbench "Leave Out": the icon shows on the desktop, the file stays where it is */
{
    EnsureIcon(src, isdir, exe);
    return Fs_LeaveOut(src);
}
static void DoSelAction(int id)     /* right-click: Put shortcut on / Remove shortcut from Workbench, Snapshot */
{
    char p[512], msg[200];
    int i, ok = 0, same = 0, bad = 0;
    if (!cwd[0] || !nsel) return;
    for (i = 0; i < nents; i++) if (selF[i]) {
        int r;
        Fs_Join(p, sizeof p, cwd, ents[i].name);
        if (id == C_LEAVEOUT) r = LeaveOutItem(p, ents[i].dir, ents[i].exe);
        else if (id == C_PUTAWAY) r = Fs_PutAway(p);
        else r = EnsureIcon(p, ents[i].dir, ents[i].exe) ? 1 : 0;
        if (r == 1) ok++; else if (r == 2 && id != C_SNAP) same++; else bad++;
    }
    if (id == C_LEAVEOUT) snprintf(msg, sizeof msg, bad ? "%d put on the Workbench, %d failed" : "%d put on the Workbench (it shows when the Workbench refreshes)", ok + same, bad);
    else if (id == C_PUTAWAY) snprintf(msg, sizeof msg, ok ? "%d removed from the Workbench" : "Not on the Workbench", ok);
    else snprintf(msg, sizeof msg, bad ? "Snapshot saved for %d, %d failed" : "Snapshot saved for %d item(s)", ok, bad);
    Status(msg);
}
static void DoDropImpl(void);
static void DoDrop(void) { G_Busy(1); DoDropImpl(); G_Busy(0); }
static void DoDropImpl(void)
{
    char dest[512], src[512], dst[512], si[560], di[560], msg[200];
    int i, ok = 0, bad = 0, skipped = 0, shortcut = (dropKind == 4);
    if (!dropKind || !cwd[0] || !nsel) return;
    if (dropKind == 1) Fs_Join(dest, sizeof dest, cwd, ents[vis[dropIdx]].name);
    else if (dropKind == 2) { strncpy(dest, side[dropIdx].path, sizeof dest - 1); dest[sizeof dest - 1] = 0; }
    else if (dropKind == 3) strcpy(dest, wsPath);
    else if (dropKind == 5) snprintf(dest, sizeof dest, "%s", tabs[dropIdx].cwd);
    else strcpy(dest, deskPath);
    if (!Fs_IsDir(dest)) { Status("That place was not found."); return; }
    if (RootLocked() || PathLocked(dest)) { Status(LOCKED_MSG); return; }
    UBegin("Move");
    for (i = 0; i < nents; i++) if (selF[i]) {
        Fs_Join(src, sizeof src, cwd, ents[i].name);
        snprintf(msg, sizeof msg, "%s %s", shortcut ? "Leaving out" : "Moving", ents[i].name); Status(msg); Redraw();
        if (shortcut) { int lr = LeaveOutItem(src, ents[i].dir, ents[i].exe); if (lr) ok++; else bad++; continue; }
        if (CiEq(cwd, dest) || IsInside(dest, src)) { skipped++; continue; }
        UniqueName(dest, ents[i].name, dst, sizeof dst, "Moved");
        if (Fs_Move(src, dst)) {
            size_t n = strlen(ents[i].name);
            ok++; UPush(U_MOVE, src, dst);
            if (!(n > 5 && CiEq(ents[i].name + n - 5, ".info"))) {      /* take the icon file along */
                snprintf(si, sizeof si, "%s.info", src); snprintf(di, sizeof di, "%s.info", dst);
                if (Fs_Exists(si) && !Fs_Exists(di)) Fs_Move(si, di);
            }
        } else bad++;
    }
    Reload();
    if (shortcut) {
        if (bad) snprintf(msg, sizeof msg, "%d put on the Workbench, %d failed", ok, bad);
        else snprintf(msg, sizeof msg, "%d item%s put on the Workbench (Wanderer > Update all if it is not visible yet)", ok, ok == 1 ? "" : "s");
    } else {
        const char *nmDest = dropKind == 3 ? "My Workspace" : dropKind == 5 ? Fs_FilePart(dest) : Fs_FilePart(dest);
        if (bad) snprintf(msg, sizeof msg, "%d moved, %d failed", ok, bad);
        else if (!ok && skipped) snprintf(msg, sizeof msg, "Already in %s", nmDest);
        else snprintf(msg, sizeof msg, "Moved %d item%s to %s", ok, ok == 1 ? "" : "s", nmDest[0] ? nmDest : dest);
    }
    Status(msg);
}

static int ExtDropImpl(char **paths, int n, int x, int y);
int UI_ExternalDrop(char **paths, int n, int x, int y) { int r; G_Busy(1); r = ExtDropImpl(paths, n, x, y); G_Busy(0); return r; }
static int ExtDropImpl(char **paths, int n, int x, int y)     /* files dragged here from another Directory Surfer window */
{
    char dest[512], dst[512], si[560], di[560], msg[200];
    int i, ok = 0, bad = 0, skipped = 0, shortcut;
    if (!cwd[0] && x >= 0) { /* Computer view: only the tiles / sidebar can take a drop */ }
    UpdateDropTarget(x, y);
    shortcut = (dropKind == 4);
    if (dropKind == 1) Fs_Join(dest, sizeof dest, cwd, ents[vis[dropIdx]].name);
    else if (dropKind == 2) { strncpy(dest, side[dropIdx].path, sizeof dest - 1); dest[sizeof dest - 1] = 0; }
    else if (dropKind == 3) strcpy(dest, wsPath);
    else if (dropKind == 4) strcpy(dest, deskPath);
    else if (dropKind == 5) snprintf(dest, sizeof dest, "%s", tabs[dropIdx].cwd);
    else { if (!cwd[0] || viewMode) { dropKind = 0; return 0; } strcpy(dest, cwd); }
    dropKind = 0; dropIdx = -1;
    if (!Fs_IsDir(dest)) { Status("That place was not found."); return 0; }
    if (PathLocked(dest)) { Status(LOCKED_MSG); return 0; }
    for (i = 0; i < n; i++) {
        if (!shortcut) { char par0[512]; snprintf(par0, sizeof par0, "%s", paths[i]); Fs_Parent(par0); if (PathLocked(par0)) { Status(LOCKED_MSG); return 0; } }
        const char *nm = Fs_FilePart(paths[i]);
        if (shortcut) { if (LeaveOutItem(paths[i], Fs_IsDir(paths[i]), 0)) ok++; else bad++; continue; }
        { char par[512]; strncpy(par, paths[i], sizeof par - 1); par[sizeof par - 1] = 0; Fs_Parent(par); if (CiEq(par, dest) || IsInside(dest, paths[i])) { skipped++; continue; } }
        snprintf(msg, sizeof msg, "Moving %s", nm); Status(msg); Redraw();
        UniqueName(dest, nm, dst, sizeof dst, "Moved");
        if (Fs_Move(paths[i], dst)) {
            size_t ln = strlen(nm); ok++; UBegin("Move"); UPush(U_MOVE, paths[i], dst);
            if (!(ln > 5 && CiEq(nm + ln - 5, ".info"))) {
                snprintf(si, sizeof si, "%s.info", paths[i]); snprintf(di, sizeof di, "%s.info", dst);
                if (Fs_Exists(si) && !Fs_Exists(di)) Fs_Move(si, di);
            }
        } else bad++;
    }
    if (cwd[0]) Reload();
    if (bad) snprintf(msg, sizeof msg, "%d moved, %d failed", ok, bad);
    else if (!ok && skipped) snprintf(msg, sizeof msg, "Already in this folder");
    else snprintf(msg, sizeof msg, "Moved %d item%s here", ok, ok == 1 ? "" : "s");
    Status(msg);
    return ok > 0 || skipped > 0;
}

/* ------------------------------------------------------------------ settings logic */
static void SpSave(void)
{
    int g; char k[16];
    Fs_WriteSetting("showsys", showSys ? "1" : "0"); Fs_WriteSetting("showram", showRam ? "1" : "0"); Fs_WriteSetting("defbrowser", defBrowser ? "1" : "0");
    Fs_SetEnv("SanpOS/ShowRamDisk", showRam ? "1" : "0");
    Fs_SetEnv("SanpOS/DefaultBrowser", defBrowser ? "DirectorySurfer" : "Wanderer");
    for (g = 0; g < NGRP; g++) {
        const char *e = GRP[g].exts;
        snprintf(k, sizeof k, "app%d", g); Fs_WriteSetting(k, grpProg[g]);
        while (*e) {                                                 /* ENV:SanpOS/OpenWith/<ext> so other programs can read it too */
            char ext[16], nm[60]; int n = 0;
            while (*e && *e != ' ' && n < 15) ext[n++] = *e++;
            ext[n] = 0; while (*e == ' ') e++;
            snprintf(nm, sizeof nm, "SanpOS/OpenWith/%s", ext); Fs_SetEnv(nm, grpProg[g]);
        }
    }
}
/* The settings window is a Zune (MUI) window in settings_zune.c. It reads the values from here and hands every change back, so it applies at once. */
void (*UI_SettingsHook)(void);
void (*UI_ProgInfoHook)(const char *path);
const char *UI_GroupLabel(int g) { return g >= 0 && g < NGRP ? GRP[g].label : ""; }
const char *UI_GroupExts(int g) { return g >= 0 && g < NGRP ? GRP[g].exts : ""; }
int UI_AppCount(void) { return NAPPS; }
const char *UI_AppName(int k) { return k >= 0 && k < NAPPS ? APPS[k][0] : ""; }
const char *UI_AppPath(int k)
{
    if (k < 0 || k >= NAPPS) return "";
    if (k == 0 && !Fs_Exists(APPS[0][1]) && Fs_Exists("SYS:Utilities/Quillwork")) return "SYS:Utilities/Quillwork";     /* Quillwork lives in Tools or Utilities */
    return APPS[k][1];
}
void UI_GetSettings(UISettings *s)
{
    int g; memset(s, 0, sizeof *s);
    s->showRam = showRam; s->defBrowser = defBrowser; s->classic = classic; s->showSys = showSys;
    for (g = 0; g < NGRP; g++) strncpy(s->prog[g], grpProg[g], sizeof s->prog[g] - 1);
}
void UI_SetSettings(const UISettings *s)
{
    int g, ramChanged = (s->showRam != 0) != (showRam != 0), classicChanged = (s->classic != 0) != (classic != 0), browserChanged = (s->defBrowser != 0) != (defBrowser != 0), sysChanged = (s->showSys != 0) != (showSys != 0);
    showSys = s->showSys != 0; showRam = s->showRam != 0; defBrowser = s->defBrowser != 0; classic = s->classic != 0;
    for (g = 0; g < NGRP; g++) { strncpy(grpProg[g], s->prog[g], sizeof grpProg[g] - 1); grpProg[g][sizeof grpProg[g] - 1] = 0; }
    SpSave();
    if (ramChanged) { LoadVols(); if (!cwd[0]) Load(cwd); }
    if (browserChanged) Status(defBrowser ? "Directory Surfer is now the default browser setting" : "Wanderer is the default browser");
    if (sysChanged) { Rebuild(); ClearSel(); focus = anchor = -1; }
    if (classicChanged) { SaveSettings(); scroll = 0; Layout(); Rebuild(); }
    dirty = 1;
}

static void MarqueeUpdate(void)
{
    int x0 = Mini(pressXc, curXc), x1 = Maxi(pressXc, curXc), y0 = Mini(pressYc, curYc), y1 = Maxi(pressYc, curYc), i, first = -1, last = -1;
    for (i = 0; i < nents; i++) selF[i] = baseSel ? baseSel[i] : 0;
    for (i = 0; i < nvis; i++) {
        int ix0, iy0, ix1, iy1;
        if (viewIcons) { ix0 = 14 + (i % cellCols) * cellW; iy0 = 8 + (i / cellCols) * cellH; ix1 = ix0 + cellW - 4; iy1 = iy0 + cellH - 4; }
        else { ix0 = 6; ix1 = rList.w - 6; iy0 = i * rowH; iy1 = iy0 + rowH; }
        if (x1 >= ix0 && x0 <= ix1 && y1 >= iy0 && y0 <= iy1) { selF[vis[i]] = 1; if (first < 0) first = i; last = i; }
    }
    CountSel();
    if (last >= 0) { focus = last; anchor = first; }
    dirty = 1;
}

void UI_MouseMove(int x, int y)
{
    int hb, hr, hs, hm;
    mx = x; my = y;
    if (pv.on) return;
    { int tx = 0, ti = TabAt(x, y, &tx), pl = 0; Rect pr = TabPlus(); if (rTabs.h > 0 && inR(&pr, x, y)) pl = 1; if (ti < 0 && pl) ti = -2; if (ti != hoverTab || (tx ? ti : -1) != hoverTabX) { hoverTab = ti; hoverTabX = tx ? ti : -1; dirty = 1; } }
    if (lc.on) { int h = lc.closing ? -2 : LcAt(x, y); if (h == 9) h = -1; if (h != lc.hover) { lc.hover = h; dirty = 1; } return; }
    if (dlg.on) {
        int dw = 360, dh = DlgH(), bx = (W - dw) / 2 + dw - 24 - 220, by = (H - dh) / 2 + dh - 54, nh = -1;
        if (dlg.kind == 1 && x >= bx + 120 && x < bx + 230 && y >= by && y < by + 34) nh = 1;
        if (dlg.kind == 2 && dlg.canEdit && x >= (W - dw) / 2 + 24 && x < (W - dw) / 2 + dw - 24 - 122 && y >= by && y < by + 34) nh = 2;
        if (nh != dlg.hover) { dlg.hover = nh; dirty = 1; }
        return;
    }
    if (menu.on) { hm = MenuItemAt(x, y); if (hm != menu.hover) { menu.hover = hm; dirty = 1; } return; }
    if (dragSB) {
        int track = rList.h - 8, th = Maxi(36, track * rList.h / Maxi(1, scrollMax + rList.h));
        scroll = (y - dragOff - rList.y) * scrollMax / Maxi(1, track - th);
        if (scroll < 0) scroll = 0; if (scroll > scrollMax) scroll = scrollMax;
        dirty = 1; return;
    }
    if (dragPress && !dragging && nsel > 0 && !InArc() && (abs(x - dragX0) > 6 || abs(y - dragY0) > 6)) { dragging = 1; collapseRow = -1; hoverRow = hoverBtn = hoverSide = -1; }
    if (dragging) { UpdateDropTarget(x, y); dirty = 1; return; }
    if (lmb) {
        if (!marq && (abs(x - rList.x - pressXc) > 4 || abs(y - rList.y + scroll - pressYc) > 4)) {
            marq = 1; free(baseSel); baseSel = NULL;
            if (pressQual & (Q_CTRL | Q_SHIFT)) { baseSel = (char *)malloc(nents + 1); memcpy(baseSel, selF, nents); }
        }
        if (marq) {
            if (y < rList.y + 16) scroll -= 24; else if (y > rList.y + rList.h - 16) scroll += 24;
            if (scroll < 0) scroll = 0; if (scroll > scrollMax) scroll = scrollMax;
            curXc = Maxi(0, Mini(rList.w, x - rList.x)); curYc = y - rList.y + scroll;
            MarqueeUpdate(); mx = x; my = y; return;
        }
    }
    if (rArc.h > 0) { int h = -1, k; for (k = 0; k < 2; k++) { Rect b = ArcBtn(k); if (inR(&b, x, y)) h = k; } if (h != arcHover) { arcHover = h; dirty = 1; } } else arcHover = -1;
    { int ph = 0; if (rProg.w > 0) { Rect pb = ProgBtn(); ph = inR(&pb, x, y); } if (ph != progHover) { progHover = ph; dirty = 1; } }
    hb = BtnAt(x, y); hr = RowAt(x, y); hs = SideAt(x, y);
    if (hb != hoverBtn || hr != hoverRow || hs != hoverSide) { hoverBtn = hb; hoverRow = hr; hoverSide = hs; dirty = 1; }
    if (inR(&rAddr, x, y) || !cwd[0]) dirty = 1;
}

void UI_MouseUp(int x, int y, int button)
{
    (void)button;
    if (egg.on) return;
    if (lc.on) return;
    if (dragPress) {
        dragPress = 0;
        if (dragging && (x < 0 || y < 0 || x >= W || y >= H) && UI_ExtDropHook && cwd[0]) {      /* released outside: maybe over another Surfer window */
            char **pp = (char **)calloc((size_t)nsel + 1, sizeof(char *)); int i, k = 0, took = 0;
            dragging = 0; dropKind = 0; dropIdx = -1;
            if (pp) {
                for (i = 0; i < nents; i++) if (selF[i]) { char p[512]; Fs_Join(p, sizeof p, cwd, ents[i].name); pp[k++] = strdup(p); }
                took = UI_ExtDropHook(pp, k);
                for (i = 0; i < k; i++) free(pp[i]);
                free(pp);
            }
            if (took) { Load(cwd); Status("Moved to the other Directory Surfer window"); }
            else Status("Drop the files on another Directory Surfer window, a folder or the sidebar");
            dirty = 1;
        }
        else if (dragging) { UpdateDropTarget(x, y); dragging = 0; DoDrop(); dirty = 1; }
        else if (collapseRow >= 0) { SelectPos(collapseRow, 0, 0); collapseRow = -1; }
    }
    if (dragSB) { dragSB = 0; dirty = 1; }
    if (lmb) { lmb = 0; if (marq) { marq = 0; free(baseSel); baseSel = NULL; dirty = 1; } }
}

void UI_MouseDown(int x, int y, int button, int qual)
{
    int r;
    mx = x; my = y;
    if (egg.on) { egg.on = 0; dirty = 1; return; }
    if (pv.on) { Rect pc = PvCard(); if (!inR(&pc, x, y) || button == 1) PvClose(); return; }
    if (lc.on) {                                                   /* the launch card */
        if (lc.closing) return;
        if (button == 1) { LcClose(); return; }
        r = LcAt(x, y);
        if (r == 9) LcClose(); else if (r >= 0) LcClick(r);
        return;
    }
    if (dlg.on) {
        int dw = 360, dh = DlgH(), dx = (W - dw) / 2, dy = (H - dh) / 2, bw = 110, bh = 34, by = dy + dh - bh - 20;
        if (y >= by && y < by + bh) {
            if (dlg.kind == 1) {
                int bx = dx + dw - 24 - bw * 2 - 10;
                if (x >= bx && x < bx + bw) { dlg.on = 0; DoDelete(); }
                else if (x >= bx + bw + 10 && x < bx + 2 * bw + 10) dlg.on = 0;
            } else if (x >= dx + dw - 24 - bw && x < dx + dw - 24) dlg.on = 0;
            else if (dlg.kind == 2 && dlg.canEdit && UI_ProgInfoHook && x >= dx + 24 && x < dx + dw - 24 - bw - 12) { dlg.on = 0; UI_ProgInfoHook(dlg.path); }
        }
        dirty = 1; return;
    }
    if (pal.on) { int i = PalAt(x, y); if (i >= 0) SetFontIdx(i); pal.on = 0; dirty = 1; return; }
    if (menu.on) {
        int i = MenuItemAt(x, y), id = i >= 0 && menu.it[i].enabled ? menu.it[i].id : 0;
        int inside = x >= menu.x && x < menu.x + menu.w && y >= menu.y && y < menu.y + menu.h;
        if (inside && i < 0) return;
        menu.on = 0; dirty = 1;
        if (id) Command(id);
        return;
    }
    if (ed.on) {
        int inEd = ((ed.kind == 0 || ed.kind == 3) && inR(&rAddr, x, y)) || ((ed.kind == 1 || ed.kind == 4) && inR(&rSearch, x, y));
        if (ed.kind == 2) { EditCommit(); }
        else if (!inEd) { if (ed.kind == 1) { strncpy(filter, ed.buf, sizeof filter - 1); } ed.on = 0; dirty = 1; }
        else { ed.selAll = 0; ed.cur = ed.len; dirty = 1; return; }
    }
    if (button == 0 && rProg.w > 0) { Rect pb = ProgBtn(); if (inR(&pb, x, y)) { ProgRun(); dirty = 1; return; } }
    if (rTabs.h > 0 && inR(&rTabs, x, y)) { TabClick(x, y, button); return; }
    if (button == 0 && ArcBarClick(x, y)) return;
    /* buttons */
    r = BtnAt(x, y);
    if (r > 0 && button == 0) {
        if (r == C_SORT) SortMenu(btns[6].r.x, btns[6].r.y + btns[6].r.h + 2); else Command(r);
        return;
    }
    if (button == 0 && inR(&rAddr, x, y) && viewMode) { GoTo(cwd, 0); return; }               /* back out of search results */
    if (button == 0 && inR(&rAddr, x, y)) {
        char p[512];
        if (cwd[0] && SegmentAt(x, p, sizeof p)) { if (strcmp(p, cwd)) GoTo(p, 1); return; }
        EditStart(0, cwd, 0); return;
    }
    if (button == 0 && inR(&rSearch, x, y)) { EditStart(1, filter, 0); ed.selAll = 0; Status("Enter filters this drawer. Shift+Enter searches every drawer inside (kind:image size:>1mb ext:png tag:red work too)"); return; }
    r = SideAt(x, y);
    if (r >= 0 && button == 0) { GoTo(side[r].path, 1); return; }
    if (button == 0 && inR(&rTileWs, x, y)) { GoTo(wsPath, 1); return; }
    if (button == 0 && inR(&rTileDesk, x, y)) { GoTo("WBSHORTCUTS:", 1); Status("Workbench shortcuts: right-click one to remove it. Drag files onto the tile to add."); return; }
    /* scrollbar */
    if (button == 0 && scrollMax > 0 && x >= rList.x + rList.w - 14 && inR(&rList, x, y)) {
        int track = rList.h - 8, th = Maxi(36, track * rList.h / (scrollMax + rList.h)), ty = rList.y + 4 + (track - th) * scroll / scrollMax;
        if (y >= ty && y < ty + th) { dragSB = 1; dragOff = y - ty; }
        else { scroll += (y < ty ? -1 : 1) * rList.h; if (scroll < 0) scroll = 0; if (scroll > scrollMax) scroll = scrollMax; }
        dirty = 1; return;
    }
    /* column header: sort */
    if (button == 0 && !viewIcons && inR(&rHdr, x, y) && rHdr.h) {
        int lx = x - rHdr.x, k = lx >= colSize - 20 ? 3 : lx >= colType ? 2 : lx >= colDate ? 1 : 0;
        if (k == sortKey) sortDesc = !sortDesc; else { sortKey = k; sortDesc = 0; }
        Rebuild(); SaveSettings(); dirty = 1; return;
    }
    /* This PC drive cards */
    if (!cwd[0] && inR(&rList, x, y) && button == 0) {
        int cw = 318, ch = 84, gap = 14, per = Maxi(1, (rList.w - 24 + gap) / (cw + gap)), i;
        for (i = 0; i < nvols; i++) {
            int cx = rList.x + 16 + (i % per) * (cw + gap), cy = rList.y + 44 + (i / per) * (ch + gap);
            if (x >= cx && x < cx + cw && y >= cy && y < cy + ch) { GoTo(vols[i].name, 1); return; }
        }
        return;
    }
    if (button == 0 && inR(&rList, x, y) && cwd[0] && x < rList.x + rList.w - 14 && RowAt(x, y) < 0) {
        lmb = 1; marq = 0; pressXc = curXc = x - rList.x; pressYc = curYc = y - rList.y + scroll; pressQual = qual;
    }
    /* items */
    r = RowAt(x, y);
    if (r >= 0) {
        unsigned long now = Fs_Ms();
        if (button == 1) {
            if (!selF[vis[r]]) SelectPos(r, 0, 0);
            if (vis[r] == startEnt && nsel == 1) { LcOpen(r); return; }          /* the start file: the launch card (Execute Program, pin it) */
            ContextMenu(x, y, 1); return;
        }
        if (r == lastClickRow && now - lastClickMs < 450 && !(qual & (Q_CTRL | Q_SHIFT))) { lastClickRow = -1; OpenPos(r); return; }
        lastClickRow = r; lastClickMs = now;
        if (button == 0 && !(qual & (Q_CTRL | Q_SHIFT)) && selF[vis[r]]) {       /* keep the selection so it can be dragged */
            focus = anchor = r; collapseRow = nsel > 1 ? r : -1; dragPress = 1; dragX0 = x; dragY0 = y; dirty = 1; return;
        }
        SelectPos(r, (qual & Q_CTRL) != 0, (qual & Q_SHIFT) != 0);
        if (button == 0) { dragPress = 1; dragX0 = x; dragY0 = y; collapseRow = -1; }
        return;
    }
    if (inR(&rList, x, y) && cwd[0]) {
        if (button == 1) { ClearSel(); ContextMenu(x, y, 0); }
        else { ClearSel(); focus = anchor = -1; dirty = 1; }
    }
}

void UI_Wheel(int x, int y, int dy)
{
    (void)x; (void)y;
    if (egg.on) { egg.on = 0; dirty = 1; return; }
    if (pv.on) { pv.scroll += dy * 3; if (pv.scroll < 0) pv.scroll = 0; dirty = 1; return; }
    if (menu.on || dlg.on || lc.on) return;
    scroll += dy * (viewIcons ? 60 : rowH * 2);
    if (scroll < 0) scroll = 0; if (scroll > scrollMax) scroll = scrollMax;
    dirty = 1;
}

static void EditKey(int code, int ch, int qual)
{
    int i;
    switch (code) {
    case K_ENTER: if (ed.kind == 4 || (ed.kind == 1 && (qual & Q_SHIFT))) { char q[300]; snprintf(q, sizeof q, "%s", ed.buf); ed.on = 0; filter[0] = 0; if (ed.kind == 1) Rebuild(); DoSearch(q); dirty = 1; return; }
                  if (ed.kind == 1) { strncpy(filter, ed.buf, sizeof filter - 1); filter[sizeof filter - 1] = 0; ed.on = 0; Rebuild(); ClearSel(); focus = anchor = -1; scroll = 0; }
                  else EditCommit(); dirty = 1; return;
    case K_ESC: if (ed.kind == 1) { filter[0] = 0; Rebuild(); } ed.on = 0; dirty = 1; return;
    case K_LEFT: if (ed.selAll) { ed.cur = 0; ed.selAll = 0; } else if (ed.cur) ed.cur--; break;
    case K_RIGHT: if (ed.selAll) { ed.cur = ed.len; ed.selAll = 0; } else if (ed.cur < ed.len) ed.cur++; break;
    case K_HOME: ed.cur = 0; ed.selAll = 0; break;
    case K_END: ed.cur = ed.len; ed.selAll = 0; break;
    case K_BACKSPACE:
        if (ed.selAll) { ed.buf[0] = 0; ed.len = ed.cur = 0; ed.selAll = 0; }
        else if (ed.cur) { memmove(ed.buf + ed.cur - 1, ed.buf + ed.cur, ed.len - ed.cur + 1); ed.cur--; ed.len--; }
        break;
    case K_DEL:
        if (ed.selAll) { ed.buf[0] = 0; ed.len = ed.cur = 0; ed.selAll = 0; }
        else if (ed.cur < ed.len) { memmove(ed.buf + ed.cur, ed.buf + ed.cur + 1, ed.len - ed.cur); ed.len--; }
        break;
    default:
        if (ch >= 32 && ch < 127 && !(qual & Q_CTRL)) {
            if (ed.selAll) { ed.buf[0] = 0; ed.len = ed.cur = 0; ed.selAll = 0; }
            if (ed.len < (int)sizeof ed.buf - 2) { memmove(ed.buf + ed.cur + 1, ed.buf + ed.cur, ed.len - ed.cur + 1); ed.buf[ed.cur++] = (char)ch; ed.len++; }
            if (ed.kind == 1) { strncpy(filter, ed.buf, sizeof filter - 1); filter[sizeof filter - 1] = 0; Rebuild(); scroll = 0; ClearSel(); focus = anchor = -1; }
        }
    }
    if (code == K_BACKSPACE || code == K_DEL) { if (ed.kind == 1) { strncpy(filter, ed.buf, sizeof filter - 1); filter[sizeof filter - 1] = 0; Rebuild(); ClearSel(); focus = anchor = -1; } }
    (void)i; dirty = 1;
}

void UI_Key(int code, int ch, int qual)
{
    int per, np;
    if (egg.on) { egg.on = 0; dirty = 1; return; }
    if (lc.on) { if (code == K_ESC) LcClose(); else if (code == K_ENTER && !lc.closing) LcExecute(); return; }
    if (pv.on) { PvKey(code, ch, qual); return; }
    if (dragging && code == K_ESC) { dragging = 0; dragPress = 0; dirty = 1; return; }
    if (dlg.on) { if (code == K_ESC || code == K_ENTER) { int kd = dlg.kind; dlg.on = 0; dirty = 1; if (code == K_ENTER && kd == 1) DoDelete(); } return; }
    if (pal.on) { if (code == K_ESC) { pal.on = 0; dirty = 1; } return; }
    if (menu.on) { if (code == K_ESC) { menu.on = 0; dirty = 1; } return; }
    if (ed.on) { EditKey(code, ch, qual); return; }
    if (qual & Q_CTRL) {
        switch (tolower(ch)) {
        case 'c': Command(C_COPY); return; case 'x': Command(C_CUT); return; case 'v': Command(C_PASTE); return;
        case 'a': Command(C_SELALL); return; case 'l': EditStart(0, cwd, 0); return; case 'f': if (qual & Q_SHIFT) { Command(C_SEARCHALL); return; } EditStart(1, filter, 0); ed.selAll = 0; return;
        case 'n': if (qual & Q_SHIFT) Command(C_NEW); return; case 'r': Refresh(); return;
        case 't': tabMenuIdx = -1; Command(C_TABNEW); return; case 'w': tabMenuIdx = -1; Command(C_TABCLOSE); return; case 'z': Command(C_UNDO); return;
        case '1': case '2': case '3': case '4': case '5': case '6': case '7': case '8': case '9': TabSwitch(ch - '1'); return;
        }
    }
    if (ch == ' ' && !(qual & Q_CTRL)) { Command(C_PREVIEW); return; }
    per = viewIcons ? cellCols : 1; np = nvis;
    switch (code) {
    case K_TAB: if ((qual & Q_CTRL) && ntabs > 1) TabSwitch((curTab + ((qual & Q_SHIFT) ? ntabs - 1 : 1)) % ntabs); break;
    case K_F2: Command(C_RENAME); break;
    case K_F5: Refresh(); break;
    case K_DEL: if (nsel) Command((qual & Q_SHIFT) ? C_DELPERM : C_DELETE); break;
    case K_BACKSPACE: GoUp(); break;
    case K_ENTER: if (focus >= 0) OpenPos(focus); break;
    case K_UP: if (np) SelectPos(focus < 0 ? 0 : Maxi(0, focus - per), 0, (qual & Q_SHIFT) != 0); break;
    case K_DOWN: if (np) SelectPos(focus < 0 ? 0 : Mini(np - 1, focus + per), 0, (qual & Q_SHIFT) != 0); break;
    case K_LEFT: if (qual & Q_ALT) GoBack(); else if (np && viewIcons) SelectPos(Maxi(0, focus - 1), 0, (qual & Q_SHIFT) != 0); break;
    case K_RIGHT: if (qual & Q_ALT) GoFwd(); else if (np && viewIcons) SelectPos(Mini(np - 1, focus + 1), 0, (qual & Q_SHIFT) != 0); break;
    case K_HOME: if (np) SelectPos(0, 0, (qual & Q_SHIFT) != 0); break;
    case K_END: if (np) SelectPos(np - 1, 0, (qual & Q_SHIFT) != 0); break;
    case K_PGUP: if (np) SelectPos(Maxi(0, focus - Maxi(1, rList.h / rowH) * per), 0, 0); break;
    case K_PGDN: if (np) SelectPos(Mini(np - 1, focus + Maxi(1, rList.h / rowH) * per), 0, 0); break;
    case K_ESC: ClearSel(); dirty = 1; break;
    default:
        if (ch >= 33 && ch < 127 && np) {                       /* type-ahead: jump to first name starting with the key */
            int i, start = focus + 1;
            for (i = 0; i < np; i++) { int p = (start + i) % np; if (tolower((unsigned char)ents[vis[p]].name[0]) == tolower(ch)) { SelectPos(p, 0, 0); break; } }
        }
    }
}
