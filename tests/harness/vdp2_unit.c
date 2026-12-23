/* Exact-value tests of the VDP2: display timing, registers, colour RAM,
 * and small renderer cases (colour maths, window edges, pattern names),
 * called from C without a CPU program. See plans/06-vdp2-display.md.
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
    if (fails_in_group) printf("FAIL vdp2-unit/%s: %d problem(s); first: %s\n", name, fails_in_group, first_fail);
    else printf("PASS vdp2-unit/%s: %s\n", name, desc);
    return fails_in_group != 0;
}

static Saturn *S;
static uint8_t *regs(void) { return S->st.vdp2_regs; }
static void reg(uint32_t off, uint16_t v) { regs()[off] = (uint8_t)(v >> 8); regs()[off + 1] = (uint8_t)v; }
static void vram16(uint32_t a, uint16_t v) { S->st.vdp2_vram[a] = (uint8_t)(v >> 8); S->st.vdp2_vram[a + 1] = (uint8_t)v; }
static void cram16(uint32_t a, uint16_t v) { S->st.vdp2_cram[a] = (uint8_t)(v >> 8); S->st.vdp2_cram[a + 1] = (uint8_t)v; }

/* ---- 1. display timing ---- */

/* Run the timing from power-on until `frames` V-blank OUTs, recording the
 * time of each kind of event. */
typedef struct { uint64_t vbin[4], vbout[4]; unsigned nvbin, nvbout, hbl; uint64_t first_hbl, second_hbl; } Trace;

static Trace run_timing(Vdp2Timing *v, unsigned frames, void (*mid)(void))
{
    Trace tr;
    memset(&tr, 0, sizeof tr);
    while (tr.nvbout < frames) {
        uint64_t t = vdp2_next(v);
        unsigned a = vdp2_event(v, regs());
        if (a & VDP2_ACT_HBLANK_IN) {
            if (tr.hbl == 0) tr.first_hbl = t;
            if (tr.hbl == 1) tr.second_hbl = t;
            tr.hbl++;
        }
        if ((a & VDP2_ACT_VBLANK_IN) && tr.nvbin < 4) tr.vbin[tr.nvbin++] = t;
        if (a & VDP2_ACT_VBLANK_OUT) { if (tr.nvbout < 4) tr.vbout[tr.nvbout] = t; tr.nvbout++; if (mid) mid(); }
    }
    return tr;
}

static void to_352(void) { reg(VDP2_TVMD, 0x8001); }

