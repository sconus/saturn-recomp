/* VDP1 drawing: the command list, sprites, polygons, lines, colour
 * modes and colour calculation. See vdp1.h and plans/07-vdp1.md, whose
 * "Drawing rules" say which dots a shape covers (the manual gives no
 * algorithm). Register and bit names follow Sega's VDP1 User's Manual.
 */
#include "vdp1.h"
#include "vdp1_ctx.h"
#include "vdp1_hi.h"
#include "saturn.h"
#include <string.h>

/* ---- colour maths ---- */

uint16_t vdp1_half(uint16_t c) { return (uint16_t)((c & 0x8000u) | ((c >> 1) & 0x3DEFu)); }

uint16_t vdp1_average(uint16_t a, uint16_t b)
{
    uint16_t out = (uint16_t)(a & 0x8000u);
    for (int sh = 0; sh < 15; sh += 5)
        out |= (uint16_t)(((((a >> sh) & 31u) + ((b >> sh) & 31u)) >> 1) << sh);
    return out;
}

uint16_t vdp1_gouraud(uint16_t c, uint16_t g)
{
    uint16_t out = (uint16_t)(c & 0x8000u);
    for (int sh = 0; sh < 15; sh += 5) {
        int v = (int)((c >> sh) & 31u) + (int)((g >> sh) & 31u) - 16;
        if (v < 0) v = 0;
        if (v > 31) v = 31;
        out |= (uint16_t)(v << sh);
    }
    return out;
}

int32_t vdp1_div_round(int32_t a, int32_t b)
{
    return a >= 0 ? (2 * a + b) / (2 * b) : -((-2 * a + b) / (2 * b));
}

/* floor(a / 2) */
static int32_t half_down(int32_t a) { return a >= 0 ? a / 2 : -((-a + 1) / 2); }

static int32_t step(int32_t a, int32_t d, int32_t i, int32_t n) { return n ? a + vdp1_div_round(d * i, n) : a; }

static int32_t iabs(int32_t a) { return a < 0 ? -a : a; }
static int32_t imax(int32_t a, int32_t b) { return a > b ? a : b; }

/* Gouraud colours between a and b, channel by channel */
static uint16_t glerp(uint16_t a, uint16_t b, int32_t i, int32_t n)
{
    uint16_t out = 0;
    for (int sh = 0; sh < 15; sh += 5) {
        int32_t x = (a >> sh) & 31, y = (b >> sh) & 31;
        out |= (uint16_t)(step(x, y - x, i, n) << sh);
    }
    return out;
}

/* ---- the drawing context of one command ---- */

typedef Vdp1Ctx Ctx;      /* vdp1_ctx.h */

static uint8_t  V8(const Ctx *c, uint32_t a) { return c->vram[a & VDP1_VRAM_MASK]; }
static uint16_t V16(const Ctx *c, uint32_t a) { return (uint16_t)((V8(c, a) << 8) | V8(c, a + 1)); }

/* Corners are 13-bit signed numbers, and so are their sums and
 * differences; local coordinates and the dot counters have 11 bits
 * (Mednafen; plans/22. The manual only promises -1024..1023). */
static int32_t s13(int32_t v) { return ((v & 0x1FFF) ^ 0x1000) - 0x1000; }
static int32_t s11(int32_t v) { return ((v & 0x7FF) ^ 0x400) - 0x400; }

