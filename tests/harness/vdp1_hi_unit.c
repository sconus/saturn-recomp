/* Tests of the large polygons (plans/24-sharp-polygons.md): the machine is
 * the same with them on, the picture is the Saturn's where it should be
 * and finer where it should be. Prints one PASS or FAIL line per group.
 */
#include "../../runtime/saturn/saturn.h"
#include "../../runtime/saturn/vdp1_hi.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails_in_group;
static char first_fail[512];
#define CHECK(cond, ...) do { if (!(cond)) { if (!fails_in_group++) snprintf(first_fail, sizeof first_fail, __VA_ARGS__); } } while (0)
static void group_start(void) { fails_in_group = 0; first_fail[0] = 0; }
static int group_end(const char *name, const char *desc)
{
    if (fails_in_group) printf("FAIL vdp1-hi/%s: %d problem(s); first: %s\n", name, fails_in_group, first_fail);
    else printf("PASS vdp1-hi/%s: %s\n", name, desc);
    return fails_in_group != 0;
}

static Saturn *S, *T;
static Vdp2Frame F, G;

static uint32_t seed;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static int between(int a, int b) { return a + (int)(rnd() % (unsigned)(b - a + 1)); }

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static uint16_t get16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static void fresh(Saturn *s) { saturn_init(s, 16); s->st.vdp2.next = SH2_NEVER; }

/* ---- building a list ---- */
static Saturn *L;
static uint32_t at;
static void v16(uint32_t a, uint16_t v) { put16(L->st.vdp1_vram + a, v); }
static void begin(Saturn *s) { L = s; at = 0; }
static void cmd(uint16_t ctrl, uint16_t pmod, uint16_t colr, uint16_t src, uint16_t size, const int *xy, int n, uint16_t grda)
{
    memset(L->st.vdp1_vram + at, 0, 32);
    v16(at, ctrl); v16(at + 4, pmod); v16(at + 6, colr); v16(at + 8, src); v16(at + 10, size);
    for (int k = 0; k < n; k++) v16(at + 12 + 2u * (unsigned)k, (uint16_t)xy[k]);
    v16(at + 0x1C, grda);
    at += 32;
}
static void sysclip(int x, int y) { const int c[6] = { 0, 0, 0, 0, x, y }; cmd(9, 0, 0, 0, 0, c, 6, 0); }
static void usrclip(int x1, int y1, int x2, int y2) { const int c[6] = { x1, y1, 0, 0, x2, y2 }; cmd(8, 0, 0, 0, 0, c, 6, 0); }
static void shape(uint16_t pmod, uint16_t colr, const int *xy) { cmd(4, pmod, colr, 0, 0, xy, 8, 0); }
static void rect(uint16_t pmod, uint16_t colr, int x0, int y0, int x1, int y1)
{
    const int q[8] = { x0, y0, x1, y0, x1, y1, x0, y1 };
    shape(pmod, colr, q);
}
static void finish(void) { v16(at, 0x8000); }
static void draw(Saturn *s)
{
    int ended;
    vdp1_draw_list(&s->st, &ended);
}

/* ---- looking at the large picture ---- */
static Vdp1HiView V;
static int look(void) { return vdp1_hi_view(&S->st, S->st.vdp1.draw & 1u, &V); }
static uint16_t lo(unsigned x, unsigned y)
{
    const uint8_t *fb = S->st.vdp1_fb[S->st.vdp1.draw & 1u];
    unsigned i = y * V.w + x;
    return V.bpp8 ? fb[i] : get16(fb + 2u * i);
}
/* finer dot (x, y), whatever its dot's detail flag says */
static uint16_t fine(int x, int y)
{
    unsigned bx = (unsigned)x / V.sx, by = (unsigned)y / V.sy, i = by * V.w + bx;
    return V.detail[i] ? V.px[(size_t)i * V.sx * V.sy + (unsigned)y % V.sy * V.sx + (unsigned)x % V.sx] : lo(bx, by);
}

