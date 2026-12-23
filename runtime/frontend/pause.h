/* The pause menu drawn in the game window (plans/13-gui.md). Plain C, no
 * SDL: the front end gives it keys and what it shows, and does what it
 * asks for. While it is open the machine does not run.
 *
 * Pages: the main page (resume, save, load, slot, rewind on/off, sound,
 * window, video, FPS, controllers, record on/off and save picture
 * (plans/16), all keys, reset, quit), VIDEO (size, full screen, scaling,
 * shape, filter; plans/19-polish.md), CONTROLLERS (who is
 * player 1 and 2, a button test, swap players), REMAP BUTTONS (which key
 * or pad button each Saturn button is on; plans/19), PAIRING (how to pair
 * a pad with a Mac) and ALL KEYS (two pages: the game, the window;
 * plans/13b-extras.md).
 */
#ifndef PAUSE_H
#define PAUSE_H

#include <stdint.h>
#include "overlay.h"
#include "padmap.h"

enum { PK_UP = 1, PK_DOWN, PK_LEFT, PK_RIGHT, PK_OK, PK_BACK, PK_CLOSE };

enum {
    PA_NONE, PA_RESUME, PA_SAVE, PA_LOAD, PA_SLOT_PREV, PA_SLOT_NEXT, PA_REWIND,
    PA_SWAP, PA_RESET, PA_QUIT,
    /* plans/13b-extras.md */
    PA_VOL_DOWN, PA_VOL_UP, PA_MUTE, PA_WIN_PREV, PA_WIN_NEXT, PA_FULL, PA_FPS,
    /* plans/16-record-screenshots.md */
    PA_RECORD, PA_PICTURE,
    /* plans/19-polish.md */
    PA_SIZE_PREV, PA_SIZE_NEXT, PA_SCALING_PREV, PA_SCALING_NEXT, PA_SHAPE, PA_FILTER_PREV, PA_FILTER_NEXT,
    PA_POLYGONS_PREV, PA_POLYGONS_NEXT,                       /* plans/24 */
    PA_MAP_ALL_GAMES, PA_MAP_RESET
};

enum { PAGE_MAIN, PAGE_PADS, PAGE_PAIR, PAGE_KEYS, PAGE_VIDEO, PAGE_REMAP, PAGE_COUNT };

typedef struct {
    int slot;                    /* 1-4 */
    int slot_used;               /* the slot has a saved state */
    int rewind;                  /* rewind is on */
    int can_quit;                /* show QUIT (the app) */
    struct {
        int present;
        char name[48];           /* upper case */
        const char *link;        /* "BLUETOOTH", "USB" or NULL */
        int battery;             /* percent, -1 unknown */
        uint16_t buttons;        /* Saturn buttons held (smpc.h PAD_*) */
    } pad[2];
    uint16_t keyboard[2];        /* buttons the keyboard holds, for players 1 and 2 */
    /* plans/13b-extras.md */
    int volume, mute;            /* 0..100, 0/1 */
    int scale, fullscreen;       /* window size 1..8, 0/1 */
    int fps;                     /* the FPS box is on */
    int recording;               /* a movie is being made (plans/16) */
    /* plans/19-polish.md */
    int scaling, shape, filter;  /* video.h VID_* */
    int polygons;                /* 1 = original, else times the size (plans/24) */
    char map[PM_COUNT][PB_COUNT][12];   /* the key or pad button of each Saturn button, upper case; "-" none */
} PauseInfo;

#define PAUSE_DIM 110            /* the picture under the menu: ov_dim's keep */

typedef struct {
    int open;
    int page, sel;
    int keys_page;               /* ALL KEYS: 0 the game, 1 the window */
    /* plans/19-polish.md: REMAP BUTTONS */
    int map_src;                 /* PM_*: whose keys or pad it shows */
    int wait;                    /* waiting for the new key of the button picked: */
    int wait_btn;                /* PB_*; the front end gives it, or clears wait */
    char note[48];               /* what happened, instead of the hint line */
} Pause;

void pause_open(Pause *p);
void pause_close(Pause *p);

/* A key; returns what the front end should do (PA_*). Leaving the menu
 * by PK_CLOSE or RESUME returns PA_RESUME. */
int  pause_key(Pause *p, int key, const PauseInfo *in);

/* Draw over the picture (already in the overlay's buffer). */
void pause_draw(const Pause *p, const PauseInfo *in, Ov *o);

/* The rows of the main page, for checks: the text of row i ("" past the
 * end). */
const char *pause_row(const Pause *p, const PauseInfo *in, int i, char *buf, int len);

/* ALL KEYS, for drawing and checks: line i of page pg (0 the game, 1 the
 * window), column col (0..2; the window page has two). NULL past the
 * last line. The game's keys and pad buttons are player 1's layout in use
 * (in->map), cut short where they would not fit. buf: 32 bytes or more. */
const char *pause_keys_text(const PauseInfo *in, int pg, int i, int col, char *buf, int len);

#endif
