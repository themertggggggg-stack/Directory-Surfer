/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* proginfo_zune.c - "Edit more information about the program": a Zune (MUI) window of its own.
   It edits the file comment, the icon's switches (tool types, one per line, e.g. DONOTWAIT or TOOLPRI=5) and the stack size.
   Like the settings window it lives in the main task: the main loop waits on PZ_Mask() and calls PZ_Handle(). */
#include <exec/types.h>
#include <libraries/mui.h>
#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/muimaster.h>
#include <proto/utility.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "fsys.h"

enum { ID_SAVE = 1, ID_CANCEL };
#define NSW 10

static Object *app, *win, *stComment, *stStack, *stSw[NSW];
static char target[512], winTitle[160];
static ULONG mask;

static IPTR xget(Object *o, ULONG a) { IPTR v = 0; GetAttr(a, o, &v); return v; }
static Object *Lbl(const char *s) { return MUI_MakeObject(MUIO_Label, (IPTR)s, 0); }
static Object *Str(const char *txt, int maxlen, const char *hint)
{
    return StringObject, StringFrame, MUIA_String_MaxLen, maxlen, MUIA_String_Contents, (IPTR)txt, MUIA_CycleChain, 1, MUIA_ShortHelp, (IPTR)hint, End;
}

static void Close(void)
{
    if (!app) return;
    set(win, MUIA_Window_Open, FALSE);
    MUI_DisposeObject(app);
    app = win = NULL; mask = 0;
}

static void Save(void)
{
    FsProgInfo pi; int i; const char *s;
    memset(&pi, 0, sizeof pi);
    s = (const char *)xget(stComment, MUIA_String_Contents); if (s) strncpy(pi.comment, s, sizeof pi.comment - 1);
    s = (const char *)xget(stStack, MUIA_String_Contents); pi.stack = (s && s[0]) ? strtoul(s, NULL, 10) : 0;
    for (i = 0; i < NSW; i++) {
        s = (const char *)xget(stSw[i], MUIA_String_Contents);
        if (s && s[0] && pi.ntt < FS_TT_MAX) { strncpy(pi.tt[pi.ntt], s, sizeof pi.tt[0] - 1); pi.ntt++; }
    }
    Fs_SetProgInfo(target, &pi);
}

void PZ_Open(struct Window *ref, const char *path)
{
    (void)ref;                                   /* the window opens centred on the screen; MUIA_Window_RefWindow wants a Zune window object, not an Intuition window */
    FsProgInfo pi; static char swTxt[NSW][100], stackTxt[24], cmt[100], note[160]; int i; Object *save, *cancel, *swGroup;
    if (app) Close();
    strncpy(target, path, sizeof target - 1); target[sizeof target - 1] = 0;
    memset(&pi, 0, sizeof pi);
    Fs_GetProgInfo(target, &pi);
    strncpy(cmt, pi.comment, sizeof cmt - 1); cmt[sizeof cmt - 1] = 0;
    for (i = 0; i < NSW; i++) { swTxt[i][0] = 0; if (i < pi.ntt) { strncpy(swTxt[i], pi.tt[i], 99); swTxt[i][99] = 0; } }
    if (pi.stack) snprintf(stackTxt, sizeof stackTxt, "%lu", pi.stack); else stackTxt[0] = 0;
    snprintf(winTitle, sizeof winTitle, "Information - %s", Fs_FilePart(target));
    snprintf(note, sizeof note, "%s", pi.hasIcon ? "Switches are saved in the program's icon." : "This program has no icon yet - one will be made when you save.");
    stComment = Str(cmt, 86, "A note about this program, saved with the file");
    stStack = Str(stackTxt, 10, "Stack size in bytes (leave empty to keep it as it is)");
    set(stStack, MUIA_String_Accept, (IPTR)"0123456789");
    for (i = 0; i < NSW; i++) stSw[i] = Str(swTxt[i], 99, "One switch per line, for example DONOTWAIT or TOOLPRI=5");
    swGroup = VGroup, GroupFrameT("Switches (tool types)"),
        Child, stSw[0], Child, stSw[1], Child, stSw[2], Child, stSw[3], Child, stSw[4],
        Child, stSw[5], Child, stSw[6], Child, stSw[7], Child, stSw[8], Child, stSw[9],
    End;
    save = SimpleButton("Save"); cancel = SimpleButton("Cancel");
    app = ApplicationObject,
        MUIA_Application_Title, (IPTR)"Program information", MUIA_Application_Version, (IPTR)"$VER: DirectorySurferInfo 1.0",
        MUIA_Application_Description, (IPTR)"Directory Surfer program information", MUIA_Application_Copyright, (IPTR)"SanpOS",
        SubWindow, win = WindowObject,
            MUIA_Window_Title, (IPTR)winTitle, MUIA_Window_NoMenus, TRUE,
            MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered, MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered,
            WindowContents, VGroup,
                Child, ColGroup(2), GroupFrameT("Program"),
                    Child, Lbl("Comment"), Child, stComment,
                    Child, Lbl("Stack size"), Child, stStack,
                End,
                Child, swGroup,
                Child, TextObject, MUIA_Text_Contents, (IPTR)note, MUIA_Text_PreParse, (IPTR)"\33c", End,
                Child, HGroup, Child, save, Child, HSpace(0), Child, cancel, End,
            End,
        End,
    End;
    if (!app) { win = NULL; return; }
    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CANCEL);
    DoMethod(cancel, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CANCEL);
    DoMethod(save, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_SAVE);
    set(win, MUIA_Window_Open, TRUE);
    if (!xget(win, MUIA_Window_Open)) { Close(); return; }
    DoMethod(app, MUIM_Application_NewInput, (IPTR)&mask);
}

ULONG PZ_Mask(void) { return app ? mask : 0; }

void PZ_Handle(void)
{
    ULONG s = 0; LONG id;
    while (app && (id = (LONG)DoMethod(app, MUIM_Application_NewInput, (IPTR)&s)) != 0) {
        if (id == (LONG)MUIV_Application_ReturnID_Quit || id == ID_CANCEL) { Close(); return; }
        if (id == ID_SAVE) { Save(); Close(); return; }
    }
    if (app) mask = s;
}

void PZ_Dispose(void) { Close(); }