/* ---- random lists ---- */
enum { GOURAUD = 1, CODES = 2 };
static void random_list(Saturn *s, int n, int how)
{
    begin(s);
    for (unsigned i = 0; i < 0x4000; i += 2) {       /* textures of 16-colour dots and 16-bit ones */
        v16(0x40000 + i, (uint16_t)(rnd() & (how & CODES ? 0xFFFF : 0xEEEE)));
        v16(0x50000 + i, (uint16_t)(0x8000 | rnd()));
    }
    for (unsigned i = 0; i < 64; i += 2) v16(0x60000 + i, (uint16_t)(rnd() & 0x7FFF));
    sysclip(319, 223);
    for (int k = 0; k < n; k++) {
        static const uint16_t maths[] = { 0, 0, 0, 1, 2, 3 };
        uint16_t pmod = maths[rnd() % 6];
        if ((how & GOURAUD) && rnd() % 3 == 0) pmod = (uint16_t)(pmod & 2 ? 6 : 4);
        if (rnd() % 8 == 0) pmod |= 0x100;           /* mesh */
        if (rnd() % 16 == 0) pmod |= 0x8000;         /* MSB on */
        if (rnd() % 4 == 0) pmod |= (uint16_t)(0x400 | (rnd() & 0x200));     /* user clipping */
        if (rnd() % 4 == 0) pmod |= 0x800;           /* no pre-clipping */
        if (rnd() % 8 == 0) pmod |= 0x40;
        if (rnd() % 8 == 0) pmod |= 0x1000;
        if (rnd() % 10 == 0) usrclip(between(0, 150), between(0, 100), between(160, 319), between(110, 223));
        int c = between(0, 6), xy[8], far = rnd() % 6 == 0 ? 700 : 40, ox = between(-20, 320), oy = between(-20, 220);
        for (int i = 0; i < 8; i++) xy[i] = (i & 1 ? oy : ox) + between(-far, far);
        if (rnd() % 8 == 0) { xy[6] = xy[4]; xy[7] = xy[5]; }        /* a triangle */
        uint16_t colr = (uint16_t)(0x8000 | rnd()), src = 0, size = 0;
        if (c <= 3) {
            int rgb = rnd() & 1;
            pmod |= rgb ? 5 << 3 : 0;
            src = (uint16_t)((rgb ? 0x50000 : 0x40000) / 8 + rnd() % 64);
            size = (uint16_t)(between(1, 4) << 8 | between(1, 40));
            if (!rgb) colr &= 0x7FF0;
        }
        cmd((uint16_t)(c | (c <= 3 ? (rnd() & 0x30) : 0)), pmod, colr, src, size, xy, 8, (uint16_t)(0x60000 / 8 + rnd() % 4));
    }
    finish();
    for (unsigned i = 0; i < VDP1_FB_SIZE; i += 2) put16(s->st.vdp1_fb[0] + i, (uint16_t)(i / 2 % 512 * 97 ^ i / 1024 * 31));
}

static void setup_screen(Saturn *s, uint16_t tvmd)
{
    uint8_t *r = s->st.vdp2_regs;
    for (unsigned i = 0; i < 1024; i++) put16(s->st.vdp2_cram + 2 * i, (uint16_t)(i * 23 & 0x7FFF));
    put16(s->st.vdp2_vram + 0x10000, 0x3DEF);
    put16(r + 0x0AE, 0x8000);
    put16(r, tvmd);
    put16(r + 0x0E0, 0x0723);                        /* sprite type 3, RGB dots too, condition 0 */
    put16(r + 0x0E2, 0x0120);                        /* shadows */
    for (unsigned k = 0; k < 8; k += 2) { put16(r + 0x0F0 + k, 0x0607); put16(r + 0x100 + k, (uint16_t)(0x0810 + k)); }
    put16(r + 0x0EC, 0x0040);
}

/* ---- 1. the machine is the same ---- */
static int test_machine(void)
{
    group_start();
    static const int sizes[] = { 1, 3, 4, 9 };
    for (unsigned i = 0; i < 4; i++)
        for (int tvm = 0; tvm < 2; tvm++) {
            for (int on = 0; on < 2; on++) {
                Saturn *s = on ? S : T;
                fresh(s);
                if (on) vdp1_hi_set(&s->st, sizes[i]);
                seed = 100 + i;
                setup_screen(s, tvm ? 0x8002 : 0x8000);
                s->st.vdp1.tvmr = (uint16_t)tvm;
                for (int list = 0; list < 3; list++) {
                    random_list(s, 60, GOURAUD | CODES);
                    vdp1_start(&s->st, 1000);
                    vdp1_field_change(&s->st, 2000000);
                    vdp2_render(&s->st, on ? &F : &G);
                }
            }
            CHECK(!memcmp(&S->st, &T->st, sizeof S->st), "%dx, TVM %d: the machine's state is not the same", sizes[i], tvm);
            CHECK(F.w == G.w && F.h == G.h && !memcmp(F.px, G.px, F.w * F.h * 4), "%dx, TVM %d: the normal picture is not the same", sizes[i], tvm);
        }
    return group_end("machine", "state, drawing time and the normal picture are the same with the large polygons on (1x, 3x, 4x, 9x)");
}

/* ---- 2. at 1x the large drawing is the chip's ---- */
static int test_one(void)
{
    group_start();
    unsigned seen = 0;
    for (int tvm = 0; tvm < 2; tvm++)
        for (unsigned k = 0; k < 40; k++) {
            fresh(S);
            vdp1_hi_set(&S->st, 1);
            seed = 7000 + k;
            setup_screen(S, tvm ? 0x8002 : 0x8000);
            S->st.vdp1.tvmr = (uint16_t)tvm;
            random_list(S, 40, 0);
            draw(S);
            CHECK(look(), "list %u: no detail at all", k);
            for (unsigned i = 0; i < V.w * V.h; i++)
                if (V.detail[i]) {
                    seen++;
                    CHECK(V.px[i] == lo(i % V.w, i / V.w), "TVM %d, list %u: dot %u,%u is %04x, the chip's %04x", tvm, k, i % V.w, i / V.w, V.px[i], lo(i % V.w, i / V.w));
                }
            /* and through the layers */
            S->st.vdp1.draw ^= 1u;
            vdp2_render(&S->st, &F);
            const Vdp1HiPicture *p = &vdp1_hi_picture;
            CHECK(p->on && p->w == F.w && p->h == F.h && !memcmp(p->px, F.px, F.w * F.h * 4), "TVM %d, list %u: the picture at 1x is not the normal one", tvm, k);
        }
    CHECK(seen > 100000, "only %u dots compared", seen);
    return group_end("one", "at 1x every dot of 80 random lists is the chip's, and the picture is the normal one");
}