static int test_timing(void)
{
    group_start();
    Vdp2Timing v;
    memset(regs(), 0, 0x200);

    /* NTSC 320 x 224: 1708 cycles a line, H-blank IN 1280 in, 263 lines */
    vdp2_reset(&v, regs(), 0, 0);
    Trace t = run_timing(&v, 2, NULL);
    CHECK(t.first_hbl == 1280, "first H-blank IN at %llu, want 1280", (unsigned long long)t.first_hbl);
    CHECK(t.second_hbl == 1708 + 1280, "second H-blank IN at %llu", (unsigned long long)t.second_hbl);
    CHECK(t.vbin[0] == 224ull * 1708, "V-blank IN at %llu, want %u", (unsigned long long)t.vbin[0], 224u * 1708);
    /* plans/18: V-blank OUT comes with the last line (262), not line 0 */
    CHECK(t.vbout[0] == 262ull * 1708, "V-blank OUT at %llu, want %u", (unsigned long long)t.vbout[0], 262u * 1708);
    CHECK(t.vbin[1] - t.vbin[0] == 263ull * 1708, "frame length %llu", (unsigned long long)(t.vbin[1] - t.vbin[0]));
    CHECK(t.hbl == 2 * 263 - 1, "%u H-blanks up to the second V-blank OUT, want %u", t.hbl, 2 * 263 - 1);
    CHECK(v.frames == 2, "frame counter %u, want 2", v.frames);

    /* 240 lines: V-blank IN on line 240 */
    reg(VDP2_TVMD, 0x8010);
    vdp2_reset(&v, regs(), 0, 0);
    t = run_timing(&v, 1, NULL);
    CHECK(t.vbin[0] == 240ull * 1708, "240 lines: V-blank IN at %llu", (unsigned long long)t.vbin[0]);

    /* PAL: 313 lines */
    reg(VDP2_TVMD, 0x8000);
    vdp2_reset(&v, regs(), 1, 0);
    t = run_timing(&v, 1, NULL);
    CHECK(t.vbout[0] == 312ull * 1708, "PAL: V-blank OUT at %llu", (unsigned long long)t.vbout[0]);

    /* 352 dots: 1820 cycles a line, H-blank IN 1408 in */
    reg(VDP2_TVMD, 0x8001);
    vdp2_reset(&v, regs(), 0, 0);
    t = run_timing(&v, 1, NULL);
    CHECK(t.first_hbl == 1408, "352: first H-blank IN at %llu", (unsigned long long)t.first_hbl);
    CHECK(t.vbout[0] == 262ull * 1820, "352: V-blank OUT at %llu", (unsigned long long)t.vbout[0]);

    /* a mode change during a frame waits for the next frame */
    reg(VDP2_TVMD, 0x8000);
    vdp2_reset(&v, regs(), 0, 0);
    (void)vdp2_event(&v, regs());                      /* line 0 H-blank IN */
    to_352();
    t = run_timing(&v, 2, NULL);
    CHECK(t.vbout[0] == 262ull * 1708, "mode change: first frame still 1708 a line (%llu)", (unsigned long long)t.vbout[0]);
    CHECK(t.vbout[1] - t.vbout[0] == 1708ull + 262ull * 1820, "mode change: next frame 1820 a line (%llu)",
          (unsigned long long)(t.vbout[1] - t.vbout[0]));
    return group_end("timing", "line and frame lengths for 320/352 dots, 224/240 lines, NTSC/PAL; mode changes wait for the next frame");
}

/* ---- 2. TVSTAT, HCNT, VCNT, read-only and write-only registers ---- */

/* advance the timing to the start of `line` + `cycles` */
static uint64_t goto_line(Vdp2Timing *v, unsigned line, unsigned cycles)
{
    while (v->line != line || v->hblank) (void)vdp2_event(v, regs());
    return v->line_start + cycles;
}

