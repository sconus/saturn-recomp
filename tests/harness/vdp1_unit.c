/* Exact-value tests of VDP1 and the sprite side of VDP2, called from C
 * without a CPU program: registers, drawing time and the end interrupt,
 * the field change sequence for each FBCR setting, erase areas, colour
 * maths and rounding, and the decoding of every sprite type. The expected
 * values come from the VDP1 and VDP2 manuals and plans/07-vdp1.md.
 * Prints one PASS or FAIL line per group.
 */
#include "../../runtime/saturn/saturn.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails_in_group;
static char first_fail[512];

#define CHECK(cond, ...) do { if (!(cond)) { if (!fails_in_group++) snprintf(first_fail, sizeof first_fail, __VA_ARGS__); } } while (0)

static void group_start(void) { fails_in_group = 0; first_fail[0] = 0; }
static int group_end(const char *name, const char *desc)
{
    if (fails_in_group) printf("FAIL vdp1-unit/%s: %d problem(s); first: %s\n", name, fails_in_group, first_fail);
    else printf("PASS vdp1-unit/%s: %s\n", name, desc);
    return fails_in_group != 0;
}

static Saturn *S;
static Vdp2Frame F;

static uint32_t R(int w, uint32_t a)
{
    const SH2Bus *b = &S->d.ext;
    return w == 1 ? b->rd8(b->ctx, a) : w == 2 ? b->rd16(b->ctx, a) : b->rd32(b->ctx, a);
}
static void W(int w, uint32_t a, uint32_t v)
{
    const SH2Bus *b = &S->d.ext;
    if (w == 1) b->wr8(b->ctx, a, (uint8_t)v);
    else if (w == 2) b->wr16(b->ctx, a, (uint16_t)v);
    else b->wr32(b->ctx, a, v);
}
/* no display timing events: the tests drive the field changes */
static void fresh(void) { saturn_init(S, 16); S->st.vdp2.next = SH2_NEVER; }
static void at(uint64_t t) { S->d.running = 0; S->d.chip[0].cpu.cycles = t; }
static void vw(uint32_t off, uint16_t v) { W(2, 0x25D00000u + off, v); }
static uint16_t vr(uint32_t off) { return (uint16_t)R(2, 0x25D00000u + off); }
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static uint16_t get16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static void vram16(uint32_t a, uint16_t v) { put16(S->st.vdp1_vram + a, v); }
static uint16_t fb16(int buf, unsigned x, unsigned y) { return get16(S->st.vdp1_fb[buf] + (y * 512u + x) * 2u); }
static void setfb16(int buf, unsigned x, unsigned y, uint16_t v) { put16(S->st.vdp1_fb[buf] + (y * 512u + x) * 2u, v); }

