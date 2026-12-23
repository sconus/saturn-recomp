/* The large drawing of the VDP1's polygons. See vdp1_hi.h and
 * plans/24-sharp-polygons.md.
 *
 * A list is drawn again from copies: the command memory, the registers
 * and the framebuffer as they were before it. The rows are shared out in
 * bands; every band runs the whole list (vdp1_run_list) with the normal
 * drawing cut to its own rows, which says what each dot held before every
 * command, and draws the large shapes between. So bands never meet, and
 * the result does not depend on how many threads there are.
 *
 * Shapes are drawn as the chip does it, as lines from edge A-D to edge
 * B-C with an extra dot at every corner of a step: folded and crossed
 * shapes come out as on the Saturn, only finer. A Saturn shape includes
 * its edge dots, so its corners are moved out by half a Saturn dot first.
 */
#include "vdp1_hi.h"
#include "vdp1_ctx.h"
#include "saturn.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <dispatch/dispatch.h>
#endif

int vdp1_hi_threads = 8;
Vdp1HiPicture vdp1_hi_picture;

#define DOTS   0x40000u            /* the most dots a framebuffer has (8 bits a dot) */
#define MAX_W  1024u
#define BANDS  24u

typedef struct {
    uint8_t  lo[VDP1_FB_SIZE];     /* the normal picture, as the large one knows it */
    uint8_t  detail[DOTS];
    uint8_t  wrote[DOTS];          /* dots a program wrote itself since */
    int      any_wrote;
    int      any;                  /* some dot may have detail */
    uint16_t *px;
    unsigned w, h, sx, sy;
    int      bpp8;
} HiBuf;

struct Vdp1HiBand {
    HiBuf *b;
    unsigned sx, sy, nn;
    int flat, any, die;
    const uint32_t *col, *row;     /* where column x and row y are: the dot's block + the place in it */
    const uint16_t *dotx;          /* the dot column x is in */
    unsigned row0, row1;
};

typedef struct {
    uint8_t   vram[VDP1_VRAM_MASK + 1u];
    Vdp1State v;
    uint32_t  cmds;
    HiBuf    *b;
    uint32_t  col[MAX_W * VDP1_HI_MAX];
    uint16_t  dotx[MAX_W * VDP1_HI_MAX];
    uint32_t  row[512u * VDP1_HI_MAX];
    unsigned  bands;
    int       any[BANDS];
} Job;

static struct {
    const SaturnState *owner;
    int      n;
    HiBuf   *buf[2];
    Job     *job;
    int      running;
#ifdef __APPLE__
    dispatch_group_t group;
#endif
} H;

static void wait_job(void)
{
    if (!H.running) return;
#ifdef __APPLE__
    dispatch_group_wait(H.group, DISPATCH_TIME_FOREVER);
#endif
    H.running = 0;
    for (unsigned i = 0; i < H.job->bands; i++) if (H.job->any[i]) H.job->b->any = 1;
}

/* ... only if it draws into this buffer: the other one, on the screen
 * meanwhile, is not touched by it */
static void wait_for(const HiBuf *b)
{
    if (H.running && H.job->b == b) wait_job();
}

static void forget(HiBuf *b)
{
    memset(b->detail, 0, sizeof b->detail);
    memset(b->wrote, 0, sizeof b->wrote);
    b->any = b->any_wrote = 0;
}

int vdp1_hi_size(const SaturnState *st) { return st == H.owner ? H.n : 0; }

void vdp1_hi_clear(const SaturnState *st)
{
    if (st != H.owner || !H.n) return;
    wait_job();
    vdp1_hi_picture.on = 0;
    for (int k = 0; k < 2; k++) forget(H.buf[k]);
}

