/* Shared by vdp1_draw.c and vdp1_hi.c: the drawing context of one command. */
#ifndef VDP1_CTX_H
#define VDP1_CTX_H

#include <stdint.h>
#include "vdp1.h"

struct Vdp1HiBand;

typedef struct Vdp1Ctx {
    const uint8_t *vram;
    Vdp1State   *v;
    uint8_t     *fb;
    struct Vdp1HiBand *hi;    /* the large drawing (plans/24); NULL: the machine's own */
    int32_t      row0, row1;  /* framebuffer rows drawn, row1 not included */
    unsigned     fbw, fbh;
    int          bpp8;
    uint32_t     work;        /* cycles, without the dots */
    uint64_t     dots;        /* dot costs, before the 16/8-bit factor */
    unsigned     line_cost;   /* each line of the current sprite or polygon */
    /* CMDPMOD */
    int          mon, hss, clip_on, clip_out, mesh, ecd, spd, preclip;
    int32_t      rx1, ry1, rx2, ry2;        /* the window lines are cut to, see span */
    unsigned     cmode, ccalc;
    int          gour;
    uint16_t     g[4];
    /* texture */
    int          textured, flipx, flipy, eos;
    uint32_t     src;
    unsigned     tw, th;
    uint16_t     colr;
} Vdp1Ctx;

/* Run a command list; stops after max commands (0: as the chip does, at
 * the end command or the time limit). Returns the commands read. */
uint32_t vdp1_run_list(Vdp1Ctx *c, uint32_t max, int *ended);

/* Row v of the texture: each dot's colour, what it is, and where a line
 * that starts at either end stops (the second end code). */
enum { VDP1_TX_DOT, VDP1_TX_SKIP };
void vdp1_texture_row(const Vdp1Ctx *c, unsigned v, uint16_t *col, uint8_t *what, int ecd, int32_t *from, int32_t *to);

/* ---- vdp1_hi.c, called while a list is run with hi set ---- */
/* The shape X, Y (four corners A B C D) with colours g is about to be
 * drawn: flat = its dots are whole Saturn dots. */
void vdp1_hi_shape(Vdp1Ctx *c, int flat);
/* ... and has been: draw it at the large size. corners: with the extra
 * dots where a line steps both ways (shapes have them, lines do not). */
void vdp1_hi_quad(Vdp1Ctx *c, const int32_t *X, const int32_t *Y, const uint16_t *g, int corners);
/* The normal drawing is about to change dot i. */
void vdp1_hi_dot(Vdp1Ctx *c, uint32_t i, uint16_t col, uint16_t g);

#endif
