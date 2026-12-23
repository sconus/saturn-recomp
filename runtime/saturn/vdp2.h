/* VDP2: display timing, registers and the picture.
 * See plans/06-vdp2-display.md.
 *
 * Timing. A frame is 263 lines (NTSC) or 313 (PAL). A line is 1708 CPU
 * cycles in the 320/640-dot modes and 1820 in the 352/704-dot modes (427
 * and 455 dots, one dot every 4 cycles). The first 224/240/256 lines
 * (VRESO) are shown; H-blank starts after the shown dots of each line.
 * Mode changes (TVMD) take effect at the start of the next frame.
 *
 * Interlace (LSMD 2 or 3, plans/12-homebrew.md): each frame is one field;
 * the ODD flag (TVSTAT bit 1) flips at every field start, and an odd
 * field is one line shorter (NTSC 262 + 263 = 525 lines, PAL 312 + 313).
 * Not interlaced, ODD stays 1. In double-density interlace (LSMD 3) the
 * V counter is the line number times two plus 1 in an even field (VDP2
 * manual table 2.4), and the picture has both fields' lines: 448, 480
 * or 512.
 *
 * Events, in master CPU cycles, as with the SMPC: vdp2_next gives the
 * time of the next one, vdp2_event handles it and returns what the
 * machine has to do (VDP2_ACT_* bits).
 *
 * Registers are the 512-byte window at 0x05F80000 (stored big-endian in
 * SaturnState.vdp2_regs). TVSTAT, HCNT and VCNT are computed on read.
 */
#ifndef VDP2_H
#define VDP2_H

#include <stdint.h>

#define VDP2_NEVER UINT64_MAX

/* register offsets */
#define VDP2_TVMD   0x000
#define VDP2_EXTEN  0x002
#define VDP2_TVSTAT 0x004
#define VDP2_VRSIZE 0x006
#define VDP2_HCNT   0x008
#define VDP2_VCNT   0x00A

#define VDP2_ACT_VBLANK_IN  1u   /* raise V-blank IN; the frame is finished */
#define VDP2_ACT_VBLANK_OUT 2u   /* raise V-blank OUT */
#define VDP2_ACT_HBLANK_IN  4u   /* raise H-blank IN */
#define VDP2_ACT_VDP1_VBLANK 16u /* the first H-blank of the V-blank: the VDP1's erase starts */
#define VDP2_ACT_VDP1_CHANGE 8u  /* the VDP1's field change (before H-blank IN) */

#define VDP2_NTSC_LINES 263u
#define VDP2_PAL_LINES  313u
#define VDP2_CYCLES_PER_DOT 4u

/* the largest picture: 704 x 512 */
#define VDP2_MAX_W 704
#define VDP2_MAX_H 512

typedef struct {
    uint8_t  pal;            /* 1 = PAL timing (host setting)          */
    uint8_t  hblank;         /* this line is past its shown dots       */
    uint16_t line;           /* current line, 0 = first shown line     */
    uint16_t lines;          /* lines in this frame                    */
    uint16_t shown;          /* shown lines in this frame              */
    uint32_t line_cycles;    /* cycles per line in this frame          */
    uint32_t hbl_at;         /* cycles from line start to H-blank IN   */
    uint64_t line_start;     /* time the current line started          */
    uint64_t next;           /* next event                             */
    uint16_t hcnt, vcnt;     /* latched counters                       */
    uint32_t frames;         /* frames finished (V-blank IN count)     */
    uint8_t  odd;            /* TVSTAT ODD: 1 = odd field (always 1
                                when not interlaced)                   */
    uint8_t  dd;             /* this frame is double-density interlace */
} Vdp2Timing;

/* Power on at time t: TVMD 0 (320 x 224, NTSC unless pal). */
void     vdp2_reset(Vdp2Timing *v, const uint8_t *regs, int pal, uint64_t t);

uint64_t vdp2_next(const Vdp2Timing *v);
unsigned vdp2_event(Vdp2Timing *v, const uint8_t *regs);

/* Register access (offset within the 512-byte window, even). A read can
 * latch the counters (EXTEN), so it takes the timing and the time. */
uint16_t vdp2_read(Vdp2Timing *v, const uint8_t *regs, uint32_t off, uint64_t t);
void     vdp2_write(uint8_t *regs, uint32_t off, uint16_t val);

/* Mode numbers from TVMD */
unsigned vdp2_width(const uint8_t *regs);        /* 320, 352, 640, 704 */
unsigned vdp2_height(const uint8_t *regs, int pal); /* 224, 240, 256    */
/* LSMD = 3: double-density interlace (the picture has twice the lines) */
int      vdp2_double(const uint8_t *regs);

/* ---- the picture (vdp2_render.c) ---- */

typedef struct {
    uint32_t w, h;
    uint32_t px[VDP2_MAX_W * VDP2_MAX_H];   /* 0x00RRGGBB, row by row */
} Vdp2Frame;

struct SaturnState;
/* Draw the picture the registers and memory describe now. */
void vdp2_render(const struct SaturnState *st, Vdp2Frame *f);
/* How many threads draw the lines of a picture (macOS; 1 = one at a
 * time). The picture is the same either way (plans/14). */
extern int vdp2_render_threads;
/* 1: a screen reads only the VRAM banks the program gave it time for
 * (CYCxx, RAMCTL; plans/20). 0, the default: every screen reads
 * everything. Only the picture, never the machine's state. */
extern int vdp2_vram_access;

#endif