/* ---- 3. 2D stays as it is ---- */
static int test_flat(void)
{
    group_start();
    for (int n = 2; n <= 4; n++) {
        fresh(S);
        vdp1_hi_set(&S->st, n);
        seed = 5;
        random_list(S, 0, 0);
        memset(S->st.vdp1_fb, 0, sizeof S->st.vdp1_fb);
        begin(S);
        sysclip(319, 223);
        const int a[2] = { 20, 30 }, z[6] = { 60, 40, 0, 0, 141, 99 };
        cmd(0, 5 << 3, 0, 0x50000 / 8, 0x0210, a, 2, 0);
        cmd(1, 5 << 3, 0, 0x50000 / 8, 0x0210, z, 6, 0);
        rect(0, 0x801F, 200, 10, 250, 60);
        rect(3, 0x83E0, 220, 30, 280, 90);
        finish();
        draw(S);
        CHECK(!look(), "%dx: sprites and upright rectangles made detail", n);
        memset(S->st.vdp1_fb, 0, sizeof S->st.vdp1_fb);
        /* over a slanted shape: its detail goes where a sprite covers it,
         * and a half-transparent rectangle keeps it */
        begin(S);
        sysclip(319, 223);
        const int d[8] = { 30, 10, 290, 60, 270, 200, 10, 150 };
        shape(0, 0x801F, d);
        rect(0, 0x83E0, 0, 0, 160, 223);
        rect(3, 0xFC00, 161, 0, 319, 223);
        finish();
        draw(S);
        CHECK(look(), "%dx: no detail", n);
        int mixed = 0;
        for (int y = 0; y < 224; y++)
            for (int x = 0; x < 320; x++) {
                int det = V.detail[y * 512 + x];
                if (x <= 160) CHECK(!det, "%dx: detail at %d,%d under a rectangle", n, x, y);
                else if (det)
                    for (int b = 0; b < n; b++)
                        for (int c = 0; c < n; c++) {
                            uint16_t v = fine(x * n + c, y * n + b);
                            if (v != fine(x * n, y * n)) mixed = 1;
                            CHECK(v == lo(319, 0) || v == 0xBC0F || V.px == NULL, "%dx: %d,%d is %04x through the half-transparent rectangle", n, x, y, v);
                        }
            }
        CHECK(mixed, "%dx: the edge under a half-transparent rectangle has no detail left", n);
        /* a sprite drawn as a distorted one, not stretched: the same dots */
        fresh(S);
        seed = 5;
        random_list(S, 0, 0);
        memset(S->st.vdp1_fb, 0, sizeof S->st.vdp1_fb);
        begin(S);
        sysclip(319, 223);
        const int q[8] = { 20, 30, 35, 30, 35, 45, 20, 45 };
        cmd(2, 5 << 3 | 0xC0, 0, 0x50000 / 8, 0x0210, q, 8, 0);
        finish();
        draw(S);
        look();
        for (int y = 30 * n; y < 46 * n; y++)
            for (int x = 20 * n; x < 36 * n; x++)
                CHECK(fine(x, y) == lo((unsigned)(x / n), (unsigned)(y / n)), "%dx: the unstretched distorted sprite differs at %d,%d", n, x, y);
        CHECK(fine(20 * n - 1, 30 * n) == lo(19, 30) && fine(36 * n, 30 * n) == lo(36, 30) && fine(20 * n, 46 * n) == lo(20, 46), "%dx: it is too large", n);
    }
    return group_end("flat", "sprites and upright rectangles stay in whole Saturn dots, cover detail, or tint it when half-transparent (2x, 3x, 4x)");
}

/* ---- 4. finer edges: compared with the shape itself ---- */
/* the distance from (x, y) to the convex shape p (clockwise on screen): negative inside */
static double outside(const double *p, double x, double y)
{
    double far = -1e9;
    for (int k = 0; k < 4; k++) {
        double ax = p[2 * k], ay = p[2 * k + 1], bx = p[(2 * k + 2) & 7], by = p[(2 * k + 3) & 7], l = hypot(bx - ax, by - ay);
        if (l < 1e-9) continue;
        double d = ((by - ay) * (x - ax) - (bx - ax) * (y - ay)) / l;
        if (d > far) far = d;
    }
    return far;
}