static int test_status(void)
{
    group_start();
    Vdp2Timing v;
    memset(regs(), 0, 0x200);
    reg(VDP2_TVMD, 0x8000);
    vdp2_reset(&v, regs(), 0, 0);

    uint64_t t = goto_line(&v, 10, 400);
    CHECK(vdp2_read(&v, regs(), VDP2_TVSTAT, t) == 0x0002, "TVSTAT in shown dots: %04X, want 0002", vdp2_read(&v, regs(), VDP2_TVSTAT, t));
    t = v.line_start + 1280;
    CHECK(vdp2_read(&v, regs(), VDP2_TVSTAT, t) == 0x0006, "TVSTAT at H-blank: %04X, want 0006", vdp2_read(&v, regs(), VDP2_TVSTAT, t));
    reg(VDP2_TVMD, 0x0000);
    t = v.line_start + 400;
    CHECK(vdp2_read(&v, regs(), VDP2_TVSTAT, t) == 0x000A, "TVSTAT with DISP 0: %04X, want 000A", vdp2_read(&v, regs(), VDP2_TVSTAT, t));
    reg(VDP2_TVMD, 0x8000);

    /* HV counters: latched by reading EXTEN when EXLTEN = 0 */
    t = goto_line(&v, 5, 100 * 4 + 3);
    (void)vdp2_read(&v, regs(), VDP2_EXTEN, t);
    CHECK(vdp2_read(&v, regs(), VDP2_VCNT, t) == 5, "VCNT %u, want 5", vdp2_read(&v, regs(), VDP2_VCNT, t));
    CHECK(vdp2_read(&v, regs(), VDP2_HCNT, t) == 200, "HCNT %u, want 200 (dot 100 in bits 9-1)", vdp2_read(&v, regs(), VDP2_HCNT, t));
    /* later reads of HCNT/VCNT alone keep the latched values */
    t = goto_line(&v, 7, 0);
    CHECK(vdp2_read(&v, regs(), VDP2_VCNT, t) == 5, "VCNT changed without a latch: %u", vdp2_read(&v, regs(), VDP2_VCNT, t));
    /* EXLTEN = 1: reading EXTEN does not latch */
    reg(VDP2_EXTEN, 0x0200);
    (void)vdp2_read(&v, regs(), VDP2_EXTEN, t);
    CHECK(vdp2_read(&v, regs(), VDP2_VCNT, t) == 5, "EXLTEN 1 still latched: VCNT %u", vdp2_read(&v, regs(), VDP2_VCNT, t));
    reg(VDP2_EXTEN, 0);

    /* V-blank lines */
    t = goto_line(&v, 230, 10);
    CHECK(vdp2_read(&v, regs(), VDP2_TVSTAT, t) == 0x000A, "TVSTAT in V-blank: %04X, want 000A", vdp2_read(&v, regs(), VDP2_TVSTAT, t));

    /* PAL bit */
    vdp2_reset(&v, regs(), 1, 0);
    CHECK((vdp2_read(&v, regs(), VDP2_TVSTAT, 10) & 1) == 1, "PAL bit not set");

    /* TVSTAT, HCNT, VCNT are read only; VRSIZE keeps only bit 15, version 0 */
    vdp2_write(regs(), VDP2_TVSTAT, 0xFFFF);
    vdp2_write(regs(), VDP2_VRSIZE, 0xFFFF);
    CHECK(regs()[VDP2_TVSTAT] == 0 && regs()[VDP2_TVSTAT + 1] == 0, "TVSTAT write was stored");
    CHECK(vdp2_read(&v, regs(), VDP2_VRSIZE, 10) == 0x8000, "VRSIZE reads %04X, want 8000", vdp2_read(&v, regs(), VDP2_VRSIZE, 10));
    return group_end("status", "TVSTAT bits, HCNT/VCNT latching by EXTEN, EXLTEN, read-only registers, VRSIZE");
}

/* ---- 2b. interlace (step 12, plans/12-homebrew.md) ---- */
static int test_interlace(void)
{
    group_start();
    Vdp2Timing v;
    memset(regs(), 0, 0x200);
    /* not interlaced: ODD stays 1, every frame 263 lines */
    reg(VDP2_TVMD, 0x8000);
    vdp2_reset(&v, regs(), 0, 0);
    Trace t = run_timing(&v, 3, NULL);
    CHECK(t.vbout[1] - t.vbout[0] == 263ull * 1708 && t.vbout[2] - t.vbout[1] == 263ull * 1708, "non-interlaced frame lengths");
    CHECK(vdp2_read(&v, regs(), VDP2_TVSTAT, v.line_start + 10) & 2, "non-interlaced: ODD not 1");
    /* double density: fields of 263 and 262 lines, ODD flips at each */
    reg(VDP2_TVMD, 0x80C0);
    vdp2_reset(&v, regs(), 0, 0);
    uint64_t t0 = goto_line(&v, 5, 400);
    unsigned odd0 = (vdp2_read(&v, regs(), VDP2_TVSTAT, t0) >> 1) & 1;
    (void)vdp2_read(&v, regs(), VDP2_EXTEN, t0);
    unsigned vc0 = vdp2_read(&v, regs(), VDP2_VCNT, t0);
    CHECK(odd0 == 0 && vc0 == 11, "first field: ODD %u, VCNT at line 5 = %u, want 0 and 11", odd0, vc0);
    while (v.line == 5) (void)vdp2_event(&v, regs());
    t0 = goto_line(&v, 5, 400);                  /* the same line of the next field */
    unsigned odd1 = (vdp2_read(&v, regs(), VDP2_TVSTAT, t0) >> 1) & 1;
    (void)vdp2_read(&v, regs(), VDP2_EXTEN, t0);
    unsigned vc1 = vdp2_read(&v, regs(), VDP2_VCNT, t0);
    CHECK(odd1 == 1 && vc1 == 10, "second field: ODD %u, VCNT at line 5 = %u, want 1 and 10", odd1, vc1);
    vdp2_reset(&v, regs(), 0, 0);
    t = run_timing(&v, 3, NULL);
    /* (V-blank OUT on each field's last line: 262 in, then 262 and 263 apart) */
    CHECK(t.vbout[0] == 262ull * 1708 && t.vbout[1] - t.vbout[0] == 262ull * 1708 && t.vbout[2] - t.vbout[1] == 263ull * 1708,
          "field lengths %llu %llu %llu lines", (unsigned long long)(t.vbout[0] / 1708),
          (unsigned long long)((t.vbout[1] - t.vbout[0]) / 1708), (unsigned long long)((t.vbout[2] - t.vbout[1]) / 1708));
    /* single-density interlace: ODD flips, VCNT is the plain line */
    reg(VDP2_TVMD, 0x8080);
    vdp2_reset(&v, regs(), 0, 0);
    t0 = goto_line(&v, 5, 400);
    (void)vdp2_read(&v, regs(), VDP2_EXTEN, t0);
    CHECK(vdp2_read(&v, regs(), VDP2_VCNT, t0) == 5 && !(vdp2_read(&v, regs(), VDP2_TVSTAT, t0) & 2),
          "single density: VCNT %u", vdp2_read(&v, regs(), VDP2_VCNT, t0));
    return group_end("interlace", "ODD flag per field, 263/262-line fields, VCNT doubled in double density, single density and progressive unchanged");
}