int vdp1_hi_set(const SaturnState *st, int n)
{
    wait_job();
    if (n < 0) n = 0;
    if (n > VDP1_HI_MAX) n = VDP1_HI_MAX;
    for (int k = 0; k < 2; k++) {
        if (H.buf[k]) free(H.buf[k]->px);
        free(H.buf[k]);
        H.buf[k] = NULL;
    }
    free(H.job);
    H.job = NULL;
    H.owner = NULL;
    H.n = 0;
    vdp1_hi_picture.on = 0;
    if (!n) return 0;
#ifdef __APPLE__
    if (!H.group) H.group = dispatch_group_create();
#endif
    H.job = malloc(sizeof *H.job);
    for (int k = 0; k < 2; k++) {
        H.buf[k] = calloc(1, sizeof *H.buf[k]);
        /* the larger of 512 x 256 dots of n x n and 1024 x 256 of (n + 1) / 2 x n, 512 x 512 of n x n */
        if (H.buf[k]) H.buf[k]->px = calloc((size_t)DOTS * (unsigned)n * (unsigned)n, sizeof(uint16_t));
    }
    if (!H.job || !H.buf[0] || !H.buf[1] || !H.buf[0]->px || !H.buf[1]->px) { vdp1_hi_set(st, 0); return -1; }
    H.owner = st;
    H.n = n;
    return 0;
}

/* ---- keeping in step with the normal framebuffer ---- */

void vdp1_hi_erased(const SaturnState *st, unsigned buf, uint32_t at, uint32_t dots)
{
    if (st != H.owner || !H.n) return;
    wait_for(H.buf[buf & 1u]);
    if (at < DOTS) memset(H.buf[buf & 1u]->detail + at, 0, at + dots > DOTS ? DOTS - at : dots);
}

void vdp1_hi_wrote(const SaturnState *st, uint32_t off, unsigned bytes)
{
    if (st != H.owner || !H.n) return;
    HiBuf *b = H.buf[st->vdp1.draw & 1u];
    /* by byte; a running drawing does not look at these */
    for (unsigned i = 0; i < bytes; i++) b->wrote[(off + i) & (VDP1_FB_SIZE - 1u)] = 1;
    b->any_wrote = 1;
}

/* Detail goes where the program wrote, or where the normal dot is not
 * what the large drawing left (the whole state was replaced). */
static void in_step(const SaturnState *st, unsigned buf)
{
    HiBuf *b = H.buf[buf];
    const uint8_t *fb = st->vdp1_fb[buf];
    unsigned shift = b->bpp8 ? 0 : 1;
    if (b->any) {
        for (uint32_t r = 0; r < VDP1_FB_SIZE; r += 512u) {
            if (memcmp(b->lo + r, fb + r, 512u))
                for (uint32_t i = r; i < r + 512u; i++) if (b->lo[i] != fb[i]) b->detail[i >> shift] = 0;
        }
        if (b->any_wrote)
            for (uint32_t i = 0; i < VDP1_FB_SIZE; i++) if (b->wrote[i]) b->detail[i >> shift] = 0;
    }
    if (b->any_wrote) { memset(b->wrote, 0, sizeof b->wrote); b->any_wrote = 0; }
    memcpy(b->lo, fb, VDP1_FB_SIZE);
}

/* ---- dots ---- */

/* a dot gets detail: its block starts as the normal dot */
static void fill(const struct Vdp1HiBand *h, uint32_t i)
{
    HiBuf *b = h->b;
    uint16_t v = b->bpp8 ? b->lo[i] : (uint16_t)((b->lo[2u * i] << 8) | b->lo[2u * i + 1u]);
    uint16_t *p = b->px + (size_t)i * h->nn;
    for (unsigned k = 0; k < h->nn; k++) p[k] = v;
    b->detail[i] = 1;
}

/* the colour maths of plot() (vdp1_draw.c), over whatever the dot holds */
static inline void mix(const Vdp1Ctx *c, uint16_t *p, uint16_t col, uint16_t g)
{
    if (c->bpp8) { *p = (uint8_t)col; return; }
    uint16_t old = *p;
    if (c->mon) { *p = (uint16_t)(old | 0x8000u); return; }
    if (c->gour) col = vdp1_gouraud(col, g);
    switch (c->ccalc) {
    case 1:         if (old & 0x8000u) *p = vdp1_half(old); return;
    case 2: case 6: *p = vdp1_half(col); return;
    case 3: case 7: *p = (old & 0x8000u) ? vdp1_average(col, old) : col; return;
    default:        *p = col; return;
    }
}