static void plot(Ctx *c, int32_t x, int32_t y, uint16_t col, uint16_t g)
{
    const Vdp1State *v = c->v;
    /* double interlace (FBCR DIE): coordinates are in the 448/480/512-line
     * picture; only lines whose bit 0 is DIL are drawn, each into
     * framebuffer row y / 2 (Mednafen's PlotPixel; VDP1 manual, FBCR).
     * Clipping and mesh use the full coordinates. */
    int32_t row = y;
    if (v->fbcr & 8u) {
        if ((y & 1) != (int32_t)((v->fbcr >> 2) & 1u)) return;
        row = y >> 1;
    }
    if (x < 0 || y < 0 || x >= (int32_t)c->fbw || row >= (int32_t)c->fbh) return;
    if (row < c->row0 || row >= c->row1) return;
    if (x > v->sys_x2 || y > v->sys_y2) return;
    if (c->clip_on) {
        int inside = x >= v->usr_x1 && x <= v->usr_x2 && y >= v->usr_y1 && y <= v->usr_y2;
        if (inside == c->clip_out) return;
    }
    if (c->mesh && ((x ^ y) & 1)) return;
    uint32_t i = (uint32_t)row * c->fbw + (uint32_t)x;
    if (c->hi) vdp1_hi_dot(c, i, col, g);
    if (c->bpp8) {                          /* only replace at 8 bits a dot */
        c->fb[i] = (uint8_t)col;
        return;
    }
    uint8_t *p = c->fb + 2u * i;
    uint16_t old = (uint16_t)((p[0] << 8) | p[1]), out;
    if (c->mon) {
        c->dots += VDP1_CYCLES_RMW - VDP1_CYCLES_DOT;
        out = (uint16_t)(old | 0x8000u);
    } else {
        if (c->gour) col = vdp1_gouraud(col, g);
        switch (c->ccalc) {
        case 1:                             /* shadow: the framebuffer, if RGB */
            c->dots += VDP1_CYCLES_RMW - VDP1_CYCLES_DOT;
            if (!(old & 0x8000u)) return;
            out = vdp1_half(old);
            break;
        case 2: case 6:                     /* half luminance */
            out = vdp1_half(col);
            break;
        case 3: case 7:                     /* half transparency over RGB */
            c->dots += VDP1_CYCLES_RMW - VDP1_CYCLES_DOT;
            out = (old & 0x8000u) ? vdp1_average(col, old) : col;
            break;
        default:
            out = col;
            break;
        }
    }
    p[0] = (uint8_t)(out >> 8);
    p[1] = (uint8_t)out;
}

static uint32_t texel(const Ctx *c, unsigned u, unsigned v)
{
    if (c->flipx) u = c->tw - 1 - u;
    if (c->flipy) v = c->th - 1 - v;
    uint32_t idx = v * c->tw + u;
    switch (c->cmode) {
    case 0: case 1: {
        uint8_t b = V8(c, c->src + idx / 2);
        return (idx & 1) ? b & 15u : b >> 4;
    }
    case 2: case 3: case 4:
        return V8(c, c->src + idx);
    default:
        return V16(c, c->src + idx * 2);
    }
}

/* End code and transparent dot. With 16 bits a dot the manual writes 7FFF
 * and 0000, but the chip looks at the top two bits only: 01 is an end code
 * and 00 is transparent (Mednafen; plans/23: Sonic X-treme's sprites lie on
 * 0x2800). */
static int is_end(unsigned cmode, uint32_t t) { return cmode <= 1 ? t == 0xFu : cmode <= 4 ? t == 0xFFu : (t & 0xC000u) == 0x4000u; }
static int is_clear(unsigned cmode, uint32_t t) { return cmode <= 4 ? t == 0 : t < 0x4000u; }

static uint16_t texel_color(const Ctx *c, uint32_t t)
{
    switch (c->cmode) {
    case 0:  return (uint16_t)((c->colr & 0xFFF0u) | t);
    case 1:  return V16(c, (uint32_t)c->colr * 8u + t * 2u);
    case 2:  return (uint16_t)((c->colr & 0xFFC0u) | (t & 0x3Fu));
    case 3:  return (uint16_t)((c->colr & 0xFF80u) | (t & 0x7Fu));
    case 4:  return (uint16_t)((c->colr & 0xFF00u) | t);
    default: return (uint16_t)t;
    }
}

static int in_window(const Ctx *c, int32_t x, int32_t y)
{
    return x >= c->rx1 && x <= c->rx2 && y >= c->ry1 && y <= c->ry2;
}

