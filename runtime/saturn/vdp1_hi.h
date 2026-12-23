/* Sharper polygons: the VDP1's list drawn again at N times the size.
 * See plans/24-sharp-polygons.md.
 *
 * A host view only. It belongs to one machine, lives outside SaturnState,
 * and nothing in the machine reads it: the normal framebuffer, the
 * drawing time and save states are the same with it on or off.
 *
 * Every dot of a framebuffer has a block of sx x sy finer dots and a
 * "detail" flag. A dot without detail is shown as the normal framebuffer
 * has it. Only distorted sprites, polygons and slanted lines make detail;
 * normal and scaled sprites take it away, so 2D costs nothing.
 *
 * The large drawing runs on other threads from copies of the command
 * memory and of the framebuffer before the list; vdp1_hi_view waits for
 * it.
 */
#ifndef VDP1_HI_H
#define VDP1_HI_H

#include <stddef.h>
#include <stdint.h>
#include "vdp1.h"

#define VDP1_HI_MAX 9

struct SaturnState;
struct Vdp1Ctx;

/* Draw st's polygons at n times the size (1..VDP1_HI_MAX; 0 = off).
 * Returns 0, or -1 without memory (then it is off). */
int  vdp1_hi_set(const struct SaturnState *st, int n);
int  vdp1_hi_size(const struct SaturnState *st);      /* n, 0 = off for st */
/* Forget all detail: the machine's state was replaced (load, rewind). */
void vdp1_hi_clear(const struct SaturnState *st);
extern int vdp1_hi_threads;                           /* 1 = one at a time */

/* ---- called by the VDP1 (vdp1.c, vdp1_draw.c) and the bus ---- */
void vdp1_hi_before(const struct SaturnState *st);               /* a list is about to be drawn */
void vdp1_hi_after(const struct SaturnState *st, uint32_t cmds); /* it was, with this many commands */
void vdp1_hi_erased(const struct SaturnState *st, unsigned buf, uint32_t at, uint32_t dots);
void vdp1_hi_wrote(const struct SaturnState *st, uint32_t off, unsigned bytes);   /* a CPU or DMA write */

/* ---- for the VDP2 (vdp2_render.c) ---- */
typedef struct {
    unsigned n, sx, sy;         /* a dot's block */
    unsigned w, h;              /* the framebuffer's shape when it was drawn */
    int bpp8;
    const uint8_t  *detail;     /* 1 a dot */
    const uint16_t *px;         /* sx * sy values a dot, row by row */
} Vdp1HiView;
/* The large picture of framebuffer buf; 0 if there is no detail in it. */
int vdp1_hi_view(const struct SaturnState *st, unsigned buf, Vdp1HiView *v);

/* The whole picture at the large size, made by vdp2_render beside the
 * normal one; on = 0 when the last picture had no detail (or the state
 * was replaced since), and the normal one says it all. */
typedef struct {
    int on;
    unsigned w, h;
    uint32_t *px;               /* 0x00RRGGBB, row by row */
    size_t room;
} Vdp1HiPicture;
extern Vdp1HiPicture vdp1_hi_picture;
/* Make room for w x h dots; 0, or -1 without memory. */
int vdp1_hi_picture_size(unsigned w, unsigned h);

#endif
