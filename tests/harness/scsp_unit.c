/* Exact-value tests of the SCSP, called from C (scsp.h) and through the
 * Saturn bus: register widths and read-back, key on/off, waveforms, pitch,
 * interpolation, every loop mode, envelopes, levels, pan and sends, the
 * sound stack and FM, LFOs, timers, interrupts, the SCSP DMA, the DSP,
 * and on the machine: the SCU sound request at exact times and the 68000
 * running a program in step with the master. The expected values come
 * from the SCSP manual and plans/09-scsp-68k.md, worked out by hand.
 * Prints one PASS or FAIL line per group.
 */
#include "../../runtime/saturn/saturn.h"
#include "../../tools/m68kasm/m68kasm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails_in_group;
static char first_fail[512];

static int verbose;   /* SCSP_UNIT_VERBOSE=1: print every problem */
#define CHECK(cond, ...) do { if (!(cond)) { \
        if (verbose) { printf("  problem: "); printf(__VA_ARGS__); printf("\n"); } \
        if (!fails_in_group++) snprintf(first_fail, sizeof first_fail, __VA_ARGS__); } } while (0)

static void group_start(void) { fails_in_group = 0; first_fail[0] = 0; }
static int group_end(const char *name, const char *desc)
{
    if (fails_in_group) printf("FAIL scsp-unit/%s: %d problem(s); first: %s\n", name, fails_in_group, first_fail);
    else printf("PASS scsp-unit/%s: %s\n", name, desc);
    return fails_in_group != 0;
}

/* ---- the SCSP alone ---- */

static ScspState *A;
static uint8_t ram[0x80000];
static int16_t out[2];

static void fresh(void)
{
    scsp_reset(A);
    memset(ram, 0, sizeof ram);
}
static int  w(uint32_t a, uint16_t v) { return scsp_write(A, ram, a, v, 0xFFFF, 0); }
static int  wm(uint32_t a, uint16_t v) { return scsp_write(A, ram, a, v, 0xFFFF, 1); }
static uint16_t r(uint32_t a) { return scsp_read(A, a); }
static int  smp(void) { return scsp_sample(A, ram, out); }
static void run(int n) { for (int i = 0; i < n; i++) smp(); }
static void put16(uint32_t a, uint16_t v) { ram[a] = (uint8_t)(v >> 8); ram[a + 1] = (uint8_t)v; }
static uint16_t get16(uint32_t a) { return (uint16_t)(ram[a] << 8 | ram[a + 1]); }

/* slot register word k (0-11) of slot n */
static uint16_t sreg(int n, int k) { return A->reg[n * 16 + k]; }
static void sset(int n, int k, uint16_t v) { w((uint32_t)(n * 0x20 + k * 2), v); }
/* change bits [lo, lo+bits) of a slot word */
static void sfield(int n, int k, int lo, int bits, unsigned v)
{
    uint16_t m = (uint16_t)(((1u << bits) - 1u) << lo);
    sset(n, k, (uint16_t)((sreg(n, k) & ~m) | ((v << lo) & m)));
}

/* a slot playing 16-bit (or 8-bit) samples at SA with a loop; full level,
 * straight to the output (DISDL 7, centre), MVOL 15 */
static void slot_setup(int n, uint32_t sa, unsigned lpctl, unsigned lsa, unsigned lea, int pcm8, int sdir)
{
    sset(n, 0, (uint16_t)((lpctl << 5) | (pcm8 ? 0x10u : 0) | (sa >> 16)));
    sset(n, 1, (uint16_t)sa);
    sset(n, 2, (uint16_t)lsa);
    sset(n, 3, (uint16_t)lea);
    sset(n, 4, 0x001F);                      /* AR 31 */
    sset(n, 5, 0x3C00);                      /* KRS 0xF (off) */
    sset(n, 6, sdir ? 0x0100 : 0);
    sset(n, 11, 0xE000);                     /* DISDL 7 */
    w(0x400, 0x000F);                        /* MVOL 15 */
}
static void key_on(int n)
{
    sfield(n, 0, 11, 1, 1);
    w((uint32_t)(n * 0x20), (uint16_t)(sreg(n, 0) | 0x1000));
}
static void key_off(int n)
{
    sfield(n, 0, 11, 1, 0);
    w((uint32_t)(n * 0x20), (uint16_t)(sreg(n, 0) | 0x1000));
}

/* ---- 1. registers ---- */
static int test_registers(void)
{
    group_start();
    fresh();
    static const uint16_t mask[12] = { 0x0FFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x7FFF, 0x03FF, 0xFFFF, 0x7BFF, 0xFFFF, 0x007F, 0xFFFF };
    for (int k = 0; k < 16; k++) w((uint32_t)(3 * 0x20 + k * 2), 0xFFFF);
    for (int k = 0; k < 12; k++) CHECK(r((uint32_t)(3 * 0x20 + k * 2)) == mask[k], "slot word %d reads 0x%04x, expected 0x%04x", k, r((uint32_t)(3 * 0x20 + k * 2)), mask[k]);
    for (int k = 12; k < 16; k++) CHECK(r((uint32_t)(3 * 0x20 + k * 2)) == 0, "slot word %d (unused) reads 0x%04x", k, r((uint32_t)(3 * 0x20 + k * 2)));
    CHECK(A->slot[3].eg_state == SCSP_EG_ATTACK, "KYONEX in the all-ones write keyed slot 3 on");
    CHECK(A->slot[2].eg_state == SCSP_EG_OFF, "slot 2 (KYONB 0) stays off");
    /* byte writes change one byte */
    scsp_write(A, ram, 0x22, 0x5600, 0xFF00, 1);
    CHECK(r(0x22) == 0x5600, "byte write high: 0x%04x", r(0x22));
    scsp_write(A, ram, 0x22, 0x0078, 0x00FF, 1);
    CHECK(r(0x22) == 0x5678, "byte write low: 0x%04x", r(0x22));
    /* common registers */
    w(0x400, 0xFFFF); CHECK(r(0x400) == 0, "0x400 is write only: 0x%04x", r(0x400));
    CHECK((A->reg[0x200] & 0x3FF) == 0x3FF, "0x400 kept as written");
    w(0x402, 0xFFFF); CHECK(r(0x402) == 0, "0x402 is write only");
    CHECK(r(0x404) == 0x0900, "MIDI status 0x%04x (MOEMP, MIEMP)", r(0x404));
    CHECK(r(0x406) == 0, "MOBUF reads 0");
    w(0x412, 0xFFFF); w(0x414, 0xFFFF);
    CHECK(r(0x412) == 0 && r(0x414) == 0, "DMEA, DRGA are write only");
    w(0x416, 0x6FFE);
    CHECK(r(0x416) == 0x6000, "DGATE, DDIR read back, DTLG does not: 0x%04x", r(0x416));
    w(0x418, 0x07FF); CHECK(r(0x418) == 0 && A->timer[0] == 0xFF && A->timer_ctl[0] == 7, "timer A write only, loaded");
    w(0x41E, 0xFFFF); CHECK(r(0x41E) == 0x07FF, "SCIEB 11 bits: 0x%04x", r(0x41E));
    w(0x424, 0xFFFF); CHECK(r(0x424) == 0x00FF, "SCILV0 8 bits: 0x%04x", r(0x424));
    w(0x42A, 0xFFFF); CHECK(r(0x42A) == 0x07FF, "MCIEB 11 bits");
    w(0x700, 0xFFFF); CHECK(r(0x700) == 0xFFF8, "COEF 13 bits in 15-3: 0x%04x", r(0x700));
    w(0x780, 0xBEEF); CHECK(r(0x780) == 0xBEEF, "MADRS");
    w(0x800, 0x1234); CHECK(r(0x800) == 0x1234, "MPRO");
    /* TEMP: bits 7-0 then 23-8 */
    w(0xC00, 0x1234); w(0xC02, 0xABCD);
    CHECK(r(0xC00) == 0x0034 && r(0xC02) == 0xABCD, "TEMP halves 0x%04x 0x%04x", r(0xC00), r(0xC02));
    CHECK(A->temp[0] == (int32_t)0xFFABCD34, "TEMP 24 bits signed: 0x%08x", (unsigned)A->temp[0]);
    w(0xE80, 0xFFFF); CHECK(r(0xE80) == 0x000F, "MIXS low half 4 bits: 0x%04x", r(0xE80));
    w(0xEC0, 0x8001); CHECK(r(0xEC0) == 0x8001, "EFREG");
    w(0xEE2, 0x0102); CHECK(r(0xEE2) == 0x0102, "EXTS");
    CHECK(r(0xF00) == 0, "unused area reads 0");
    /* CA: the position of slot MSLC in 4096 samples */
    fresh();
    A->slot[5].phase = (int64_t)0x5123 << 18;
    w(0x408, 5 << 11);
    CHECK(r(0x408) == (5u << 7), "CA of slot 5: 0x%04x", r(0x408));
    return group_end("registers", "slot and common register widths, write-only registers, byte writes, CA");
}