static int test_edges(void)
{
    group_start();
    for (int n = 2; n <= 4; n++) {
        seed = 77;
        double worst = 0, worst_lo = 0;
        for (int k = 0; k < 60; k++) {
            /* a convex shape: four points around a centre */
            int xy[8], cx = between(100, 200), cy = between(80, 140);
            double p[8], turn = between(0, 89) * 3.14159265 / 180;
            for (int i = 0; i < 4; i++) {
                double a = turn + (i * 90 + between(-20, 20)) * 3.14159265 / 180, r = between(40, 75);
                xy[2 * i] = cx + (int)lround(r * cos(a)); xy[2 * i + 1] = cy + (int)lround(r * sin(a));
                p[2 * i] = xy[2 * i] + 0.5; p[2 * i + 1] = xy[2 * i + 1] + 0.5;
            }
            fresh(S);
            vdp1_hi_set(&S->st, n);
            begin(S);
            sysclip(319, 223);
            shape(0, 0x801F, xy);
            finish();
            draw(S);
            CHECK(look(), "no detail");
            for (int y = 0; y < 224 * n; y++)
                for (int x = 0; x < 320 * n; x++) {
                    int on = fine(x, y) == 0x801F;
                    double d = outside(p, (x + 0.5) / n, (y + 0.5) / n);
                    /* all of the shape between the corner dots' middles, nothing more than a dot outside */
                    CHECK(on || d > -0.01, "%dx, shape %d: a hole at %d,%d (%.2f dots inside)", n, k, x, y, -d);
                    CHECK(!on || d < 1.01, "%dx, shape %d: %d,%d is %.2f dots outside", n, k, x, y, d);
                    if (on && d > worst) worst = d;
                    if (lo((unsigned)(x / n), (unsigned)(y / n)) == 0x801F && d > worst_lo) worst_lo = d;
                }
        }
        CHECK(worst < worst_lo - 0.2, "%dx: the edges reach %.2f dots out, the Saturn's %.2f: not sharper", n, worst, worst_lo);
    }
    /* thin shapes and lines stay a Saturn dot thick, whatever their direction */
    for (int n = 2; n <= 4; n++)
        for (int k = 0; k < 40; k++) {
            seed = 900 + (uint32_t)k;
            int x0 = between(20, 300), y0 = between(20, 200), x1 = between(20, 300), y1 = between(20, 200);
            if (abs(x1 - x0) + abs(y1 - y0) < 30) continue;
            for (int as = 0; as < 3; as++) {
                fresh(S);
                vdp1_hi_set(&S->st, n);
                begin(S);
                sysclip(319, 223);
                const int l[4] = { x0, y0, x1, y1 }, a[8] = { x0, y0, x1, y1, x1, y1, x0, y0 }, b[8] = { x0, y0, x0, y0, x1, y1, x1, y1 };
                if (as == 0) cmd(6, 0, 0x801F, 0, 0, l, 4, 0);
                else shape(0, 0x801F, as == 1 ? a : b);
                finish();
                draw(S);
                look();
                int count = 0;
                for (int y = 0; y < 224 * n; y++) for (int x = 0; x < 320 * n; x++) count += fine(x, y) == 0x801F;
                double len = hypot(x1 - x0, y1 - y0) + 1, thick = count / (len * n * n);
                CHECK(thick > 0.7 && thick < 1.8, "%dx: line %d (as %d) is %.2f dots thick", n, k, as, thick);
            }
        }
    return group_end("edges", "60 slanted shapes have no holes, reach less than a dot out and less than the Saturn's do; lines and flat shapes stay a dot thick (2x, 3x, 4x)");
}

/* ---- 5. neighbours meet ---- */
static int test_seams(void)
{
    group_start();
    for (int n = 2; n <= 4; n++)
        for (int k = 0; k < 120; k++) {
            seed = 3000 + (uint32_t)k;
            fresh(S);
            vdp1_hi_set(&S->st, n);
            begin(S);
            sysclip(319, 223);
            /* a 3 x 3 net of shapes with shaken corners, some folded to triangles */
            int gx[16], gy[16];
            for (int i = 0; i < 16; i++) { gx[i] = 40 + i % 4 * 60 + between(-20, 20); gy[i] = 30 + i / 4 * 50 + between(-16, 16); }
            for (int i = 0; i < 9; i++) {
                int a = i / 3 * 4 + i % 3, c[4] = { a, a + 1, a + 5, a + 4 }, r = between(0, 3), xy[8];
                int split = rnd() & 1;
                for (int t = 0; t <= split; t++) {
                    /* as two triangles: corners 0 1 2 2 and 0 2 3 3 */
                    static const int tri[2][4] = { { 0, 1, 2, 2 }, { 0, 2, 3, 3 } };
                    for (int j = 0; j < 4; j++) {
                        int at_ = split ? c[tri[t][(j + r) & 3]] : c[(j + r) & 3];
                        xy[2 * j] = gx[at_]; xy[2 * j + 1] = gy[at_];
                    }
                    shape(0, (uint16_t)(0x8001 + i), xy);
                }
            }
            finish();
            draw(S);
            CHECK(look(), "no detail");
            /* inside the net's smallest outline nothing is empty */
            for (int y = 47 * n; y < 163 * n; y++)
                for (int x = 62 * n; x < 198 * n; x++)
                    CHECK(fine(x, y) & 0x8000, "%dx, net %d: a gap at %d,%d", n, k, x, y);
        }
    return group_end("seams", "360 nets of nine shapes and triangles have no gap between neighbours (2x, 3x, 4x)");
}

/* ---- 6. effects ---- */
static void one_shape(int n, uint16_t pmod, uint16_t under, uint16_t grda)
{
    fresh(S);
    vdp1_hi_set(&S->st, n);
    for (unsigned i = 0; i < VDP1_FB_SIZE; i += 2) put16(S->st.vdp1_fb[0] + i, under);
    begin(S);
    /* gouraud table: dark, dark, light, light */
    v16(0x60000, 0x0000); v16(0x60002, 0x0000); v16(0x60004, 0x7FFF); v16(0x60006, 0x7FFF);
    sysclip(319, 223);
    usrclip(60, 50, 120, 90);
    const int q[8] = { 20, 10, 200, 20, 190, 180, 30, 170 };
    cmd(4, pmod, 0xC210, 0, 0, q, 8, grda);
    finish();
    draw(S);
    look();
}