void vdp1_hi_shape(Vdp1Ctx *c, int flat) { c->hi->flat = flat; }

void vdp1_hi_dot(Vdp1Ctx *c, uint32_t i, uint16_t col, uint16_t g)
{
    struct Vdp1HiBand *h = c->hi;
    uint8_t *d = h->b->detail + i;
    if (!h->flat) {                             /* the shape itself comes later: keep what was there */
        if (!*d) fill(h, i);
        h->any = 1;
        return;
    }
    if (!*d) return;
    if (!c->bpp8 && (c->mon || c->ccalc == 1 || c->ccalc == 3 || c->ccalc == 7)) {
        uint16_t *p = h->b->px + (size_t)i * h->nn;
        for (unsigned k = 0; k < h->nn; k++) mix(c, p + k, col, g);
    } else {
        *d = 0;
    }
}

/* ---- shapes ---- */

typedef struct { double x, y; } Vec;

/* the direction from b to a, length 1 (0 if they are the same) */
static Vec away(const int32_t *X, const int32_t *Y, int a, int b)
{
    double x = X[a] - X[b], y = Y[a] - Y[b], l = sqrt(x * x + y * y);
    Vec v = { l > 0 ? x / l : 0, l > 0 ? y / l : 0 };
    return v;
}

/* the larger part becomes 1 */
static Vec square(Vec v)
{
    double m = fmax(fabs(v.x), fabs(v.y));
    if (m < 1e-9) { v.x = v.y = 0; return v; }
    v.x /= m; v.y /= m;
    return v;
}

static double longer(const int32_t *X, const int32_t *Y, int a, int b)
{
    return fmax(fabs((double)X[a] - X[b]), fabs((double)Y[a] - Y[b]));
}

static double clamp2(double v) { return v < -2 ? -2 : v > 2 ? 2 : v; }

/* How far each corner goes, in half dots, when the shape grows: both its
 * sides move out by half a dot, counted the way a line counts its dots
 * (across for a steep side, up for a flat one), and the corner is where
 * they meet, but at most a dot away. A shape thinner than a dot also grows to both
 * sides, so it stays a dot wide. */