/* ---- 2. key on and off ---- */
static int test_keys(void)
{
    group_start();
    fresh();
    slot_setup(0, 0x1000, 1, 0, 8, 0, 1);
    slot_setup(1, 0x1000, 1, 0, 8, 0, 1);
    key_on(0);
    CHECK(A->slot[0].eg_state == SCSP_EG_ATTACK && A->slot[0].eg == 0x280 && A->slot[0].phase == 0, "key on: attack from 0x280");
    CHECK(A->slot[1].eg_state == SCSP_EG_OFF, "slot 1 not keyed");
    CHECK(!(r(0) & 0x1000), "KYONEX reads 0");
    run(3);
    int64_t ph = A->slot[0].phase;
    key_on(0);                                 /* already playing: no change */
    CHECK(A->slot[0].phase == ph && ph == 3 << 18, "a playing slot is not restarted (phase 0x%llx)", (long long)A->slot[0].phase);
    key_off(0);
    CHECK(A->slot[0].eg_state == SCSP_EG_RELEASE, "KYONB 0 + KYONEX: release");
    key_on(0);
    CHECK(A->slot[0].eg_state == SCSP_EG_ATTACK && A->slot[0].phase == 0, "a releasing slot is keyed on again");
    /* KYONEX in one slot acts on all of them */
    sfield(1, 0, 11, 1, 1);
    w(0x5 * 0x20, 0x1000);
    CHECK(A->slot[1].eg_state == SCSP_EG_ATTACK, "KYONEX written in slot 5 keys slot 1 on");
    CHECK(A->slot[5].eg_state == SCSP_EG_OFF, "slot 5 has KYONB 0");
    return group_end("keys", "key on from off and release, playing slots untouched, key off, KYONEX for every slot");
}

/* ---- 3. waveforms, pitch, interpolation ---- */
static int test_wave(void)
{
    group_start();
    static const int16_t v[5] = { 1000, 2000, -3000, 4000, 1000 };
    int16_t got[8];
    /* 16-bit, one sample a step, normal loop 0-4 */
    fresh();
    for (int i = 0; i < 5; i++) put16(0x1000 + 2u * (unsigned)i, (uint16_t)v[i]);
    slot_setup(0, 0x1000, 1, 0, 4, 0, 1);
    key_on(0);
    static const int16_t e1[6] = { 1000, 2000, -3000, 4000, 1000, 2000 };
    for (int i = 0; i < 6; i++) { smp(); got[i] = out[0]; CHECK(out[0] == e1[i] && out[1] == e1[i], "OCT 0 sample %d: %d %d, expected %d", i, out[0], out[1], e1[i]); }
    /* OCT -1: half steps, linear interpolation */
    fresh();
    for (int i = 0; i < 5; i++) put16(0x1000 + 2u * (unsigned)i, (uint16_t)v[i]);
    slot_setup(0, 0x1000, 1, 0, 4, 0, 1);
    sfield(0, 8, 11, 4, 0xF);
    key_on(0);
    static const int16_t e2[6] = { 1000, 1500, 2000, -500, -3000, 500 };
    for (int i = 0; i < 6; i++) { smp(); CHECK(out[0] == e2[i], "OCT -1 sample %d: %d, expected %d", i, out[0], e2[i]); }
    /* FNS 0x200: 1.5 samples a step, the loop wraps the fraction */
    fresh();
    for (int i = 0; i < 5; i++) put16(0x1000 + 2u * (unsigned)i, (uint16_t)v[i]);
    slot_setup(0, 0x1000, 1, 0, 4, 0, 1);
    sset(0, 8, 0x0200);
    key_on(0);
    static const int16_t e3[4] = { 1000, -500, 4000, 1500 };
    for (int i = 0; i < 4; i++) { smp(); CHECK(out[0] == e3[i], "FNS 0x200 sample %d: %d, expected %d", i, out[0], e3[i]); }
    /* OCT +1: two samples a step */
    fresh();
    for (int i = 0; i < 5; i++) put16(0x1000 + 2u * (unsigned)i, (uint16_t)v[i]);
    slot_setup(0, 0x1000, 1, 0, 4, 0, 1);
    sfield(0, 8, 11, 4, 1);
    key_on(0);
    static const int16_t e4[3] = { 1000, -3000, 1000 };
    for (int i = 0; i < 3; i++) { smp(); CHECK(out[0] == e4[i], "OCT +1 sample %d: %d, expected %d", i, out[0], e4[i]); }
    /* 8-bit, loop off: three samples then silence */
    fresh();
    ram[0x2000] = 0x10; ram[0x2001] = 0xF0; ram[0x2002] = 0x7F; ram[0x2003] = 0x33;
    slot_setup(0, 0x2000, 0, 0, 3, 1, 1);
    key_on(0);
    static const int16_t e5[5] = { 4096, -4096, 32512, 0, 0 };
    for (int i = 0; i < 5; i++) { smp(); CHECK(out[0] == e5[i], "PCM8 loop off sample %d: %d, expected %d", i, out[0], e5[i]); }
    CHECK(A->slot[0].eg_state == SCSP_EG_OFF && A->slot[0].eg == 0x3FF, "loop off: the slot ends at LEA");
    /* SBCTL */
    static const int16_t e6[4] = { 1000, 31767, -31768, -1001 };
    for (unsigned sb = 0; sb < 4; sb++) {
        fresh();
        put16(0x1000, 1000); put16(0x1002, 1000);
        slot_setup(0, 0x1000, 1, 0, 1, 0, 1);
        sfield(0, 0, 9, 2, sb);
        key_on(0);
        smp();
        CHECK(out[0] == e6[sb], "SBCTL %u: %d, expected %d", sb, out[0], e6[sb]);
    }
    /* SSCTL 1: noise from the LFSR (1, 0x80200003, 0xC0300002); 2: zero */
    fresh();
    put16(0x1000, 1000);
    slot_setup(0, 0x1000, 1, 0, 1, 0, 1);
    sfield(0, 0, 7, 2, 1);
    key_on(0);
    static const int16_t e7[3] = { 1, 3, 2 };
    for (int i = 0; i < 3; i++) { smp(); CHECK(out[0] == e7[i], "noise sample %d: %d, expected %d", i, out[0], e7[i]); }
    sfield(0, 0, 7, 2, 2);
    smp();
    CHECK(out[0] == 0, "SSCTL 2: %d", out[0]);
    /* SA bits 19-16 */
    fresh();
    put16(0x51000, 777); put16(0x51002, 777);
    slot_setup(0, 0x51000, 1, 0, 1, 0, 1);
    key_on(0);
    smp();
    CHECK(out[0] == 777, "SA 0x51000: %d", out[0]);
    (void)got;
    return group_end("wave", "16/8-bit samples, pitch at OCT -1/0/+1 and FNS, interpolation, loop off end, SBCTL, noise, zero, SA");
}

