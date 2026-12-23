/* Host controls to Saturn pad buttons (PAD_* in smpc.h).
 * See plans/06-vdp2-display.md.
 *
 * Keyboard (port 1): arrows = d-pad; Z X C = A B C; A S D = X Y Z;
 * Q W = L R; Return = Start.
 * Game controllers (by SDL's button positions): south = A, east = B,
 * right shoulder = C, west = X, north = Y, left shoulder = Z, left and
 * right trigger = L and R, d-pad and left stick = d-pad, start = Start.
 *
 * That is the built-in layout. The player can change it (plans/19-polish.md):
 * a PadLayout says which key or pad button each Saturn button is on, for
 * the keyboard and the pad of each player. Two Saturn buttons are never on
 * one key, a button is never left without one, and the app's own keys
 * cannot be taken.
 *
 * Plain functions with no state, so they can be tested without SDL
 * running (only SDL's key and button numbers are used).
 */
#ifndef PADMAP_H
#define PADMAP_H

#include <stdint.h>

/* SDL_Scancode -> buttons (0 if the key is not used) */
uint16_t padmap_key(int scancode);

/* SDL_GamepadButton -> buttons (0 if not used) */
uint16_t padmap_button(int button);

/* Stick and triggers (SDL ranges: -32768..32767, triggers 0..32767) ->
 * buttons. A stick direction counts past half way, a trigger past half. */
uint16_t padmap_axes(int left_x, int left_y, int left_trigger, int right_trigger);

/* ---- layouts (plans/19-polish.md) ---- */

/* the Saturn pad's buttons, in the order the menu lists them */
enum { PB_UP, PB_DOWN, PB_LEFT, PB_RIGHT, PB_A, PB_B, PB_C, PB_X, PB_Y, PB_Z, PB_L, PB_R, PB_START, PB_COUNT };

/* what can be mapped: the keyboard and the pad of players 1 and 2 (the
 * keyboard is player 1's; player 2 has no keys until some are picked) */
enum { PM_KEYS1, PM_PAD1, PM_KEYS2, PM_PAD2, PM_COUNT };
#define PM_IS_KEYS(src) ((src) == PM_KEYS1 || (src) == PM_KEYS2)
#define PM_PLAYER(src)  ((src) >= PM_KEYS2)          /* 0 or 1 */

#define PM_KEYS  512             /* SDL_SCANCODE_COUNT */
/* pad codes are SDL_GamepadButton numbers (positions), and: */
#define PC_LT    30              /* left trigger past half */
#define PC_RT    31              /* right trigger past half */

typedef struct { int16_t code[PM_COUNT][PB_COUNT]; } PadLayout;   /* a key, a pad code, or -1: none */

#define PB_NAMES { "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "C", "X", "Y", "Z", "L", "R", "START" }
uint16_t pb_bit(int button);                         /* PB_* -> PAD_* */

void padlayout_default(PadLayout *l);

/* Put Saturn button b of src on a key or pad code. */
enum {
    PL_OK,
    PL_SWAPPED,                  /* another button had it: the two swapped */
    PL_APP,                      /* one of the app's own keys: refused */
    PL_TAKEN                     /* another button has it and b has nothing to give: refused */
};
int padlayout_set(PadLayout *l, int src, int b, int code);

int padmap_app_key(int scancode);                    /* Esc, Tab, Backspace, F, V, P, Cmd, Ctrl, Caps Lock */
int padmap_app_pad(int code);                        /* Back, Home, L3, R3, Share */

/* Saturn buttons for what is held: down[scancode], or a bit per pad code */
uint16_t padmap_keys(const PadLayout *l, int src, const int *down);
uint16_t padmap_pad(const PadLayout *l, int src, uint32_t held);

/* A pad code's short name by position ("A", "RB", "LT"; Xbox names). */
const char *padmap_pad_name(int code);

/* Layout files: "keys1.A=29" lines. Load keeps what l has for a source
 * the file leaves out, or whose lines break the rules above. 0 read,
 * 1 no file, -1 cannot read. Text: the length written. */
int padlayout_load(PadLayout *l, const char *path);
int padlayout_text(const PadLayout *l, char *buf, int len);

#endif
