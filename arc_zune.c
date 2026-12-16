/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* arc_zune.c - the Compress / Decompress window of Directory Surfer: a Zune (MUI) window of its own with a big zip icon.
   Compress:    choose the format (LhA is the default), the name and an optional password.
   Decompress:  choose where to unpack to, and give the password of a protected archive.
   Like the settings window it lives in the main task: the main loop waits on AZ_Mask() and calls AZ_Handle().
   Pressing the button hands the choices to the file manager (UI_ArcRun), which does the work with its progress bar. */
#include <exec/types.h>
#include <libraries/mui.h>
#include <clib/alib_protos.h>
#include <aros/asmcall.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/muimaster.h>
#include <proto/utility.h>
#include <cybergraphx/cybergraphics.h>
#include <proto/cybergraphics.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "fsys.h"
#include "ui.h"
#include "arc.h"
#include "zip_icon.h"

#ifndef BOOPSI_DISPATCHER
#define BOOPSI_DISPATCHER(rt, name, cl, obj, msg) \
    AROS_UFH3S(rt, name, AROS_UFHA(Class *, cl, A0), AROS_UFHA(Object *, obj, A2), AROS_UFHA(Msg, msg, A1)) { AROS_USERFUNC_INIT
#define BOOPSI_DISPATCHER_END AROS_USERFUNC_EXIT }
#endif

enum { ID_OK = 1, ID_CANCEL, ID_CHANGED, ID_ACK };
#define NF 4
static const int fmtId[NF] = { AC_LHA, AC_ZIP, AC_7Z, AC_RAR };
static const char *const fmtTool[NF] = { "", "", "7za", "Rar" };
static char fmtLbl[NF][56]; static const char *fmtEnt[NF + 1]; static int fmtOk[NF];
static char destLbl[2][220]; static const char *destEnt[3];

static UIArcInfo I;
static Object *app, *win, *icon, *txTitle, *txSub, *txNote, *txHint, *cyFmt, *cyDest, *stName, *stPw, *stPw2, *btOK, *btCancel;
static Object *lbFmt, *lbName, *lbDest, *lbPw, *lbPw2;
static char hintBuf[300], noteBuf[200], titleBuf[80], subBuf[320];
static ULONG mask;
static struct MUI_CustomClass *icls;

static IPTR xget(Object *o, ULONG a) { IPTR v = 0; GetAttr(a, o, &v); return v; }
static Object *Lbl(const char *s) { return MUI_MakeObject(MUIO_Label, (IPTR)s, 0); }
static Object *Str(const char *txt, int secret, const char *hint)
{
    return StringObject, StringFrame, MUIA_String_MaxLen, secret ? 100 : 150, MUIA_String_Contents, (IPTR)txt, MUIA_String_Secret, secret ? TRUE : FALSE,
        MUIA_CycleChain, 1, MUIA_ShortHelp, (IPTR)hint, End;
}

/* ------------------------------------------------------------------ the big icon: an Area that draws a 128 x 128 ARGB picture */
BOOPSI_DISPATCHER(IPTR, IconDispatch, cl, obj, msg)
{
    switch (msg->MethodID) {
    case MUIM_AskMinMax: {
        struct MUIP_AskMinMax *m = (struct MUIP_AskMinMax *)msg;
        DoSuperMethodA(cl, obj, msg);
        m->MinMaxInfo->MinWidth += ZIP_ICON_W; m->MinMaxInfo->DefWidth += ZIP_ICON_W; m->MinMaxInfo->MaxWidth += ZIP_ICON_W;
        m->MinMaxInfo->MinHeight += ZIP_ICON_H; m->MinMaxInfo->DefHeight += ZIP_ICON_H; m->MinMaxInfo->MaxHeight += ZIP_ICON_H;
        return 0;
    }
    case MUIM_Draw: {
        struct MUIP_Draw *m = (struct MUIP_Draw *)msg;
        DoSuperMethodA(cl, obj, msg);
        if ((m->flags & MADF_DRAWOBJECT) && _rp(obj)) {
            /* blend the picture over what the window already shows (so it fits the Zune dark / light colours) and write plain RGB:
               no dependence on the byte order of ARGB data or on a premultiplied-alpha convention */
            int x = _mleft(obj) + (_mwidth(obj) - ZIP_ICON_W) / 2, y = _mtop(obj) + (_mheight(obj) - ZIP_ICON_H) / 2, i;
            unsigned char *b = (unsigned char *)malloc(ZIP_ICON_W * ZIP_ICON_H * 3);
            if (b) {
                ReadPixelArray(b, 0, 0, ZIP_ICON_W * 3, _rp(obj), x, y, ZIP_ICON_W, ZIP_ICON_H, RECTFMT_RGB);
                for (i = 0; i < ZIP_ICON_W * ZIP_ICON_H; i++) {
                    unsigned int p = zip_icon_argb[i], a = p >> 24; unsigned char *d = b + i * 3;
                    if (!a) continue;
                    d[0] = (unsigned char)((((p >> 16) & 255) * a + d[0] * (255 - a)) / 255);
                    d[1] = (unsigned char)((((p >> 8) & 255) * a + d[1] * (255 - a)) / 255);
                    d[2] = (unsigned char)(((p & 255) * a + d[2] * (255 - a)) / 255);
                }
                WritePixelArray(b, 0, 0, ZIP_ICON_W * 3, _rp(obj), x, y, ZIP_ICON_W, ZIP_ICON_H, RECTFMT_RGB);
                free(b);
            }
        }
        return 0;
    }
    }
    return DoSuperMethodA(cl, obj, msg);
}
BOOPSI_DISPATCHER_END

/* ------------------------------------------------------------------ what the window shows follows the choices */
static void Refresh(void)
{
    const char *pw, *pw2, *name; int ok = 1;
    if (!app) return;
    pw = (const char *)xget(stPw, MUIA_String_Contents); pw2 = (const char *)xget(stPw2, MUIA_String_Contents); name = (const char *)xget(stName, MUIA_String_Contents);
    if (!pw) pw = ""; if (!pw2) pw2 = ""; if (!name) name = "";
    if (I.mode == 0) {
        int fm = (int)xget(cyFmt, MUIA_Cycle_Active), canPw, hasPw;
        if (fm < 0 || fm >= NF) fm = 0;
        canPw = Arc_CanPassword(fmtId[fm]); hasPw = canPw && pw[0];
        set(lbPw, MUIA_ShowMe, canPw); set(stPw, MUIA_ShowMe, canPw);
        set(lbPw2, MUIA_ShowMe, hasPw); set(stPw2, MUIA_ShowMe, hasPw);
        ok = fmtOk[fm] && name[0] && (!hasPw || !strcmp(pw, pw2));
        if (!fmtOk[fm]) snprintf(hintBuf, sizeof hintBuf, "%s archives need the %s program. Put it in C: or SYS:Tools to use this format.", fmtLbl[fm], fmtTool[fm]);
        else if (hasPw && strcmp(pw, pw2)) snprintf(hintBuf, sizeof hintBuf, "The two passwords are not the same.");
        else if (!canPw) snprintf(hintBuf, sizeof hintBuf, "LhA archives can't have a password. Choose Zip, 7z or RAR for that.");
        else if (fmtId[fm] == AC_ZIP) snprintf(hintBuf, sizeof hintBuf, "Zip passwords use the standard zip encryption, which is not strong. Choose 7z or RAR for strong protection.");
        else snprintf(hintBuf, sizeof hintBuf, "It will be saved as %s%s in this drawer. An empty password means no protection.", name[0] ? name : "Archive", Arc_CreateExt(fmtId[fm]));
    } else {
        if (I.encrypted == 1 && !pw[0]) ok = 0;
        hintBuf[0] = 0;
        if (I.encrypted == -1) snprintf(hintBuf, sizeof hintBuf, "If this archive is password protected, type the password. Otherwise leave it empty.");
        else if (I.encrypted == 1) snprintf(hintBuf, sizeof hintBuf, "Type the password to open it.");
    }
    set(txHint, MUIA_Text_Contents, (IPTR)hintBuf);
    set(btOK, MUIA_Disabled, ok ? FALSE : TRUE);
}

static void Close(void)
{
    if (!app) return;
    set(win, MUIA_Window_Open, FALSE);
    MUI_DisposeObject(app);
    app = win = NULL; mask = 0;
}

static void Finish(void)                                     /* the button: hand the choices over and do the work */
{
    UIArcOpts o; const char *s; int fm;
    memset(&o, 0, sizeof o);
    if (I.mode == 0) {
        fm = (int)xget(cyFmt, MUIA_Cycle_Active); if (fm < 0 || fm >= NF) fm = 0;
        o.fmt = fmtId[fm];
        s = (const char *)xget(stName, MUIA_String_Contents); if (s) strncpy(o.name, s, sizeof o.name - 1);
        if (Arc_CanPassword(o.fmt)) { s = (const char *)xget(stPw, MUIA_String_Contents); if (s) strncpy(o.password, s, sizeof o.password - 1); }
    } else {
        o.toNewDrawer = xget(cyDest, MUIA_Cycle_Active) == 0;
        s = (const char *)xget(stPw, MUIA_String_Contents); if (s) strncpy(o.password, s, sizeof o.password - 1);
    }
    Close();
    UI_ArcRun(&o);
    memset(&o, 0, sizeof o);                                 /* do not leave the password lying around */
}

void AZ_Open(const UIArcInfo *info)
{
    Object *g, *right, *done; int k; int showPw;
    Close();
    I = *info;
    if (!icls) icls = MUI_CreateCustomClass(NULL, MUIC_Area, NULL, 0, (APTR)IconDispatch);
    icon = icls ? NewObject(icls->mcc_Class, NULL, TAG_DONE) : NULL;
    if (!icon) icon = RectangleObject, MUIA_FixWidth, ZIP_ICON_W, MUIA_FixHeight, ZIP_ICON_H, End;
    for (k = 0; k < NF; k++) {
        fmtOk[k] = Arc_CanCreate(fmtId[k]);
        snprintf(fmtLbl[k], sizeof fmtLbl[k], "%s", k == 0 ? "LhA" : k == 1 ? "Zip" : k == 2 ? "7z" : "RAR");
        fmtEnt[k] = fmtLbl[k];
    }
    snprintf(fmtLbl[0], sizeof fmtLbl[0], "LhA  (recommended for AROS)");
    snprintf(fmtLbl[1], sizeof fmtLbl[1], "Zip  (opens everywhere)");
    snprintf(fmtLbl[2], sizeof fmtLbl[2], fmtOk[2] ? "7z  (small, strong password)" : "7z  (needs the 7za program)");
    snprintf(fmtLbl[3], sizeof fmtLbl[3], fmtOk[3] ? "RAR  (strong password)" : "RAR  (needs the Rar program)");
    fmtEnt[NF] = NULL;
    snprintf(destLbl[0], sizeof destLbl[0], "A new drawer called \"%s\"", I.stem);
    snprintf(destLbl[1], sizeof destLbl[1], "Here, in this drawer");
    destEnt[0] = destLbl[0]; destEnt[1] = destLbl[1]; destEnt[2] = NULL;

    snprintf(titleBuf, sizeof titleBuf, "%s", I.mode ? "Decompress" : "Compress");
    snprintf(subBuf, sizeof subBuf, "%s", I.summary);
    snprintf(noteBuf, sizeof noteBuf, "%s", I.note);
    txTitle = TextObject, MUIA_Font, MUIV_Font_Big, MUIA_Text_PreParse, (IPTR)"\033l\033b", MUIA_Text_Contents, (IPTR)titleBuf, End;
    txSub = TextObject, MUIA_Text_PreParse, (IPTR)"\033l", MUIA_Text_Contents, (IPTR)subBuf, End;
    txNote = TextObject, MUIA_Text_PreParse, (IPTR)"\033l\033b", MUIA_Text_Contents, (IPTR)noteBuf, End;
    txHint = TextObject, MUIA_Text_PreParse, (IPTR)"\033l", MUIA_Text_Contents, (IPTR)"", End;
    lbFmt = Lbl("Format"); lbName = Lbl("Name"); lbDest = Lbl("Extract to"); lbPw = Lbl("Password"); lbPw2 = Lbl("Repeat password");
    cyFmt = CycleObject, MUIA_Cycle_Entries, (IPTR)fmtEnt, MUIA_Cycle_Active, 0, MUIA_CycleChain, 1, End;
    cyDest = CycleObject, MUIA_Cycle_Entries, (IPTR)destEnt, MUIA_Cycle_Active, 0, MUIA_CycleChain, 1, End;
    stName = Str(I.stem, 0, "The name of the new archive, without the .lha / .zip ending");
    stPw = Str("", 1, I.mode ? "The password of this archive" : "Leave empty for no password");
    stPw2 = Str("", 1, "Type the password again");
    btOK = SimpleButton(I.mode ? "Decompress" : "Compress");
    btCancel = SimpleButton("Cancel");
    done = NULL; (void)done; g = NULL; (void)g;

    right = VGroup,
        Child, txTitle,
        Child, txSub,
        Child, VSpace(4),
        Child, ColGroup(2),
            Child, lbFmt, Child, cyFmt,
            Child, lbName, Child, stName,
            Child, lbDest, Child, cyDest,
            Child, lbPw, Child, stPw,
            Child, lbPw2, Child, stPw2,
        End,
        Child, txNote,
        Child, txHint,
    End;
    app = ApplicationObject,
        MUIA_Application_Title, (IPTR)"Directory Surfer Archive", MUIA_Application_Version, (IPTR)"$VER: DirectorySurferArchive 1.0",
        MUIA_Application_Description, (IPTR)"Compress and decompress", MUIA_Application_Copyright, (IPTR)"SanpOS",
        SubWindow, win = WindowObject,
            MUIA_Window_Title, (IPTR)(I.mode ? "Decompress" : "Compress"), MUIA_Window_NoMenus, TRUE,
            MUIA_Window_LeftEdge, MUIV_Window_LeftEdge_Centered, MUIA_Window_TopEdge, MUIV_Window_TopEdge_Centered,
            MUIA_Window_ActiveObject, (IPTR)(I.mode ? stPw : stName),
            WindowContents, VGroup,
                Child, HGroup,
                    Child, VGroup, Child, icon, Child, VSpace(0), End,
                    Child, HSpace(10),
                    Child, right,
                End,
                Child, VSpace(6),
                Child, HGroup, Child, HSpace(0), Child, btCancel, Child, btOK, End,
            End,
        End,
    End;
    if (!app) { win = NULL; return; }
    showPw = I.mode == 0 ? 1 : (I.kind == AK_ZIP || I.kind == AK_7Z || I.kind == AK_RAR);
    if (I.mode == 0) { set(lbDest, MUIA_ShowMe, FALSE); set(cyDest, MUIA_ShowMe, FALSE); }
    else { set(lbFmt, MUIA_ShowMe, FALSE); set(cyFmt, MUIA_ShowMe, FALSE); set(lbName, MUIA_ShowMe, FALSE); set(stName, MUIA_ShowMe, FALSE); }
    if (!showPw) { set(lbPw, MUIA_ShowMe, FALSE); set(stPw, MUIA_ShowMe, FALSE); }
    set(lbPw2, MUIA_ShowMe, FALSE); set(stPw2, MUIA_ShowMe, FALSE);
    if (!I.note[0]) set(txNote, MUIA_ShowMe, FALSE);
    DoMethod(win, MUIM_Notify, MUIA_Window_CloseRequest, TRUE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CANCEL);
    DoMethod(btCancel, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CANCEL);
    DoMethod(btOK, MUIM_Notify, MUIA_Pressed, FALSE, (IPTR)app, 2, MUIM_Application_ReturnID, ID_OK);
    DoMethod(cyFmt, MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CHANGED);
    DoMethod(stName, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CHANGED);
    DoMethod(stPw, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CHANGED);
    DoMethod(stPw2, MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_CHANGED);
    DoMethod(stName, MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_ACK);
    DoMethod(stPw, MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_ACK);
    DoMethod(stPw2, MUIM_Notify, MUIA_String_Acknowledge, MUIV_EveryTime, (IPTR)app, 2, MUIM_Application_ReturnID, ID_ACK);
    Refresh();
    set(win, MUIA_Window_Open, TRUE);
    if (!xget(win, MUIA_Window_Open)) { Close(); return; }
    DoMethod(app, MUIM_Application_NewInput, (IPTR)&mask);
}

ULONG AZ_Mask(void) { return app ? mask : 0; }

void AZ_Handle(void)
{
    ULONG s = 0; LONG id;
    while (app && (id = (LONG)DoMethod(app, MUIM_Application_NewInput, (IPTR)&s)) != 0) {
        if (id == (LONG)MUIV_Application_ReturnID_Quit || id == ID_CANCEL) { Close(); return; }
        if (id == ID_CHANGED) Refresh();
        if (id == ID_OK || id == ID_ACK) {
            if (!xget(btOK, MUIA_Disabled)) { Finish(); return; }
        }
    }
    if (app) mask = s;
}

void AZ_Dispose(void)
{
    Close();
    if (icls) { MUI_DeleteCustomClass(icls); icls = NULL; }
}