/* The large drawing (plans/24) runs the list once for each band of rows:
 * is nothing between y0 and y1 in this one? Not where 11-bit dot counters
 * would come round to the other side. */
static int no_row(const Ctx *c, int32_t y0, int32_t y1)
{
    int die = (c->v->fbcr >> 3) & 1;
    int32_t lo = c->row0 << die, hi = (c->row1 << die) - 1;
    if (y0 <= -1024 || y0 >= 1024 || y1 <= -1024 || y1 >= 1024) return 0;
    return (y0 < lo && y1 < lo) || (y0 > hi && y1 > hi);
}

/* One line of dots from (x0, y0) to (x1, y1). Textured: reads texture
 * row v. aa: an extra dot where a step moves in both X and Y.
 *
 * The chip does not visit every dot of a line that leaves the picture
 * (Mednafen, VDP1_SetupDrawLine and VDP1_PBODY; plans/22). The window is
 * the system clipping area, or the user area when drawing inside it:
 * - with pre-clipping on, a line wholly to one side of it is skipped, and
 *   a level line that starts outside it is drawn from its other end;
 * - always: a line that was inside the window ends where it leaves it. */
static void span(Ctx *c, int32_t x0, int32_t y0, int32_t x1, int32_t y1, unsigned v,
                 uint16_t g0, uint16_t g1, int aa)
{
    int32_t dx = s13(x1 - x0), dy = s13(y1 - y0);
    int32_t n = imax(iabs(dx), iabs(dy));
    uint32_t k = (uint32_t)n + 1;
    int shrink = c->textured && c->hss && k < c->tw;
    int ecd = c->ecd || shrink;
    int ends = 0;
    int64_t last_u = -1;
    int32_t px = s11(x0), py = s11(y0);
    int rev = 0, entered = 0;
    if (c->hi && no_row(c, y0, y1)) return;
    if (c->preclip) {
        if ((x0 < c->rx1 && x1 < c->rx1) || (x0 > c->rx2 && x1 > c->rx2) ||
            (y0 < c->ry1 && y1 < c->ry1) || (y0 > c->ry2 && y1 > c->ry2)) return;
        rev = y0 == y1 && (x0 < c->rx1 || x0 > c->rx2);
    }
    for (int32_t i = 0; i <= n; i++) {
        int32_t j = rev ? n - i : i;
        int32_t x = s11(step(x0, dx, j, n)), y = s11(step(y0, dy, j, n));
        int32_t ox = px, oy = py;
        px = x; py = y;
        if (in_window(c, x, y)) entered = 1;
        else if (entered) break;
        c->dots += VDP1_CYCLES_DOT;
        uint16_t col = c->colr, g = 0;
        if (c->textured) {
            unsigned u = (unsigned)(((uint64_t)j * c->tw) / k);
            if (shrink) u = (u & ~1u) | (unsigned)c->eos;
            if (u >= c->tw) u = c->tw - 1;
            uint32_t t = texel(c, u, v);
            if (!ecd && is_end(c->cmode, t)) {
                if ((int64_t)u != last_u) ends++;
                last_u = u;
                if (ends >= 2) break;               /* the second end code ends the line */
                continue;                           /* end codes are not drawn */
            }
            last_u = u;
            if (!c->spd && is_clear(c->cmode, t)) continue;        /* transparent */
            col = texel_color(c, t);
        }
        if (c->gour) g = glerp(g0, g1, j, n);
        if (aa && i > 0 && x != ox && y != oy) {
            c->dots += VDP1_CYCLES_DOT;
            plot(c, x, oy, col, g);
        }
        plot(c, x, y, col, g);
    }
}

static int32_t cheb(int32_t ax, int32_t ay, int32_t bx, int32_t by) { return imax(iabs(s13(bx - ax)), iabs(s13(by - ay))); }