/* ---- 3. colour RAM through the bus ---- */
static int test_cram(void)
{
    group_start();
    saturn_init(S, 16);
    const SH2Bus *b = &S->d.ext;
    b->wr16(b->ctx, 0x25F00010, 0x1234);                  /* mode 0: mirrored */
    CHECK(b->rd16(b->ctx, 0x25F00810) == 0x1234, "mode 0: no mirror (%04X)", b->rd16(b->ctx, 0x25F00810));
    b->wr16(b->ctx, 0x25F80000 + 0x0E, 0x1000);           /* RAMCTL: mode 1 */
    b->wr16(b->ctx, 0x25F00020, 0x5678);
    CHECK(b->rd16(b->ctx, 0x25F00820) == 0, "mode 1: mirrored (%04X)", b->rd16(b->ctx, 0x25F00820));
    b->wr16(b->ctx, 0x25F00830, 0x9ABC);                  /* second half write stays there */
    CHECK(b->rd16(b->ctx, 0x25F00030) == 0, "mode 1: second half write copied to first");
    unsigned before = S->st.bad_width_writes;
    b->wr8(b->ctx, 0x25F80001, 0x55);                     /* byte write to a register */
    CHECK(S->st.bad_width_writes == before + 1, "byte register write not counted");
    return group_end("cram", "colour RAM mode 0 mirrors writes to the second half, mode 1 does not; byte register writes counted");
}

/* ---- 4. small pictures ---- */

/* NBG0: 16-colour 1x1 cells, 1-word names, page at 0x4000, every name
 * `name`; character 1 every dot 1, character 2 dots 1-8 by column. */
static void scene(uint16_t name)
{
    saturn_init(S, 16);
    for (uint32_t a = 0x20; a < 0x40; a += 2) vram16(a, 0x1111);
    for (uint32_t r = 0; r < 8; r++) { vram16(0x40 + 4 * r, 0x1234); vram16(0x42 + 4 * r, 0x5678); }
    for (uint32_t a = 0x4000; a < 0x6000; a += 2) vram16(a, name);
    reg(0x020, 0x0001);                          /* BGON NBG0 */
    reg(0x030, 0x8000);                          /* 1-word names */
    reg(0x040, 0x0202); reg(0x042, 0x0202);
    reg(0x078, 1); reg(0x07C, 1);                /* increments 1.0 */
    reg(0x0F8, 0x0001);                          /* priority 1 */
    reg(0x000, 0x8000);
}
static uint32_t px(unsigned x, unsigned y) { vdp2_render(&S->st, &S->frame); return S->frame.px[y * S->frame.w + x]; }

