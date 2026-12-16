/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* main_aros.c - Directory Surfer: Intuition window, input and main loop */
#include <exec/types.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <workbench/startup.h>
#include <intuition/intuition.h>
#include <intuition/intuitionbase.h>
#include <devices/inputevent.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/keymap.h>
#include <proto/graphics.h>
#include <exec/ports.h>
#include <exec/memory.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "gfx.h"
#include "fsys.h"
#include "ui.h"
#include <devices/timer.h>
#include "selficon.h"
#include "surfer_icon.h"

LONG __stacksize = 131072;
void GA_Attach(struct Window *w); void GA_Detach(void); void GA_Resized(void);
void SZ_Open(struct Window *ref); ULONG SZ_Mask(void); void SZ_Handle(void); void SZ_Dispose(void);
void TZ_BatchOpen(const UIBatchInfo *i); void TZ_UsageOpen(const char *p, int d); void TZ_OpenWithOpen(const char *p, const char *e, const char *s); ULONG TZ_Mask(void); void TZ_Handle(void); void TZ_Dispose(void);   /* the v22 tool windows (tools_zune.c) */
void AZ_Open(const UIArcInfo *info); ULONG AZ_Mask(void); void AZ_Handle(void); void AZ_Dispose(void);     /* the Zune Compress / Decompress window (arc_zune.c) */     /* the Zune settings window (settings_zune.c) */

static struct Window *win;
static char lastTitle[640];

/* ---- drag & drop between Directory Surfer windows (each window is its own process: they talk through a public port) ---- */
struct SurfMsg { struct Message msg; char **paths; int n, sx, sy, result; };
static struct MsgPort *myPort; static char myPortName[48];

static int ExtDrop(char **paths, int n)
{
    struct Screen *scr; struct Window *w, *tw = NULL; char name[48]; struct MsgPort *rp, *tp; struct SurfMsg sm; ULONG lock; int px, py;
    if (!win || !(scr = win->WScreen) || n <= 0) return 0;
    px = scr->MouseX; py = scr->MouseY; name[0] = 0;
    lock = LockIBase(0);
    for (w = scr->FirstWindow; w; w = w->NextWindow)                  /* front-most window under the pointer */
        if (px >= w->LeftEdge && px < w->LeftEdge + w->Width && py >= w->TopEdge && py < w->TopEdge + w->Height) { tw = w; break; }
    if (tw && (tw == win || !tw->Title || !strstr((const char *)tw->Title, "Directory Surfer"))) tw = NULL;
    if (tw) snprintf(name, sizeof name, "DirectorySurfer.%lx", (unsigned long)tw);
    UnlockIBase(lock);
    if (!tw) return 0;
    if (!(rp = CreateMsgPort())) return 0;
    memset(&sm, 0, sizeof sm);
    sm.msg.mn_ReplyPort = rp; sm.msg.mn_Length = sizeof sm; sm.paths = paths; sm.n = n; sm.sx = px; sm.sy = py;
    Forbid(); tp = FindPort((CONST_STRPTR)name); if (tp) PutMsg(tp, &sm.msg); Permit();
    if (!tp) { DeleteMsgPort(rp); return 0; }
    WaitPort(rp); GetMsg(rp); DeleteMsgPort(rp);
    return sm.result;
}

void PZ_Open(struct Window *ref, const char *path); ULONG PZ_Mask(void); void PZ_Handle(void); void PZ_Dispose(void);     /* the Zune program information window (proginfo_zune.c) */
static void OpenSettings(void) { SZ_Open(win); }
static void OpenProgInfo(const char *path) { PZ_Open(win, path); }

static void SurfDraw(void)
{
    if (!win) return;
    UI_Draw();
    if (strcmp(lastTitle, UI_Title())) { strncpy(lastTitle, UI_Title(), sizeof lastTitle - 1); SetWindowTitles(win, (CONST_STRPTR)lastTitle, (CONST_STRPTR)~0); }
}

static int Qual(UWORD q)
{
    int r = 0;
    if (q & (IEQUALIFIER_LSHIFT | IEQUALIFIER_RSHIFT)) r |= Q_SHIFT;
    if (q & IEQUALIFIER_CONTROL) r |= Q_CTRL;
    if (q & (IEQUALIFIER_LALT | IEQUALIFIER_RALT)) r |= Q_ALT;
    return r;
}

static int MapKey(UWORD code)
{
    switch (code) {
    case 0x4C: return K_UP;   case 0x4D: return K_DOWN; case 0x4F: return K_LEFT; case 0x4E: return K_RIGHT;
    case 0x70: return K_HOME; case 0x71: return K_END;  case 0x48: return K_PGUP; case 0x49: return K_PGDN;
    case 0x44: case 0x43: return K_ENTER; case 0x45: return K_ESC; case 0x41: return K_BACKSPACE; case 0x46: return K_DEL;
    case 0x42: return K_TAB;  case 0x51: return K_F2;  case 0x54: return K_F5;
    }
    return K_NONE;
}