/* a 32-byte command table at VRAM address a */
static void table(uint32_t a, uint16_t ctrl, uint16_t link, uint16_t colr, const int16_t *xy, int n)
{
    memset(S->st.vdp1_vram + a, 0, 32);
    vram16(a, ctrl);
    vram16(a + 2, link);
    vram16(a + 6, colr);
    for (int k = 0; k < n; k++) vram16(a + 0x0C + 2u * (unsigned)k, (uint16_t)xy[k]);
}
static void sysclip(uint32_t a) { const int16_t xy[6] = { 0, 0, 0, 0, 319, 223 }; table(a, 9, 0, 0, xy, 6); }
static void poly(uint32_t a, uint16_t colr, int x0, int y0, int x1, int y1)
{
    const int16_t xy[8] = { (int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y0, (int16_t)x1, (int16_t)y1, (int16_t)x0, (int16_t)y1 };
    table(a, 4, 0, colr, xy, 8);
}
static void end(uint32_t a) { table(a, 0x8000, 0, 0, NULL, 0); }

/* ---- 1. registers ---- */
static int test_registers(void)
{
    group_start();
    fresh();
    CHECK(vr(VDP1_MODR) == 0x1000, "MODR after reset %04x, want 0x1000 (version 1)", vr(VDP1_MODR));
    vw(VDP1_TVMR, 0x03);
    vw(VDP1_FBCR, 0x1F);
    vw(VDP1_PTMR, 2);
    CHECK(vr(VDP1_MODR) == 0x11F3, "MODR %04x, want 0x11F3 (PTM1, EOS DIE DIL FCM, TVM 3; FCT not shown)", vr(VDP1_MODR));
    vw(VDP1_TVMR, 0x0B);
    CHECK(vr(VDP1_MODR) == 0x11FB, "MODR %04x, want 0x11FB (VBE added)", vr(VDP1_MODR));
    CHECK(vr(VDP1_MODR + 0x20) == 0x11FB, "MODR mirror");
    static const uint32_t wo[] = { VDP1_TVMR, VDP1_FBCR, VDP1_PTMR, VDP1_EWDR, VDP1_EWLR, VDP1_EWRR, VDP1_ENDR };
    for (unsigned i = 0; i < sizeof wo / sizeof wo[0]; i++)
        CHECK(vr(wo[i]) == 0, "write-only register %02x reads %04x", wo[i], vr(wo[i]));
    unsigned bad = S->st.bad_width_writes;
    W(1, 0x25D00001, 0x05);
    CHECK(S->st.bad_width_writes == bad + 1 && (vr(VDP1_MODR) & 0xF) == 0xB, "byte write to a VDP1 register not ignored");
    CHECK(R(1, 0x25D00016) == 0x11 && R(1, 0x25D00017) == 0xFB, "byte reads of MODR");
    return group_end("registers", "MODR, mirrors, write-only registers read 0, byte writes ignored and counted");
}

/* ---- 2. drawing time, end interrupt, EDSR, COPR, ENDR ---- */
static int test_timing(void)
{
    group_start();
    fresh();
    sysclip(0x00);
    poly(0x20, 0x801F, 0, 0, 3, 1);
    end(0x40);
    W(4, 0x25FE00A0, 0xBFFF & ~(1u << SCU_SPRITE_END));    /* IMS: the sprite draw end */
    at(1000);
    vw(VDP1_PTMR, 1);
    CHECK(fb16(0, 0, 0) == 0x801F && fb16(0, 3, 1) == 0x801F && fb16(0, 4, 1) == 0 && fb16(0, 0, 2) == 0,
          "polygon not drawn into framebuffer 0 at once");
    /* plans/18: 3 tables x 16 + 2 lines x (8 + 4 pre-clipping) + 8 dots x
     * 1.1875 (rounded up) = 48 + 24 + 10 */
    const uint64_t D = 82;
    CHECK(saturn_next_event(S, 0) == 1000 + D, "drawing ends at %llu, want %llu", (unsigned long long)saturn_next_event(S, 0),
          (unsigned long long)(1000 + D));
    CHECK(vr(VDP1_EDSR) == 0, "EDSR %04x while drawing", vr(VDP1_EDSR));
    at(1000 + D - 1);
    CHECK(vr(VDP1_EDSR) == 0, "EDSR %04x one cycle before the end", vr(VDP1_EDSR));
    saturn_sync(S, 1000 + D - 1);
    CHECK(!(S->st.scu.ist & (1u << SCU_SPRITE_END)), "end interrupt too early");
    at(1000 + D);
    CHECK(vr(VDP1_EDSR) == 2, "EDSR %04x at the end, want CEF", vr(VDP1_EDSR));
    saturn_sync(S, 1000 + D);
    CHECK(S->st.scu.ist & (1u << SCU_SPRITE_END), "no sprite draw end interrupt: IST %08x", S->st.scu.ist);
    unsigned lvl, vec;
    scu_output(&S->st.scu, &lvl, &vec);
    CHECK(lvl == 2 && vec == 0x4D, "sprite draw end at level %u vector %02x, want 2 and 4D", lvl, vec);
    CHECK(vr(VDP1_COPR) == 0x40 / 8, "COPR %04x, want the end table 0x40 / 8", vr(VDP1_COPR));
    CHECK(saturn_next_event(S, 3) == SH2_NEVER, "nothing else pending");
    /* starting again: CEF moves to BEF */
    W(4, 0x25FE00A4, ~(1u << SCU_SPRITE_END));
    at(2000);
    vw(VDP1_PTMR, 1);
    CHECK(vr(VDP1_EDSR) == 1, "EDSR %04x after a restart, want BEF only", vr(VDP1_EDSR));
    at(2000 + D);
    CHECK(vr(VDP1_EDSR) == 3, "EDSR %04x at the second end, want BEF and CEF", vr(VDP1_EDSR));
    /* ENDR stops a drawing: no end, no interrupt */
    saturn_sync(S, 2000 + D);
    W(4, 0x25FE00A4, ~(1u << SCU_SPRITE_END));
    at(3000);
    vw(VDP1_PTMR, 1);
    at(3010);
    vw(VDP1_ENDR, 0);
    CHECK(saturn_next_event(S, 0) == SH2_NEVER, "a drawing stopped by ENDR still ends");
    at(3100);
    saturn_sync(S, 3100);
    CHECK(vr(VDP1_EDSR) == 1 && !(S->st.scu.ist & (1u << SCU_SPRITE_END)), "after ENDR: EDSR %04x IST %08x",
          vr(VDP1_EDSR), S->st.scu.ist);
    /* a list that never ends: cut off, never an end */
    table(0x00, 0x1000, 0, 0, NULL, 0);           /* jump assign to itself */
    at(4000);
    vw(VDP1_PTMR, 1);
    CHECK(!S->st.vdp1.busy && saturn_next_event(S, 0) == SH2_NEVER && S->st.vdp1.work >= VDP1_MAX_WORK,
          "an endless list: busy %d work %u", S->st.vdp1.busy, S->st.vdp1.work);
    CHECK(vr(VDP1_EDSR) == 0, "EDSR %04x for an endless list", vr(VDP1_EDSR));
    return group_end("timing", "drawn at once, end after 16 a table + 12 a line + 1.1875 a dot, CEF and BEF, SCU source 13, COPR, ENDR, endless list");
}

/* ---- 2b. the time of shapes that leave the picture (plans/22) ---- */
static uint32_t work_of(uint16_t pmod, int x0, int y0, int x1, int y1)
{
    fresh();
    sysclip(0x00);
    const int16_t uc[6] = { 100, 100, 0, 0, 199, 149 };
    table(0x20, 8, 0, 0, uc, 6);
    poly(0x40, 0x801F, x0, y0, x1, y1);
    vram16(0x44, pmod);
    end(0x60);
    at(1000);
    vw(VDP1_PTMR, 1);
    return S->st.vdp1.work;
}

static int test_clip_time(void)
{
    group_start();
    /* 4 tables x 16, then per line 12 (8 with pre-clipping off, PCD) and
     * 1.1875 a dot visited, the sum rounded up */
#define T(lines, per, dots) (64u + (lines) * (per) + (((lines) * (dots)) * 38u + 31u) / 32u)
    static const struct { const char *what; uint16_t pmod; int x0, y0, x1, y1; uint32_t want; } k[] = {
        { "inside",                           0x0000,   10,  10,  109,  19, T(10u, 12u, 100u) },
        { "left of the picture",              0x0000, -500,  10, -401,  19, T(10u, 12u, 0u) },
        { "right of it",                      0x0000,  400,  10,  499,  19, T(10u, 12u, 0u) },
        { "above it",                         0x0000,   10, -50,  109, -41, T(10u, 12u, 0u) },
        { "below it",                         0x0000,   10, 300,  109, 309, T(10u, 12u, 0u) },
        { "left, pre-clipping off",           0x0800, -500,  10, -401,  19, T(10u, 8u, 100u) },
        { "leaving on the right",             0x0000,  300,  10,  799,  19, T(10u, 12u, 20u) },
        { "leaving, pre-clipping off",        0x0800,  300,  10,  799,  19, T(10u, 8u, 20u) },
        { "from the left: drawn backwards",   0x0000, -400,  10,   19,  19, T(10u, 12u, 20u) },
        { "the same, pre-clipping off",       0x0800, -400,  10,   19,  19, T(10u, 8u, 420u) },
        { "outside the user area",            0x0400,   10, 110,   59, 119, T(10u, 12u, 0u) },
        { "leaving the user area",            0x0400,  190, 110,  289, 119, T(10u, 12u, 10u) },
        { "drawing outside the user area",    0x0600,   90, 110,  289, 119, T(10u, 12u, 200u) },
    };
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
        uint32_t w = work_of(k[i].pmod, k[i].x0, k[i].y0, k[i].x1, k[i].y1);
        CHECK(w == k[i].want, "%s: %u cycles, want %u", k[i].what, w, k[i].want);
    }
#undef T
    /* nothing of the picture is lost */
    work_of(0x0000, -400, 10, 19, 19);
    CHECK(fb16(0, 0, 10) == 0x801F && fb16(0, 19, 19) == 0x801F && !fb16(0, 20, 10), "a line from the left is not whole");
    work_of(0x0000, 300, 10, 799, 19);
    CHECK(fb16(0, 300, 10) == 0x801F && fb16(0, 319, 19) == 0x801F && !fb16(0, 320, 10), "a line to the right is not whole");
    /* corners have 13 bits: far off to the right is not back on the left */
    static const struct { int x0, x1; } far[] = { { 2000, 2100 }, { 1100, 1900 }, { 3000, 4000 }, { -4000, -3000 }, { -2100, -1900 } };
    for (unsigned i = 0; i < sizeof far / sizeof far[0]; i++) {
        work_of(0x0000, far[i].x0, 10, far[i].x1, 19);
        unsigned lit = 0;
        for (unsigned x = 0; x < 512; x++) lit += fb16(0, x, 12) != 0;
        CHECK(!lit, "a polygon at x %d to %d shows %u dots", far[i].x0, far[i].x1, lit);
    }
    work_of(0x0000, 310, 10, 1200, 19);
    CHECK(fb16(0, 310, 10) == 0x801F && fb16(0, 319, 19) == 0x801F && !fb16(0, 309, 10), "a polygon from x 310 to 1200");
    work_of(0x0000, 10, 10, 20, 1500);
    CHECK(fb16(0, 10, 10) == 0x801F && fb16(0, 20, 223) == 0x801F && !fb16(0, 10, 9), "a polygon from y 10 to 1500");
    /* a level line from the left meets its end codes from the right: the
     * second one from there (texel 2) ends it, texels 0 and 1 stay away */
    fresh();
    sysclip(0x00);
    const int16_t sc[6] = { -8, 5, 0, 0, 7, 5 };      /* 8 texels on 16 dots */
    table(0x20, 1, 0, 0, sc, 6);
    vram16(0x24, 0x0028);                             /* 16-bit texels */
    vram16(0x28, 0x1000 / 8);
    vram16(0x2A, (1u << 8) | 1u);
    static const uint16_t tx[8] = { 0x8001, 0x8002, 0x8003, 0x8004, 0x7FFF, 0x8005, 0x7FFF, 0x8006 };
    for (unsigned i = 0; i < 8; i++) vram16(0x1000 + 2 * i, tx[i]);
    end(0x40);
    at(1000);
    vw(VDP1_PTMR, 1);
    CHECK(fb16(0, 6, 5) == 0x8006 && fb16(0, 2, 5) == 0x8005 && fb16(0, 4, 5) == 0 && fb16(0, 0, 5) == 0,
          "a level line from the left: %04x %04x %04x %04x", fb16(0, 0, 5), fb16(0, 2, 5), fb16(0, 4, 5), fb16(0, 6, 5));
    /* a list of more than two fields' work is still drawn to its end */
    fresh();
    sysclip(0x00);
    for (uint32_t i = 0; i < 24; i++) poly(0x20 + 0x20 * i, 0x801F, 0, 0, 319, 199);
    poly(0x320, 0x83E0, 5, 5, 5, 5);
    end(0x340);
    at(1000);
    vw(VDP1_PTMR, 1);
    CHECK(S->st.vdp1.work > 1800000u && fb16(0, 5, 5) == 0x83E0 && S->st.vdp1.busy, "a long list: %u cycles, its last dot %04x",
          S->st.vdp1.work, fb16(0, 5, 5));
    return group_end("clip-time", "lines off the picture are skipped, lines leaving it end there, level lines from outside are drawn backwards, corners have 13 bits, a long list is whole");
}

