/* The SDL3 front end shared by satview and the Mac app.
 * See plans/06-vdp2-display.md (window, pads, sound) and
 * plans/11-macos-app.md (discs, backup RAM, settings, menus).
 */
#ifndef FRONTEND_H
#define FRONTEND_H

#include <stddef.h>
#include "../saturn/saturn.h"
#include "settings.h"

/* What a program built on the front end adds to it. */
typedef struct {
    const char *name;       /* window title, prefs folder name           */
    int  app;               /* app behaviour: Escape leaves full screen,
                               the disc in the bundle, prefs by default  */
    /* After every boot (first disc, reset, another disc). */
    void (*boot)(Saturn *s, void *ctx);
    /* When the front end stops; returns non-zero to make it fail. */
    int  (*finish)(Saturn *s, void *ctx);
    /* Extra options: return the number of arguments used (0: not ours). */
    int  (*option)(int argc, char **argv, int a, void *ctx);
    const char *usage;      /* extra options, for the usage line          */
    /* What it adds to the black-screen report (plans/14), as text. */
    void (*report)(Saturn *s, void *ctx, char *out, size_t n);
    /* The share of CPU time run interpreted since the last call, in %
     * (-1: not known), shown in the FPS box as "INT n%" (plans/15). */
    int  (*int_share)(void *ctx);
    void *ctx;
} FeHooks;

int fe_main(int argc, char **argv, const FeHooks *hooks);

/* Commands of the menu bar and their keys (plans/11-macos-app.md). */
enum {
    FE_CMD_NONE, FE_CMD_OPEN, FE_CMD_RESET,
    FE_CMD_SCALE1, FE_CMD_SCALE2, FE_CMD_SCALE3, FE_CMD_SCALE4,
    FE_CMD_FULLSCREEN, FE_CMD_VOL_UP, FE_CMD_VOL_DOWN, FE_CMD_MUTE,
    /* plans/13-gui.md */
    FE_CMD_SAVE_STATE, FE_CMD_LOAD_STATE, FE_CMD_SLOT1, FE_CMD_SLOT2, FE_CMD_SLOT3, FE_CMD_SLOT4,
    FE_CMD_REWIND, FE_CMD_PAUSE,
    FE_CMD_FPS,                              /* plans/13b-extras.md */
    FE_CMD_RECORD, FE_CMD_SNAP, FE_CMD_REVEAL,  /* plans/16-record-screenshots.md */
    /* plans/19-polish.md; each group in the order of video.h */
    FE_CMD_SCALE5, FE_CMD_SCALE6,
    FE_CMD_SHARP, FE_CMD_FILL, FE_CMD_STRETCH,
    FE_CMD_SQUARE, FE_CMD_43,
    FE_CMD_NO_FILTER, FE_CMD_SCANLINES, FE_CMD_CRT,
    FE_CMD_POLY1, FE_CMD_POLY2, FE_CMD_POLY3, FE_CMD_POLY4,   /* plans/24-sharp-polygons.md */
    FE_CMD_COUNT
};

/* modifier bits of FeMenuItem.mods */
#define FE_MOD_CMD   1
#define FE_MOD_CTRL  2
#define FE_MOD_SHIFT 4

typedef struct {
    const char *menu;       /* "Disc", "View", "Sound", "State", "Capture" */
    const char *title;
    const char *key;        /* SDL key name ("O", "1", "Up"); "" none */
    int mods;
    int cmd;
} FeMenuItem;

extern const FeMenuItem fe_menu_items[];
extern const int fe_menu_count;

/* The menu bar (menu_mac.m). Items push an SDL event of type event_type
 * with user.code = the command. */
void fe_menu_install(unsigned event_type);
int  fe_menu_dump(void);                    /* prints the items; their count */
int  fe_menu_perform(const char *title);    /* 0 done, -1 no such item */
void fe_menu_state(const FeSettings *s);    /* check marks */
void fe_menu_rec(int on);                   /* Record Movie's check mark (plans/16) */
void fe_reveal(const char *dir);            /* show a folder in Finder */

#endif