static int test_effects(void)
{
    group_start();
    const int n = 3;
    const uint16_t c = 0xC210;
    one_shape(n, 0x100, 0, 0);                          /* mesh */
    for (int y = 40 * n; y < 44 * n; y++)
        for (int x = 60 * n; x < 64 * n; x++)
            CHECK(fine(x, y) == (((x / n) ^ (y / n)) & 1 ? 0 : c), "mesh: %d,%d is %04x", x, y, fine(x, y));
    one_shape(n, 1, 0xFFFF, 0);                         /* shadow */
    CHECK(fine(300, 300) == vdp1_half(0xFFFF) && fine(1, 1) == 0xFFFF, "shadow: %04x", fine(300, 300));
    one_shape(n, 1, 0x7FFF, 0);
    CHECK(fine(300, 300) == 0x7FFF, "shadow over a palette dot: %04x", fine(300, 300));
    one_shape(n, 2, 0, 0);
    CHECK(fine(300, 300) == vdp1_half(c), "half brightness: %04x", fine(300, 300));
    one_shape(n, 0x8000, 0x1234, 0);
    CHECK(fine(300, 300) == 0x9234, "MSB on: %04x", fine(300, 300));
    one_shape(n, 3, 0x7FFF, 0);
    CHECK(fine(300, 300) == c, "half-transparent over a palette dot: %04x", fine(300, 300));
    one_shape(n, 0x400, 0, 0);                          /* inside the user area */
    CHECK(fine(60 * n, 50 * n) == c && fine(121 * n - 1, 91 * n - 1) == c, "user area: its corners are empty");
    CHECK(fine(60 * n - 1, 60 * n) == 0 && fine(121 * n, 60 * n) == 0 && fine(70 * n, 50 * n - 1) == 0 && fine(70 * n, 91 * n) == 0, "user area: drawn outside");
    one_shape(n, 0x600, 0, 0);                          /* outside it */
    CHECK(fine(60 * n, 50 * n) == 0 && fine(121 * n - 1, 91 * n - 1) == 0, "outside the user area: drawn inside");
    CHECK(fine(60 * n - 1, 60 * n) == c && fine(121 * n, 60 * n) == c && fine(70 * n, 50 * n - 1) == c && fine(70 * n, 91 * n) == c, "outside the user area: not up to it");
    one_shape(n, 4, 0, 0x60000 / 8);                    /* gouraud: from 16 lower to 15 higher, in finer steps */
    int last = -1, steps = 0;
    for (int y = 20 * n; y < 170 * n; y++) {
        int v = fine(110 * n, y) & 31;
        CHECK(v >= last, "gouraud: %d after %d at row %d", v, last, y);
        steps += v != last;
        last = v;
    }
    CHECK(steps >= 28 && (fine(110 * n, 20 * n) & 31) <= 2 && last >= 29, "gouraud: %d steps up to %d", steps, last);
    /* half-transparent: a blend over the whole shape (the extra dots of slanted lines blend twice, as on the chip) */
    one_shape(n, 3, 0xFFFF, 0);
    CHECK(fine(300, 300) == vdp1_average(c, 0xFFFF) || fine(300, 300) == vdp1_average(c, vdp1_average(c, 0xFFFF)), "half-transparent: %04x", fine(300, 300));
    /* end codes and transparent dots of a texture */
    fresh(S);
    vdp1_hi_set(&S->st, n);
    begin(S);
    for (int i = 0; i < 8; i++) v16(0x50000 + 2u * (unsigned)i, (uint16_t[]){ 0x8001, 0, 0x8003, 0x7FFF, 0x8005, 0x7FFF, 0x8007, 0x8008 }[i]);
    sysclip(319, 223);
    const int q[8] = { 10, 10, 89, 10, 89, 20, 10, 20 }, r[8] = { 10, 50, 89, 50, 89, 60, 10, 60 };
    cmd(2, 5 << 3, 0, 0x50000 / 8, 0x0101, q, 8, 0);
    cmd(2, 5 << 3 | 0x10, 0, 0x50000 / 8, 0x0101, r, 8, 0);      /* flipped sideways */
    v16(at - 32, 0x12); v16(at - 32 + 4, 5 << 3);
    finish();
    draw(S);
    look();
    static const uint16_t want[8] = { 0x8001, 0, 0x8003, 0, 0x8005, 0, 0, 0 }, back[8] = { 0x8008, 0x8007, 0, 0x8005, 0, 0, 0, 0 };
    for (int i = 0; i < 8; i++)
        for (int x = 0; x < 10 * n; x++) {
            CHECK(fine((10 + 10 * i) * n + x, 15 * n + 1) == want[i], "end codes: texture dot %d is %04x, want %04x", i, fine((10 + 10 * i) * n + x, 15 * n + 1), want[i]);
            CHECK(fine((10 + 10 * i) * n + x, 55 * n + 1) == back[i], "end codes, flipped: texture dot %d is %04x, want %04x", i, fine((10 + 10 * i) * n + x, 55 * n + 1), back[i]);
        }
    return group_end("effects", "mesh, shadow, half brightness, half-transparency, MSB on, both user areas, gouraud, end codes at 3x");
}