/* ---- 3. field changes ---- */
static void marks(void)
{
    for (int b = 0; b < 2; b++) { setfb16(b, 0, 0, 0xAAAA); setfb16(b, 20, 0, 0xAAAA); }
}
static void change(void) { vdp1_field_change(&S->st, S->d.chip[0].cpu.cycles); }

static int test_fields(void)
{
    group_start();
    fresh();
    sysclip(0x00);
    poly(0x20, 0x83E0, 100, 100, 100, 100);
    end(0x40);
    vw(VDP1_EWDR, 0x1234);
    vw(VDP1_EWLR, 0x0000);
    vw(VDP1_EWRR, (1u << 9) | 0);                  /* x 0-7, line 0 */
    CHECK(S->st.vdp1.draw == 0, "framebuffer 0 is not drawn after reset");
    /* CPU access reaches the drawn framebuffer */
    W(2, 0x25C80000 + (5 * 512 + 5) * 2, 0x4321);
    CHECK(fb16(0, 5, 5) == 0x4321 && fb16(1, 5, 5) == 0, "CPU framebuffer write");
    /* one-cycle: erase the shown buffer, swap */
    marks();
    change();
    CHECK(S->st.vdp1.draw == 1 && fb16(1, 0, 0) == 0x1234 && fb16(1, 20, 0) == 0xAAAA && fb16(0, 0, 0) == 0xAAAA,
          "one-cycle change: draw %d fb1 %04x %04x fb0 %04x", S->st.vdp1.draw, fb16(1, 0, 0), fb16(1, 20, 0), fb16(0, 0, 0));
    CHECK(R(2, 0x25C80000 + (5 * 512 + 5) * 2) == 0 && R(2, 0x25CC0000 + (5 * 512 + 5) * 2) == 0, "CPU reads the old buffer after a change");
    /* manual change (FCM 1, FCT 1): acts once */
    vw(VDP1_FBCR, 3);
    marks();
    change();                                       /* the ending field was one-cycle: erase fb0 (shown), then swap */
    CHECK(S->st.vdp1.draw == 0 && fb16(0, 0, 0) == 0x1234 && fb16(1, 0, 0) == 0xAAAA,
          "manual change: draw %d fb0 %04x fb1 %04x", S->st.vdp1.draw, fb16(0, 0, 0), fb16(1, 0, 0));
    marks();
    change();                                       /* the change field does not erase; then idle */
    CHECK(S->st.vdp1.draw == 0 && fb16(0, 0, 0) == 0xAAAA && fb16(1, 0, 0) == 0xAAAA,
          "after a manual change: draw %d fb0 %04x fb1 %04x", S->st.vdp1.draw, fb16(0, 0, 0), fb16(1, 0, 0));
    change();
    CHECK(S->st.vdp1.draw == 0 && fb16(1, 0, 0) == 0xAAAA, "idle field swapped or erased");
    /* manual erase (FCM 1, FCT 0): this field erases at its end, no swap */
    vw(VDP1_FBCR, 2);
    change();
    CHECK(S->st.vdp1.draw == 0 && fb16(1, 0, 0) == 0xAAAA, "manual erase field: erased before it ran");
    change();
    CHECK(S->st.vdp1.draw == 0 && fb16(1, 0, 0) == 0x1234 && fb16(0, 0, 0) == 0xAAAA,
          "end of the manual erase field: draw %d fb1 %04x fb0 %04x", S->st.vdp1.draw, fb16(1, 0, 0), fb16(0, 0, 0));
    /* VBE erases in an idle field */
    marks();
    vw(VDP1_TVMR, 8);
    vdp1_vblank(&S->st, 60000);
    vw(VDP1_TVMR, 0);                                /* only its value as the V-blank began counts (plans/23) */
    change();
    CHECK(S->st.vdp1.draw == 0 && fb16(1, 0, 0) == 0x1234, "VBE did not erase");
    marks();
    change();
    CHECK(fb16(1, 0, 0) == 0xAAAA, "one V-blank with VBE erased two fields");
    marks();
    vdp1_vblank(&S->st, 60000);
    vw(VDP1_TVMR, 8);
    change();
    CHECK(fb16(1, 0, 0) == 0xAAAA, "VBE set after the V-blank began erased");
    vw(VDP1_TVMR, 0);
    change();
    CHECK(fb16(1, 0, 0) == 0xAAAA, "VBE erased a field later");
    /* plot trigger 2: drawn after each change, from the next change on */
    vw(VDP1_FBCR, 0);
    unsigned d0 = S->st.vdp1.draws;
    vw(VDP1_PTMR, 2);
    CHECK(S->st.vdp1.draws == d0, "PTMR 2 drew at once");
    change();
    CHECK(S->st.vdp1.draws == d0 + 1 && S->st.vdp1.draw == 1 && fb16(1, 100, 100) == 0x83E0,
          "PTM 2 after a change: draws %u draw %d", S->st.vdp1.draws - d0, S->st.vdp1.draw);
    CHECK(vr(VDP1_LOPR) == 0, "LOPR %04x", vr(VDP1_LOPR));
    at(S->d.chip[0].cpu.cycles + 100000);
    change();
    CHECK(S->st.vdp1.draws == d0 + 2 && vr(VDP1_EDSR) == 1 && vr(VDP1_LOPR) == 0x40 / 8,
          "second PTM 2 change: draws %u EDSR %04x LOPR %04x", S->st.vdp1.draws - d0, vr(VDP1_EDSR), vr(VDP1_LOPR));
    /* a change cuts a drawing off: no CEF */
    change();
    CHECK(vr(VDP1_EDSR) == 0, "a drawing cut off by a change: EDSR %04x, want 0", vr(VDP1_EDSR));
    /* PTMR 0 written: no drawing after the next change */
    vw(VDP1_PTMR, 0);
    unsigned d1 = S->st.vdp1.draws;
    change();
    CHECK(S->st.vdp1.draws == d1, "PTM 0 still drew");
    return group_end("fields", "one-cycle, manual change, idle, manual erase, VBE, PTM 2 and 0, LOPR and BEF at a change, CPU window follows the drawn buffer");
}