/* ---- 4. loop modes ---- */
static int test_loops(void)
{
    group_start();
    /* ramp: sample i = 100 i */
    fresh();
    for (unsigned i = 0; i < 32; i++) put16(0x1000 + 2 * i, (uint16_t)(100 * i));
    slot_setup(0, 0x1000, 2, 2, 6, 0, 1);       /* reverse, LSA 2, LEA 6 */
    key_on(0);
    static const int16_t rev[11] = { 0, 100, 600, 500, 400, 300, 200, 500, 400, 300, 200 };
    for (int i = 0; i < 11; i++) { smp(); CHECK(out[0] == rev[i], "reverse sample %d: %d, expected %d", i, out[0], rev[i]); }
    fresh();
    for (unsigned i = 0; i < 32; i++) put16(0x1000 + 2 * i, (uint16_t)(100 * i));
    slot_setup(0, 0x1000, 3, 2, 5, 0, 1);       /* alternate, LSA 2, LEA 5 */
    key_on(0);
    static const int16_t alt[12] = { 0, 100, 200, 300, 400, 500, 400, 300, 200, 300, 400, 500 };
    for (int i = 0; i < 12; i++) { smp(); CHECK(out[0] == alt[i], "alternate sample %d: %d, expected %d", i, out[0], alt[i]); }
    fresh();
    for (unsigned i = 0; i < 32; i++) put16(0x1000 + 2 * i, (uint16_t)(100 * i));
    slot_setup(0, 0x1000, 1, 2, 5, 0, 1);       /* normal, LSA 2, LEA 5 */
    key_on(0);
    static const int16_t nor[9] = { 0, 100, 200, 300, 400, 200, 300, 400, 200 };
    for (int i = 0; i < 9; i++) { smp(); CHECK(out[0] == nor[i], "normal sample %d: %d, expected %d", i, out[0], nor[i]); }
    /* a step longer than the loop */
    fresh();
    for (unsigned i = 0; i < 32; i++) put16(0x1000 + 2 * i, (uint16_t)(100 * i));
    slot_setup(0, 0x1000, 1, 2, 5, 0, 1);
    sfield(0, 8, 11, 4, 2);                     /* 4 samples a step */
    key_on(0);
    static const int16_t fast[4] = { 0, 400, 200, 300 };
    for (int i = 0; i < 4; i++) { smp(); CHECK(out[0] == fast[i], "4 a step, loop of 3, sample %d: %d, expected %d", i, out[0], fast[i]); }
    return group_end("loops", "reverse, alternate, normal, steps longer than the loop");
}

/* ---- 5. envelope and level ---- */
static int test_envelope(void)
{
    group_start();
    /* AR 31 (rate 0x3C): attack shift 1 every 2 samples */
    fresh();
    put16(0x1000, 16384); put16(0x1002, 16384);
    slot_setup(0, 0x1000, 1, 0, 1, 0, 0);
    sfield(0, 5, 5, 5, 1);                       /* DL 1 */
    key_on(0);
    static const uint16_t att[18] = { 319, 319, 159, 159, 79, 79, 39, 39, 19, 19, 9, 9, 4, 4, 1, 1, 0, 0 };
    for (int i = 0; i < 18; i++) {
        smp();
        CHECK(A->slot[0].eg == att[i], "attack sample %d: eg %u, expected %u", i, A->slot[0].eg, att[i]);
        if (i == 0) CHECK(out[0] == 2912, "level at eg 319: %d, expected 2912", out[0]);
    }
    CHECK(A->slot[0].eg_state == SCSP_EG_DECAY1, "attack ends at 0");
    /* decay 1 rate 0x3C (+8 every 2 samples), DL 1: decay 2 at 32 */
    sfield(0, 4, 6, 5, 30);
    run(8);
    CHECK(A->slot[0].eg == 32 && A->slot[0].eg_state == SCSP_EG_DECAY2, "decay 1 to DL: eg %u state %u", A->slot[0].eg, A->slot[0].eg_state);
    run(10);
    CHECK(A->slot[0].eg == 32, "D2R 0 holds: eg %u", A->slot[0].eg);
    /* release at rate 0x3C to the end */
    sfield(0, 5, 0, 5, 30);
    key_off(0);
    run(2 * 115);
    CHECK(A->slot[0].eg == 32 + 8 * 115 && A->slot[0].eg_state == SCSP_EG_RELEASE, "release: eg %u", A->slot[0].eg);
    run(2);
    CHECK(A->slot[0].eg == 0x3FF && A->slot[0].eg_state == SCSP_EG_OFF, "above 0x3BF the slot ends: eg %u", A->slot[0].eg);
    smp();
    CHECK(out[0] == 0, "an ended slot is silent");

    /* AR 2, KRS off: rate 4, a step every 4096 samples */
    fresh();
    put16(0x1000, 16384);
    slot_setup(0, 0x1000, 1, 0, 1, 0, 0);
    sfield(0, 4, 0, 5, 2);
    key_on(0);
    smp();
    CHECK(A->slot[0].eg == 599, "rate 4 first step: %u", A->slot[0].eg);
    run(4095);
    CHECK(A->slot[0].eg == 599, "rate 4 no step before 4096: %u", A->slot[0].eg);
    smp();
    CHECK(A->slot[0].eg == 561, "rate 4 second step at 4096: %u", A->slot[0].eg);

    /* KRS 0, OCT 2, FNS bit 9, RR 10: rate 2(0+2+10)+1 = 25: steps when
     * the counter is a multiple of 64 and pattern 1 says so: 5 in 512 */
    fresh();
    put16(0x1000, 16384);
    slot_setup(0, 0x1000, 1, 0, 1, 0, 0);
    sset(0, 5, 0x000A);                         /* KRS 0, DL 0, RR 10 */
    sset(0, 8, (2u << 11) | 0x200);
    key_on(0);
    A->slot[0].eg = 0;
    A->slot[0].eg_state = SCSP_EG_RELEASE;
    run(512);
    CHECK(A->slot[0].eg == 5, "rate 25: %u steps in 512 samples, expected 5", A->slot[0].eg);
    smp();
    CHECK(A->slot[0].eg == 6, "rate 25: a step at 512");
    sset(0, 8, (uint16_t)(0xFu << 11));          /* OCT -1: rate 2(0-1+10) = 18: u 8, pattern 2 */
    A->slot[0].eg = 0;
    A->eg_counter = 0;
    run(2048);
    CHECK(A->slot[0].eg == 6, "rate 18: %u steps in 2048 samples, expected 6", A->slot[0].eg);

    /* EGHOLD: the attack is heard at full level; TL steps */
    fresh();
    put16(0x1000, 16384); put16(0x1002, 16384);
    slot_setup(0, 0x1000, 1, 0, 1, 0, 0);
    sset(0, 4, 0x0020);                         /* EGHOLD, AR 0: attack forever */
    key_on(0);
    smp();
    CHECK(out[0] == 16384, "EGHOLD: %d", out[0]);
    static const struct { unsigned tl; int v; } tl[] = { { 0x10, 8192 }, { 0x01, 15689 }, { 0x30, 2048 }, { 0xFF, 0 } };
    for (int i = 0; i < 4; i++) {
        sfield(0, 6, 0, 8, tl[i].tl);
        smp();
        CHECK(out[0] == tl[i].v, "TL 0x%02x: %d, expected %d", tl[i].tl, out[0], tl[i].v);
    }
    /* SDIR bypasses TL */
    sfield(0, 6, 8, 1, 1);
    smp();
    CHECK(out[0] == 16384, "SDIR with TL 0xFF: %d", out[0]);

    /* LPSLNK: the attack waits at 0 for the loop start */
    fresh();
    for (unsigned i = 0; i < 64; i++) put16(0x1000 + 2 * i, 1000);
    slot_setup(0, 0x1000, 1, 40, 50, 0, 0);
    sfield(0, 5, 14, 1, 1);
    sfield(0, 4, 6, 5, 30);                      /* D1R fast */
    key_on(0);
    run(30);
    CHECK(A->slot[0].eg == 0 && A->slot[0].eg_state == SCSP_EG_ATTACK, "LPSLNK holds the attack: eg %u state %u", A->slot[0].eg, A->slot[0].eg_state);
    run(10);
    CHECK(A->slot[0].eg_state != SCSP_EG_ATTACK, "LPSLNK: decay after the loop start");
    return group_end("envelope", "attack/decay/release steps and sizes, DL, end of sound, rates 4/18/25 with KRS, EGHOLD, TL, SDIR, LPSLNK");
}

