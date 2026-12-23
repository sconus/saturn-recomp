/* Game controllers as Saturn pads: players, Bluetooth, the extra buttons
 * (plans/13-gui.md).
 *
 * SDL3 sees Bluetooth controllers (Xbox, DualShock 4, DualSense, Switch
 * Pro, 8BitDo, ...) through Apple's Game Controller framework and its own
 * HIDAPI drivers, the same as USB ones. Pads take players 1 and 2 in the
 * order they join; a pad that leaves and comes back (a Bluetooth pad
 * that went to sleep) gets its old player if that is still free. Each
 * pad is told its player (the player lights on pads that have them).
 *
 * The buttons a Saturn pad does not have do the rest: Back (Select,
 * Share, View, Minus) or Home opens the pause menu, holding the left
 * stick in (L3) rewinds, holding the right stick in (R3) fast forwards.
 * The Share or Capture button (SDL's misc1: Xbox Series Share, Switch Pro
 * Capture), if the pad has one, saves a picture when tapped and starts or
 * stops a movie when held for a second (plans/16-record-screenshots.md).
 */
#ifndef PADS_H
#define PADS_H

#include <stdint.h>
#include <SDL3/SDL.h>

/* extra buttons (pads_extra) */
#define PX_MENU   0x01u          /* Back or Home */
#define PX_REWIND 0x02u          /* L3 */
#define PX_FAST   0x04u          /* R3 */
#define PX_OK     0x08u          /* south: menu choose */
#define PX_BACK   0x10u          /* east: menu back */
#define PX_SHARE  0x20u          /* Share / Capture (misc1): pictures, movies (plans/16) */

typedef struct {
    SDL_Gamepad *g;
    char name[48];               /* upper case, for messages and the menu */
    char key[96];                /* who it is, to give it its old player back */
} PadSlot;

typedef struct {
    PadSlot slot[2];
    char last_key[2][96];        /* who had each player last */
    char msg[96];                /* set when a pad joins or leaves */
    int  log;                    /* print PAD lines (checks) */
} Pads;

/* SDL hints that let Bluetooth controllers in; before SDL_Init. */
void pads_hints(void);

void pads_added(Pads *p, SDL_JoystickID id);
void pads_removed(Pads *p, SDL_JoystickID id);
void pads_close(Pads *p);
void pads_swap(Pads *p);

uint32_t pads_held(const Pads *p, int player);        /* a bit per pad code (padmap.h): buttons, triggers; the
                                                       * left stick counts as the d-pad */
uint16_t pads_bits(const Pads *p, int player);        /* Saturn buttons, built-in layout (menus, the launcher) */
unsigned pads_extra(const Pads *p, int player);       /* PX_* held */

/* "BLUETOOTH", "USB" or NULL (not known); battery percent or -1 */
const char *pads_link(const Pads *p, int player);
int pads_battery(const Pads *p, int player);

#endif