/* ---- 4. erase areas ---- */
static int test_erase(void)
{
    group_start();
    fresh();
    vw(VDP1_EWDR, 0x7C1F);
    vw(VDP1_EWLR, (2u << 9) | 3);                  /* x 16, y 3 */
    vw(VDP1_EWRR, (4u << 9) | 5);                  /* x 4 x 8 - 1 = 31, y 5 */
    vdp1_erase(&S->st, 0);                             /* the shown buffer: 1 */
    CHECK(fb16(1, 16, 3) == 0x7C1F && fb16(1, 31, 5) == 0x7C1F && fb16(1, 20, 4) == 0x7C1F, "16-bit erase area");
    CHECK(fb16(1, 15, 3) == 0 && fb16(1, 32, 5) == 0 && fb16(1, 16, 2) == 0 && fb16(1, 16, 6) == 0 && fb16(0, 16, 3) == 0,
          "16-bit erase outside its area");
    /* 8 bits a dot, 1024 wide: X in units of 16, two dots per EWDR */
    fresh();
    vw(VDP1_TVMR, 1);
    vw(VDP1_EWDR, 0xABCD);
    vw(VDP1_EWLR, (1u << 9) | 0);
    vw(VDP1_EWRR, (3u << 9) | 1);                  /* x 16-47, y 0-1 */
    vdp1_erase(&S->st, 0);
    const uint8_t *b = S->st.vdp1_fb[1];
    CHECK(b[16] == 0xAB && b[17] == 0xCD && b[1024 + 47] == 0xCD && b[1024 + 46] == 0xAB, "8-bit erase values");
    CHECK(b[15] == 0 && b[48] == 0 && b[1024 + 48] == 0 && b[2048 + 16] == 0, "8-bit erase outside its area");
    /* an empty area is one dot */
    fresh();
    vw(VDP1_EWDR, 0x1111);
    vw(VDP1_EWLR, (3u << 9) | 2);
    vw(VDP1_EWRR, (1u << 9) | 9);
    vdp1_erase(&S->st, 0);
    CHECK(fb16(1, 24, 2) == 0x1111 && fb16(1, 25, 2) == 0 && fb16(1, 24, 3) == 0, "left past right: one dot");
    /* plans/23: in a V-blank it has only so much time: 8 cycles a line and 8
     * for each 8 dots. 2 lines of 16 dots: 48; with 40, the last 8 stay */
    for (unsigned left = 0; left < 2; left++) {
        fresh();
        vw(VDP1_EWDR, 0x1111);
        vw(VDP1_EWLR, 0);
        vw(VDP1_EWRR, (2u << 9) | 1);
        vdp1_erase(&S->st, left ? 40 : 48);
        CHECK(fb16(1, 15, 0) == 0x1111 && fb16(1, 7, 1) == 0x1111 && fb16(1, 8, 1) == (left ? 0 : 0x1111),
              "erase in %u cycles: %04x %04x", left ? 40 : 48, fb16(1, 7, 1), fb16(1, 8, 1));
    }
    /* the machine gives it the V-blank's lines: a 512 x 256 erase does not fit (Mega Man 8) */
    saturn_init(S, 16);
    W(2, 0x25F80000, 0x8000);                       /* 224 lines */
    vw(VDP1_FBCR, 3);
    vw(VDP1_TVMR, 8);
    vw(VDP1_EWDR, 0x2222);
    vw(VDP1_EWRR, (64u << 9) | 255);
    while (S->st.vdp2.frames < 4) saturn_sync(S, vdp2_next(&S->st.vdp2));
    int shown = S->st.vdp1.draw ^ 1, done = 0;
    while (done < 256 && fb16(shown, 511, (unsigned)done) == 0x2222) done++;
    CHECK(done == 38 * 1708 / 520, "a V-blank of 38 lines erased %d lines of 512 dots", done);
    return group_end("erase", "16-bit area in units of 8, 8-bit area in units of 16 with two dots per word, empty area");
}