/* a quadrangle A B C D, drawn as lines from edge A-D to edge B-C */
static void quad(Ctx *c, const int32_t *x, const int32_t *y)
{
    int32_t nl = imax(cheb(x[0], y[0], x[3], y[3]), cheb(x[1], y[1], x[2], y[2]));
    uint32_t m = (uint32_t)nl + 1;
    if (c->hi) {
        int32_t a = y[0], b = y[0];
        for (int k = 1; k < 4; k++) { if (y[k] < a) a = y[k]; if (y[k] > b) b = y[k]; }
        if (no_row(c, a, b)) return;
    }
    for (int32_t i = 0; i <= nl; i++) {
        int32_t lx = s13(step(x[0], s13(x[3] - x[0]), i, nl)), ly = s13(step(y[0], s13(y[3] - y[0]), i, nl));
        int32_t rx = s13(step(x[1], s13(x[2] - x[1]), i, nl)), ry = s13(step(y[1], s13(y[2] - y[1]), i, nl));
        unsigned v = c->textured ? (unsigned)(((uint64_t)i * c->th) / m) : 0;
        uint16_t gl = 0, gr = 0;
        if (c->gour) { gl = glerp(c->g[0], c->g[3], i, nl); gr = glerp(c->g[1], c->g[2], i, nl); }
        c->work += c->line_cost;
        span(c, lx, ly, rx, ry, v, gl, gr, 1);
    }
}

/* a line command, one dot thick */
static void line(Ctx *c, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t g0, uint16_t g1)
{
    int flat = (x0 == x1 || y0 == y1) && !c->gour;
    if (c->hi) vdp1_hi_shape(c, flat);
    span(c, x0, y0, x1, y1, 0, g0, g1, 0);
    if (c->hi && !flat) {
        const int32_t x[4] = { x0, x1, x1, x0 }, y[4] = { y0, y1, y1, y0 };
        const uint16_t g[4] = { g0, g1, g1, g0 };
        vdp1_hi_quad(c, x, y, g, 0);
    }
}

/* a rectangle with level and upright sides, whichever corner is first */
static int upright(const int32_t *x, const int32_t *y)
{
    return (x[0] == x[3] && x[1] == x[2] && y[0] == y[1] && y[2] == y[3]) ||
           (y[0] == y[3] && y[1] == y[2] && x[0] == x[1] && x[2] == x[3]);
}

/* plans/24: a whole row at once, for the large drawing */
void vdp1_texture_row(const Ctx *c, unsigned v, uint16_t *col, uint8_t *what, int ecd, int32_t *from, int32_t *to)
{
    int ends = 0;
    *from = 0;
    *to = (int32_t)c->tw;
    for (unsigned u = 0; u < c->tw; u++) {
        uint32_t t = texel(c, u, v);
        what[u] = VDP1_TX_DOT;
        if (!ecd && is_end(c->cmode, t)) {
            what[u] = VDP1_TX_SKIP;
            if (++ends == 2) *to = (int32_t)u;
        } else if (!c->spd && is_clear(c->cmode, t)) what[u] = VDP1_TX_SKIP;
        col[u] = texel_color(c, t);
    }
    if (ends >= 2)
        for (int32_t u = (int32_t)c->tw - 1, k = 0; u >= 0; u--)
            if (is_end(c->cmode, texel(c, (unsigned)u, v)) && ++k == 2) { *from = u + 1; break; }
}

/* ---- commands ---- */