static APTR oldWinPtr; static struct Process *myProc;
static void RestoreWinPtr(void) { if (myProc) myProc->pr_WindowPtr = oldWinPtr; }

int main(int argc, char **argv)
{
    myProc = (struct Process *)FindTask(NULL);
    oldWinPtr = myProc->pr_WindowPtr;
    myProc->pr_WindowPtr = (APTR)-1;                  /* no "Please insert volume ..." requesters from a file manager */
    atexit(RestoreWinPtr);
    struct MsgPort *tport = NULL; struct timerequest *treq = NULL, *areq = NULL; int tready = 0, apend = 0;
    SelfIcon_Ensure(icon_png, icon_png_len, icon_sel_png, icon_sel_png_len);
    struct Screen *scr;
    int sw, sh, ww, wh, running = 1;
    char start[512] = "";

    if (argc > 1 && argv[1][0]) { strncpy(start, argv[1], sizeof start - 1); start[sizeof start - 1] = 0; }
    else if (argc == 0 && argv) {                                     /* started from Workbench: use the first dropped drawer */
        struct WBStartup *wbs = (struct WBStartup *)argv;
        if (wbs->sm_NumArgs > 1 && wbs->sm_ArgList[1].wa_Lock) NameFromLock(wbs->sm_ArgList[1].wa_Lock, (STRPTR)start, sizeof start);
    }

    scr = LockPubScreen(NULL);
    if (!scr) return 20;
    sw = scr->Width; sh = scr->Height;
    ww = sw * 4 / 5; wh = sh * 4 / 5;
    if (ww > 1400) ww = 1400; if (wh > 880) wh = 880;
    if (ww < 760) ww = sw;
    win = OpenWindowTags(NULL,
        WA_Left, (sw - ww) / 2, WA_Top, (sh - wh) / 3 + 10, WA_InnerWidth, ww, WA_InnerHeight, wh,
        WA_Title, (IPTR)"Directory Surfer", WA_ScreenTitle, (IPTR)"Directory Surfer",
        WA_PubScreen, (IPTR)scr, WA_MinWidth, 640, WA_MinHeight, 420, WA_MaxWidth, ~0, WA_MaxHeight, ~0,
        WA_CloseGadget, TRUE, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_SizeGadget, TRUE, WA_SizeBBottom, FALSE,
        WA_Activate, TRUE, WA_RMBTrap, TRUE, WA_ReportMouse, TRUE, WA_SimpleRefresh, TRUE, WA_NoCareRefresh, FALSE,
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_NEWSIZE | IDCMP_MOUSEMOVE | IDCMP_MOUSEBUTTONS | IDCMP_RAWKEY | IDCMP_INTUITICKS | IDCMP_REFRESHWINDOW,
        TAG_DONE);
    UnlockPubScreen(NULL, scr);
    if (!win) return 20;

    GA_Attach(win);
    snprintf(myPortName, sizeof myPortName, "DirectorySurfer.%lx", (unsigned long)win);
    if ((myPort = CreateMsgPort())) { myPort->mp_Node.ln_Name = myPortName; AddPort(myPort); }
    UI_ExtDropHook = ExtDrop;
    UI_SettingsHook = OpenSettings; UI_ProgInfoHook = OpenProgInfo; UI_ArcHook = AZ_Open;
    UI_BatchHook = TZ_BatchOpen; UI_UsageHook = TZ_UsageOpen; UI_OpenWithHook = TZ_OpenWithOpen;
    UI_Init(win->GZZWidth, win->GZZHeight, start);
    UI_RedrawHook = SurfDraw;
    SurfDraw();
    /* half-second timer: follows the system dark/light mode even when this window is not the active one */
    tport = CreateMsgPort();
    if (tport) treq = (struct timerequest *)CreateIORequest(tport, sizeof(struct timerequest));
    if (treq && OpenDevice((STRPTR)"timer.device", UNIT_VBLANK, (struct IORequest *)treq, 0) == 0) {
        treq->tr_node.io_Command = TR_ADDREQUEST; treq->tr_time.tv_secs = 0; treq->tr_time.tv_micro = 500000;
        SendIO((struct IORequest *)treq); tready = 1;
        /* a second request on the same port: a 20 ms beat while the launch card animates (the 500 ms one is only for the dark/light mode) */
        areq = (struct timerequest *)CreateIORequest(tport, sizeof(struct timerequest));
        if (areq) { *areq = *treq; areq->tr_node.io_Message.mn_ReplyPort = tport; }
    }

    while (running) {
        struct IntuiMessage *m;
        ULONG sigs = Wait((1UL << win->UserPort->mp_SigBit) | (myPort ? (1UL << myPort->mp_SigBit) : 0) | (tready ? (1UL << tport->mp_SigBit) : 0) | SZ_Mask() | PZ_Mask() | AZ_Mask() | TZ_Mask());
        if (SZ_Mask() && (sigs & SZ_Mask())) SZ_Handle();
        if (AZ_Mask() && (sigs & AZ_Mask())) AZ_Handle();
        if (TZ_Mask() && (sigs & TZ_Mask())) TZ_Handle();
        if (PZ_Mask() && (sigs & PZ_Mask())) PZ_Handle();
        if (tready && (sigs & (1UL << tport->mp_SigBit))) {
            struct Message *tm;
            while ((tm = GetMsg(tport))) {
                if (areq && tm == (struct Message *)areq) { apend = 0; UI_AnimStep(); }
                else {
                    UI_PollMode();
                    treq->tr_node.io_Command = TR_ADDREQUEST; treq->tr_time.tv_secs = 0; treq->tr_time.tv_micro = 500000;
                    SendIO((struct IORequest *)treq);
                }
            }
        }
        if (myPort) {
            struct SurfMsg *sm;
            while ((sm = (struct SurfMsg *)GetMsg(myPort))) {
                sm->result = UI_ExternalDrop(sm->paths, sm->n, sm->sx - win->LeftEdge - win->BorderLeft, sm->sy - win->TopEdge - win->BorderTop);
                ReplyMsg(&sm->msg);
            }
        }
        while ((m = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            ULONG cls = m->Class; UWORD code = m->Code, qual = m->Qualifier; int mx = m->MouseX - win->BorderLeft, my = m->MouseY - win->BorderTop;
            APTR addr = m->IAddress;
            ReplyMsg((struct Message *)m);
            switch (cls) {
            case IDCMP_CLOSEWINDOW: running = 0; break;
            case IDCMP_NEWSIZE: GA_Resized(); UI_Resize(win->GZZWidth, win->GZZHeight); break;
            case IDCMP_REFRESHWINDOW: BeginRefresh(win); EndRefresh(win, TRUE); UI_Resize(win->GZZWidth, win->GZZHeight); break;
            case IDCMP_MOUSEMOVE: UI_MouseMove(mx, my); break;
            case IDCMP_INTUITICKS: UI_Tick(); break;
            case IDCMP_MOUSEBUTTONS:
                if (code == IECODE_LBUTTON) UI_MouseDown(mx, my, 0, Qual(qual));
                else if (code == IECODE_RBUTTON) UI_MouseDown(mx, my, 1, Qual(qual));
                else if (code == (IECODE_LBUTTON | IECODE_UP_PREFIX)) UI_MouseUp(mx, my, 0);
                else if (code == (IECODE_RBUTTON | IECODE_UP_PREFIX)) UI_MouseUp(mx, my, 1);
                break;
            case IDCMP_RAWKEY:
                if (code & IECODE_UP_PREFIX) break;
                if (code == 0x7A) UI_Wheel(mx, my, -1);                /* wheel up   */
                else if (code == 0x7B) UI_Wheel(mx, my, 1);            /* wheel down */
                else {
                    int k = MapKey(code), ch = 0;
                    if (!k) {
                        struct InputEvent ie; char buf[8];
                        memset(&ie, 0, sizeof ie);
                        ie.ie_Class = IECLASS_RAWKEY; ie.ie_Code = code; ie.ie_Qualifier = qual & ~IEQUALIFIER_CONTROL; ie.ie_EventAddress = addr;
                        if (MapRawKey(&ie, buf, sizeof buf, NULL) == 1) ch = (unsigned char)buf[0];
                    }
                    if (k || ch) UI_Key(k, ch, Qual(qual));
                }
                break;
            }
        }
        if (UI_WantsQuit()) running = 0;
        if (UI_Dirty()) SurfDraw();
        if (areq && tready && !apend && UI_Animating()) {
            areq->tr_node.io_Command = TR_ADDREQUEST; areq->tr_time.tv_secs = 0; areq->tr_time.tv_micro = 20000;
            SendIO((struct IORequest *)areq); apend = 1;
        }
    }
    if (myPort) {
        struct SurfMsg *sm;
        Forbid(); RemPort(myPort);
        while ((sm = (struct SurfMsg *)GetMsg(myPort))) { sm->result = 0; ReplyMsg(&sm->msg); }
        Permit();
        DeleteMsgPort(myPort); myPort = NULL;
    }
    UI_ExtDropHook = NULL; UI_SettingsHook = NULL; UI_ProgInfoHook = NULL; UI_ArcHook = NULL; UI_BatchHook = NULL; UI_UsageHook = NULL; UI_OpenWithHook = NULL;
    SZ_Dispose(); PZ_Dispose(); AZ_Dispose(); TZ_Dispose();
    if (apend) { AbortIO((struct IORequest *)areq); WaitIO((struct IORequest *)areq); apend = 0; }
    if (areq) { DeleteIORequest((struct IORequest *)areq); areq = NULL; }
    if (tready) { AbortIO((struct IORequest *)treq); WaitIO((struct IORequest *)treq); CloseDevice((struct IORequest *)treq); }
    if (treq) DeleteIORequest((struct IORequest *)treq);
    if (tport) DeleteMsgPort(tport);
    UI_Shutdown();
    GA_Detach();
    G_Free();
    CloseWindow(win);
    return 0;
}