/* ---- 7. in step with the normal picture ---- */
static const int SLANT[8] = { 20, 10, 200, 40, 180, 200, 30, 170 };
static void slanted(int n)
{
    fresh(S);
    vdp1_hi_set(&S->st, n);
    begin(S);
    sysclip(319, 223);
    shape(0, 0x801F, SLANT);
    finish();
    draw(S);
}
/* a dot on the edge whose block is part shape, part empty, and whose normal dot is empty */
static int find_edge(int *ex, int *ey, int want_lo)
{
    for (int y = 0; y < 224; y++)
        for (int x = 0; x < 320; x++) {
            if (!V.detail[y * 512 + x] || (lo((unsigned)x, (unsigned)y) != 0) != want_lo) continue;
            int on = 0;
            for (int k = 0; k < (int)(V.sx * V.sy); k++) on += V.px[(size_t)(y * 512 + x) * V.sx * V.sy + (unsigned)k] != 0;
            if (on && on < (int)(V.sx * V.sy)) { *ex = x; *ey = y; return 1; }
        }
    return 0;
}

static int test_step(void)
{
    group_start();
    int x = 0, y = 0;
    const SH2Bus *b = &S->d.ext;
    for (int how = 0; how < 3; how++) {
        /* a write of the value the dot has already takes its detail away too */
        slanted(3);
        CHECK(look() && find_edge(&x, &y, 0), "no edge dot");
        uint32_t a = 0x25C80000u + (uint32_t)(y * 512 + x) * 2u;
        b = &S->d.ext;
        if (how == 0) b->wr8(b->ctx, a, 0);
        else if (how == 1) b->wr16(b->ctx, a, 0);
        else b->wr32(b->ctx, a & ~3u, 0);
        look();
        CHECK(!V.detail[y * 512 + x], "a %d-bit write left old detail at %d,%d", 8 << how, x, y);
        CHECK(look(), "a write took all detail away");
    }
    /* the origin and the clipping a list leaves behind are for the next
     * list: the first draws at 0,0, the second 100,20 further */
    fresh(S);
    vdp1_hi_set(&S->st, 3);
    begin(S);
    sysclip(319, 223);
    finish();
    draw(S);
    const int small[8] = { 20, 20, 60, 28, 52, 60, 16, 50 }, org[2] = { 100, 20 };
    for (int list = 0; list < 2; list++) {
        begin(S);
        shape(0, list ? 0x83E0 : 0x801F, small);
        cmd(10, 0, 0, 0, 0, org, 2, 0);
        finish();
        draw(S);
        look();
        CHECK(fine(40 * 3, 40 * 3) == 0x801F && fine(140 * 3, 60 * 3) == (list ? 0x83E0 : 0), "list %d is drawn with the origin set after it", list);
        CHECK(V.detail[40 * 512 + 40] && V.detail[60 * 512 + 140] == list, "list %d: no detail where it draws", list);
    }
    /* written before a second list: the list starts from it */
    slanted(3);
    look(); find_edge(&x, &y, 0);
    b = &S->d.ext;
    b->wr16(b->ctx, 0x25C80000u + (uint32_t)(y * 512 + x) * 2u, 0xFC00);
    begin(S);
    sysclip(319, 223);
    const int tiny[8] = { 300, 200, 310, 205, 305, 215, 300, 210 };
    shape(0, 0x83E0, tiny);
    finish();
    draw(S);
    look();
    CHECK(fine(x * 3 + 1, y * 3 + 1) == 0xFC00 && !V.detail[y * 512 + x], "a write between two lists is lost (%04x)", fine(x * 3 + 1, y * 3 + 1));
    CHECK(fine(100 * 3, 100 * 3) == 0x801F && fine(305 * 3, 208 * 3) == 0x83E0, "a second list does not add to the first");

    /* the erase: the part it covers is empty, the rest keeps its detail */
    slanted(3);
    look();
    S->st.vdp1.draw ^= 1u;
    S->st.vdp1.ewdr = 0;
    S->st.vdp1.ewlr = 0;
    S->st.vdp1.ewrr = (uint16_t)(40 << 9 | 99);                   /* 320 dots, rows 0 to 99 */
    vdp1_erase(&S->st, 0);
    S->st.vdp1.draw ^= 1u;
    CHECK(look(), "the erase took all detail away");
    unsigned top = 0, rest = 0;
    for (unsigned i = 0; i < 512u * 224u; i++) { if (i < 512u * 100u) top += V.detail[i]; else rest += V.detail[i]; }
    CHECK(top == 0 && rest > 5000, "after erasing rows 0-99: %u dots with detail in them, %u below", top, rest);
    /* ... cut short by time: 8 cycles a line and 40 x 8 for its 320 dots */
    slanted(3);
    look();
    S->st.vdp1.draw ^= 1u;
    S->st.vdp1.ewrr = (uint16_t)(40 << 9 | 223);
    vdp1_erase(&S->st, 100 * (8 + 320));
    S->st.vdp1.draw ^= 1u;
    look();
    top = rest = 0;
    for (unsigned i = 0; i < 512u * 224u; i++) { if (i < 512u * 99u) top += V.detail[i]; else if (i >= 512u * 101u) rest += V.detail[i]; }
    CHECK(top == 0 && rest > 5000, "an erase cut short after 100 rows: %u dots with detail above, %u below", top, rest);

    /* the field change swaps both */
    slanted(3);
    S->st.vdp1.field_mode = VDP1_ONE_CYCLE;
    S->st.vdp1.ewrr = (uint16_t)(40 << 9 | 223);
    setup_screen(S, 0x8000);
    vdp1_field_change(&S->st, 1000);
    vdp2_render(&S->st, &F);
    CHECK(vdp1_hi_picture.on && vdp1_hi_picture.w == 960 && vdp1_hi_picture.h == 672, "nothing shown after the field change");
    vdp1_field_change(&S->st, 2000);                            /* erases it, shows the empty one */
    vdp2_render(&S->st, &F);
    CHECK(!vdp1_hi_picture.on, "an empty framebuffer has detail");
    vdp1_field_change(&S->st, 3000);
    vdp2_render(&S->st, &F);
    CHECK(!vdp1_hi_picture.on, "an erased framebuffer has detail");
    /* a new state: nothing of the old picture */
    slanted(3);
    look();
    vdp1_hi_clear(&S->st);
    CHECK(!look(), "detail after the state was replaced");
    /* off, and another machine */
    slanted(3);
    CHECK(vdp1_hi_size(&T->st) == 0 && !vdp1_hi_view(&T->st, 0, &V), "another machine has it");
    vdp1_hi_set(&S->st, 0);
    CHECK(!vdp1_hi_view(&S->st, 0, &V) && vdp1_hi_size(&S->st) == 0, "off is not off");
    return group_end("step", "CPU writes, erases (also cut short), the field change, a loaded state and switching off leave no old detail");
}