/* ---- 5. colour maths and rounding ---- */
static int test_maths(void)
{
    group_start();
    CHECK(vdp1_half(0xFFFF) == 0xBDEF, "half of white %04x", vdp1_half(0xFFFF));
    CHECK(vdp1_half(0x7C1F) == 0x3C0F, "half of magenta %04x", vdp1_half(0x7C1F));
    CHECK(vdp1_average(0x801F, 0xFFFF) == 0xBDFF, "average red and white %04x", vdp1_average(0x801F, 0xFFFF));
    CHECK(vdp1_average(0x0001, 0x0002) == 0x0001, "average rounds down");
    CHECK(vdp1_gouraud(0x801F | (20u << 10), 0x001F | (20u << 10)) == (0x801F | (24u << 10)),
          "Gouraud clamp %04x", vdp1_gouraud(0x801F | (20u << 10), 0x001F | (20u << 10)));
    CHECK(vdp1_gouraud(0x4210, 0x4210) == 0x4210, "Gouraud 16 changes nothing");
    CHECK(vdp1_gouraud(0x0000, 0x7FFF) == 0x3DEF, "Gouraud 31 adds 15: %04x", vdp1_gouraud(0x0000, 0x7FFF));
    static const int32_t r[][3] = { { 5, 2, 3 }, { -5, 2, -3 }, { 4, 3, 1 }, { -4, 3, -1 }, { 3, 2, 2 }, { -3, 2, -2 },
                                    { 1, 2, 1 }, { -1, 2, -1 }, { 7, 7, 1 }, { 0, 5, 0 }, { 217, 15, 14 }, { 248, 15, 17 } };
    for (unsigned i = 0; i < sizeof r / sizeof r[0]; i++)
        CHECK(vdp1_div_round(r[i][0], r[i][1]) == r[i][2], "round(%d / %d) = %d, want %d", r[i][0], r[i][1],
              vdp1_div_round(r[i][0], r[i][1]), r[i][2]);
    return group_end("maths", "half luminance, average, Gouraud offset 16 and clamp, rounding halves away from zero");
}