static void draw_command(Ctx *c, uint32_t a, uint16_t ctrl)
{
    Vdp1State *v = c->v;
    unsigned comm = ctrl & 15u;
    uint16_t pmod = V16(c, a + 4);
    int32_t X[4], Y[4];
    for (int k = 0; k < 4; k++) { X[k] = s13(V16(c, a + 0x0C + 4u * (unsigned)k)); Y[k] = s13(V16(c, a + 0x0E + 4u * (unsigned)k)); }

    switch (comm) {
    case 8:                                     /* user clipping */
        v->usr_x1 = (int16_t)(V16(c, a + 0x0C) & 0x3FFu); v->usr_y1 = (int16_t)(V16(c, a + 0x0E) & 0x1FFu);
        v->usr_x2 = (int16_t)(V16(c, a + 0x14) & 0x3FFu); v->usr_y2 = (int16_t)(V16(c, a + 0x16) & 0x1FFu);
        return;
    case 9:                                     /* system clipping */
        v->sys_x2 = (int16_t)(V16(c, a + 0x14) & 0x3FFu); v->sys_y2 = (int16_t)(V16(c, a + 0x16) & 0x1FFu);
        return;
    case 10:                                    /* local coordinates */
        v->local_x = (int16_t)s11(X[0]); v->local_y = (int16_t)s11(Y[0]);
        return;
    case 0: case 1: case 2: case 3: case 4: case 5: case 6:
        break;
    default:
        return;                                 /* "setting prohibited" */
    }

    c->mon = (pmod >> 15) & 1;
    c->hss = (pmod >> 12) & 1;
    c->clip_on = (pmod >> 10) & 1;
    c->clip_out = c->clip_on && ((pmod >> 9) & 1);
    c->mesh = (pmod >> 8) & 1;
    c->ecd = (pmod >> 7) & 1;
    c->spd = (pmod >> 6) & 1;
    c->cmode = (pmod >> 3) & 7u;
    c->ccalc = c->bpp8 ? 0 : pmod & 7u;
    c->gour = c->ccalc == 4 || c->ccalc == 6 || c->ccalc == 7;
    c->colr = V16(c, a + 6);
    c->textured = comm <= 3;
    c->flipx = (ctrl >> 4) & 1;
    c->flipy = (ctrl >> 5) & 1;
    c->eos = (v->fbcr >> 4) & 1;
    c->preclip = !((pmod >> 11) & 1);
    c->line_cost = VDP1_CYCLES_LINE + (c->preclip ? VDP1_CYCLES_PRECLIP : 0);
    c->rx1 = c->ry1 = 0; c->rx2 = v->sys_x2; c->ry2 = v->sys_y2;
    if (c->clip_on && !c->clip_out) { c->rx1 = v->usr_x1; c->ry1 = v->usr_y1; c->rx2 = v->usr_x2; c->ry2 = v->usr_y2; }
    if (c->gour) {
        c->work += VDP1_CYCLES_GOURAUD;
        uint32_t ga = (uint32_t)V16(c, a + 0x1C) * 8u;
        for (int k = 0; k < 4; k++) c->g[k] = V16(c, ga + 2u * (unsigned)k);
    }
    if (c->textured) {
        c->src = (uint32_t)V16(c, a + 8) * 8u;
        uint16_t size = V16(c, a + 0x0A);
        c->tw = ((size >> 8) & 0x3Fu) * 8u;
        c->th = size & 0xFFu;
        if (!c->tw || !c->th) return;           /* "setting prohibited" */
        if (c->cmode == 1) c->work += VDP1_CYCLES_CLUT;
    }
    int32_t lx = v->local_x, ly = v->local_y;
    if (c->hi) vdp1_hi_shape(c, 1);

    switch (comm) {
    case 0: {                                   /* normal sprite */
        int32_t x0 = X[0] + lx, y0 = Y[0] + ly, x1 = x0 + (int32_t)c->tw - 1, y1 = y0 + (int32_t)c->th - 1;
        int32_t qx[4] = { x0, x1, x1, x0 }, qy[4] = { y0, y0, y1, y1 };
        quad(c, qx, qy);
        return;
    }
    case 1: {                                   /* scaled sprite */
        unsigned zp = (ctrl >> 8) & 15u;
        int32_t x0, x1, y0, y1;
        if (!zp) {
            x0 = X[0] + lx; y0 = Y[0] + ly; x1 = X[2] + lx; y1 = Y[2] + ly;
        } else {
            int32_t xa = X[0] + lx, ya = Y[0] + ly, wb = X[1], hb = Y[1];
            switch (zp & 3u) {
            case 2:  x0 = xa - half_down(wb); x1 = xa + half_down(wb + 1); break;
            case 3:  x0 = xa - wb; x1 = xa; break;
            default: x0 = xa; x1 = xa + wb; break;
            }
            switch ((zp >> 2) & 3u) {
            case 2:  y0 = ya - half_down(hb); y1 = ya + half_down(hb + 1); break;
            case 3:  y0 = ya - hb; y1 = ya; break;
            default: y0 = ya; y1 = ya + hb; break;
            }
        }
        int32_t qx[4] = { x0, x1, x1, x0 }, qy[4] = { y0, y0, y1, y1 };
        quad(c, qx, qy);
        return;
    }
    case 2: case 3: case 4: {                   /* distorted sprite, polygon */
        for (int k = 0; k < 4; k++) { X[k] += lx; Y[k] += ly; }
        int flat = !c->textured && !c->gour && upright(X, Y);
        if (c->hi) vdp1_hi_shape(c, flat);
        quad(c, X, Y);
        if (c->hi && !flat) vdp1_hi_quad(c, X, Y, c->g, 1);
        return;
    }
    case 5: {                                   /* polyline */
        for (int k = 0; k < 4; k++) { X[k] += lx; Y[k] += ly; }
        for (int k = 0; k < 4; k++) {
            int e = (k + 1) & 3;
            c->work += VDP1_CYCLES_SEG + (c->gour ? VDP1_CYCLES_SEG_G : 0);
            line(c, s13(X[k]), s13(Y[k]), s13(X[e]), s13(Y[e]), c->g[k], c->g[e]);
        }
        return;
    }
    default:                                    /* line */
        c->work += VDP1_CYCLES_SEG + (c->gour ? VDP1_CYCLES_SEG_G : 0);
        line(c, s13(X[0] + lx), s13(Y[0] + ly), s13(X[1] + lx), s13(Y[1] + ly), c->g[0], c->g[1]);
        return;
    }
}