/* ---- 6. pan, sends, mixer ---- */
static int test_mixer(void)
{
    group_start();
    static const struct { unsigned disdl, pan; int l, rr; } p[] = {
        { 7, 0x00, 16384, 16384 }, { 6, 0x00, 8192, 8192 }, { 7, 0x03, 5792, 16384 },
        { 7, 0x13, 16384, 5792 }, { 7, 0x0F, 0, 16384 }, { 7, 0x1F, 16384, 0 }, { 0, 0x00, 0, 0 },
    };
    for (int i = 0; i < 7; i++) {
        fresh();
        put16(0x1000, 16384); put16(0x1002, 16384);
        slot_setup(0, 0x1000, 1, 0, 1, 0, 1);
        sset(0, 11, (uint16_t)(p[i].disdl << 13 | p[i].pan << 8));
        key_on(0);
        smp();
        CHECK(out[0] == p[i].l && out[1] == p[i].rr, "DISDL %u DIPAN 0x%02x: %d %d, expected %d %d", p[i].disdl, p[i].pan, out[0], out[1], p[i].l, p[i].rr);
    }
    /* MVOL */
    fresh();
    put16(0x1000, 16384); put16(0x1002, 16384);
    slot_setup(0, 0x1000, 1, 0, 1, 0, 1);
    key_on(0);
    w(0x400, 14); smp(); CHECK(out[0] == 11585, "MVOL 14: %d", out[0]);
    w(0x400, 0); smp(); CHECK(out[0] == 0, "MVOL 0: %d", out[0]);
    /* two slots add up and clip */
    fresh();
    put16(0x1000, 30000); put16(0x1002, 30000);
    put16(0x2000, (uint16_t)-30000); put16(0x2002, (uint16_t)-30000);
    slot_setup(0, 0x1000, 1, 0, 1, 0, 1);
    slot_setup(1, 0x1000, 1, 0, 1, 0, 1);
    key_on(0); key_on(1);
    smp();
    CHECK(out[0] == 32767, "clip high: %d", out[0]);
    sset(0, 1, 0x2000); sset(1, 1, 0x2000);
    smp();
    CHECK(out[0] == -32768, "clip low: %d", out[0]);
    /* EFREG n with slot n's EFSDL/EFPAN; EXTS with slots 16, 17 */
    fresh();
    w(0x400, 15);
    w(0xEC0 + 2 * 3, 1000);
    sset(3, 11, 0x00E0 | 0x13);                 /* EFSDL 7, EFPAN right lowered */
    w(0xEE2, 2000);
    sset(17, 11, 0x00C0);                       /* EFSDL 6 */
    smp();
    CHECK(out[0] == 1000 + 1000 && out[1] == 353 + 1000, "effect sends: %d %d, expected 2000 1353", out[0], out[1]);
    /* MIXS: IMXL 7 to MIXS 3 (bits 19-4 = the sample), IMXL 6 half */
    fresh();
    put16(0x1000, 16384); put16(0x1002, 16384);
    slot_setup(0, 0x1000, 1, 0, 1, 0, 1);
    sset(0, 10, (3u << 3) | 7u);
    slot_setup(1, 0x1000, 1, 0, 1, 0, 1);
    sset(1, 10, (3u << 3) | 6u);
    key_on(0);
    key_on(1);
    smp();
    CHECK(A->mixs[3] == (16384 + 8192) * 16, "MIXS 3 = 0x%x, expected 0x%x", (unsigned)A->mixs[3], (16384 + 8192) * 16);
    CHECK(r(0xE8E) == 16384 + 8192 && r(0xE8C) == 0, "MIXS 3 read: 0x%04x 0x%04x", r(0xE8E), r(0xE8C));
    return group_end("mixer", "send levels, both pan sides, pan off, MVOL, clipping, EFREG and EXTS sends, MIXS");
}

/* ---- 7. sound stack and FM ---- */
static int test_fm(void)
{
    group_start();
    /* every slot plays its own constant, 100 (n + 1) */
    fresh();
    for (int n = 0; n < 32; n++) {
        put16(0x1000 + 4u * (unsigned)n, (uint16_t)(100 * (n + 1)));
        put16(0x1002 + 4u * (unsigned)n, (uint16_t)(100 * (n + 1)));
        slot_setup(n, 0x1000 + 4u * (unsigned)n, 1, 0, 1, 0, 1);
        sset(n, 11, 0);
    }
    sfield(7, 6, 9, 1, 1);                      /* slot 7: STWINH */
    for (int n = 0; n < 32; n++) sfield(n, 0, 11, 1, 1);
    w(0, (uint16_t)(sreg(0, 0) | 0x1000));
    smp();                                       /* sample 0: words 0-26 */
    for (int n = 0; n < 32; n++) {
        uint16_t want = n < 27 && n != 7 ? (uint16_t)(100 * (n + 1)) : 0;
        CHECK(r(0x600 + 2u * (unsigned)n) == want, "after sample 0, stack word %d = %d, expected %d", n, r(0x600 + 2u * (unsigned)n), want);
    }
    smp();                                       /* sample 1: words 27-31, 32-58 */
    CHECK(r(0x600 + 2 * 27) == 2800 && r(0x600 + 2 * 31) == 3200, "slots 27-31 of sample 0 written in sample 1");
    CHECK(r(0x600 + 2 * 32) == 100 && r(0x600 + 2 * 58) == 2700 && r(0x600 + 2 * 59) == 0, "sample 1 in words 32-58");
    CHECK(r(0x600 + 2 * 39) == 0, "STWINH: slot 7 never writes");

    /* FM: slot 0 (16384, SDIR) modulates slot 10 (ramp 30 i) */
    static const struct { unsigned mdl, xsl; int s0, s1; } f[] = {
        { 0xA, 0x36, 512 * 30, 513 * 30 },        /* latest: d = 512 */
        { 0xA, 0x16, 0, 513 * 30 },               /* past: 0 in sample 0 */
        { 0x4, 0x36, 0, 30 },                     /* MDL 4: no modulation */
        { 0xB, 0x36, 0, 30 },                     /* d = 1024 wraps to 0 */
        { 0x9, 0x36, 256 * 30, 257 * 30 },
    };
    for (int k = 0; k < 5; k++) {
        fresh();
        put16(0x1000, 16384); put16(0x1002, 16384);
        for (unsigned i = 0; i < 1100; i++) put16(0x4000 + 2 * i, (uint16_t)(30 * i));
        slot_setup(0, 0x1000, 1, 0, 1, 0, 1);
        sset(0, 11, 0);
        slot_setup(10, 0x4000, 1, 0, 1050, 0, 1);
        sset(10, 7, (uint16_t)(f[k].mdl << 12 | f[k].xsl << 6 | f[k].xsl));
        sfield(0, 0, 11, 1, 1);
        key_on(10);
        smp();
        CHECK(out[0] == f[k].s0, "FM MDL %X MDXSL %02X sample 0: %d, expected %d", f[k].mdl, f[k].xsl, out[0], f[k].s0);
        smp();
        CHECK(out[0] == f[k].s1, "FM MDL %X MDXSL %02X sample 1: %d, expected %d", f[k].mdl, f[k].xsl, out[0], f[k].s1);
    }
    /* X and Y averaged: X from slot 0 (16384), Y from slot 1 (0): d 256 */
    fresh();
    put16(0x1000, 16384); put16(0x1002, 16384);
    for (unsigned i = 0; i < 1100; i++) put16(0x4000 + 2 * i, (uint16_t)(30 * i));
    slot_setup(0, 0x1000, 1, 0, 1, 0, 1);
    sset(0, 11, 0);
    slot_setup(10, 0x4000, 1, 0, 1050, 0, 1);
    sset(10, 7, (uint16_t)(0xAu << 12 | 0x36u << 6 | 0x37u));
    sfield(0, 0, 11, 1, 1);
    key_on(10);
    smp();
    CHECK(out[0] == 256 * 30, "FM (X + Y) / 2: %d, expected %d", out[0], 256 * 30);
    /* the modulated position wraps into the loop: 768 in a loop 0-600 -> 168 */
    fresh();
    put16(0x1000, 12288); put16(0x1002, 12288);
    for (unsigned i = 0; i < 1100; i++) put16(0x4000 + 2 * i, (uint16_t)(30 * i));
    slot_setup(0, 0x1000, 1, 0, 1, 0, 1);
    sset(0, 11, 0);
    slot_setup(10, 0x4000, 1, 0, 600, 0, 1);
    sset(10, 7, (uint16_t)(0xBu << 12 | 0x36u << 6 | 0x36u));
    sfield(0, 0, 11, 1, 1);
    key_on(10);
    smp();
    CHECK(out[0] == 168 * 30, "FM wraps into the loop: %d, expected %d", out[0], 168 * 30);
    return group_end("fm", "stack ring words per sample, the last 5 slots late, STWINH, FM latest/past, MDL, (X+Y)/2, wrap");
}