static int test_render(void)
{
    group_start();

    /* colour calculation: NBG0 colour (0x80, 0x40, 0x00) over back (0x00, 0x40, 0xF8) */
    static const struct { unsigned ratio; int add; uint32_t want; } cc[] = {
        { 0,  0, 0x7C4007 },     /* (a*31 + b*1) >> 5 */
        { 15, 0, 0x40407C },     /* (a*16 + b*16) >> 5 */
        { 31, 0, 0x0040F8 },     /* (a*0 + b*32) >> 5 */
        { 0,  1, 0x8080F8 },     /* add */
    };
    for (unsigned i = 0; i < sizeof cc / sizeof cc[0]; i++) {
        scene(1);
        cram16(2, (uint16_t)(0x10 | (0x08 << 5)));   /* colour 1: R 0x80, G 0x40 */
        vram16(0, (uint16_t)((0x08 << 5) | (0x1F << 10)));   /* back: G 0x40, B 0xF8 */
        reg(0x0EC, (uint16_t)(0x0001 | (cc[i].add ? 0x0100 : 0)));
        reg(0x108, (uint16_t)cc[i].ratio);
        uint32_t c = px(5, 5);
        CHECK(c == cc[i].want, "colour calc ratio %u add %d: %06X, want %06X", cc[i].ratio, cc[i].add, c, cc[i].want);
    }
    /* add saturates */
    scene(1);
    cram16(2, 0x7FFF);
    vram16(0, 0x7FFF);
    reg(0x0EC, 0x0101);
    CHECK(px(0, 0) == 0xFFFFFF, "add: %06X, want FFFFFF (saturated)", px(0, 0));

    /* colour offset: 9-bit signed, clamped */
    scene(1);
    cram16(2, (uint16_t)(0x10 | (0x10 << 5) | (0x10 << 10)));   /* 0x80 each */
    reg(0x110, 0x0001);                           /* CLOFEN NBG0, offset A */
    reg(0x114, 0x0100); reg(0x116, 0x00FF); reg(0x118, 0x01C0);  /* -256, +255, -64 */
    CHECK(px(0, 0) == 0x00FF40, "offset: %06X, want 00FF40", px(0, 0));

    /* window W0 x 10-20 (normal mode registers x2), y 3-5, inside hidden */
    scene(1);
    cram16(2, 0x001F);
    reg(0x0C0, 20); reg(0x0C2, 3); reg(0x0C4, 40); reg(0x0C6, 5);
    reg(0x0D0, 0x0002);
    CHECK(px(9, 3) == 0xF80000 && px(21, 3) == 0xF80000, "window: dots beside it hidden");
    CHECK(px(10, 3) == 0 && px(20, 5) == 0, "window: border dots shown");
    CHECK(px(10, 2) == 0xF80000 && px(10, 6) == 0xF80000, "window: lines above/below hidden");
    reg(0x0C0, 42);                               /* start after end: no inside at all */
    CHECK(px(15, 4) == 0xF80000, "window with start > end hides dots");
    reg(0x0C0, 20); reg(0x0D0, 0x0003);           /* outside */
    CHECK(px(15, 4) == 0xF80000 && px(9, 4) == 0, "window outside area wrong");

    /* pattern names: character 2 (dots 1-8 along a row), palette 3, flips */
    static const struct { uint16_t name; unsigned x; unsigned dot; } pn[] = {
        { 0x3002, 0, 1 }, { 0x3002, 7, 8 },          /* no flip */
        { 0x3402, 0, 8 }, { 0x3402, 7, 1 },          /* horizontal flip */
        { 0x3802, 2, 3 },                            /* vertical flip: same row data */
    };
    for (unsigned i = 0; i < sizeof pn / sizeof pn[0]; i++) {
        scene(pn[i].name);
        for (unsigned k = 1; k <= 8; k++) cram16(2 * (0x30 + k), (uint16_t)k);   /* palette 3: red = k*8 */
        uint32_t c = px(pn[i].x, 1);
        CHECK(c == (uint32_t)(pn[i].dot * 8) << 16, "name %04X at x %u: %06X, want dot %u", pn[i].name, pn[i].x, c, pn[i].dot);
    }
    /* 2-word names: palette in bits 22-16, flips in 31-30, character in 14-0 */
    scene(0);
    reg(0x030, 0x0000);
    reg(0x040, 0x0101); reg(0x042, 0x0101);      /* 2-word pages are 0x4000 bytes: page 1 */
    for (uint32_t a = 0x4000; a < 0x8000; a += 4) { vram16(a, 0x4005); vram16(a + 2, 0x0002); }   /* HF, palette 5 */
    for (unsigned k = 1; k <= 8; k++) cram16(2 * (0x50 + k), (uint16_t)(k << 5));
    CHECK(px(0, 0) == (8u * 8) << 8, "2-word name: %06X, want dot 8 of palette 5", px(0, 0));
    /* double density: 448 lines, windows ignore bit 0 of Y */
    scene(1);
    cram16(2, 0x001F);
    reg(0x000, 0x80C0);
    reg(0x0C0, 20); reg(0x0C2, 3); reg(0x0C4, 40); reg(0x0C6, 5);
    reg(0x0D0, 0x0002);
    vdp2_render(&S->st, &S->frame);
    CHECK(S->frame.h == 448, "double density: %u lines, want 448", S->frame.h);
    CHECK(px(10, 2) == 0 && px(10, 5) == 0, "double density window: lines 2 and 5 not inside (%06X %06X)", px(10, 2), px(10, 5));
    CHECK(px(10, 1) == 0xF80000 && px(10, 6) == 0xF80000, "double density window: lines 1 and 6 inside");
    return group_end("render", "colour ratio and add, saturation, signed colour offset, window borders and empty windows, pattern names and flips, double-density height and windows");
}

