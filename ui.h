/*
 * Directory Surfer - Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 * Licensed under the PolyForm Noncommercial License 1.0.0 (see LICENSE).
 * Required Notice: Copyright (c) 2026 NAZMERTSdev (Matt Ertas)
 */
/* ui.h - Directory Surfer UI core (portable: talks only to gfx.h and fsys.h) */
#ifndef UI_H
#define UI_H
enum { K_NONE = 0, K_UP, K_DOWN, K_LEFT, K_RIGHT, K_HOME, K_END, K_PGUP, K_PGDN, K_ENTER, K_ESC, K_BACKSPACE, K_DEL, K_TAB, K_F2, K_F5 };
enum { Q_SHIFT = 1, Q_CTRL = 2, Q_ALT = 4 };

void UI_Init(int w, int h, const char *startPath);
void UI_Resize(int w, int h);
void UI_Draw(void);                                        /* draws one complete frame via gfx.h */
void UI_MouseDown(int x, int y, int button, int qual);     /* button 0 = left, 1 = right */
void UI_MouseUp(int x, int y, int button);
void UI_MouseMove(int x, int y);
void UI_Wheel(int x, int y, int dy);                       /* dy > 0: scroll down */
void UI_Key(int code, int ch, int qual);                   /* code: K_*, ch: printable character or 0 */
void UI_Tick(void);
int  UI_Animating(void);                                   /* the launch card is moving: the main loop should wake every ~20 ms */
void UI_AnimStep(void);                                     /* one animation step (marks the frame dirty) */
void UI_PollMode(void);                                      /* follow the system dark/light mode (SanpOS/mode) */                                        /* ~10 times a second: caret blink, hover refresh */
int  UI_Dirty(void);                                       /* returns 1 (and clears) if the frame needs redrawing */
const char *UI_Title(void);                                /* window title (current folder) */
int  UI_WantsQuit(void);
void UI_Shutdown(void);                                    /* saves settings */
extern int (*UI_ExtDropHook)(char **paths, int n);       /* hand dragged files to another Directory Surfer window; 1 = taken */
int  UI_ExternalDrop(char **paths, int n, int x, int y);   /* files dropped on this window from another one (x,y in window coordinates) */
extern void (*UI_RedrawHook)(void);
/* settings: the Zune window (settings_zune.c) reads and changes them through these */
/* right-click > Compress / Decompress: the Zune window (arc_zune.c) asks how, then calls UI_ArcRun */
typedef struct { int mode;                    /* 0 compress, 1 decompress */
                 int count, kind, encrypted;  /* items / archives selected, AK_* of the first archive, 1 = needs a password, 0 = no, -1 = unknown */
                 char summary[200], stem[120], note[160], where[300]; } UIArcInfo;
typedef struct { int fmt; char name[160]; char password[110]; int toNewDrawer; } UIArcOpts;
extern void (*UI_ArcHook)(const UIArcInfo *info);          /* set by main: opens the window */
void UI_ArcRun(const UIArcOpts *o);
typedef struct { int showRam, defBrowser, classic, showSys; char prog[5][160]; } UISettings;
extern void (*UI_ProgInfoHook)(const char *path);                /* set by main: opens the program information window for a file */
extern void (*UI_SettingsHook)(void);                      /* set by main: opens the settings window */
void UI_GetSettings(UISettings *s);
void UI_SetSettings(const UISettings *s);                  /* applies and saves at once */
const char *UI_GroupLabel(int g); const char *UI_GroupExts(int g);       /* the 5 "open these files with" groups */
int UI_AppCount(void); const char *UI_AppName(int k); const char *UI_AppPath(int k);                        /* called during long operations so progress shows */
/* ---- v22: tools windows (tools_zune.c) ---- */
typedef struct { const char *dir; int count; const char **names; } UIBatchInfo;      /* the selected items, for Batch rename */
extern void (*UI_BatchHook)(const UIBatchInfo *info);                              /* set by main: opens the Batch rename window */
int  UI_BatchRun(const char **newNames);                                           /* rename the items (newNames is parallel to info.names); returns how many were renamed, -1 if a name is taken */
extern void (*UI_UsageHook)(const char *path, int isDir);                          /* set by main: opens the Size and checksums window */
extern void (*UI_OpenWithHook)(const char *path, const char *ext, const char *saved);   /* set by main: opens the Open with window; saved = the program remembered for this ending, or "" */
void UI_OpenWithRun(const char *path, const char *prog, int always);               /* run prog on path; always = remember it for this ending (prog "" with always = forget it) */
#endif