static void grow(const int32_t *X, const int32_t *Y, Vec *o)
{
    int point = 1;
    const double turn = (double)(X[2] - X[0]) * (Y[3] - Y[1]) - (double)(Y[2] - Y[0]) * (X[3] - X[1]);   /* twice its area */
    for (int k = 0; k < 4; k++) {
        int p = (k + 3) & 3, n = (k + 1) & 3;
        for (int s = 0; s < 2 && X[p] == X[k] && Y[p] == Y[k]; s++) p = (p + 3) & 3;
        for (int s = 0; s < 2 && X[n] == X[k] && Y[n] == Y[k]; s++) n = (n + 1) & 3;
        Vec a = away(X, Y, k, p), b = away(X, Y, n, k);      /* along the side before it, and after */
        double way = turn < 0 ? -1 : 1, cross = a.x * b.y - a.y * b.x;
        Vec na = { a.y * way, -a.x * way }, nb = { b.y * way, -b.x * way };     /* outwards */
        double da = fmax(fabs(na.x), fabs(na.y)), db = fmax(fabs(nb.x), fabs(nb.y));
        if (fabs(cross) > 1e-6) {
            o[k].x = (da * nb.y - db * na.y) / (na.x * nb.y - na.y * nb.x);
            o[k].y = (db * na.x - da * nb.x) / (na.x * nb.y - na.y * nb.x);
        } else if (a.x * b.x + a.y * b.y > 0) {              /* a straight side */
            o[k].x = na.x * da; o[k].y = na.y * da;
        } else o[k] = square(a);                             /* there and back */
        double m = fmax(fabs(o[k].x), fabs(o[k].y));
        if (m > 2) { o[k].x *= 2 / m; o[k].y *= 2 / m; }
        if (X[k] != X[0] || Y[k] != Y[0]) point = 0;
    }
    if (point) {
        static const Vec box[4] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
        memcpy(o, box, sizeof box);
        return;
    }
    double across = fmax(longer(X, Y, 0, 1), longer(X, Y, 3, 2)), down = fmax(longer(X, Y, 0, 3), longer(X, Y, 1, 2));
    double area = fabs(turn) / 2;
    if (area >= fmax(across, down)) return;
    /* thin: the long way, and the two corners on each side of it */
    int wide = across >= down;
    Vec t = wide ? away(X, Y, 1, 0) : away(X, Y, 3, 0);
    if (t.x == 0 && t.y == 0) t = wide ? away(X, Y, 2, 3) : away(X, Y, 2, 1);
    Vec p = { -t.y, t.x };
    p = square(p);
    double side = wide ? p.x * (X[3] - X[0] + X[2] - X[1]) + p.y * (Y[3] - Y[0] + Y[2] - Y[1])
                       : p.x * (X[1] - X[0] + X[2] - X[3]) + p.y * (Y[1] - Y[0] + Y[2] - Y[3]);
    if (side < 0) { p.x = -p.x; p.y = -p.y; }
    for (int k = 0; k < 4; k++) {
        double s = (wide ? k >= 2 : k == 1 || k == 2) ? 1 : -1;
        o[k].x = clamp2(o[k].x + s * p.x);
        o[k].y = clamp2(o[k].y + s * p.y);
    }
}

static int32_t s13(int32_t v) { return ((v & 0x1FFF) ^ 0x1000) - 0x1000; }
static int32_t iabs(int32_t a) { return a < 0 ? -a : a; }
static int32_t imax(int32_t a, int32_t b) { return a > b ? a : b; }
static int32_t imin(int32_t a, int32_t b) { return a < b ? a : b; }

/* Corners are kept to a 256th of a fine dot. part: the dot at step i of
 * n from a to b, halves away from a, as the chip's lines step. */
#define SUB 256
static int32_t part(int32_t a, int32_t b, int32_t i, int32_t n)
{
    if (!n) n = 1;
    const int64_t den = (int64_t)SUB * n, num = (int64_t)a * n + (int64_t)(b - a) * i;
    int64_t t = b >= a ? 2 * num + den : -2 * num + den;         /* rounded down, or its mirror */
    t = t >= 0 ? t / (2 * den) : -((-t + 2 * den - 1) / (2 * den));
    return (int32_t)(b >= a ? t : -t);
}

/* the same for a run of steps: 32.32 steps made a little too long, and a
 * start that takes exact halves away from it */
static int64_t slope(int32_t d, int32_t n)
{
    if (!n) return 0;
    return d >= 0 ? (((int64_t)d << 32) + n - 1) / n : -((((int64_t)-d << 32) + n - 1) / n);
}
static int64_t start(int32_t v, int32_t d) { return v * (1ll << 32) + (1ll << 31) - (d < 0); }

typedef struct {
    int32_t x0, y0, x1, y1;        /* the dots this band may draw */
    int32_t wx1, wy1, wx2, wy2;    /* the chip's window: a line ends where it leaves it */
    int32_t ux1, uy1, ux2, uy2;    /* the user area, to draw outside of */
} Box;

/* cut [*a, *b], the steps of a line, to those with v0 + d * j / n in
 * lo .. hi, one to spare on both sides */