/* ---- 5. VRAM access timing (plans/20; off unless vdp2_vram_access) ----
 * scene(1) with character 0 full of dot 2 instead of nothing, so a name
 * that reads 0 shows as colour 2 (green) and the real one as colour 1 (red). */
static void access_scene(void)
{
    scene(1);
    for (uint32_t a = 0; a < 0x20; a += 2) vram16(a, 0x2222);
    reg(0x0AC, 0x0003); reg(0x0AE, 0x0000);      /* the back colour from 0x60000, black */
    cram16(2, 0x001F); cram16(4, 0x03E0);
    for (uint32_t r = 0x010; r < 0x020; r += 2) reg(r, 0xFFFF);
}
enum { RED = 0xF80000, GREEN = 0x00F800 };

static int test_access(void)
{
    group_start();
    access_scene();
    CHECK(px(0, 0) == RED, "off: %06X", px(0, 0));
    vdp2_vram_access = 1;
    CHECK(px(0, 0) == 0, "no slots: %06X, want nothing", px(0, 0));
    reg(0x010, 0x04FF);
    CHECK(px(0, 0) == RED, "name and dot slots: %06X", px(0, 0));
    reg(0x010, 0x4FFF);
    CHECK(px(0, 0) == GREEN, "no name slot: %06X, want character 0", px(0, 0));
    reg(0x010, 0x0FFF);
    CHECK(px(0, 0) == 0, "no dot slot: %06X, want nothing", px(0, 0));
    reg(0x010, 0x15FF);                          /* NBG1's slots */
    CHECK(px(0, 0) == 0, "another screen's slots: %06X", px(0, 0));
    reg(0x020, 0x0002); reg(0x032, 0x8000); reg(0x044, 0x0202); reg(0x046, 0x0202);
    reg(0x088, 1); reg(0x08C, 1); reg(0x0F8, 0x0100);
    CHECK(px(0, 0) == RED, "NBG1 with its slots: %06X", px(0, 0));
    /* T4-T7 do not count in the high resolutions */
    access_scene();
    reg(0x012, 0x04FF);
    CHECK(px(0, 0) == RED, "slots T4 and T5: %06X", px(0, 0));
    reg(0x000, 0x8002);
    CHECK(px(0, 0) == 0, "slots T4 and T5 at 640: %06X", px(0, 0));
    /* names in A1: A0's slots when bank A is whole, its own when divided */
    access_scene();
    for (uint32_t a = 0x20000; a < 0x22000; a += 2) vram16(a, 1);
    reg(0x040, 0x1010); reg(0x042, 0x1010);
    reg(0x010, 0x04FF);
    CHECK(px(0, 0) == RED, "bank A whole: %06X", px(0, 0));
    reg(0x00E, 0x0100);
    CHECK(px(0, 0) == GREEN, "bank A divided, no slot in A1: %06X", px(0, 0));
    reg(0x014, 0x0FFF);
    CHECK(px(0, 0) == RED, "bank A divided, a slot in A1: %06X", px(0, 0));
    /* a bank RBG0 uses is closed to the others */
    reg(0x020, 0x0011); reg(0x00E, 0x0100 | 2 << 2);
    CHECK(px(0, 0) == GREEN, "A1 used by RBG0: %06X", px(0, 0));
    /* RBG0 itself: dots from A0, names from A1 */
    reg(0x020, 0x0010); reg(0x038, 0x8000); reg(0x0FC, 1);
    for (uint32_t r = 0x050; r < 0x070; r += 2) reg(r, 0x1010);
    reg(0x00E, 0x0100 | 2 << 2 | 3);
    CHECK(px(0, 0) == RED, "RBG0: %06X", px(0, 0));
    reg(0x00E, 0x0100 | 3);
    CHECK(px(0, 0) == GREEN, "RBG0 without its names: %06X", px(0, 0));
    reg(0x00E, 0x0100 | 2 << 2);
    CHECK(px(0, 0) == 0, "RBG0 without its dots: %06X", px(0, 0));
    /* a coefficient table in B0 that says "transparent" everywhere */
    for (uint32_t a = 0x40000; a < 0x50000; a += 4) vram16(a, 0x8000);
    reg(0x0B4, 0x0001); reg(0x0B6, 0x0001);
    reg(0x00E, 0x0300 | 1 << 4 | 2 << 2 | 3);
    CHECK(px(0, 0) == 0, "coefficients: %06X, want nothing", px(0, 0));
    reg(0x00E, 0x0300 | 2 << 2 | 3);
    CHECK(px(0, 0) == RED, "coefficients without access: %06X", px(0, 0));
    /* the vertical cell scroll table, in B1 (whole bank B: B0's slots): one cell down */
    access_scene();
    for (uint32_t a = 0x4080; a < 0x4100; a += 2) vram16(a, 2);
    for (uint32_t a = 0x68000; a < 0x68100; a += 4) vram16(a, 8);
    reg(0x010, 0x04FF); reg(0x09A, 0x0001); reg(0x09C, 0x0003); reg(0x09E, 0x4000);
    CHECK(px(1, 0) == RED, "cell scroll without a slot: %06X", px(1, 0));
    reg(0x018, 0xCFFF);
    CHECK(px(1, 0) == GREEN, "cell scroll with its slot: %06X", px(1, 0));
    vdp2_vram_access = 0;
    /* plans/23: which entry of the table a column gets depends on the slots:
     * read in T0 or T1 for this column, in T2 for the next, later for the one
     * after; two slots step over every other entry (Mega Man 8). One entry
     * moves its column a cell down: which column is green? */
    static const struct { uint16_t lo, hi; unsigned entry, col; } v[] = {
        { 0xCFFF, 0xFFFF, 3, 3 }, { 0xFCFF, 0xFFFF, 3, 3 }, { 0xFFCF, 0xFFFF, 3, 4 }, { 0xFFFC, 0xFFFF, 3, 5 },
        { 0xFFFF, 0xCFFF, 3, 5 }, { 0xCCFF, 0xFFFF, 7, 3 }, { 0xFFFF, 0xFFFF, 3, 3 } };
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++) {
        access_scene();
        for (uint32_t a = 0x4080; a < 0x4100; a += 2) vram16(a, 0);
        for (uint32_t a = 0x68000; a < 0x68200; a += 2) vram16(a, 0);
        vram16(0x68000u + 4 * v[i].entry, 8);
        reg(0x09A, 0x0001); reg(0x09C, 0x0003); reg(0x09E, 0x4000);
        reg(0x018, v[i].lo); reg(0x01A, v[i].hi);
        for (unsigned c = 0; c < 8; c++)
            CHECK(px(8 * c + 4, 0) == (c == v[i].col ? GREEN : RED), "cell scroll slots %04X %04X, entry %u: column %u is %06X",
                  v[i].lo, v[i].hi, v[i].entry, c, px(8 * c + 4, 0));
    }
    /* columns go with the cells when the screen is scrolled sideways */
    reg(0x070, 3);
    CHECK(px(8 * 3 - 4, 0) == RED && px(8 * 3 - 3 + 7, 0) == GREEN && px(8 * 3 - 3 + 8, 0) == RED, "columns of a screen 3 dots to the left: %06X %06X %06X",
          px(8 * 3 - 4, 0), px(8 * 3 - 3 + 7, 0), px(8 * 3 - 3 + 8, 0));
    return group_end("access", "VRAM access timing on: names, dots, coefficients and cell scroll need their slots, divided banks, 640 dots, RBG0's banks; off: everything is read");
}