/* ---- 8. LFO ---- */
static int test_lfo(void)
{
    group_start();
    /* ALFO saw, ALFOS 7, LFOF 0x1F (one sample a step): att 2 k */
    fresh();
    put16(0x1000, 16384); put16(0x1002, 16384);
    slot_setup(0, 0x1000, 1, 0, 1, 0, 0);
    sset(0, 4, 0x0020);                          /* EGHOLD */
    sset(0, 9, (uint16_t)(0x1Fu << 10 | 0u << 3 | 7u));
    key_on(0);
    smp(); CHECK(out[0] == 16384, "ALFO saw position 0: %d", out[0]);
    smp(); CHECK(out[0] == 16207, "ALFO saw position 1 (att 2): %d", out[0]);
    run(62);
    smp(); CHECK(out[0] == 8192, "ALFO saw position 64 (att 128): %d", out[0]);
    /* LFORE holds the position at 0 */
    sfield(0, 9, 15, 1, 1);
    smp(); smp();
    CHECK(out[0] == 16384 && A->slot[0].lfo_pos == 0, "LFORE: %d", out[0]);
    sfield(0, 9, 15, 1, 0);
    /* square: 0 then 255 from position 128 */
    sfield(0, 9, 3, 2, 1);
    run(128);
    smp(); CHECK(out[0] == 1035, "ALFO square position 128 (att 510): %d", out[0]);
    /* triangle */
    fresh();
    put16(0x1000, 16384); put16(0x1002, 16384);
    slot_setup(0, 0x1000, 1, 0, 1, 0, 0);
    sset(0, 4, 0x0020);
    sset(0, 9, (uint16_t)(0x1Fu << 10 | 2u << 3 | 7u));
    key_on(0);
    run(32);
    smp(); CHECK(out[0] == 8192, "ALFO triangle position 32 (64 -> att 128): %d", out[0]);
    /* LFOF 0x1E: two samples a step; LFOF 0: 1020 */
    fresh();
    sset(0, 9, (uint16_t)(0x1Eu << 10));
    put16(0x1000, 1);
    slot_setup(0, 0x1000, 1, 0, 1, 0, 1);
    sset(0, 9, (uint16_t)(0x1Eu << 10));
    key_on(0);
    run(5);
    CHECK(A->slot[0].lfo_pos == 2, "LFOF 0x1E after 5 samples: position %u", A->slot[0].lfo_pos);
    sset(0, 9, 0);
    A->slot[0].lfo_pos = 0; A->slot[0].lfo_cnt = 0;
    run(1019);
    CHECK(A->slot[0].lfo_pos == 0, "LFOF 0: no step before 1020");
    smp();
    CHECK(A->slot[0].lfo_pos == 1, "LFOF 0: a step at 1020");
    /* PLFO saw, PLFOS 7: step + step x 127 / 512 at position 0 */
    fresh();
    put16(0x1000, 1);
    slot_setup(0, 0x1000, 1, 0, 0x4000, 0, 1);
    sset(0, 9, (uint16_t)(0x1Fu << 10 | 0u << 8 | 7u << 5));
    key_on(0);
    smp();
    CHECK(A->slot[0].phase == 0x40000 + 65024, "PLFO position 0: phase 0x%llx", (long long)A->slot[0].phase);
    smp();
    CHECK(A->slot[0].phase == 0x40000 + 65024 + 0x40000 + 64512, "PLFO position 1: phase 0x%llx", (long long)A->slot[0].phase);
    /* PLFOS 1: step x 127 / 2^15 */
    fresh();
    put16(0x1000, 1);
    slot_setup(0, 0x1000, 1, 0, 0x4000, 0, 1);
    sset(0, 9, (uint16_t)(0x1Fu << 10 | 1u << 5));
    key_on(0);
    smp();
    CHECK(A->slot[0].phase == 0x40000 + 1016, "PLFOS 1: phase 0x%llx", (long long)A->slot[0].phase);
    return group_end("lfo", "ALFO saw/square/triangle and depth, LFORE, LFO periods, PLFO depth");
}

/* ---- 9. timers and interrupts ---- */
static int test_timers(void)
{
    group_start();
    fresh();
    w(0x418, 0x00FE);
    CHECK(!(A->scipd & 0x40), "timer A not yet");
    smp();
    CHECK(A->scipd & 0x40, "TIMA 0xFE, TACTL 0: bit 6 after one sample");
    CHECK((A->scipd & 0x600) == 0x600 && (A->mcipd & 0x600) == 0x600, "bits 9 and 10 every sample");
    w(0x422, 0x0040);
    CHECK(!(A->scipd & 0x40), "SCIRE clears");
    run(255);
    CHECK(!(A->scipd & 0x40), "after wrapping to 0x00, 0xFF again only after 256 samples");
    smp();
    CHECK(A->scipd & 0x40, "timer A again 256 samples later");
    fresh();
    w(0x41A, 0x01FE);                            /* TBCTL 1: every 2 samples */
    smp(); CHECK(!(A->scipd & 0x80), "TBCTL 1: not after 1");
    smp(); CHECK(A->scipd & 0x80, "TBCTL 1: after 2");
    fresh();
    w(0x41C, 0x0300);                            /* TCCTL 3, count 0 */
    run(255 * 8 - 1); CHECK(!(A->scipd & 0x100), "timer C not before 2040");
    smp(); CHECK(A->scipd & 0x100, "timer C at 255 x 8");
    /* rewriting restarts the prescaler */
    fresh();
    w(0x41A, 0x02FE);
    run(3);
    w(0x41A, 0x02FE);
    run(3); CHECK(!(A->scipd & 0x80), "rewrite restarts the prescaler");
    smp(); CHECK(A->scipd & 0x80, "TBCTL 2 after 4");

    /* 68000 level: highest SCILV level over pending, enabled bits */
    fresh();
    w(0x424, 0x0040); w(0x428, 0x0040);          /* timer A: level 5 */
    w(0x426, 0x0080);                            /* bits 7-10: level 2 */
    w(0x41E, 0x0040);
    w(0x418, 0x00FE);
    smp();
    CHECK(scsp_cpu_level(A) == 5 && A->cpu.ipl == 5, "timer A at level 5: %u", scsp_cpu_level(A));
    w(0x422, 0x0040);
    CHECK(scsp_cpu_level(A) == 0 && A->cpu.ipl == 0, "cleared: level %u", scsp_cpu_level(A));
    w(0x41E, 0x0400);                            /* sample interrupt */
    CHECK(scsp_cpu_level(A) == 2, "bit 10 uses SCILV bit 7: level %u", scsp_cpu_level(A));
    w(0x41E, 0x0020);
    w(0x424, 0x0020);
    w(0x420, 0x07FF);                            /* only bit 5 can be set */
    CHECK(A->scipd == (0x0600 | 0x0020), "SCIPD write sets only bit 5: 0x%04x", A->scipd);
    CHECK(scsp_cpu_level(A) == 1, "bit 5 at level 1: %u", scsp_cpu_level(A));

    /* the main output: an edge of MCIPD & MCIEB */
    fresh();
    CHECK(wm(0x42A, 0x0020) == 0, "MCIEB alone: no edge");
    CHECK(wm(0x42C, 0x0020) == 1, "MCIPD bit 5 by the main CPU: edge at once");
    CHECK(wm(0x42C, 0x0020) == 0, "already on: no edge");
    CHECK(wm(0x42E, 0x0020) == 0 && A->main_out == 0, "MCIRE turns it off");
    CHECK(w(0x42C, 0x0020) == 0, "a 68000 write: no edge at once");
    CHECK(smp() == 1, "the 68000's write is seen at the sample boundary");
    CHECK(smp() == 0, "no new edge");
    wm(0x42E, 0x0020);
    CHECK(wm(0x42A, 0x0400) == 1, "MCIEB enabling a pending bit (10): edge at once");
    CHECK(smp() == 0, "and none at the next sample");
    return group_end("timers", "timers A/B/C at exact samples, prescaler restart, bits 9/10, SCILV levels, SCIPD bit 5, main output edges");
}