static int cut(int32_t v0, int32_t d, int32_t n, int32_t lo, int32_t hi, int32_t *a, int32_t *b)
{
    if (d < 0) { v0 = -v0; d = -d; int32_t t = lo; lo = -hi; hi = -t; }
    if (v0 > hi + 1 || v0 + d < lo - 1) return 0;
    if (!d) return 1;
    int64_t f = ((int64_t)(lo - v0) * n) / d - n / d - 2, l = ((int64_t)(hi - v0) * n) / d + n / d + 2;
    if (f > *a) *a = (int32_t)f;
    if (l < *b) *b = (int32_t)l;
    return *a <= *b;
}

static inline void dot(Vdp1Ctx *c, const struct Vdp1HiBand *h, const Box *q, int32_t x, int32_t y, uint16_t col, uint16_t g)
{
    if (x < q->x0 || x > q->x1 || y < q->y0 || y > q->y1) return;
    if (c->clip_out && x >= q->ux1 && x <= q->ux2 && y >= q->uy1 && y <= q->uy2) return;
    unsigned dx = h->dotx[x];
    if (c->mesh) {                             /* squares of Saturn dots */
        unsigned dy = h->die ? (unsigned)y * 2u / h->sy : (unsigned)y / h->sy;
        if ((dx ^ dy) & 1u) return;
    }
    uint32_t i = (unsigned)y / h->sy * c->fbw + dx;
    if (!h->b->detail[i]) fill(h, i);
    mix(c, h->b->px + h->row[y] + h->col[x], col, g);
}

/* Steps j0 .. j1 of a level line that only replaces dots: what dot()
 * does, without asking about each one. Most sprites are drawn this way. */
static void level(const Vdp1Ctx *c, const struct Vdp1HiBand *h, const Box *q, int32_t ax, int32_t dir, int32_t y,
                  int32_t j0, int32_t j1, uint64_t du, const uint16_t *tcol, const uint8_t *what)
{
    /* each step is one dot: the steps that are in the band */
    j0 = imax(j0, dir > 0 ? q->x0 - ax : ax - q->x1);
    j1 = imin(j1, dir > 0 ? q->x1 - ax : ax - q->x0);
    const uint8_t *detail = h->b->detail + (size_t)((unsigned)y / h->sy) * c->fbw;
    uint16_t *px = h->b->px + h->row[y];
    const uint16_t mask = c->bpp8 ? 0xFFu : 0xFFFFu, plain = c->colr & mask;
    uint64_t uu = du * (uint32_t)imax(j0, 0);
    for (int32_t j = j0, x = ax + dir * j0; j <= j1; j++, x += dir, uu += du) {
        uint16_t col = plain;
        if (c->textured) {
            unsigned u = (unsigned)(uu >> 32);
            if (what[u] != VDP1_TX_DOT) continue;
            col = tcol[u] & mask;
        }
        unsigned dx = h->dotx[x];
        if (!detail[dx]) fill(h, (uint32_t)((unsigned)y / h->sy * c->fbw + dx));
        px[h->col[x]] = col;
    }
}

static uint16_t shade(const int32_t *g, const int32_t *dg, int64_t j)
{
    unsigned r = (unsigned)((g[0] + dg[0] * j) >> 16), gg = (unsigned)((g[1] + dg[1] * j) >> 16), b = (unsigned)((g[2] + dg[2] * j) >> 16);
    return (uint16_t)(r | gg << 5 | b << 10);
}