/* ---- 6. the screen-over character (RxOVR 1) ----
 * RBG0 with its whole picture outside the map: 2x2 cells, each of its own
 * colour, with one more dot in the top left corner. */
static int test_over_character(void)
{
    static const uint32_t col[6] = { 0, 0xF80000, 0x00F800, 0x0000F8, 0xF800F8, 0xF8F800 };
    group_start();
    scene(0);
    for (uint32_t c = 0; c < 4; c++)
        for (uint32_t a = 0; a < 0x20; a += 2) vram16(0x80 + 0x20 * c + a, (uint16_t)(0x1111 * (c + 1)));
    vram16(0x80, 0x5111);
    cram16(2, 0x001F); cram16(4, 0x03E0); cram16(6, 0x7C00); cram16(8, 0x7C1F); cram16(10, 0x03FF);
    reg(0x020, 0x0010); reg(0x02A, 0x0100); reg(0x038, 0x8000); reg(0x0FC, 1);
    reg(0x03A, 0x0400);
    reg(0x0BC, 0x0003); reg(0x0BE, 0x8000);      /* the rotation table at 0x70000: no turn, x from 2048 */
    vram16(0x70000, 2048);
    static const uint16_t one[] = { 0x10, 0x14, 0x1C, 0x2C, 0x4C, 0x50 };   /* DYst, DX, A, E, kx, ky: 1.0 */
    for (unsigned i = 0; i < 6; i++) vram16(0x70000u + one[i], 1);
    /* where the corner dot and the cells go for each flip */
    static const struct { uint16_t flip; unsigned x, y, cell[4]; } f[4] = {
        { 0x0000, 0, 0, { 1, 2, 3, 4 } }, { 0x0400, 15, 0, { 2, 1, 4, 3 } },
        { 0x0800, 0, 15, { 3, 4, 1, 2 } }, { 0x0C00, 15, 15, { 4, 3, 2, 1 } } };
    for (unsigned i = 0; i < 4; i++) {
        reg(0x0B8, (uint16_t)(1 | f[i].flip));
        CHECK(px(f[i].x, f[i].y) == col[5], "flip %04X: corner dot %06X", f[i].flip, px(f[i].x, f[i].y));
        for (unsigned c = 0; c < 4; c++) {
            unsigned x = 16 + 4 + 8 * (c & 1), y = 32 + 4 + 8 * (c >> 1);   /* it repeats every 16 dots */
            CHECK(px(x, y) == col[f[i].cell[c]], "flip %04X: cell %u is %06X", f[i].flip, c, px(x, y));
        }
    }
    return group_end("over-character", "the repeated character outside a rotation screen: 2x2 cells in order, both flips");
}

int main(void)
{
    S = malloc(sizeof *S);
    int bad = 0;
    bad += test_timing();
    bad += test_status();
    bad += test_interlace();
    bad += test_cram();
    bad += test_render();
    bad += test_access();
    bad += test_over_character();
    free(S);
    return bad ? 1 : 0;
}