/* ---- 8. threads ---- */
static int test_threads(void)
{
    group_start();
    const size_t room = (size_t)512 * 224 * 16 * 2;
    uint16_t *keep = malloc(room);
    int was = vdp1_hi_threads;
    for (unsigned k = 0; k < 12; k++) {
        for (int th = 1; th <= 8; th += 7) {
            vdp1_hi_threads = th;
            fresh(S);
            vdp1_hi_set(&S->st, 4);
            seed = 400 + k;
            random_list(S, 80, GOURAUD | CODES);
            draw(S);
            look();
            size_t bad = 0;
            for (unsigned y = 0; y < 224u * 4u; y++)
                for (unsigned x = 0; x < 512u * 4u; x++) {
                    uint16_t v = fine((int)x, (int)y);
                    if (th == 1) keep[y * 2048u + x] = v;
                    else bad += keep[y * 2048u + x] != v;
                }
            CHECK(!bad, "list %u: %zu dots differ with several threads", k, bad);
        }
    }
    vdp1_hi_threads = was;
    free(keep);
    return group_end("threads", "twelve random lists at 4x are the same drawn by one thread and by many");
}

/* ---- the short way for level lines ---- */
static int test_level(void)
{
    group_start();
    static uint16_t keep[512 * 4 * 224 * 4];
    unsigned drawn = 0;
    for (unsigned k = 0; k < 60; k++) {
        int n = 1 + (int)(k % 4), tvm = k % 5 == 4;
        for (int way = 0; way < 2; way++) {
            /* way 1 is told to keep out of an area where nothing is: not
             * the short way, the same picture */
            fresh(S);
            vdp1_hi_set(&S->st, n);
            S->st.vdp1.tvmr = (uint16_t)tvm;
            seed = 5000 + k;
            random_list(S, 0, CODES);                   /* textures, with end codes */
            begin(S);
            sysclip(tvm ? 639 : 319, 200);
            usrclip(1000, 500, 1010, 505);
            for (int i = 0; i < 40; i++) {
                int x = between(-60, tvm ? 660 : 340), y = between(-60, 230), w = between(0, 90), h = between(0, 70), xy[8];
                if (rnd() & 1) w = -w;                  /* drawn from the right */
                if (rnd() & 1) h = -h;
                const int q[8] = { x, y, x + w, y, x + w + (int)(rnd() % 4 == 0 ? 9 : 0), y + h, x, y + h };
                memcpy(xy, q, sizeof xy);
                int rgb = rnd() & 1, plain = rnd() % 5 == 0;
                uint16_t pmod = (uint16_t)((rgb && !plain ? 5 << 3 : 0) | (rnd() & 0x18C0 & ~0x18u) | (way ? 0x600 : 0));
                cmd((uint16_t)(plain ? 4 : 2 | (rnd() & 0x30)), pmod, (uint16_t)(0x8000 | (rnd() & 0x7FF0)), (uint16_t)((rgb ? 0x50000 : 0x40000) / 8 + rnd() % 64),
                    (uint16_t)(between(1, 4) << 8 | between(1, 40)), xy, 8, 0);
            }
            finish();
            draw(S);
            look();
            size_t bad = 0;
            unsigned wide = V.w * V.sx < 2048u ? V.w * V.sx : 2048u;
            for (unsigned y = 0; y < 224u * V.sy; y++)
                for (unsigned x = 0; x < wide; x++) {
                    uint16_t v = fine((int)x, (int)y);
                    if (!way) { keep[y * 2048u + x] = v; drawn += V.detail[y / V.sy * V.w + x / V.sx]; }
                    else bad += keep[y * 2048u + x] != v;
                }
            CHECK(!bad, "list %u at %dx, TVM %d: %zu dots differ", k, n, tvm, bad);
        }
    }
    CHECK(drawn > 1000000, "only %u dots drawn", drawn);
    return group_end("level", "60 lists of stretched upright sprites are the same drawn the short way and dot by dot (1x to 4x, 16 and 8 bits)");
}