void vdp1_hi_quad(Vdp1Ctx *c, const int32_t *X0, const int32_t *Y0, const uint16_t *gr, int corners)
{
    struct Vdp1HiBand *h = c->hi;
    if (h->nn > 1) corners = 1;                /* a line is several lines here */
    const int sx = (int)h->sx, sy = (int)h->sy;
    /* corners in one piece: the chip's sums have 13 bits */
    int32_t X[4], Y[4], x[4], y[4];
    X[0] = s13(X0[0]); Y[0] = s13(Y0[0]);
    X[1] = X[0] + s13(X0[1] - X0[0]); Y[1] = Y[0] + s13(Y0[1] - Y0[0]);
    X[3] = X[0] + s13(X0[3] - X0[0]); Y[3] = Y[0] + s13(Y0[3] - Y0[0]);
    X[2] = X[1] + s13(X0[2] - X0[1]); Y[2] = Y[1] + s13(Y0[2] - Y0[1]);
    Box q;
    q.x0 = c->rx1 * sx; q.x1 = imin(c->rx2, (int32_t)c->fbw - 1) * sx + sx - 1;
    q.x0 = imax(q.x0, 0);
    /* in double interlace two lines share a row */
    const int l = h->die ? 2 : 1;
    q.y0 = imax(c->ry1 * sy / l, (int32_t)h->row0 * sy);
    q.y1 = imin((c->ry2 + 1) * sy / l - 1, (int32_t)h->row1 * sy - 1);
    q.wx1 = c->rx1 * sx; q.wx2 = c->rx2 * sx + sx - 1; q.wy1 = c->ry1 * sy / l; q.wy2 = (c->ry2 + 1) * sy / l - 1;
    q.ux1 = c->v->usr_x1 * sx; q.ux2 = c->v->usr_x2 * sx + sx - 1;
    q.uy1 = c->v->usr_y1 * sy / l; q.uy2 = (c->v->usr_y2 + 1) * sy / l - 1;
    /* the user area also cuts by the system area */
    q.x1 = imin(q.x1, c->v->sys_x2 * sx + sx - 1);
    q.y1 = imin(q.y1, (c->v->sys_y2 + 1) * sy / l - 1);
    if (q.x0 > q.x1 || q.y0 > q.y1) return;
    /* nothing of it in this band? (before the square roots) */
    int32_t ymin = imin(imin(Y[0], Y[1]), imin(Y[2], Y[3])), ymax = imax(imax(Y[0], Y[1]), imax(Y[2], Y[3]));
    if ((ymax + 1) * sy / l < q.y0 || (ymin - 1) * sy / l > q.y1) return;

    Vec o[4];
    grow(X, Y, o);
    const double hx = (sx - 1) / 2.0, hy = fmax(0, (sy - l) / (2.0 * l));
    for (int k = 0; k < 4; k++) {
        x[k] = (int32_t)lround((X[k] * (double)sx + hx + o[k].x * hx) * SUB);
        y[k] = (int32_t)lround((Y[k] * (double)sy / l + hy + o[k].y * hy) * SUB);
    }
    h->any = 1;

    uint16_t tcol[512];
    uint8_t what[512];
    int32_t from = 0, to = 0;
    int64_t tkey = -1;
    const int32_t nl = (SUB - 1 + imax(imax(iabs(x[3] - x[0]), iabs(y[3] - y[0])), imax(iabs(x[2] - x[1]), iabs(y[2] - y[1])))) / SUB;
    const int64_t half = 1 << 15;
    const int simple = !c->mesh && !c->clip_out && !c->gour && (c->bpp8 || (!c->mon && !c->ccalc));
    for (int32_t i = 0; i <= nl; i++) {
        int32_t ax = part(x[0], x[3], i, nl), ay = part(y[0], y[3], i, nl);
        int32_t bx = part(x[1], x[2], i, nl), by = part(y[1], y[2], i, nl);
        if ((ay < q.y0 && by < q.y0) || (ay > q.y1 && by > q.y1) || (ax < q.x0 && bx < q.x0) || (ax > q.x1 && bx > q.x1)) continue;
        const int32_t dx = bx - ax, dy = by - ay, n = imax(iabs(dx), iabs(dy));
        int32_t j0 = 0, j1 = n;
        if (n && (!cut(ax, dx, n, q.x0, q.x1, &j0, &j1) || !cut(ay, dy, n, q.y0, q.y1, &j0, &j1))) continue;
        uint64_t du = 0;
        if (c->textured) {
            unsigned v = (unsigned)(((uint64_t)i * c->th) / ((uint32_t)nl + 1u));
            int shrink = c->hss && ((uint32_t)n + 1u) / (unsigned)sx < c->tw;
            int64_t key = (int64_t)v * 2 + shrink;
            if (key != tkey) {
                tkey = key;
                vdp1_texture_row(c, v, tcol, what, c->ecd || shrink, &from, &to);
                if (shrink)                                     /* every other dot, EOS says which */
                    for (unsigned u = 0; u < c->tw; u++) { unsigned e = (u & ~1u) | (unsigned)c->eos; tcol[u] = tcol[e]; what[u] = what[e]; }
            }
            du = (((uint64_t)c->tw << 32) + (uint32_t)n) / ((uint32_t)n + 1u);      /* rounded up: whole dots come out whole */
            /* where the second end code stops the line, from the end it starts at */
            int rev = c->preclip && ay == by && (ax < q.wx1 || ax > q.wx2);
            if (!rev && to < (int32_t)c->tw) j1 = imin(j1, (int32_t)(((uint64_t)to * ((uint32_t)n + 1u) + c->tw - 1u) / c->tw) - 1);
            if (rev && from > 0) j0 = imax(j0, (int32_t)(((uint64_t)from * ((uint32_t)n + 1u) + c->tw - 1u) / c->tw));
        }
        if (simple && !dy && n) {              /* (its y is in the band: tested above) */
            level(c, h, &q, ax, dx > 0 ? 1 : -1, ay, j0, j1, du, tcol, what);
            continue;
        }
        int32_t gv[3] = { 0, 0, 0 }, dg[3] = { 0, 0, 0 };
        if (c->gour)
            for (int k = 0; k < 3; k++) {
                int s = 5 * k;
                int32_t a = (gr[0] >> s) & 31, b = (gr[1] >> s) & 31, cc = (gr[2] >> s) & 31, d = (gr[3] >> s) & 31;
                int32_t l0 = (a << 16) + (nl ? (int32_t)(((int64_t)(d - a) << 16) * i / nl) : 0);
                int32_t r0 = (b << 16) + (nl ? (int32_t)(((int64_t)(cc - b) << 16) * i / nl) : 0);
                gv[k] = l0 + (int32_t)half;
                dg[k] = n ? (r0 - l0) / n : 0;
            }
        const int64_t fx = slope(dx, n), fy = slope(dy, n);
        int32_t s = j0 > 0 ? j0 - 1 : 0;
        int64_t xx = start(ax, dx) + fx * s, yy = start(ay, dy) + fy * s;
        int32_t ox = (int32_t)(xx >> 32), oy = (int32_t)(yy >> 32);
        uint64_t uu = du * (uint32_t)s;
        for (int32_t j = s; j <= j1; j++, xx += fx, yy += fy, uu += du) {
            int32_t px = (int32_t)(xx >> 32), py = (int32_t)(yy >> 32), qy = oy;
            int corner = corners && px != ox && py != oy;
            if (j > s && (px < q.wx1 || px > q.wx2 || py < q.wy1 || py > q.wy2) &&
                ox >= q.wx1 && ox <= q.wx2 && oy >= q.wy1 && oy <= q.wy2) break;
            ox = px; oy = py;
            if (j < j0) continue;
            uint16_t col = c->colr;
            if (c->textured) {
                unsigned u = (unsigned)(uu >> 32);
                if (what[u] != VDP1_TX_DOT) continue;
                col = tcol[u];
            }
            uint16_t g = c->gour ? shade(gv, dg, j) : 0;
            if (corner) dot(c, h, &q, px, qy, col, g);
            dot(c, h, &q, px, py, col, g);
        }
    }
}