/* ---- 6. sprite types (VDP2 manual figure 9.1, table 9.2) ---- */
static void reg2(uint32_t off, uint16_t v) { put16(S->st.vdp2_regs + off, v); }
static uint32_t rgb555(unsigned c) { return ((c & 31u) << 19) | (((c >> 5) & 31u) << 11) | (((c >> 10) & 31u) << 3); }

/* show one sprite dot at (0, 0): returns the screen colour there */
static uint32_t show(int bpp8, unsigned type, uint16_t data, unsigned pri_reg, unsigned cc_reg, int cc)
{
    fresh();
    for (unsigned i = 0; i < 1024; i++) put16(S->st.vdp2_cram + 2 * i, (uint16_t)i);     /* entry i: colour i */
    put16(S->st.vdp2_vram + 0x10000, 0x7FFF);
    reg2(0x0AC, 0x0000); reg2(0x0AE, 0x8000);       /* back screen white */
    reg2(0x000, 0x8000);
    reg2(0x0E0, (uint16_t)type);
    reg2(0x0E2, 0x0020);                            /* BKSDEN */
    for (unsigned k = 0; k < 8; k++)
        if (k == pri_reg) put16(S->st.vdp2_regs + 0x0F0 + 2 * (k >> 1), (uint16_t)(7u << ((k & 1) ? 8 : 0)));
    if (cc) {
        reg2(0x0EC, 0x0040);                        /* SPCCEN, condition 0: priority <= 7 */
        reg2(0x0E0, (uint16_t)(type | 0x0700));
        put16(S->st.vdp2_regs + 0x100 + 2 * (cc_reg >> 1), (uint16_t)(31u << ((cc_reg & 1) ? 8 : 0)));
    }
    S->st.vdp1.tvmr = bpp8 ? 1 : 0;
    if (bpp8) S->st.vdp1_fb[1][0] = (uint8_t)data;
    else put16(S->st.vdp1_fb[1], data);
    vdp2_render(&S->st, &F);
    return F.px[0];
}

static int test_types(void)
{
    group_start();
    static const struct { int bpp8; unsigned type; uint16_t data; unsigned pr, cc, dc; } c[] = {
        { 0, 1, (5u << 13) | (2u << 11) | 0x123, 5, 2, 0x123 },
        { 0, 2, (1u << 14) | (6u << 11) | 0x0AB, 1, 6, 0x0AB },
        { 0, 4, (3u << 13) | (5u << 10) | 0x2C5, 3, 5, 0x2C5 },
        { 0, 5, (6u << 12) | (1u << 11) | 0x1F0, 6, 1, 0x1F0 },
        { 0, 6, (4u << 12) | (3u << 10) | 0x155, 4, 3, 0x155 },
        { 0, 7, (7u << 12) | (4u << 9) | 0x0EE, 7, 4, 0x0EE },
        { 1, 8, 0x88, 1, 0, 0x08 },
        { 1, 9, 0xC5, 1, 1, 0x05 },
        { 1, 10, 0x8A, 2, 0, 0x0A },
        { 1, 11, 0xD3, 0, 3, 0x13 },
        { 1, 12, 0x9C, 1, 0, 0x9C },
        { 1, 13, 0x5D, 0, 1, 0x5D },
        { 1, 14, 0x6E, 1, 0, 0x6E },
        { 1, 15, 0xB1, 0, 2, 0xB1 },
    };
    for (unsigned i = 0; i < sizeof c / sizeof c[0]; i++) {
        uint32_t got = show(c[i].bpp8, c[i].type, c[i].data, c[i].pr, 0, 0);
        CHECK(got == rgb555(c[i].dc), "type %X data %04x: %06x, want colour RAM %03x (priority register %u)",
              c[i].type, c[i].data, got, c[i].dc, c[i].pr);
        got = show(c[i].bpp8, c[i].type, c[i].data, c[i].pr, c[i].cc, 1);
        CHECK(got == 0xF8F8F8, "type %X data %04x: ratio register %u not used (%06x)", c[i].type, c[i].data, c[i].cc, got);
    }
    /* normal shadow: the dot colour data all ones but the lowest bit */
    static const struct { int bpp8; unsigned type; uint16_t data; unsigned pr; int shadow; } s[] = {
        { 0, 0, 0x07FE, 0, 1 }, { 0, 0, 0x01FE, 0, 0 }, { 0, 4, 0x03FE, 0, 1 }, { 0, 7, 0x01FE, 0, 1 }, { 0, 7, 0x00FE, 0, 0 },
        { 1, 8, 0x7E, 0, 1 }, { 1, 9, 0x3E, 0, 1 }, { 1, 12, 0xFE, 1, 1 }, { 1, 12, 0x7E, 0, 0 },   /* type C: bit 7 is also PR0 */
    };
    for (unsigned i = 0; i < sizeof s / sizeof s[0]; i++) {
        uint32_t got = show(s[i].bpp8, s[i].type, s[i].data, s[i].pr, 0, 0);
        CHECK((got == 0x7C7C7C) == s[i].shadow, "type %X data %04x: %06x, normal shadow expected %d",
              s[i].type, s[i].data, got, s[i].shadow);
    }
    /* a transparent shadow needs TPSDSL */
    uint32_t got = show(0, 3, 0x8000, 0, 0, 0);
    CHECK(got == 0xF8F8F8, "transparent shadow without TPSDSL: %06x", got);
    reg2(0x0E2, 0x0120);
    vdp2_render(&S->st, &F);
    CHECK(F.px[0] == 0x7C7C7C, "transparent shadow with TPSDSL: %06x", F.px[0]);
    /* RGB dots with SPCLMD: priority register 0 */
    got = show(0, 0x20, 0x8000 | 0x001F, 0, 0, 0);
    CHECK(got == 0xF80000, "RGB sprite dot %06x", got);
    got = show(0, 0x20, 0x8000 | 0x001F, 1, 0, 0);
    CHECK(got == 0xF8F8F8, "RGB sprite dot does not use priority register 0 (%06x)", got);
    /* dot colour data 0 is transparent even with other bits set */
    got = show(0, 1, (5u << 13) | (2u << 11), 5, 0, 0);
    CHECK(got == 0xF8F8F8, "dot colour data 0 shown (%06x)", got);
    return group_end("types", "priority, ratio and dot colour bits of sprite types 1-F, normal shadow codes per type, RGB dots, transparent code, TPSDSL");
}

