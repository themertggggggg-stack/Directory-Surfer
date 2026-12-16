/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* settings_zune.c - the Directory Surfer settings: a Zune (MUI) window of its own.
   It lives in the main task: the main loop waits on SZ_Mask() too and calls SZ_Handle() when it wakes.
   Every change is handed to the file manager at once (UI_SetSettings), there is nothing to confirm. */
#include <exec/types.h>
#include <libraries/mui.h>
#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <proto/utility.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include "fsys.h"
#include "ui.h"

#define NG 5
#define NE 8
enum { ID_CHANGED = 1, ID_DONE };

static Object *app, *win, *cmRam, *cmBrowser, *cmClassic, *cmSys, *cyc[NG];
static char entLabel[NG][NE][64], entPath[NG][NE][160], grpTitle[NG][120];
static const char *entries[NG][NE + 1];
static int nent[NG];
static ULONG mask;

static IPTR xget(Object *o, ULONG a) { IPTR v = 0; GetAttr(a, o, &v); return v; }
static Object *Check(int on, const char *hint)
{
    return ImageObject, ImageButtonFrame, MUIA_Background, MUII_ButtonBack, MUIA_Image_Spec, MUII_CheckMark, MUIA_Image_FreeVert, TRUE,
        MUIA_InputMode, MUIV_InputMode_Toggle, MUIA_Selected, on, MUIA_ShowSelState, FALSE, MUIA_CycleChain, 1, MUIA_ShortHelp, (IPTR)hint, End;
}
static Object *Lbl(const char *s) { return MUI_MakeObject(MUIO_Label, (IPTR)s, 0); }

static void BuildEntries(int g, const char *cur, int *active)
{
    int k, n = 0; *active = 0;
    strcpy(entLabel[g][0], "System default"); entPath[g][0][0] = 0; n = 1;
    for (k = 0; k < UI_AppCount() && n < NE; k++) if (Fs_Exists(UI_AppPath(k))) {
        strncpy(entLabel[g][n], UI_AppName(k), 63); entLabel[g][n][63] = 0; strncpy(entPath[g][n], UI_AppPath(k), 159); entPath[g][n][159] = 0;
        if (cur[0] && !strcasecmp(cur, entPath[g][n])) *active = n;
        n++;
    }
    if (cur[0] && *active == 0 && n < NE) {                       /* a program chosen earlier that is not in the list */
        strncpy(entLabel[g][n], Fs_FilePart(cur), 63); entLabel[g][n][63] = 0; strncpy(entPath[g][n], cur, 159); entPath[g][n][159] = 0; *active = n; n++;
    }
    nent[g] = n;
    for (k = 0; k < n; k++) entries[g][k] = entLabel[g][k];
    entries[g][n] = NULL;
}

static void Apply(void)
{
    UISettings s; int g;
    if (!app) return;
    memset(&s, 0, sizeof s);
    s.showRam = xget(cmRam, MUIA_Selected) ? 1 : 0; s.defBrowser = xget(cmBrowser, MUIA_Selected) ? 1 : 0; s.classic = xget(cmClassic, MUIA_Selected) ? 1 : 0; s.showSys = xget(cmSys, MUIA_Selected) ? 1 : 0;
    for (g = 0; g < NG; g++) {
        int i = (int)xget(cyc[g], MUIA_Cycle_Active);
        if (i < 0 || i >= nent[g]) i = 0;
        strncpy(s.prog[g], entPath[g][i], sizeof s.prog[g] - 1);
    }
    UI_SetSettings(&s);
}

static void Close(void)
{
    if (!app) return;
    set(win, MUIA_Window_Open, FALSE);
    MUI_DisposeObject(app);
    app = win = NULL; mask = 0;
}