/* ---- a list ---- */

static void draw_band(void *ctx, size_t k)
{
    Job *j = ctx;
    HiBuf *b = j->b;
    struct Vdp1HiBand h;
    memset(&h, 0, sizeof h);
    h.b = b;
    h.sx = b->sx; h.sy = b->sy; h.nn = b->sx * b->sy;
    h.col = j->col; h.row = j->row; h.dotx = j->dotx;
    h.die = (j->v.fbcr >> 3) & 1;
    unsigned per = (b->h + j->bands - 1u) / j->bands;
    h.row0 = (unsigned)k * per;
    h.row1 = h.row0 + per > b->h ? b->h : h.row0 + per;
    if (h.row0 >= h.row1) return;
    Vdp1State v = j->v;                      /* each band follows the clipping commands itself */
    Vdp1Ctx c;
    memset(&c, 0, sizeof c);
    c.vram = j->vram;
    c.v = &v;
    c.fb = b->lo;
    c.hi = &h;
    c.row0 = (int32_t)h.row0; c.row1 = (int32_t)h.row1;
    c.fbw = b->w; c.fbh = b->h; c.bpp8 = b->bpp8;
    int ended;
    vdp1_run_list(&c, j->cmds, &ended);
    j->any[k] = h.any;
}

#ifdef __APPLE__
static void draw_all(void *ctx)
{
    Job *j = ctx;
    dispatch_apply_f(j->bands, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), j, draw_band);
}
#endif

