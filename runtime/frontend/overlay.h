/* Drawing on top of the game picture: messages, the rewind and fast
 * forward signs, the pause menu's boxes (plans/13-gui.md). Plain C on a
 * 32-bit pixel buffer (0x00RRGGBB), no SDL.
 *
 * Coordinates are in "UI dots": the picture is 320 or 352 dots wide (or
 * 640/704 for hi-res, 448+ lines for interlace), and the UI is scaled to
 * match so text has the same size on screen in every mode.
 *
 * The game's dots have 0 in the top byte; everything drawn here has
 * 0xFF there, so the UI can be told from the picture under it
 * (ov_layer: it is shown on top of the filters, plans/19-polish.md).
 */
#ifndef OVERLAY_H
#define OVERLAY_H

#include <stdint.h>

typedef struct {
    uint32_t *px;
    int w, h, pitch;        /* the buffer, in pixels */
    int sx, sy;             /* pixels per UI dot across and down (1 or 2) */
    int uw, uh;             /* size in UI dots */
} Ov;

/* A picture of w x h pixels: the scale it gets (hi-res: 2 across,
 * interlaced: 2 down). */
void ov_init(Ov *o, uint32_t *px, int w, int h, int pitch);

void ov_dim(Ov *o, int keep);            /* darken all: keep/256 of each colour */
void ov_rect(Ov *o, int x, int y, int w, int h, uint32_t c);
void ov_box(Ov *o, int x, int y, int w, int h);   /* a menu panel with a border */
void ov_text(Ov *o, int x, int y, const char *s, uint32_t c);   /* with a shadow */
void ov_text_center(Ov *o, int y, const char *s, uint32_t c);

/* A message box at the bottom (toast): fades with `left` (0..255). */
void ov_toast(Ov *o, const char *s, int left);

/* The FPS box (plans/13b-extras.md): its text for fps frames run in the
 * last second against target (60 or 50), and its colour: white at 90% of
 * the target or more, yellow below, red below 75%. Fast forward adds
 * ">>"; rewinding shows "<< REWIND" (yellow). */
uint32_t ov_fps_text(int fps, int target, int fast, int rewinding, int int_pct, char *buf, int len);
/* Draw it in the top-right corner. */
void ov_fps(Ov *o, const char *text, uint32_t c);

/* The UI alone, 0xAARRGGBB, from a buffer it was drawn in: its own dots,
 * the rest see-through, or darkened as ov_dim(keep) does (keep 256: no
 * dimming). */
void ov_layer(const Ov *o, int keep, uint32_t *out);

/* The colours of the UI */
#define OV_WHITE  0xF4F0FFu
#define OV_GREY   0x9890B0u
#define OV_YELLOW 0xFFD860u
#define OV_GREEN  0x70F080u
#define OV_RED    0xFF7070u
#define OV_BLUE   0x80C8FFu

#endif