/* ---- 7. hi-res and double interlace (step 12, plans/12-homebrew.md) ---- */
static int test_hires_interlace(void)
{
    group_start();
    /* 640 dots: each 16-bit framebuffer word is shown on two dots */
    (void)show(0, 0x20, 0x801F, 0, 0, 0);
    put16(S->st.vdp1_fb[1] + 2, 0x83E0);
    put16(S->st.vdp1_fb[1] + 2 * 300, 0x801F);
    reg2(0x000, 0x8002);
    vdp2_render(&S->st, &F);
    CHECK(F.w == 640 && F.px[0] == 0xF80000 && F.px[1] == 0xF80000 && F.px[2] == 0x00F800 && F.px[3] == 0x00F800,
          "640 dots, 16-bit sprites: %06x %06x %06x %06x (width %u)", F.px[0], F.px[1], F.px[2], F.px[3], F.w);
    CHECK(F.px[600] == 0xF80000 && F.px[601] == 0xF80000 && F.px[602] == 0xF8F8F8,
          "640 dots: dots 600-602 %06x %06x %06x, want framebuffer word 300 twice", F.px[600], F.px[601], F.px[602]);
    /* 640 dots, 8 bits a dot: a word holds two dots, high byte first */
    (void)show(1, 8, 0x05, 0, 0, 0);
    S->st.vdp1_fb[1][1] = 0x06;
    reg2(0x000, 0x8002);
    vdp2_render(&S->st, &F);
    CHECK(F.px[0] == rgb555(5) && F.px[1] == rgb555(6), "640 dots, 8-bit sprites: %06x %06x, want colours 5 and 6", F.px[0], F.px[1]);
    /* double-density interlace: the sprite screen goes by field line */
    (void)show(0, 0x20, 0x801F, 0, 0, 0);
    reg2(0x000, 0x80C0);
    vdp2_render(&S->st, &F);
    CHECK(F.h == 448 && F.px[0] == 0xF80000 && F.px[F.w] == 0xF80000 && F.px[2 * F.w] == 0xF8F8F8,
          "double density: height %u, lines 0-2: %06x %06x %06x", F.h, F.px[0], F.px[F.w], F.px[2 * F.w]);
    /* VDP1 double interlace (FBCR DIE): only lines with bit 0 = DIL, into row y / 2 */
    for (int dil = 0; dil < 2; dil++) {
        fresh();
        const int16_t clip[6] = { 0, 0, 0, 0, 319, 447 };
        table(0x00, 9, 0, 0, clip, 6);
        poly(0x20, 0x801F, 0, 0, 3, 3);
        end(0x40);
        vw(VDP1_FBCR, (uint16_t)(8 | (dil << 2)));
        at(1000);
        vw(VDP1_PTMR, 1);
        CHECK(fb16(0, 0, 0) == 0x801F && fb16(0, 0, 1) == 0x801F && fb16(0, 0, 2) == 0 && fb16(0, 4, 0) == 0,
              "DIL %d: rows 0-2 %04x %04x %04x", dil, fb16(0, 0, 0), fb16(0, 0, 1), fb16(0, 0, 2));
    }
    fresh();
    const int16_t clip[6] = { 0, 0, 0, 0, 319, 447 };
    table(0x00, 9, 0, 0, clip, 6);
    poly(0x20, 0x801F, 0, 1, 0, 1);              /* one dot on line 1 */
    end(0x40);
    vw(VDP1_FBCR, 8);                            /* DIL 0: odd lines are not drawn */
    at(1000);
    vw(VDP1_PTMR, 1);
    CHECK(fb16(0, 0, 0) == 0 && fb16(0, 0, 1) == 0, "DIL 0 drew line 1 (%04x %04x)", fb16(0, 0, 0), fb16(0, 0, 1));
    return group_end("hires-interlace", "640-dot sprites (16 and 8 bits), sprites by field line in double density, FBCR DIE/DIL");
}

/* ---- 8. edge cases (plans/18 A6): negative coordinates, a sprite partly
 * off the left edge with an odd height, high-speed shrink (VDP1 manual,
 * PMOD HSS: a shrunk texture reads only the even dots, or the odd ones
 * with FBCR EOS) ---- */