void vdp1_hi_before(const SaturnState *st)
{
    if (st != H.owner || !H.n) return;
    wait_job();
    unsigned buf = st->vdp1.draw & 1u, w, h;
    int bpp8;
    HiBuf *b = H.buf[buf];
    vdp1_fb_shape(st->vdp1.tvmr, &w, &h, &bpp8);
    if (w != b->w || h != b->h || bpp8 != b->bpp8) forget(b);      /* the dots mean something else now */
    b->w = w; b->h = h; b->bpp8 = bpp8;
    b->sx = w == 1024u ? ((unsigned)H.n + 1u) / 2u : (unsigned)H.n;       /* half-width dots */
    b->sy = (unsigned)H.n;
    in_step(st, buf);
    H.job->v = st->vdp1;
}

void vdp1_hi_after(const SaturnState *st, uint32_t cmds)
{
    if (st != H.owner || !H.n || !cmds) return;
    Job *j = H.job;
    HiBuf *b = j->b = H.buf[st->vdp1.draw & 1u];
    memcpy(j->vram, st->vdp1_vram, sizeof j->vram);
    j->cmds = cmds;
    const unsigned nn = b->sx * b->sy;
    for (unsigned x = 0; x < b->w * b->sx; x++) {
        j->dotx[x] = (uint16_t)(x / b->sx);
        j->col[x] = x / b->sx * nn + x % b->sx;
    }
    for (unsigned y = 0; y < b->h * b->sy; y++) j->row[y] = y / b->sy * b->w * nn + y % b->sy * b->sx;
    memset(j->any, 0, sizeof j->any);
#ifdef __APPLE__
    if (vdp1_hi_threads > 1) {
        j->bands = BANDS;
        H.running = 1;
        dispatch_group_async_f(H.group, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), j, draw_all);
        return;
    }
#endif
    j->bands = 1;
    draw_band(j, 0);
    if (j->any[0]) b->any = 1;
}

int vdp1_hi_picture_size(unsigned w, unsigned h)
{
    Vdp1HiPicture *p = &vdp1_hi_picture;
    size_t need = (size_t)w * h * sizeof *p->px;
    if (need > p->room) {
        free(p->px);
        p->px = malloc(need);
        p->room = p->px ? need : 0;
        if (!p->px) return -1;
    }
    p->w = w;
    p->h = h;
    return 0;
}

int vdp1_hi_view(const SaturnState *st, unsigned buf, Vdp1HiView *v)
{
    if (st != H.owner || !H.n) return 0;
    HiBuf *b = H.buf[buf & 1u];
    wait_for(b);
    if (!b->any) return 0;
    in_step(st, buf & 1u);
    v->n = (unsigned)H.n;
    v->sx = b->sx; v->sy = b->sy; v->w = b->w; v->h = b->h; v->bpp8 = b->bpp8;
    v->detail = b->detail;
    v->px = b->px;
    if (!memchr(b->detail, 1, (size_t)b->w * b->h)) { b->any = 0; return 0; }
    return 1;
}