/* ---- 10. SCSP DMA ---- */
static int test_dma(void)
{
    group_start();
    fresh();
    put16(0x21000, 0x1111); put16(0x21002, 0xFFFF); put16(0x21004, 0x3333); put16(0x21006, 0x4444);
    w(0x412, 0x1000);
    w(0x414, 0x2000 | 0x700);                    /* DMEA 0x21000, DRGA 0x700 (COEF) */
    w(0x416, 0x1000 | 8);                        /* DEXE, 8 bytes */
    CHECK(r(0x700) == 0x1110 && r(0x702) == 0xFFF8 && r(0x704) == 0x3330 && r(0x706) == 0x4440 && r(0x708) == 0,
          "RAM to COEF: %04x %04x %04x %04x %04x", r(0x700), r(0x702), r(0x704), r(0x706), r(0x708));
    CHECK(r(0x416) & 0x1000, "DEXE reads 1 until the sample boundary");
    CHECK(!(A->scipd & 0x10), "no end yet");
    smp();
    CHECK(!(r(0x416) & 0x1000) && (A->scipd & 0x10), "DMA end at the boundary");
    /* registers to RAM */
    w(0x780, 0xAAAA); w(0x782, 0xBBBB);
    w(0x412, 0x0100); w(0x414, 0x0780);
    w(0x416, 0x2000 | 0x1000 | 4);
    CHECK(get16(0x100) == 0xAAAA && get16(0x102) == 0xBBBB && get16(0x104) == 0, "MADRS to RAM: %04x %04x", get16(0x100), get16(0x102));
    smp();
    /* DGATE: zeros */
    w(0x412, 0x0100); w(0x414, 0x0780);
    w(0x416, 0x4000 | 0x2000 | 0x1000 | 2);
    CHECK(get16(0x100) == 0 && get16(0x102) == 0xBBBB, "DGATE to RAM writes zero");
    smp();
    w(0x412, 0x0100); w(0x414, 0x0780);
    w(0x416, 0x4000 | 0x1000 | 2);
    CHECK(r(0x780) == 0, "DGATE to registers writes zero");
    return group_end("dma", "RAM to registers (through their masks), registers to RAM, DGATE, DEXE and the end bit at the boundary");
}

/* ---- 11. DSP ---- */
static void mpro(int step, uint16_t w0, uint16_t w1, uint16_t w2, uint16_t w3)
{
    w((uint32_t)(0x800 + step * 8), w0); w((uint32_t)(0x802 + step * 8), w1);
    w((uint32_t)(0x804 + step * 8), w2); w((uint32_t)(0x806 + step * 8), w3);
}
static int test_dsp(void)
{
    group_start();
    /* float format */
    static const struct { int32_t i; uint16_t f; int32_t back; } fl[] = {
        { 0, 0x6000, 0 }, { 0x7FFFFF, 0x07FF, 0x7FF800 }, { -1, 0xE7FF, -1 }, { 0x400000, 0x0000, 0x400000 },
        { 0x1234, 0x511A, 0x1234 }, { -0x800000, 0x8000, -0x800000 }, { 0x7FF, 0x67FF, 0x7FF }, { -0x400001, 0x87FF, -0x400800 },
    };
    for (int i = 0; i < 8; i++) {
        uint16_t f = scsp_int_to_float(fl[i].i);
        CHECK(f == fl[i].f, "float of 0x%x: 0x%04x, expected 0x%04x", (unsigned)fl[i].i, f, fl[i].f);
        CHECK(scsp_float_to_int(f) == fl[i].back, "back from 0x%04x: 0x%x, expected 0x%x", f, (unsigned)scsp_float_to_int(f), (unsigned)fl[i].back);
    }
    /* MIXS 0 x COEF 0.5, then x2 (S1) to EFREG 0 */
    fresh();
    A->mixs[0] = 0x2000 * 16;
    w(0x700, 2048 << 3);
    mpro(0, 0, (uint16_t)(1u << 15 | 1u << 13 | 32u << 6), 0, 0);      /* XSEL INPUTS, YSEL COEF, IRA MIXS0 */
    mpro(1, 0, 0, (uint16_t)(1u << 12 | 0u << 8 | 1u << 4), 0);           /* EWT 0, SHFT 1 */
    scsp_dsp(A, ram);
    CHECK(A->efreg[0] == 0x2000, "MIXS x 0.5 x 2 to EFREG: 0x%04x", (uint16_t)A->efreg[0]);
    CHECK(A->mdec_ct == 0xFFFF, "MDEC_CT counts down: 0x%x", A->mdec_ct);
    /* the shifter: S0 saturates, S2 cuts after x2, S3 cuts */
    static const struct { unsigned shft; int32_t acc, want; } sh[] = {
        { 0, 0x900000, 0x7FFFFF }, { 0, -0x900000, -0x800000 }, { 1, 0x500000, 0x7FFFFF },
        { 2, 0x500000, -0x600000 }, { 3, 0x900000, -0x700000 }, { 3, 0x123456, 0x123456 },
    };
    for (int i = 0; i < 6; i++) {
        fresh();
        A->acc = sh[i].acc;
        mpro(0, (uint16_t)(1u << 7 | 9u), 0, (uint16_t)(1u << 1 | sh[i].shft << 4), 0);   /* TWT 9, ZERO */
        scsp_dsp(A, ram);
        CHECK(A->temp[9] == sh[i].want, "SHFT %u of 0x%x: 0x%x, expected 0x%x", sh[i].shft, (unsigned)sh[i].acc, (unsigned)A->temp[9], (unsigned)sh[i].want);
    }
    /* B: TEMP or ACC, NEGB; X x Y >> 12; YREG and its Y forms */
    fresh();
    A->temp[3] = 1000;
    A->mems[2] = 0x123400;
    mpro(0, (uint16_t)(3u << 8), (uint16_t)(1u << 15 | 1u << 13 | 2u << 6), (uint16_t)(1u << 3 | 1u << 2), (uint16_t)(1u << 9));
    w(0x702, 0x0400 << 3);                       /* COEF 1 = 0x400 (1/4) */
    /* ACC = 0x123400 x 0x400 >> 12 - TEMP 3 = 0x48D00 - 1000; YREG = MEMS 2 */
    mpro(1, 0, (uint16_t)(1u << 15 | 2u << 13 | 2u << 6), (uint16_t)(1u << 1), 0);   /* X MEMS2, Y YREG 23-11 */
    mpro(2, (uint16_t)(1u << 7 | 4u), 0, (uint16_t)(1u << 1 | 3u << 4), 0);          /* TEMP 4 = ACC (step 1) */
    mpro(3, (uint16_t)(1u << 7 | 5u), 0, (uint16_t)(1u << 1 | 3u << 4), 0);          /* TEMP 5 = ACC (step 2) */
    mpro(4, 0, (uint16_t)(1u << 15 | 3u << 13 | 2u << 6), (uint16_t)(1u << 1), 0);   /* Y YREG 15-4 */
    mpro(5, (uint16_t)(1u << 7 | 6u), 0, (uint16_t)(1u << 1 | 3u << 4), 0);
    mpro(6, (uint16_t)(1u << 7 | 7u), 0, (uint16_t)(1u << 1 | 3u << 4), 0);
    scsp_dsp(A, ram);
    /* TEMP 4 holds step 0's ACC? No: the shifter reads the ACC of the step
     * before, so step 2 stores step 1's ACC and step 3 stores step 2's
     * (0, ZERO with X x Y of TEMP x FRC = 0). */
    CHECK(A->temp[(4 + 0) & 127] == (int32_t)((0x123400LL * (0x123400 >> 11)) >> 12), "YREG bits 23-11: TEMP 4 = 0x%x", (unsigned)A->temp[4]);
    CHECK(A->temp[6] == (int32_t)((0x123400LL * ((0x123400 >> 4) & 0xFFF)) >> 12), "YREG bits 15-4: TEMP 6 = 0x%x", (unsigned)A->temp[6]);
    fresh();
    A->temp[3] = 1000;
    A->mems[2] = 0x123400;
    w(0x702, 0x0400 << 3);
    mpro(0, (uint16_t)(3u << 8), (uint16_t)(1u << 15 | 1u << 13 | 2u << 6), (uint16_t)(1u << 2), (uint16_t)(1u << 9));
    /* step 1 stores step 0's ACC and adds X x Y to it (B = ACC) */
    mpro(1, (uint16_t)(1u << 7 | 4u), (uint16_t)(1u << 15 | 1u << 13 | 2u << 6), (uint16_t)(3u << 4 | 1u << 0), (uint16_t)(1u << 9));
    mpro(2, (uint16_t)(1u << 7 | 5u), 0, (uint16_t)(1u << 1 | 3u << 4), 0);
    scsp_dsp(A, ram);
    CHECK(A->temp[4] == 0x48D00 - 1000, "X x COEF - TEMP: 0x%x, expected 0x%x", (unsigned)A->temp[4], 0x48D00 - 1000);
    CHECK(A->temp[5] == 0x48D00 + 0x48D00 - 1000, "B = ACC: 0x%x", (unsigned)A->temp[5]);
    /* FRC and ADRS latches */
    fresh();
    A->acc = 0x123456;
    A->mems[1] = 0x7F0000;
    mpro(0, 0, (uint16_t)(1u << 6), (uint16_t)(1u << 7 | 1u << 6 | 3u << 4 | 1u << 1), 0);
    scsp_dsp(A, ram);
    CHECK(A->frc == 0x456 && A->adrs == 0x123, "S3: FRC 0x%x ADRS 0x%x", A->frc, A->adrs);
    fresh();
    A->acc = 0x123456;
    A->mems[1] = 0x7F0000;
    mpro(0, 0, (uint16_t)(1u << 6), (uint16_t)(1u << 7 | 1u << 6 | 0u << 4 | 1u << 1), 0);
    scsp_dsp(A, ram);
    CHECK(A->frc == (0x123456 >> 11) && A->adrs == 0x07F, "S0: FRC 0x%x ADRS 0x%x", A->frc, A->adrs);
    /* memory: write (float and NOFL), read two steps later into MEMS */
    fresh();
    w(0x402, (uint16_t)(1u << 7 | 1u));          /* RBL 16K words, RBP 1 (8 KB) */
    w(0x780, 0x0010);
    w(0x782, 0x0020);
    A->acc = 0x001234;
    A->mdec_ct = 2;
    /* B = ACC with X x Y = 0 keeps the ACC from step to step */
    mpro(0, 0, 0, (uint16_t)(1u << 14 | 1u << 0 | 3u << 4), (uint16_t)(0u << 2));           /* MWT float to MADRS0 */
    mpro(1, 0, 0, (uint16_t)(1u << 14 | 1u << 0 | 3u << 4), (uint16_t)(1u << 15 | 1u << 2 | 1u)); /* NOFL to MADRS1 + 1 */
    mpro(2, 0, 0, (uint16_t)(1u << 13), (uint16_t)(0u << 2));                                /* MRD MADRS0 */
    mpro(3, 0, 0, (uint16_t)(1u << 13), (uint16_t)(1u << 15 | 1u << 2 | 1u));               /* MRD NOFL MADRS1+1 */
    mpro(4, 0, (uint16_t)(1u << 5 | 3u), 0, 0);                                               /* IWT MEMS 3 */
    mpro(5, 0, (uint16_t)(1u << 5 | 4u), 0, 0);                                               /* IWT MEMS 4 */
    scsp_dsp(A, ram);
    /* MADRS0 + MDEC_CT 2 = 0x12 -> byte 0x24 + 0x2000; MADRS1 + 2 + 1 = 0x23 -> 0x2046 */
    CHECK(get16(0x2024) == 0x511A, "float write: 0x%04x", get16(0x2024));
    CHECK(get16(0x2046) == 0x0012, "NOFL write (bits 23-8): 0x%04x", get16(0x2046));
    CHECK(A->mems[3] == 0x1234, "MRD then IWT 2 steps later: 0x%x", (unsigned)A->mems[3]);
    CHECK(A->mems[4] == 0x1200, "NOFL read: 0x%x", (unsigned)A->mems[4]);
    /* ring size and TABLE */
    fresh();
    w(0x402, 0);                                 /* RBL 8K words */
    w(0x780, 0x3FFF);
    A->mdec_ct = 1;
    A->acc = 0x77 << 8;
    mpro(0, 0, 0, (uint16_t)(1u << 14 | 1u << 0 | 3u << 4), (uint16_t)(1u << 15));       /* 0x4000 & 0x1FFF = 0 */
    mpro(1, 0, 0, (uint16_t)(1u << 15 | 1u << 14 | 1u << 0 | 3u << 4), (uint16_t)(1u << 15));  /* TABLE: 0x3FFF */
    scsp_dsp(A, ram);
    CHECK(get16(0) == 0x0077 && get16(0x7FFE) == 0x0077, "ring mask and TABLE: 0x%04x 0x%04x", get16(0), get16(0x7FFE));
    /* the 8K ring keeps bit 12: 0x17FF + 1 = 0x1800, byte 0x3000 */
    fresh();
    w(0x402, 0);
    w(0x780, 0x17FF);
    A->mdec_ct = 1;
    A->acc = 0x77 << 8;
    mpro(0, 0, 0, (uint16_t)(1u << 14 | 1u << 0 | 3u << 4), (uint16_t)(1u << 15));
    scsp_dsp(A, ram);
    CHECK(get16(0x3000) == 0x0077, "8K ring keeps bit 12: 0x%04x", get16(0x3000));
    /* a delay line: each sample writes INPUTS (MIXS 0) to the ring at
     * MDEC_CT and reads it back 3 samples later (MADRS 3) to EFREG 0 */
    fresh();
    w(0x402, 0);
    w(0x780, 0); w(0x782, 3);
    w(0x700, 0x0FFF << 3);
    /* COEF 0 = 0xFFF (just under 1: Y cannot be 0x1000) */
    mpro(0, 0, (uint16_t)(1u << 15 | 1u << 13 | 32u << 6), (uint16_t)(1u << 1), 0);     /* ACC = MIXS0 x 0xFFF >> 12 */
    mpro(1, 0, 0, (uint16_t)(1u << 14 | 1u << 1 | 3u << 4), (uint16_t)(1u << 15 | 0u << 2)); /* MWT NOFL at MADRS0 */
    mpro(2, 0, 0, (uint16_t)(1u << 13 | 1u << 1), (uint16_t)(1u << 15 | 1u << 2));       /* MRD NOFL at MADRS1 */
    mpro(4, 0, (uint16_t)(1u << 5 | 5u), 0, 0);                                            /* IWT MEMS 5 */
    mpro(5, 0, (uint16_t)(1u << 15 | 1u << 13 | 5u << 6), (uint16_t)(1u << 1), 0);        /* ACC = MEMS5 x 0xFFF */
    mpro(6, 0, 0, (uint16_t)(1u << 12 | 3u << 4 | 1u << 1), 0);                            /* EWT 0 */
    int16_t ef[8];
    for (int k = 0; k < 8; k++) {
        A->mixs[0] = (k + 1) * 0x1000 * 16;
        scsp_dsp(A, ram);
        ef[k] = A->efreg[0];
    }
    /* sample k's input x 0xFFF / 0x1000, bits 23-8 kept in the ring, read
     * 3 samples later, x 0xFFF / 0x1000 again, bits 23-8 to EFREG */
    for (int k = 0; k < 8; k++) {
        int32_t want = 0;
        if (k >= 3) {
            int32_t in = (int32_t)(((int64_t)((k - 2) * 0x1000 * 16 * 16) * 0xFFF) >> 12);
            int32_t mem = (int32_t)(uint16_t)(in >> 8) << 8;
            mem = (int32_t)((uint32_t)mem << 8) >> 8;
            want = (int32_t)(((int64_t)mem * 0xFFF) >> 12) >> 8;
        }
        CHECK(ef[k] == want, "delay line sample %d: %d, expected %d", k, ef[k], want);
    }
    return group_end("dsp", "float format, X/Y/B paths, YREG forms, shifter modes, FRC/ADRS, memory write/read pipeline, NOFL, ring mask, TABLE, a delay line");
}

