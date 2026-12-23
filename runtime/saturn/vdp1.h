/* VDP1: registers, the two framebuffers, field changes, erase, drawing.
 * See plans/07-vdp1.md.
 *
 * The machine (saturn.c) calls vdp1_field_change once a field, at
 * the H-blank of the last line (just after V-blank OUT), vdp1_write/vdp1_read for the registers at
 * 0x05D00000, and vdp1_event when the drawing time has passed
 * (vdp1_next). A drawing is done the moment it starts (vdp1_draw.c);
 * only its end is delayed by the time it takes.
 */
#ifndef VDP1_H
#define VDP1_H

#include <stdint.h>

#define VDP1_NEVER UINT64_MAX

/* register offsets */
#define VDP1_TVMR 0x00
#define VDP1_FBCR 0x02
#define VDP1_PTMR 0x04
#define VDP1_EWDR 0x06
#define VDP1_EWLR 0x08
#define VDP1_EWRR 0x0A
#define VDP1_ENDR 0x0C
#define VDP1_EDSR 0x10
#define VDP1_LOPR 0x12
#define VDP1_COPR 0x14
#define VDP1_MODR 0x16

#define VDP1_FB_SIZE  0x40000u
#define VDP1_VRAM_MASK 0x7FFFFu

/* drawing time (plans/18-sources.md, Mednafen's approximate model) */
#define VDP1_CYCLES_CMD     16u        /* each command table read */
#define VDP1_CYCLES_DOT     1u         /* each dot visited */
#define VDP1_CYCLES_RMW     6u         /* a dot that reads the framebuffer (MSB on,
                                          shadow, half-transparency) */
#define VDP1_CYCLES_LINE    8u         /* each line of a sprite or polygon */
#define VDP1_CYCLES_PRECLIP 4u         /* ... more with pre-clipping on (PCD 0) */
#define VDP1_CYCLES_SEG     1u         /* each line of a line or polyline command */
#define VDP1_CYCLES_SEG_G   2u         /* ... more with gouraud */
#define VDP1_CYCLES_GOURAUD 4u         /* a gouraud command reads its table */
#define VDP1_CYCLES_CLUT    16u        /* a colour lookup table command loads it */
/* dot costs are 1.1875 (19/16) in 16-bit mode, 1.09375 (35/32) in 8-bit */
#define VDP1_DOT_32THS(bpp8) ((bpp8) ? 35u : 38u)
#define VDP1_MAX_WORK       4000000u   /* a list longer than this (9 fields) never ends */

/* field modes */
enum { VDP1_ONE_CYCLE, VDP1_MANUAL_IDLE, VDP1_MANUAL_ERASE, VDP1_MANUAL_CHANGE };

#define VDP1_ACT_END 1u          /* raise the SCU sprite draw end interrupt */

typedef struct {
    /* written registers */
    uint16_t tvmr, fbcr, ptmr, ewdr, ewlr, ewrr;
    /* read registers (EDSR's CEF also depends on the time, see vdp1_read) */
    uint16_t edsr, lopr, copr;
    uint8_t  draw;           /* framebuffer being drawn; the other is shown */
    uint8_t  field_mode;     /* VDP1_ONE_CYCLE .. VDP1_MANUAL_CHANGE */
    uint8_t  fbcr_new;       /* FBCR written since the last field change */
    uint8_t  ptm;            /* plot trigger (PTMR) */
    uint8_t  vbe;            /* this V-blank erases (VBE as the V-blank began) */
    uint8_t  busy;           /* a drawing is running until 'end' */
    uint16_t vbe_time;       /* how long it may take, in 4 cycles */
    /* registers set by commands (undefined after reset; 0 here) */
    int16_t  sys_x2, sys_y2;
    int16_t  usr_x1, usr_y1, usr_x2, usr_y2;
    int16_t  local_x, local_y;
    uint64_t end;
    uint32_t draws;          /* drawings started */
    uint32_t work;           /* cycles of work of the last drawing */
} Vdp1State;

struct SaturnState;

void     vdp1_reset(Vdp1State *v);

/* Register access (offset within the 32-byte window, even), at time t.
 * vdp1_write returns 1 if the write starts a drawing (PTMR = 1); the
 * caller then calls vdp1_start. */
uint16_t vdp1_read(const Vdp1State *v, uint32_t off, uint64_t t);
int      vdp1_write(Vdp1State *v, uint32_t off, uint16_t val);

/* Start a drawing at time t: draw the whole command list now. */
void     vdp1_start(struct SaturnState *st, uint64_t t);

/* The start of a field (V-blank OUT) at time t. */
/* The first H-blank of the V-blank: VBE is looked at now; the erase has
 * the given number of cycles (until the field change). */
void     vdp1_vblank(struct SaturnState *st, uint32_t cycles);
void     vdp1_field_change(struct SaturnState *st, uint64_t t);

/* The time the running drawing ends, and its end. */
uint64_t vdp1_next(const Vdp1State *v);
unsigned vdp1_event(Vdp1State *v);

/* Erase the shown framebuffer with EWDR over EWLR..EWRR. */
void     vdp1_erase(struct SaturnState *st, uint32_t cycles);   /* cycles: the time there is; 0 = no limit */

/* Framebuffer shape for a TVM value: width, height in dots, 8 bits a dot? */
void     vdp1_fb_shape(unsigned tvm, unsigned *w, unsigned *h, int *bpp8);

/* ---- vdp1_draw.c ---- */

/* Draw the command list into the drawing framebuffer; returns the work
 * in cycles; sets COPR and whether the end command was reached. */
uint32_t vdp1_draw_list(struct SaturnState *st, int *ended);

/* colour maths on RGB555 values (bit 15 kept as the manual says) */
uint16_t vdp1_half(uint16_t c);
uint16_t vdp1_average(uint16_t a, uint16_t b);
uint16_t vdp1_gouraud(uint16_t c, uint16_t g);
/* round(a / b), halves away from zero; b > 0 */
int32_t  vdp1_div_round(int32_t a, int32_t b);

#endif