void SZ_Open(struct Window *ref)
{
    (void)ref;                                   /* the window opens centred on the screen; MUIA_Window_RefWindow wants a Zune window object, not an Intuition window */
    UISettings cur; int g, act[NG]; Object *groupFiles, *done; Object *rows[NG * 2];
    if (app) { set(win, MUIA_Window_Open, TRUE); DoMethod(win, MUIM_Window_ToFront); set(win, MUIA_Window_Activate, TRUE); return; }
    UI_GetSettings(&cur);
    cmRam = Check(cur.showRam, "Turn off to hide the RAM Disk in drive lists and on the Workbench");
    cmBrowser = Check(cur.defBrowser, "Open drawers here instead of in a Wanderer window");
    cmSys = Check(cur.showSys, "Show .orig files and the system drawers of the boot volume (C, Libs, Devs, WBStartup, Storage ...)");
    cmClassic = Check(cur.classic, "Shortcuts in a bar on top instead of the sidebar, larger icons (layout only, colours stay)");
    for (g = 0; g < NG; g++) {
        const char *e = UI_GroupExts(g); char ex[100]; int k = 0;
        for (; *e && k < 90; e++) { if (*e == ' ') { ex[k++] = ','; ex[k++] = ' '; } else ex[k++] = *e; } ex[k] = 0;
        snprintf(grpTitle[g], sizeof grpTitle[g], "%s (%s)", UI_GroupLabel(g), ex);
        BuildEntries(g, cur.prog[g], &act[g]);
        cyc[g] = CycleObject, MUIA_Cycle_Entries, (IPTR)entries[g], MUIA_Cycle_Active, act[g], MUIA_CycleChain, 1, End;
        rows[g * 2] = Lbl(grpTitle[g]); rows[g * 2 + 1] = cyc[g];
    }
    groupFiles = ColGroup(2), GroupFrameT("Open these files with"),
        Child, rows[0], Child, rows[1], Child, rows[2], Child, rows[3], Child, rows[4], Child, rows[5], Child, rows[6], Child, rows[7], Child, rows[8], Child, rows[9],
    End;
    done = SimpleButton("Done");
    app = ApplicationObject,
        MUIA_Application_Title, (IPTR)"Directory Surfer Settings", MUIA_Application_Version, (IPTR)"$VER: DirectorySurferSettings 1.0",
        MUIA_Application_Description, (IPTR)"Directory Surfer settings", MUIA_Application_Copyright, (IPTR)"SanpOS",
        SubWindow, win = WindowObject,
            MUIA_Window_Title, (IPTR)"Directory Surfer Settings", MUIA_Window_NoMenus, TRUE,
            MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered, MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered,
            WindowContents, VGroup,
                Child, ColGroup(2), GroupFrameT("General"),
                    Child, Lbl("Show the RAM Disk"), Child, HGroup, Child, cmRam, Child, HSpace(0), End,
                    Child, Lbl("Use Directory Surfer as the default file browser"), Child, HGroup, Child, cmBrowser, Child, HSpace(0), End,
                    Child, Lbl("Show important system drawers"), Child, HGroup, Child, cmSys, Child, HSpace(0), End,
                    Child, Lbl("Classic mode"), Child, HGroup, Child, cmClassic, Child, HSpace(0), End,
                End,
                Child, groupFiles,
                Child, HGroup, Child, HSpace(0), Child, done, End,
            End,
        End,
    End;
    if (!app) { win = NULL; return; }
    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_DONE);
    DoMethod(done, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_DONE);
    DoMethod(cmRam, MUIM_Notify, MUIA_Selected, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CHANGED);
    DoMethod(cmBrowser, MUIM_Notify, MUIA_Selected, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CHANGED);
    DoMethod(cmSys, MUIM_Notify, MUIA_Selected, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CHANGED);
    DoMethod(cmClassic, MUIM_Notify, MUIA_Selected, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CHANGED);
    for (g = 0; g < NG; g++) DoMethod(cyc[g], MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CHANGED);
    set(win, MUIA_Window_Open, TRUE);
    if (!xget(win, MUIA_Window_Open)) { Close(); return; }
    DoMethod(app, MUIM_Application_NewInput, (IPTR)&mask);
}

ULONG SZ_Mask(void) { return app ? mask : 0; }

void SZ_Handle(void)
{
    ULONG s = 0; LONG id;
    while (app && (id = (LONG)DoMethod(app, MUIM_Application_NewInput, (IPTR)&s)) != 0) {
        if (id == (LONG)MUIV_Application_ReturnID_Quit || id == ID_DONE) { Close(); return; }
        if (id == ID_CHANGED) Apply();
    }
    if (app) mask = s;
}

void SZ_Dispose(void) { Close(); }