/* ---- 12. on the machine ---- */
static Saturn *S;

static uint32_t R(int wd, uint32_t a)
{
    const SH2Bus *b = &S->d.ext;
    return wd == 1 ? b->rd8(b->ctx, a) : wd == 2 ? b->rd16(b->ctx, a) : b->rd32(b->ctx, a);
}
static void W(int wd, uint32_t a, uint32_t v)
{
    const SH2Bus *b = &S->d.ext;
    if (wd == 1) b->wr8(b->ctx, a, (uint8_t)v);
    else if (wd == 2) b->wr16(b->ctx, a, (uint16_t)v);
    else b->wr32(b->ctx, a, v);
}
static void at(uint64_t t) { S->d.running = 0; S->d.chip[0].cpu.cycles = t; }
static void mfresh(void) { saturn_init(S, 16); at(0); S->st.vdp2.next = SH2_NEVER; }
static int ist(unsigned bit) { return (S->st.scu.ist >> bit) & 1u; }

static int load68k(const char *src)
{
    M68KAsmOut o;
    if (m68kasm_assemble(src, &o)) { CHECK(0, "assembler: %s", o.error); return -1; }
    memcpy(S->st.sound + o.base, o.image, o.size);
    m68kasm_free(&o);
    return 0;
}

static int nsamples;
static int16_t last[2];
static void audio(void *ctx, int16_t l, int16_t rr) { (void)ctx; nsamples++; last[0] = l; last[1] = rr; }