uint32_t vdp1_run_list(Ctx *cp, uint32_t max, int *ended)
{
    Ctx c = *cp;
    *ended = 0;
    uint32_t a = 0, ret = 0, n = 0;
    int in_call = 0;
    const uint64_t f = VDP1_DOT_32THS(c.bpp8);
    while (max ? n < max : c.work + c.dots * f / 32u < VDP1_MAX_WORK) {
        a &= VDP1_VRAM_MASK;
        n++;
        c.v->copr = (uint16_t)(a >> 3);
        c.work += VDP1_CYCLES_CMD;
        uint16_t ctrl = V16(&c, a);
        if (ctrl & 0x8000u) { *ended = 1; break; }       /* drawing end */
        unsigned jp = (ctrl >> 12) & 7u;
        if (!(jp & 4u)) draw_command(&c, a, ctrl);
        uint32_t link = (uint32_t)V16(&c, a + 2) * 8u;
        switch (jp & 3u) {
        case 0: a += 0x20; break;                         /* next */
        case 1: a = link; break;                          /* assign */
        case 2: ret = a + 0x20; in_call = 1; a = link; break;   /* call */
        default:                                          /* return */
            if (in_call) { a = ret; in_call = 0; }
            else a += 0x20;                               /* "prohibited" in the main list */
            break;
        }
    }
    *cp = c;
    return n;
}

uint32_t vdp1_draw_list(SaturnState *st, int *ended)
{
    Ctx c;
    memset(&c, 0, sizeof c);
    c.vram = st->vdp1_vram;
    c.v = &st->vdp1;
    c.fb = st->vdp1_fb[st->vdp1.draw];
    vdp1_fb_shape(st->vdp1.tvmr, &c.fbw, &c.fbh, &c.bpp8);
    c.row1 = (int32_t)c.fbh;
    vdp1_hi_before(st);
    uint32_t n = vdp1_run_list(&c, 0, ended);
    vdp1_hi_after(st, n);
    uint64_t total = c.work + (c.dots * VDP1_DOT_32THS(c.bpp8) + 31u) / 32u;
    return total < VDP1_MAX_WORK ? (uint32_t)total : VDP1_MAX_WORK;
}