/* ---- 9. the picture in each screen mode ---- */
static int test_screens(void)
{
    group_start();
    /* TVMD, TVMR, FBCR, size of the large picture at 4x */
    static const struct { uint16_t tvmd, tvmr, fbcr; unsigned w, h; } m[] = {
        { 0x8000, 0, 0, 1280, 896 },       /* 320 x 224 */
        { 0x8001, 0, 0, 1408, 896 },       /* 352 x 224 */
        { 0x8002, 0, 0, 1280, 896 },       /* 640 x 224, 16-bit dots twice as wide */
        { 0x8002, 1, 0, 1280, 896 },       /* 640 x 224, 8-bit dots */
        { 0x80C0, 0, 0, 1280, 896 },       /* 320 x 448 */
        { 0x80C2, 1, 8, 1280, 896 },       /* 640 x 448, the VDP1 in double interlace too */
        { 0x8000, 2, 0, 1280, 896 },       /* 320 x 224, the framebuffer for rotation, 16 bits */
        { 0x8000, 3, 0, 1280, 896 },       /* ... and 8 bits, 512 x 512 */
    };
    for (unsigned i = 0; i < sizeof m / sizeof m[0]; i++) {
        fresh(S);
        vdp1_hi_set(&S->st, 4);
        setup_screen(S, m[i].tvmd);
        if (m[i].tvmr & 1) put16(S->st.vdp2_regs + 0x0E0, 0x070C);  /* 8-bit sprite type C */
        S->st.vdp1.tvmr = m[i].tvmr;
        S->st.vdp1.fbcr = m[i].fbcr;
        /* the same diamond on every screen: 100 dots to each side of 160, 112 in 320 x 224 dots */
        int xs = m[i].tvmr == 1 ? 2 : 1, ys = m[i].fbcr ? 2 : 1;
        int q[8] = { 160 * xs, 12 * ys, 260 * xs, 112 * ys, 160 * xs, 212 * ys, 60 * xs, 112 * ys };
        begin(S);
        sysclip(m[i].tvmr == 1 ? 639 : 351, 224 * ys - 1);
        shape(0, m[i].tvmr & 1 ? 0x0055 : 0x801F, q);
        finish();
        draw(S);
        S->st.vdp1.draw ^= 1u;
        vdp2_render(&S->st, &F);
        const Vdp1HiPicture *p = &vdp1_hi_picture;
        CHECK(p->on && p->w == m[i].w && p->h == m[i].h, "screen %u: %ux%u, want %ux%u", i, p->w, p->h, m[i].w, m[i].h);
        if (!p->on || p->w != m[i].w || p->h != m[i].h) continue;
        uint32_t in = p->px[448 * p->w + 640], out = p->px[0];
        CHECK(in != out && in == F.px[F.h / 2 * F.w + 160 * F.w / (F.w >= 640 ? 320 : F.w)], "screen %u: the middle is %06x", i, in);
        unsigned bad = 0, sloped = 0;
        for (int y = 0; y < 896; y++)
            for (int x = 0; x < 1280; x++) {
                double d = fabs((x + 0.5) / 4 - 160.5) + fabs((y + 0.5) / 4 - 112.5) - 100;     /* past the diamond's edge */
                int on = p->px[(unsigned)y * p->w + (unsigned)x] == in;
                if (d < -1.5) bad += !on;
                if (d > 2.5) bad += on;
                if (x && y == 301) sloped += on != (p->px[(unsigned)y * p->w + (unsigned)x - 1] == in);
            }
        CHECK(!bad, "screen %u: %u dots are not where the diamond is", i, bad);
        CHECK(sloped == 2, "screen %u: row 301 has %u edges", i, sloped);
        /* its edge moves with every row of fine dots, not every Saturn dot */
        unsigned moves = 0;
        for (int y = 200; y < 264; y++) {
            int e0 = 0, e1 = 0;
            while (p->px[(unsigned)y * p->w + (unsigned)e0] != in) e0++;
            while (p->px[(unsigned)(y + 1) * p->w + (unsigned)e1] != in) e1++;
            moves += e1 < e0;               /* always outwards here */
        }
        CHECK(moves >= 60, "screen %u: the edge moves in only %u of 64 rows", i, moves);
    }
    return group_end("screens", "a diamond is in the same place at 4x in 320, 352 and 640 dots, 224 and 448 lines, 16 and 8 bits a dot, VDP1 interlace, the rotation framebuffers");
}

int main(void)
{
    S = malloc(sizeof *S);
    T = malloc(sizeof *T);
    int bad = 0;
    bad += test_machine();
    bad += test_one();
    bad += test_flat();
    bad += test_edges();
    bad += test_seams();
    bad += test_effects();
    bad += test_step();
    bad += test_threads();
    bad += test_level();
    bad += test_screens();
    vdp1_hi_set(&S->st, 0);
    free(S);
    free(T);
    return bad ? 1 : 0;
}