static int test_machine(void)
{
    group_start();
    /* the main CPU's view: word, byte, long */
    mfresh();
    W(2, 0x25B00002, 0x1234);
    CHECK(R(2, 0x25B00002) == 0x1234 && R(2, 0x25B01002) == 0x1234, "SCSP register through the bus and its mirror");
    W(4, 0x25B00004, 0x00050006);
    CHECK(S->st.snd.reg[2] == 5 && S->st.snd.reg[3] == 6, "a long write is two words, high first");
    CHECK(R(4, 0x25B00004) == 0x00050006, "a long read");
    W(1, 0x25B00403, 0x0F);
    CHECK((S->st.snd.reg[0x201] & 0xFF) == 0x0F, "byte write to the low half");
    W(4, 0x25A00100, 0xDEADBEEF);
    CHECK(R(4, 0x25A00100) == 0xDEADBEEF && R(1, 0x25A80101) == 0xAD, "sound RAM and its mirror");
    /* sample boundaries at 609, 1218, 1828 (26874100 Hz / 44100) */
    mfresh();
    S->audio = audio; nsamples = 0;
    saturn_sync(S, 608);
    CHECK(nsamples == 0, "no sample before 609");
    saturn_sync(S, 1828);
    CHECK(nsamples == 3 && S->st.snd.samples == 3 && sound_next(&S->st.snd) == 2437, "3 samples by 1828 (%d, next %llu)", nsamples, (unsigned long long)sound_next(&S->st.snd));
    S->audio = NULL;
    /* the SCU sound request: timer A through MCIEB, at the boundary */
    mfresh();
    W(2, 0x25B0042A, 0x0040);
    W(2, 0x25B00418, 0x00FE);
    CHECK(saturn_next_event(S, 0) == 609, "the boundary is a machine event while MCIEB is set: %llu", (unsigned long long)saturn_next_event(S, 0));
    saturn_sync(S, 608);
    CHECK(!ist(SCU_SOUND_REQ), "no request before the boundary");
    saturn_sync(S, 609);
    CHECK(ist(SCU_SOUND_REQ), "SCU sound request at 609");
    /* a main-CPU write turns it on at once */
    mfresh();
    W(2, 0x25B0042A, 0x0020);
    at(100);
    W(2, 0x25B0042C, 0x0020);
    CHECK(ist(SCU_SOUND_REQ), "MCIPD bit 5 by the main CPU: request at once");
    mfresh();
    CHECK(saturn_next_event(S, 0) == SH2_NEVER, "no sound events with the 68000 off and MCIEB 0");
    /* SCU DMA started by the sound request (factor 5) */
    mfresh();
    W(4, 0x25FE0000, 0x05A00000);                /* level 0: sound RAM -> high work RAM */
    W(4, 0x25FE0004, 0x06000000);
    W(4, 0x25FE0008, 4);
    W(4, 0x25FE000C, 0x00000101);
    W(4, 0x25FE0010, 0x00000100);                /* enable */
    W(4, 0x25FE0014, 0x00000005);                /* factor 5 */
    W(4, 0x25A00000, 0xCAFEF00D);
    W(2, 0x25B0042A, 0x0040);
    W(2, 0x25B00418, 0x00FE);
    saturn_sync(S, 608);
    CHECK(S->st.hwram[0] == 0, "DMA waits for the sound request");
    saturn_sync(S, 609);
    CHECK(S->st.hwram[0] == 0xCA && S->st.hwram[3] == 0x0D, "SCU DMA on the sound request");

    /* the 68000 started: reset 40 clocks, then in step with the master */
    mfresh();
    load68k(" .base 0\n .long $7f000\n .long start\nstart: move.w #$1234,$1000.w\ndone: bra.s done\n");
    sound_cpu_on(&S->st.snd, S->st.sound);
    CHECK(S->st.snd.cpu.cycles == 40 && S->st.snd.cpu.pc == 8, "reset: 40 clocks, PC 8");
    saturn_sync(S, 304);                         /* 256 x 304 / 609 = 127 */
    CHECK(S->st.sound[0x1000] == 0x12 && S->st.sound[0x1001] == 0x34, "the 68000 wrote sound RAM");
    CHECK(S->st.snd.cpu.cycles == 136, "caught up to 127 by whole instructions: %llu", (unsigned long long)S->st.snd.cpu.cycles);
    saturn_sync(S, 609);
    CHECK(S->st.snd.cpu.cycles == 256, "at the boundary: %llu", (unsigned long long)S->st.snd.cpu.cycles);
    CHECK(saturn_next_event(S, 0) == 1218, "with the 68000 on, boundaries are events");
    at(700);
    CHECK(R(2, 0x25A01000) == 0x1234, "the main CPU reads what the 68000 wrote");
    /* plans/23: RESET starts the 68000 again (OutRun's driver): new stack, PC from 4, interrupts off */
    mfresh();
    load68k(" .base 0\n .long $7f000\n .long start\n"
            "start: addq.w #1,$1000.w\n cmpi.w #3,$1000.w\n beq.s done\n move.l #$6000,a7\n move #$2000,sr\n reset\n"
            " move.w #$bad0,$1002.w\ndone: bra.s done\n");
    sound_cpu_on(&S->st.snd, S->st.sound);
    saturn_sync(S, 6090);
    CHECK(S->st.sound[0x1001] == 3 && S->st.sound[0x1002] == 0 && S->st.snd.cpu.a[7] == 0x7F000 && (S->st.snd.cpu.sr & 0x700) == 0x700,
          "RESET: %u starts, went on %02x, SP %x SR %x", S->st.sound[0x1001], S->st.sound[0x1002], S->st.snd.cpu.a[7], S->st.snd.cpu.sr);
    /* a 68000 interrupt from timer A, and the 68000 raising the SCU request */
    mfresh();
    load68k(" .base 0\n .long $7f000\n .long start\n .org $64\n .long irq1\n .org $100\n"
            "start: move.w #$0040,$10041e\n move.w #$0040,$100424\n move.w #$00fe,$100418\n"
            " move.w #$0020,$10042a\n move #$2000,sr\nloop: bra.s loop\n"
            "irq1: move.w #$0040,$100422\n addq.w #1,$1000.w\n move.w #$0020,$10042c\n rte\n");
    sound_cpu_on(&S->st.snd, S->st.sound);
    saturn_sync(S, 609);
    CHECK(S->st.snd.cpu.ipl == 1, "timer A: 68000 level 1 at the boundary (%u)", S->st.snd.cpu.ipl);
    CHECK(!ist(SCU_SOUND_REQ), "no request yet");
    saturn_sync(S, 1217);
    CHECK(S->st.sound[0x1001] == 1 && S->st.snd.cpu.ipl == 0, "the handler ran once");
    CHECK(!ist(SCU_SOUND_REQ), "the 68000's MCIPD write waits for the boundary");
    saturn_sync(S, 1218);
    CHECK(ist(SCU_SOUND_REQ), "SCU request at the boundary after the 68000's write");
    /* SMPC SNDON / SNDOFF */
    mfresh();
    load68k(" .base 0\n .long $7f000\n .long start\nstart: addq.w #1,$1000.w\n bra.s start\n");
    W(1, 0x2010001F, 0x06);                      /* COMREG SNDON */
    saturn_sync(S, 20000);
    CHECK(S->st.snd.cpu_on && S->st.sound[0x1001] != 0, "SNDON starts the 68000");
    W(1, 0x2010001F, 0x07);                      /* SNDOFF */
    saturn_sync(S, 40000);
    uint8_t v = S->st.sound[0x1001];
    saturn_sync(S, 60000);
    CHECK(!S->st.snd.cpu_on && S->st.sound[0x1001] == v, "SNDOFF holds it");
    return group_end("machine", "bus access and mirrors, sample times, SCU sound request (timer, main write, 68000 write), SCU DMA factor, the 68000 in step, SNDON/SNDOFF");
}

int main(void)
{
    A = calloc(1, sizeof *A);
    S = calloc(1, sizeof *S);
    if (!A || !S) { printf("FAIL scsp-unit: out of memory\n"); return 1; }
    verbose = getenv("SCSP_UNIT_VERBOSE") != NULL;
    int bad = 0;
    bad += test_registers();
    bad += test_keys();
    bad += test_wave();
    bad += test_loops();
    bad += test_envelope();
    bad += test_mixer();
    bad += test_fm();
    bad += test_lfo();
    bad += test_timers();
    bad += test_dma();
    bad += test_dsp();
    bad += test_machine();
    free(A);
    free(S);
    return bad != 0;
}