static void sprite(uint32_t a, uint16_t ctrl, uint16_t pmod, uint32_t src, unsigned w, unsigned h, const int16_t *xy, int n)
{
    table(a, ctrl, 0, 0, xy, n);
    vram16(a + 4, pmod);
    vram16(a + 8, (uint16_t)(src / 8));
    vram16(a + 10, (uint16_t)(((w / 8) << 8) | h));
}
static int test_edges(void)
{
    group_start();
    /* texture at 0x1000, RGB (colour mode 5), 8 x 3: dot (u, v) = 0x8000 | (v << 4) | (u + 1) */
    const uint16_t rgb = 5u << 3, hss = 1u << 12;
    fresh();
    for (unsigned v = 0; v < 3; v++)
        for (unsigned u = 0; u < 8; u++) vram16(0x1000 + (v * 8 + u) * 2, (uint16_t)(0x8000 | (v << 4) | (u + 1)));
    sysclip(0x00);
    poly(0x20, 0x801F, -5, -5, 4, 4);
    const int16_t left[2] = { -4, 10 };
    sprite(0x40, 0, rgb, 0x1000, 8, 3, left, 2);
    const int16_t shrink[6] = { 0, 20, 0, 0, 2, 20 };     /* two corners: 3 dots wide, 1 high */
    sprite(0x60, 1, rgb, 0x1000, 8, 3, shrink, 6);
    sprite(0x80, 1, rgb | hss, 0x1000, 8, 3, (const int16_t[6]){ 10, 20, 0, 0, 12, 20 }, 6);
    end(0xA0);
    at(1000);
    vw(VDP1_PTMR, 1);
    CHECK(fb16(0, 0, 0) == 0x801F && fb16(0, 4, 4) == 0x801F && fb16(0, 5, 4) == 0 && fb16(0, 4, 5) == 0,
          "polygon (-5,-5)-(4,4): (0,0) %04x (4,4) %04x (5,4) %04x", fb16(0, 0, 0), fb16(0, 4, 4), fb16(0, 5, 4));
    CHECK(fb16(0, 0, 10) == 0x8005 && fb16(0, 3, 12) == 0x8028 && fb16(0, 4, 10) == 0 && fb16(0, 0, 13) == 0,
          "sprite at x -4, 8 x 3: (0,10) %04x (3,12) %04x (4,10) %04x (0,13) %04x", fb16(0, 0, 10), fb16(0, 3, 12),
          fb16(0, 4, 10), fb16(0, 0, 13));
    /* 8 dots to 3: u = j * 8 / 3 = 0, 2, 5; with HSS (EOS 0) 0, 2, 4 */
    CHECK(fb16(0, 0, 20) == 0x8001 && fb16(0, 1, 20) == 0x8003 && fb16(0, 2, 20) == 0x8006,
          "shrink without HSS: %04x %04x %04x, want 8001 8003 8006", fb16(0, 0, 20), fb16(0, 1, 20), fb16(0, 2, 20));
    CHECK(fb16(0, 10, 20) == 0x8001 && fb16(0, 11, 20) == 0x8003 && fb16(0, 12, 20) == 0x8005,
          "HSS, EOS 0: %04x %04x %04x, want 8001 8003 8005", fb16(0, 10, 20), fb16(0, 11, 20), fb16(0, 12, 20));
    fresh();
    for (unsigned u = 0; u < 8; u++) vram16(0x1000 + u * 2, (uint16_t)(0x8000 | (u + 1)));
    sysclip(0x00);
    sprite(0x20, 1, rgb | hss, 0x1000, 8, 1, (const int16_t[6]){ 10, 20, 0, 0, 12, 20 }, 6);
    end(0x40);
    vw(VDP1_FBCR, 0x10);                         /* EOS: the odd dots */
    at(1000);
    vw(VDP1_PTMR, 1);
    CHECK(fb16(0, 10, 20) == 0x8002 && fb16(0, 11, 20) == 0x8004 && fb16(0, 12, 20) == 0x8006,
          "HSS, EOS 1: %04x %04x %04x, want 8002 8004 8006", fb16(0, 10, 20), fb16(0, 11, 20), fb16(0, 12, 20));
    /* plans/23: 16-bit textures by their top two bits: 00 is transparent, 01
     * an end code, not just 0000 and 7FFF (Sonic X-treme) */
    static const uint16_t px[8] = { 0x8001, 0x2800, 0x3FFF, 0xC002, 0x4000, 0x8003, 0x6123, 0x8004 };
    fresh();
    for (unsigned u = 0; u < 8; u++) vram16(0x1000 + u * 2, px[u]);
    sysclip(0x00);
    sprite(0x20, 0, rgb, 0x1000, 8, 1, (const int16_t[2]){ 0, 5 }, 2);
    sprite(0x40, 0, rgb | 0x40, 0x1000, 8, 1, (const int16_t[2]){ 0, 6 }, 2);      /* SPD: drawn all the same */
    sprite(0x60, 0, rgb | 0x80, 0x1000, 8, 1, (const int16_t[2]){ 0, 7 }, 2);      /* ECD: no end codes */
    end(0x80);
    at(1000);
    vw(VDP1_PTMR, 1);
    static const uint16_t want[3][8] = { { 0x8001, 0, 0, 0xC002, 0, 0x8003, 0, 0 },
                                         { 0x8001, 0x2800, 0x3FFF, 0xC002, 0, 0x8003, 0, 0 },
                                         { 0x8001, 0, 0, 0xC002, 0x4000, 0x8003, 0x6123, 0x8004 } };
    for (unsigned y = 0; y < 3; y++)
        for (unsigned x = 0; x < 8; x++)
            CHECK(fb16(0, x, 5 + y) == want[y][x], "16-bit texture dot %u, case %u: %04x, want %04x", x, y, fb16(0, x, 5 + y), want[y][x]);
    return group_end("edges", "16-bit transparent dots and end codes, negative coordinates, a sprite off the left edge with an odd height, high-speed shrink with EOS 0 and 1");
}

int main(void)
{
    S = malloc(sizeof *S);
    int bad = 0;
    bad += test_registers();
    bad += test_timing();
    bad += test_clip_time();
    bad += test_fields();
    bad += test_erase();
    bad += test_maths();
    bad += test_types();
    bad += test_hires_interlace();
    bad += test_edges();
    free(S);
    return bad ? 1 : 0;
}
