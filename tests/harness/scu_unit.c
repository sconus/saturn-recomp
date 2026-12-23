/* Exact-value tests of the SCU, called from C without a CPU program:
 * registers, interrupts (A-bus and AIACK), timers 0 and 1 at exact
 * cycles, DMA (direct, indirect, every start factor, add values, odd
 * ends, illegal cases, end times) and the DSP (every instruction family,
 * flags, delay slots, loops, DMA, the control port). The expected values
 * come from the SCU User's Manual and plans/08-scu.md, worked out by hand.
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
    if (fails_in_group) printf("FAIL scu-unit/%s: %d problem(s); first: %s\n", name, fails_in_group, first_fail);
    else printf("PASS scu-unit/%s: %s\n", name, desc);
    return fails_in_group != 0;
}

static Saturn *S;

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
/* the master's time for the accesses that follow */
static void at(uint64_t t) { S->d.running = 0; S->d.chip[0].cpu.cycles = t; }
/* with the display timing (timer tests) or without it (no blanking events) */
static void fresh_timing(void) { saturn_init(S, 16); at(0); }
static void fresh(void) { fresh_timing(); S->st.vdp2.next = SH2_NEVER; }
static void sync(uint64_t t) { saturn_sync(S, t); }
static void sw(uint32_t off, uint32_t v) { W(4, 0x25FE0000u + off, v); }
static uint32_t sr(uint32_t off) { return R(4, 0x25FE0000u + off); }
static int ist(unsigned bit) { return (S->st.scu.ist >> bit) & 1u; }
static void ist_clear(void) { S->st.scu.ist = 0; S->st.scu.acked = 0; }
static uint8_t *hw(uint32_t a) { return &S->st.hwram[a & 0xFFFFFu]; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t get32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

/* hw 0x06010000.. = 0x10, 0x11, 0x12, ... */
static void pattern(void) { for (int i = 0; i < 64; i++) *hw(0x06010000u + (uint32_t)i) = (uint8_t)(0x10 + i); }

/* ---- 1. registers ---- */
static int test_registers(void)
{
    group_start();
    fresh();
    CHECK(sr(0x0C) == 0x101 && sr(0x2C) == 0x101 && sr(0x4C) == 0x101, "DxAD reset %x", sr(0x0C));
    CHECK(sr(0x14) == 7 && sr(0x34) == 7 && sr(0x54) == 7, "DxMD reset %x", sr(0x14));
    CHECK(sr(0x10) == 0, "DxEN reset");
    CHECK(sr(0xA0) == 0xBFFF && sr(0xA4) == 0 && sr(0xA8) == 0, "IMS/IST/AIACK reset %x %x %x", sr(0xA0), sr(0xA4), sr(0xA8));
    CHECK(sr(0xB8) == 0x10 && sr(0xC4) == 0 && sr(0xC8) == 4, "AREF/RSEL/VER reset %x %x %x", sr(0xB8), sr(0xC4), sr(0xC8));
    CHECK(sr(0x80) == 0 && sr(0x98) == 0, "PPAF/T1MD reset");
    sw(0x00, 0xFFFFFFFF); CHECK(sr(0x00) == 0x07FFFFFF, "D0R 27 bits: %x", sr(0x00));
    sw(0x24, 0xFFFFFFFF); CHECK(sr(0x24) == 0x07FFFFFF, "D1W 27 bits: %x", sr(0x24));
    sw(0x08, 0xFFFFFFFF); CHECK(S->st.scu.dma[0].c == 0xFFFFF && sr(0x08) == 0, "D0C 20 bits, reads 0: %x", S->st.scu.dma[0].c);
    sw(0x28, 0xFFFFFFFF); CHECK(S->st.scu.dma[1].c == 0xFFF, "D1C 12 bits: %x", S->st.scu.dma[1].c);
    sw(0x48, 0xFFFFFFFF); CHECK(S->st.scu.dma[2].c == 0xFFF, "D2C 12 bits: %x", S->st.scu.dma[2].c);
    sw(0x0C, 0xFFFFFFFF); CHECK(sr(0x0C) == 0x107, "D0AD bits: %x", sr(0x0C));
    sw(0x14, 0xFFFFFFF8); CHECK(sr(0x14) == 0x01010100, "D0MD bits: %x", sr(0x14));
    sw(0x30, 0x100); CHECK(sr(0x30) == 0x100, "D1EN enable bit");
    sw(0x90, 0xFFFFFFFF); CHECK(sr(0x90) == 0x3FF, "T0C 10 bits: %x", sr(0x90));
    sw(0x94, 0xFFFFFFFF); CHECK(sr(0x94) == 0x1FF, "T1S 9 bits: %x", sr(0x94));
    sw(0x98, 0xFFFFFFFE); CHECK(sr(0x98) == 0x100, "T1MD bits: %x", sr(0x98));
    sw(0xA8, 0xFFFFFFFF); CHECK(sr(0xA8) == 1, "AIACK 1 bit");
    sw(0xB0, 0xFFFFFFFF); CHECK(sr(0xB0) == 0x7FFD7FFD, "ASR0 bits: %x", sr(0xB0));
    sw(0xB4, 0xFFFFFFFF); CHECK(sr(0xB4) == 0x700D7FFD, "ASR1 bits: %x", sr(0xB4));
    sw(0xB8, 0xFFFFFFFF); CHECK(sr(0xB8) == 0x1F, "AREF bits: %x", sr(0xB8));
    sw(0xC4, 0xFFFFFFFF); CHECK(sr(0xC4) == 1, "RSEL 1 bit");
    sw(0xC8, 0xFFFFFFFF); CHECK(sr(0xC8) == 4, "VER read only");
    sw(0x9C, 0x12345678); CHECK(sr(0x9C) == 0x12345678, "unused register keeps plain storage");
    /* step 17: DSTA is the DMA status, read only: 0 with no level running */
    sw(0x7C, 0x12345678); CHECK(sr(0x7C) == 0, "DSTA read only, 0 when idle: %x", sr(0x7C));
    /* byte and word writes change only their bytes */
    sw(0x04, 0x06000000); W(1, 0x25FE0007, 0x55); CHECK(sr(0x04) == 0x06000055, "D0W byte write: %x", sr(0x04));
    W(2, 0x25FE0004, 0x0123); CHECK(sr(0x04) == 0x01230055, "D0W word write: %x", sr(0x04));
    /* the DSP data port: PDA then PDD writes and reads move on */
    sw(0x88, 0x41); sw(0x8C, 0xAAAA0001); sw(0x8C, 0xAAAA0002);
    CHECK(S->st.scu.dsp.data[1][1] == 0xAAAA0001 && S->st.scu.dsp.data[1][2] == 0xAAAA0002, "PDD writes");
    sw(0x88, 0x7F); sw(0x8C, 0xBB); CHECK(S->st.scu.dsp.data[1][63] == 0xBB && S->st.scu.dsp.pda == 0x40, "PDD wraps in its RAM: pda %x", S->st.scu.dsp.pda);
    sw(0x88, 0x41);
    CHECK(sr(0x8C) == 0xAAAA0001 && sr(0x8C) == 0xAAAA0002, "PDD reads move on");
    uint8_t before = S->st.scu.dsp.pda;
    (void)saturn_peek8(S, 0x25FE008F);
    CHECK(S->st.scu.dsp.pda == before, "a peek of PDD moved the address on");
    /* the program port: LE loads PC, PPD writes and moves on */
    sw(0x80, 0x8010); sw(0x84, 0x11111111); sw(0x84, 0x22222222);
    CHECK(S->st.scu.dsp.prog[0x10] == 0x11111111 && S->st.scu.dsp.prog[0x11] == 0x22222222 && (sr(0x80) & 0xFF) == 0x12,
          "PPD: prog %08x pc %x", S->st.scu.dsp.prog[0x10], sr(0x80) & 0xFF);
    sw(0x80, 0x0020); CHECK((sr(0x80) & 0xFF) == 0x12, "P7-0 without LE ignored");
    return group_end("registers", "reset values, register widths, write-only reads, partial writes, DSP ports");
}

/* ---- 2. interrupts: the new sources, A-bus and AIACK ---- */
static int test_interrupts(void)
{
    group_start();
    fresh();
    const SH2OnChip *m = &S->d.chip[0].st;
    sw(0xA0, 0);                                  /* IMS: all unmasked, A-bus too */
    saturn_raise(S, 16);
    CHECK(m->irl == 0, "A-bus with AIACK 0 drives: level %u", m->irl);
    sw(0xA8, 1);
    CHECK(m->irl == 7 && m->irl_vector == 0x50, "A-bus 0 after AIACK: level %u vector %02x", m->irl, m->irl_vector);
    S->d.chip[0].irl_ack(S->d.chip[0].irl_ack_ctx, &S->d.chip[0]);
    CHECK(sr(0xA8) == 0 && m->irl == 0, "accepting an A-bus interrupt clears AIACK: %x", sr(0xA8));
    saturn_raise(S, 25);
    CHECK(m->irl == 0, "A-bus 9 while AIACK 0");
    sw(0xA8, 1);
    CHECK(m->irl == 1 && m->irl_vector == 0x59, "A-bus 9 after AIACK: level %u vector %02x", m->irl, m->irl_vector);
    sw(0xA0, 0x8000);
    CHECK(m->irl == 0, "IMS bit 15 with AIACK 1");
    sw(0xA0, 0);
    /* accepting a normal source leaves AIACK */
    saturn_raise(S, SCU_TIMER0);
    CHECK(m->irl == 12 && m->irl_vector == 0x43, "timer 0: level %u", m->irl);
    S->d.chip[0].irl_ack(S->d.chip[0].irl_ack_ctx, &S->d.chip[0]);
    CHECK(sr(0xA8) == 1 && m->irl == 1, "AIACK after a timer interrupt: %x, level %u", sr(0xA8), m->irl);
    ist_clear();
    static const struct { unsigned bit, level, vector; } src[] = {
        { SCU_TIMER1, 11, 0x44 }, { SCU_DSP_END, 10, 0x45 }, { SCU_DMA2_END, 6, 0x49 }, { SCU_DMA1_END, 6, 0x4A },
        { SCU_DMA0_END, 5, 0x4B }, { SCU_DMA_ILLEGAL, 3, 0x4C },
    };
    for (size_t i = 0; i < sizeof src / sizeof src[0]; i++) {
        ist_clear();
        saturn_raise(S, src[i].bit);
        CHECK(m->irl == src[i].level && m->irl_vector == src[i].vector, "source %u: level %u vector %02x",
              src[i].bit, m->irl, m->irl_vector);
    }
    return group_end("interrupts", "A-bus sources need AIACK and clear it when accepted; timer, DSP and DMA sources");
}

/* ---- 3. timers (NTSC 320 dots: 1708 cycles a line, H-blank IN 1280
 * cycles into it; V-blank OUT comes with line 262, the last of the frame's
 * 263 (plans/18)) ---- */
#define LINE 1708u
#define HBI(l) ((uint64_t)(l) * LINE + 1280u)
static int test_timers(void)
{
    group_start();
    /* timer 0: line count 5 is the H-blank IN of line 4 */
    fresh_timing();
    sw(0x90, 5); sw(0x98, 1);
    sync(HBI(4) - 1);
    CHECK(!ist(3), "timer 0 early (count %u)", S->st.scu.t0count);
    sync(HBI(4));
    CHECK(ist(3) && S->st.scu.t0count == 5, "timer 0 at the 5th H-blank IN: IST %x count %u", S->st.scu.ist, S->st.scu.t0count);
    /* T0C = 0: at V-blank OUT */
    fresh_timing();
    sw(0x90, 0); sw(0x98, 1);
    sync(262u * LINE - 1);
    CHECK(!ist(3) && S->st.scu.t0count == 262, "T0C 0 before V-blank OUT: count %u", S->st.scu.t0count);
    sync(262u * LINE);
    CHECK(ist(3) && S->st.scu.t0count == 0, "T0C 0 at V-blank OUT: count %u", S->st.scu.t0count);
    /* TENB = 0: no timer interrupts, timer 0 still counts */
    fresh_timing();
    sw(0x90, 3); sw(0x94, 10); sw(0x98, 0);
    sync(HBI(10));
    CHECK(!ist(3) && !ist(4) && S->st.scu.t0count == 11, "TENB 0: IST %x count %u", S->st.scu.ist, S->st.scu.t0count);
    /* timer 1: T1S 10 = 40 cycles after each H-blank IN */
    fresh_timing();
    sw(0x94, 10); sw(0x98, 1);
    sync(HBI(0) + 39);
    CHECK(!ist(4), "timer 1 early");
    sync(HBI(0) + 40);
    CHECK(ist(4), "timer 1 at H-blank IN + 40");
    ist_clear();
    sync(HBI(1) + 39);
    CHECK(!ist(4), "timer 1 line 1 early");
    sync(HBI(1) + 40);
    CHECK(ist(4), "timer 1 again on line 1");
    /* T1S 0 = 512 counts = 2048 cycles, longer than a line: the H-blank
     * IN of line 1 comes while it runs, so the next load is on line 2 */
    fresh_timing();
    sw(0x94, 0); sw(0x98, 1);
    sync(HBI(0) + 2047);
    CHECK(!ist(4), "T1S 0 early");
    sync(HBI(0) + 2048);
    CHECK(ist(4), "T1S 0 counts 512");
    ist_clear();
    sync(HBI(2) + 2047);
    CHECK(!ist(4), "not reloaded on line 1");
    sync(HBI(2) + 2048);
    CHECK(ist(4), "reloaded on line 2");
    /* T1MD bit 8: only on the line where timer 0 matched (count 3 = line 2) */
    fresh_timing();
    sw(0x90, 3); sw(0x94, 10); sw(0x98, 0x101);
    sync(HBI(2) + 39);
    CHECK(!ist(4) && ist(3), "mode 1: IST %x before", S->st.scu.ist);
    sync(HBI(2) + 40);
    CHECK(ist(4), "mode 1: timer 1 on the timer 0 line");
    ist_clear();
    sync(HBI(3) + 40);
    CHECK(!ist(4), "mode 1: not on the next line");
    /* clearing TENB stops a running timer 1 */
    fresh_timing();
    sw(0x94, 100); sw(0x98, 1);
    sync(HBI(0) + 100);
    at(HBI(0) + 100);
    sw(0x98, 0);
    sync(HBI(0) + 500);
    CHECK(!ist(4) && S->st.scu.t1_at == SCU_NEVER, "TENB cleared while running");
    return group_end("timers", "timer 0 count, compare and T0C 0, timer 1 at 4 cycles a count, T1S 0, a long T1S, T1MD, TENB");
}

/* ---- 4. DMA, direct mode ---- */
static void dma_set(unsigned l, uint32_t r, uint32_t w, uint32_t c, uint32_t ad, uint32_t md)
{
    uint32_t b = 0x20u * l;
    sw(b + 0x00, r); sw(b + 0x04, w); sw(b + 0x08, c); sw(b + 0x0C, ad); sw(b + 0x14, md);
}
static void go(unsigned l) { sw(0x20u * l + 0x10, 0x101); }

static int test_dma(void)
{
    group_start();
    fresh();
    pattern();
    /* level 0, work RAM to VDP2 VRAM, 16 bytes; end 8 + 4 x 4 cycles later */
    at(1000);
    dma_set(0, 0x06010000, 0x05E00000, 16, 0x101, 7);
    go(0);
    int ok = 1;
    for (int i = 0; i < 16; i++) if (S->st.vdp2_vram[i] != 0x10 + i) ok = 0;
    CHECK(ok && S->st.vdp2_vram[16] == 0, "direct copy to VDP2 VRAM");
    CHECK(S->st.scu.dma[0].end == 1024, "end time %llu", (unsigned long long)S->st.scu.dma[0].end);
    /* plans/23: the source is in work RAM: both CPUs are off their bus until then */
    CHECK(S->d.chip[0].st.bus_free == 1024 && S->d.chip[1].st.bus_free == 1024, "bus of the CPUs free at %llu, %llu",
          (unsigned long long)S->d.chip[0].st.bus_free, (unsigned long long)S->d.chip[1].st.bus_free);
    /* while running: the registers take the next transfer, and GO starts it at the end of this one */
    at(1010);
    sw(0x00, 0x06010020); sw(0x04, 0x05E00100);
    CHECK(sr(0x00) == 0x06010020, "D0R written while running: %x", sr(0x00));
    go(0);
    CHECK(sr(0x10) == 0x100 && S->st.vdp2_vram[0x100] == 0 && S->st.scu.dma[0].end == 1024, "a queued start: EN %x", sr(0x10));
    sync(1023);
    CHECK(!ist(SCU_DMA0_END) && S->st.vdp2_vram[0x100] == 0, "end interrupt early");
    sync(1024);
    CHECK(ist(SCU_DMA0_END) && S->st.vdp2_vram[0x100] == 0x30 && S->st.scu.dma[0].end == 1048, "the queued transfer: %02x, end %llu",
          S->st.vdp2_vram[0x100], (unsigned long long)S->st.scu.dma[0].end);
    ist_clear();
    sync(1048);
    CHECK(ist(SCU_DMA0_END) && S->st.scu.dma[0].end == SCU_NEVER, "end interrupt of the queued transfer, and no third one");
    /* from B-bus to B-bus-free CPUs: sound RAM is not on the CPUs' bus, but the target is always seen: A-bus to B-bus */
    fresh();
    at(1000);
    dma_set(0, 0x02400000, 0x05E00000, 16, 0x101, 7);
    go(0);
    CHECK(S->d.chip[0].st.bus_free < 1000 && S->st.scu.dma[0].end != SCU_NEVER, "A-bus to B-bus took the CPUs' bus until %llu",
          (unsigned long long)S->d.chip[0].st.bus_free);

    /* level 1, write add 0x20 (code 5) to VDP1 VRAM, WUP: 16-bit units 32 bytes apart */
    fresh();
    pattern();
    dma_set(1, 0x06010000, 0x05C00008, 8, 0x105, 0x107);
    go(1);
    const uint8_t *v1 = S->st.vdp1_vram;
    CHECK(v1[0x08] == 0x10 && v1[0x09] == 0x11 && v1[0x28] == 0x12 && v1[0x29] == 0x13 &&
          v1[0x48] == 0x14 && v1[0x49] == 0x15 && v1[0x68] == 0x16 && v1[0x69] == 0x17 && v1[0x0A] == 0 && v1[0x2A] == 0,
          "write add 0x20: %02x %02x %02x %02x", v1[0x08], v1[0x28], v1[0x48], v1[0x68]);
    CHECK(sr(0x24) == 0x05C00088 && sr(0x20) == 0x06010000, "WUP: D1W %x D1R %x", sr(0x24), sr(0x20));

    /* level 2, odd ends (the manual's figure 2.1: 1H-50H to 6H-55H) into sound RAM */
    fresh();
    for (uint32_t j = 0; j < 0x60; j++) *hw(0x06020000u + j) = (uint8_t)(j * 7 + 3);
    dma_set(2, 0x06020001, 0x05A00006, 0x50, 0x101, 7);
    go(2);
    ok = 1;
    for (uint32_t i = 0; i < 0x50; i++) if (S->st.sound[6 + i] != *hw(0x06020001u + i)) ok = 0;
    CHECK(ok && S->st.sound[5] == 0 && S->st.sound[0x56] == 0, "odd ends: %02x %02x %02x", S->st.sound[5], S->st.sound[6], S->st.sound[0x56]);
    /* plans/18: 13 a 16-bit word into sound RAM (40 words) */
    CHECK(S->st.scu.dma[2].end == 8 + 13u * 40u, "odd ends time %llu", (unsigned long long)S->st.scu.dma[2].end);

    /* read add 0: the same longword three times */
    fresh();
    pattern();
    dma_set(0, 0x06010000, 0x05E00040, 12, 0x001, 7);
    go(0);
    ok = 1;
    for (int i = 0; i < 12; i++) if (S->st.vdp2_vram[0x40 + i] != 0x10 + (i & 3)) ok = 0;
    CHECK(ok, "read add 0: %02x %02x", S->st.vdp2_vram[0x44], S->st.vdp2_vram[0x48]);

    /* plans/20: the B-bus reads on even so; only the address register stays */
    fresh();
    for (int i = 0; i < 8; i++) S->st.vdp1_vram[i] = (uint8_t)(0xC0 + i);
    dma_set(0, 0x05C00000, 0x06060000, 8, 0x002, 0x10007);
    go(0);
    CHECK(get32(hw(0x06060000)) == 0xC0C1C2C3 && get32(hw(0x06060004)) == 0xC4C5C6C7 && sr(0x00) == 0x05C00000,
          "B-bus read add 0: %08x D0R %x", get32(hw(0x06060004)), sr(0x00));

    /* plans/20: a write step of 2 into work RAM: two longwords to each address */
    fresh();
    for (int i = 0; i < 21; i++) S->st.vdp1_vram[i] = (uint8_t)(0xC0 + i);
    dma_set(0, 0x05C00000, 0x06060000, 21, 0x101, 0x107);
    go(0);
    CHECK(get32(hw(0x06060000)) == 0xC4C5C6C7 && get32(hw(0x06060004)) == 0xCCCDCECF && get32(hw(0x06060008)) == 0xD4D1D2D3 &&
          get32(hw(0x0606000C)) == 0 && sr(0x04) == 0x06060009, "write add 2 to work RAM: %08x %08x %08x D0W %x",
          get32(hw(0x06060000)), get32(hw(0x06060004)), get32(hw(0x06060008)), sr(0x04));
    fresh();
    for (int i = 0; i < 10; i++) S->st.vdp1_vram[i] = (uint8_t)(0xC0 + i);
    dma_set(0, 0x05C00000, 0x06060002, 10, 0x101, 7);
    go(0);
    CHECK(get32(hw(0x06060000)) == 0x0000C0C1 && get32(hw(0x06060004)) == 0xC6C7C8C9, "the same from +2: %08x %08x",
          get32(hw(0x06060000)), get32(hw(0x06060004)));

    fresh();
    for (int i = 0; i < 12; i++) S->st.vdp1_vram[i] = (uint8_t)(0xC0 + i);
    dma_set(0, 0x05C00000, 0x06060000, 12, 0x103, 0x107);
    go(0);
    CHECK(get32(hw(0x06060000)) == 0xC0C1C2C3 && get32(hw(0x06060004)) == 0 && get32(hw(0x06060008)) == 0xC4C5C6C7 &&
          get32(hw(0x06060010)) == 0xC8C9CACB && sr(0x04) == 0x06060014, "write add 8 to work RAM: %08x %08x D0W %x",
          get32(hw(0x06060008)), get32(hw(0x06060010)), sr(0x04));

    /* write add 0 to work RAM: every longword to the same address */
    fresh();
    pattern();
    dma_set(0, 0x05A00000, 0x06060000, 8, 0x100, 7);
    memcpy(S->st.sound, "ABCDEFGH", 8);
    go(0);
    CHECK(get32(hw(0x06060000)) == 0x45464748 && get32(hw(0x06060004)) == 0, "write add 0: %08x", get32(hw(0x06060000)));

    /* RUP and WUP: the next start goes on from where the last ended */
    fresh();
    pattern();
    at(0);
    dma_set(0, 0x06010000, 0x05E00100, 4, 0x101, 0x10107);
    go(0);
    CHECK(sr(0x00) == 0x06010004 && sr(0x04) == 0x05E00104, "RUP/WUP: %x %x", sr(0x00), sr(0x04));
    sync(100);
    at(100);
    go(0);
    CHECK(get32(&S->st.vdp2_vram[0x100]) == 0x10111213 && get32(&S->st.vdp2_vram[0x104]) == 0x14151617,
          "second start: %08x", get32(&S->st.vdp2_vram[0x104]));

    /* count 0 is the largest: 4 KB for level 1 */
    fresh();
    for (uint32_t j = 0; j < 0x1004; j++) *hw(0x06040000u + j) = (uint8_t)(j ^ 0x5A);
    dma_set(1, 0x06040000, 0x05E10000, 0, 0x101, 7);
    go(1);
    CHECK(S->st.vdp2_vram[0x10FFF] == (uint8_t)(0xFFF ^ 0x5A) && S->st.vdp2_vram[0x11000] == 0,
          "count 0: %02x %02x", S->st.vdp2_vram[0x10FFF], S->st.vdp2_vram[0x11000]);
    CHECK(S->st.scu.dma[1].end == 8 + 4u * 1024u, "count 0 time");

    /* illegal: low work RAM, same bus, writing to the A-bus, reading VDP2 */
    static const struct { uint32_t r, w; const char *what; } bad[] = {
        { 0x00200000, 0x05E00000, "low work RAM" },
        { 0x06010000, 0x06070000, "work RAM to work RAM" },
        { 0x05C00000, 0x05E00000, "B-bus to B-bus" },
        { 0x06010000, 0x02000000, "writing to the A-bus" },
        { 0x05E00000, 0x06070000, "reading VDP2" },
        { 0x06010000, 0x05FE0000, "SCU registers" },
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        fresh();
        pattern();
        S->st.lwram[0] = 0x77;
        S->st.vdp2_vram[0] = 0x66;
        dma_set(0, bad[i].r, bad[i].w, 4, 0x101, 7);
        go(0);
        CHECK(ist(SCU_DMA_ILLEGAL) && S->st.scu.dma[0].end == SCU_NEVER && *hw(0x06070000) == 0 &&
              S->st.vdp2_vram[0] == 0x66, "illegal %s: IST %x", bad[i].what, S->st.scu.ist);
    }
    /* allowed: A-bus to work RAM (no cartridge: all ones) */
    fresh();
    dma_set(0, 0x02000000, 0x06070000, 4, 0x101, 7);
    go(0);
    CHECK(!ist(SCU_DMA_ILLEGAL) && get32(hw(0x06070000)) == 0xFFFFFFFF, "A-bus to work RAM");

    /* GO does nothing without the enable bit or with another factor */
    fresh();
    pattern();
    dma_set(0, 0x06010000, 0x05E00000, 4, 0x101, 7);
    sw(0x10, 1);
    dma_set(1, 0x06010000, 0x05E00010, 4, 0x101, 0);
    sw(0x30, 0x101);
    CHECK(S->st.vdp2_vram[0] == 0 && S->st.vdp2_vram[0x10] == 0, "GO without enable or factor 7");
    return group_end("dma", "direct copies, end time, write protection, B-bus write add, odd ends, read add 0, RUP/WUP, count 0, illegal cases");
}

/* ---- 5. DMA start factors ---- */
static int test_factors(void)
{
    group_start();
    /* V-blank IN (line 224 starts at 224 x 1708 = 382592) */
    fresh_timing();
    pattern();
    dma_set(2, 0x06010000, 0x05E00200, 4, 0x101, SCU_F_VBIN);
    sw(0x50, 0x100);
    sync(382591);
    CHECK(S->st.vdp2_vram[0x200] == 0, "V-blank IN DMA early");
    sync(382592);
    CHECK(S->st.vdp2_vram[0x200] == 0x10 && S->st.scu.dma[2].end == 382592 + 12, "V-blank IN DMA");
    sync(382603);
    CHECK(!ist(SCU_DMA2_END), "level 2 end early");
    sync(382604);
    CHECK(ist(SCU_DMA2_END), "level 2 end");
    /* V-blank OUT at 262 x 1708 (plans/18: with the last line) */
    fresh_timing();
    pattern();
    dma_set(0, 0x06010000, 0x05E00200, 4, 0x101, SCU_F_VBOUT);
    sw(0x10, 0x100);
    sync(262u * LINE - 1);
    CHECK(S->st.vdp2_vram[0x200] == 0, "V-blank OUT DMA early");
    sync(262u * LINE);
    CHECK(S->st.vdp2_vram[0x200] == 0x10, "V-blank OUT DMA");
    /* H-blank IN with RUP/WUP: a new longword every line */
    fresh_timing();
    pattern();
    dma_set(1, 0x06010000, 0x05E00300, 4, 0x101, 0x10100 | SCU_F_HBIN);
    sw(0x30, 0x100);
    sync(HBI(0));
    CHECK(get32(&S->st.vdp2_vram[0x300]) == 0x10111213 && S->st.vdp2_vram[0x304] == 0, "H-blank IN line 0");
    sync(HBI(1) - 1);
    CHECK(S->st.vdp2_vram[0x304] == 0, "H-blank IN line 1 early");
    sync(HBI(1));
    CHECK(get32(&S->st.vdp2_vram[0x304]) == 0x14151617, "H-blank IN line 1");
    /* timer 0 (count 2: line 1) and timer 1 (T1S 10: 40 cycles after H-blank IN) */
    fresh_timing();
    pattern();
    sw(0x90, 2); sw(0x94, 10); sw(0x98, 1);
    dma_set(0, 0x06010000, 0x05E00400, 4, 0x101, SCU_F_TIMER0);
    sw(0x10, 0x100);
    dma_set(1, 0x06010004, 0x05E00500, 4, 0x101, SCU_F_TIMER1);
    sw(0x30, 0x100);
    sync(HBI(0) + 39);
    CHECK(S->st.vdp2_vram[0x500] == 0, "timer 1 DMA early");
    sync(HBI(0) + 40);
    CHECK(S->st.vdp2_vram[0x500] == 0x14 && S->st.vdp2_vram[0x400] == 0, "timer 1 DMA");
    sync(HBI(1) - 1);
    CHECK(S->st.vdp2_vram[0x400] == 0, "timer 0 DMA early");
    sync(HBI(1));
    CHECK(S->st.vdp2_vram[0x400] == 0x10, "timer 0 DMA");
    /* sprite draw end: a VDP1 list that is only an end command */
    fresh();
    pattern();
    S->st.vdp1_vram[0] = 0x80;
    dma_set(2, 0x06010000, 0x05E00600, 4, 0x101, SCU_F_SPRITE);
    sw(0x50, 0x100);
    at(500);
    W(2, 0x25D00004, 1);                          /* PTMR: draw now */
    uint64_t e = vdp1_next(&S->st.vdp1);
    CHECK(e > 500 && e != VDP1_NEVER, "drawing end %llu", (unsigned long long)e);
    sync(e - 1);
    CHECK(S->st.vdp2_vram[0x600] == 0, "sprite end DMA early");
    sync(e);
    CHECK(S->st.vdp2_vram[0x600] == 0x10 && ist(SCU_SPRITE_END), "sprite end DMA");
    /* a factor arriving while the level runs is ignored */
    fresh_timing();
    pattern();
    dma_set(0, 0x06040000, 0x05E00000, 0, 0x101, 0x10100 | SCU_F_HBIN);   /* 1 MB: runs for many lines */
    sw(0x10, 0x100);
    sync(HBI(0));
    uint32_t r_after = sr(0x00);
    sync(HBI(3));
    CHECK(sr(0x00) == r_after && r_after == 0x06140000, "busy level restarted: D0R %x", sr(0x00));
    return group_end("factors", "V-blank IN/OUT, H-blank IN, timer 0, timer 1 and sprite end start DMA at their time; busy levels ignore them");
}

/* ---- 6. DMA, indirect mode ---- */
static int test_indirect(void)
{
    group_start();
    fresh();
    pattern();
    uint8_t *t = hw(0x06030000);
    put32(t + 0x00, 8); put32(t + 0x04, 0x05E00500); put32(t + 0x08, 0x06010000);
    put32(t + 0x0C, 4); put32(t + 0x10, 0x05E00600); put32(t + 0x14, 0x06010008 | 0x08000000);
    put32(t + 0x18, 4); put32(t + 0x1C, 0x05E00700); put32(t + 0x20, 0x06010020 | 0x80000000);
    at(2000);
    dma_set(0, 0, 0x06030000, 0, 0x101, 0x01000007);
    go(0);
    CHECK(get32(&S->st.vdp2_vram[0x500]) == 0x10111213 && get32(&S->st.vdp2_vram[0x504]) == 0x14151617 &&
          get32(&S->st.vdp2_vram[0x600]) == 0x18191A1B && S->st.vdp2_vram[0x700] == 0, "indirect: two entries, bit 27 ends");
    CHECK(sr(0x04) == 0x06030000, "WUP 0 keeps D0W: %x", sr(0x04));
    CHECK(S->st.scu.dma[0].end == 2000 + 8 + 2 * 12 + 4 * 3, "indirect time %llu", (unsigned long long)S->st.scu.dma[0].end);
    sync(2044);
    CHECK(ist(SCU_DMA0_END), "indirect end interrupt");
    /* WUP 1: D0W moves past the end entry; the next start runs the next table */
    sw(0x14, 0x01000107);
    at(3000);
    go(0);
    CHECK(sr(0x04) == 0x06030018, "WUP 1: D0W %x", sr(0x04));
    sync(4000);
    at(4000);
    go(0);
    CHECK(get32(&S->st.vdp2_vram[0x700]) == 0x30313233 && sr(0x04) == 0x06030024, "bit 31 ends too: %08x D0W %x",
          get32(&S->st.vdp2_vram[0x700]), sr(0x04));
    /* a table outside high work RAM */
    fresh();
    dma_set(1, 0, 0x00200000, 0, 0x101, 0x01000007);
    go(1);
    CHECK(ist(SCU_DMA_ILLEGAL), "table in low work RAM");
    return group_end("indirect", "table of count/write/read, end bit 27 or 31, WUP keeping or moving the table address, time");
}

/* ---- 7. the DSP ---- */
#define ALU(x)    ((uint32_t)(x) << 26)
enum { A_NOP, A_AND, A_OR, A_XOR, A_ADD, A_SUB, A_AD2, A_SR = 8, A_RR, A_SL, A_RL, A_RL8 = 15 };
#define XLD(s)    ((1u << 25) | ((uint32_t)(s) << 20))
#define XMUL      (2u << 23)
#define XP(s)     ((3u << 23) | ((uint32_t)(s) << 20))
#define YLD(s)    ((1u << 19) | ((uint32_t)(s) << 14))
#define YCLR      (1u << 17)
#define YALU      (2u << 17)
#define YA(s)     ((3u << 17) | ((uint32_t)(s) << 14))
#define D1I(i, d) ((1u << 12) | ((uint32_t)(d) << 8) | ((uint32_t)(i) & 0xFFu))
#define D1M(s, d) ((3u << 12) | ((uint32_t)(d) << 8) | (uint32_t)(s))
#define MVI(i, d) (0x80000000u | ((uint32_t)(d) << 26) | ((uint32_t)(i) & 0x1FFFFFFu))
#define MVIC(i, d, c) (0x80000000u | ((uint32_t)(d) << 26) | (1u << 25) | ((uint32_t)(c) << 19) | ((uint32_t)(i) & 0x7FFFFu))
#define JMP(a)    (0xD0000000u | (uint32_t)(a))
#define JMPC(c, a) (0xD0000000u | (1u << 25) | ((uint32_t)(c) << 19) | (uint32_t)(a))
#define BTM       0xE0000000u
#define LPS       0xE8000000u
#define END       0xF0000000u
#define ENDI      0xF8000000u
#define DMAI(add, hold, out, ram, n) (0xC0000000u | ((uint32_t)(add) << 15) | ((uint32_t)(hold) << 14) | ((uint32_t)(out) << 12) | ((uint32_t)(ram) << 8) | (uint32_t)(n))
#define DMAS(add, hold, out, ram, s) (DMAI(add, hold, out, ram, s) | (1u << 13))
enum { M0, M1, M2, M3, MC0, MC1, MC2, MC3, ALL = 9, ALH = 10 };
enum { D_RX = 4, D_PL, D_RA0, D_WA0, D_LOP = 10, D_TOP, D_CT0, D_CT1, D_CT2, D_CT3 };
#define D_PC 12
enum { C_Z = 0x21, C_NZ = 0x01, C_S = 0x22, C_NS = 0x02, C_C = 0x24, C_NC = 0x04, C_T0 = 0x28, C_NT0 = 0x08, C_ZS = 0x23, C_NZS = 0x03 };

static ScuDsp *D;
static void dsp_load(const uint32_t *p, int n, unsigned addr)
{
    sw(0x80, 0x8000u | addr);
    for (int i = 0; i < n; i++) sw(0x84, p[i]);
}
/* start at addr at time t */
static void dsp_start(unsigned addr, uint64_t t)
{
    sync(t);
    at(t);
    sw(0x80, 0x18000u | addr);
}
/* the same, and run to the end; returns the end time, or SCU_NEVER for a
 * program that still runs after 100 looks */
static uint64_t dsp_go(unsigned addr, uint64_t t)
{
    dsp_start(addr, t);
    uint64_t e = t;
    for (int i = 0; i < 100 && D->ex; i++) { e = D->end; sync(e); }
    return D->ex ? SCU_NEVER : e;
}
static void dram(unsigned r, unsigned a, uint32_t v) { D->data[r][a] = v; }

/* one ALU operation on ACL = a, PL = p; the 32-bit result is stored in RAM1[0] */
static uint32_t alu_op(unsigned op, uint32_t a, uint32_t p)
{
    fresh();
    D = &S->st.scu.dsp;
    dram(0, 0, a); dram(0, 1, p);
    const uint32_t prog[] = {
        YA(MC0),                                  /* ACL = RAM0[0], ACH its sign */
        XP(MC0),                                  /* PL = RAM0[1] */
        ALU(op) | YALU | D1M(ALL, 1),             /* the result to A and RAM1[0] */
        ENDI,
    };
    dsp_load(prog, 4, 0);
    dsp_go(0, 0);
    return D->data[1][0];
}
#define FLAGS(s_, z_, c_) (D->s == (s_) && D->z == (z_) && D->c == (c_))

static int test_dsp_alu(void)
{
    group_start();
    uint32_t r;
    r = alu_op(A_AND, 0xF0F0F0F0, 0xFF00FF00); CHECK(r == 0xF000F000 && FLAGS(1, 0, 0), "AND %08x", r);
    r = alu_op(A_OR, 0x0000F0F0, 0x00FF0000);  CHECK(r == 0x00FFF0F0 && FLAGS(0, 0, 0), "OR %08x", r);
    r = alu_op(A_XOR, 0x12345678, 0x12345678); CHECK(r == 0 && FLAGS(0, 1, 0), "XOR %08x", r);
    r = alu_op(A_ADD, 0xFFFFFFFF, 1);          CHECK(r == 0 && FLAGS(0, 1, 1) && D->v == 0, "ADD carry %08x", r);
    r = alu_op(A_ADD, 0x7FFFFFFF, 1);          CHECK(r == 0x80000000 && FLAGS(1, 0, 0) && D->v == 1, "ADD overflow %08x", r);
    r = alu_op(A_SUB, 0, 1);                   CHECK(r == 0xFFFFFFFF && FLAGS(1, 0, 1) && D->v == 0, "SUB borrow %08x", r);
    r = alu_op(A_SUB, 0x80000000, 1);          CHECK(r == 0x7FFFFFFF && FLAGS(0, 0, 0) && D->v == 1, "SUB overflow %08x", r);
    r = alu_op(A_SR, 0x80000003, 0);           CHECK(r == 0xC0000001 && FLAGS(1, 0, 1), "SR %08x", r);
    r = alu_op(A_RR, 0x00000003, 0);           CHECK(r == 0x80000001 && FLAGS(1, 0, 1), "RR %08x", r);
    r = alu_op(A_SL, 0x80000001, 0);           CHECK(r == 0x00000002 && FLAGS(0, 0, 1), "SL %08x", r);
    r = alu_op(A_RL, 0x80000001, 0);           CHECK(r == 0x00000003 && FLAGS(0, 0, 1), "RL %08x", r);
    r = alu_op(A_RL8, 0x12345678, 0);          CHECK(r == 0x34567812 && FLAGS(0, 0, 0), "RL8 %08x", r);
    r = alu_op(A_RL8, 0x01000080, 0);          CHECK(r == 0x00008001 && FLAGS(0, 0, 1), "RL8 bit 24 %08x", r);
    /* the 32-bit operations keep ACH (here the sign of ACL = all ones) */
    alu_op(A_AND, 0x80000000, 0x80000000);
    CHECK(D->a == 0xFFFF80000000ull, "ACH kept: %012llx", (unsigned long long)D->a);
    /* NOP leaves the flags and gives A unchanged */
    alu_op(A_NOP, 0x00000005, 0);
    CHECK(D->data[1][0] == 5 && FLAGS(0, 0, 0), "ALU NOP");

    /* AD2: 48 bits. A = 0x0000_FFFFFFFF, P = 1: 0x0001_00000000 */
    fresh();
    D = &S->st.scu.dsp;
    D->a = 0x0000FFFFFFFFull; D->p = 1;
    const uint32_t p3[] = {
        ALU(A_AD2) | YALU | D1M(ALH, 1),          /* RAM1[0] = bits 47-16 */
        ALU(A_NOP) | D1M(ALL, 1),                 /* ALU NOP: A, now the sum */
        ENDI,
    };
    dsp_load(p3, 3, 0);
    dsp_go(0, 0);
    CHECK(D->data[1][0] == 0x00010000 && D->data[1][1] == 0 && D->a == 0x000100000000ull && FLAGS(0, 0, 0),
          "AD2: %08x %08x A %012llx", D->data[1][0], D->data[1][1], (unsigned long long)D->a);
    /* AD2 carry out of bit 47, and its sign and zero flags */
    fresh();
    D = &S->st.scu.dsp;
    D->a = 0xFFFFFFFFFFFFull; D->p = 1;
    const uint32_t p4[] = { ALU(A_AD2) | YALU, ENDI };
    dsp_load(p4, 2, 0);
    dsp_go(0, 0);
    CHECK(D->a == 0 && FLAGS(0, 1, 1) && D->v == 0, "AD2 carry: A %012llx s%d z%d c%d", (unsigned long long)D->a, D->s, D->z, D->c);
    fresh();
    D = &S->st.scu.dsp;
    D->a = 0x7FFFFFFFFFFFull; D->p = 1;
    dsp_load(p4, 2, 0);
    dsp_go(0, 0);
    CHECK(D->a == 0x800000000000ull && FLAGS(1, 0, 0) && D->v == 1, "AD2 overflow");
    /* PPAF shows the flags; reading it clears V (and E) */
    uint32_t f = sr(0x80);
    CHECK((f & 0x007C0000u) == ((1u << 22) | (1u << 19) | (1u << 18)), "PPAF flags %08x", f);
    f = sr(0x80);
    CHECK(!(f & (1u << 19)) && !(f & (1u << 18)) && (f & (1u << 22)), "PPAF read clears V and E: %08x", f);
    return group_end("dsp-alu", "AND OR XOR ADD SUB AD2 SR RR SL RL RL8 and NOP: results, ACH, flags S Z C V, PPAF reads");
}

static int test_dsp_flow(void)
{
    group_start();
    /* the assembler's sample 1: copy 12 words of RAM0 to RAM1 with LPS */
    fresh();
    D = &S->st.scu.dsp;
    for (unsigned i = 0; i < 12; i++) dram(0, i, 0x100 + i);
    const uint32_t s1[] = { D1I(0, D_CT0), D1I(0, D_CT1), D1I(11, D_LOP), LPS, D1M(MC0, 1), ENDI };
    dsp_load(s1, 6, 0);
    dsp_start(0, 1000);
    uint64_t e = D->end;
    /* an empty step (the first fetch), 3 setup + LPS + 12 copies + ENDI = 18 steps, 2 cycles each */
    CHECK(e == 1000 + 36, "sample 1 end %llu", (unsigned long long)e);
    CHECK((sr(0x80) & 0x10000u) && !ist(SCU_DSP_END), "EX while running");
    /* plans/20: it runs along: at 1020 ten steps are done, five words copied */
    at(1020);
    CHECK((sr(0x80) & 0x10000u) && D->ct[1] == 5 && D->data[1][4] == 0x104 && D->data[1][5] == 0, "half way: ct1 %u", D->ct[1]);
    CHECK(sr(0x8C) == 0xFFFFFFFFu, "PDD while running: %08x", sr(0x8C));
    sync(1035);
    CHECK(!ist(SCU_DSP_END) && D->ex, "DSP end early");
    sync(1036);
    int ok = 1;
    for (unsigned i = 0; i < 12; i++) if (D->data[1][i] != 0x100 + i) ok = 0;
    CHECK(ok && D->data[1][12] == 0 && D->ct[0] == 12 && D->ct[1] == 12 && D->lop == 0xFFF, "sample 1: ct %u %u", D->ct[0], D->ct[1]);
    at(1036);
    CHECK(ist(SCU_DSP_END) && !(sr(0x80) & 0x10000u), "DSP end interrupt, EX 0");
    CHECK((sr(0x80) & 0xFFu) == 7, "PC after ENDI: %x", sr(0x80) & 0xFF);

    /* sample 2b: 2 x 3 + 4 x 5 = 26, the buses of one instruction in parallel */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t s2[] = {
        D1I(0, D_CT0), D1I(0, D_CT1),
        MVI(2, 0), MVI(3, 1), MVI(4, 0), MVI(5, 1),
        D1I(0, D_CT0), D1I(0, D_CT1),
        XLD(MC0) | YLD(MC1) | D1I(0, D_CT2),
        XLD(MC0) | XMUL | YLD(MC1) | YCLR,
        ALU(A_AD2) | XMUL | YALU,
        ALU(A_AD2) | D1M(ALL, 2),                 /* MOV ALL,MC2 */
        ENDI,
    };
    dsp_load(s2, 13, 0);
    dsp_go(0, 0);
    CHECK(D->data[2][0] == 26 && D->ct[2] == 1, "sample 2b: %u", D->data[2][0]);
    CHECK(D->p == 20 && D->a == 6, "sample 2b registers P %llu A %llu", (unsigned long long)D->p, (unsigned long long)D->a);

    /* MVI: 25-bit signed, conditional 19-bit signed */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t mv[] = {
        MVI(0x1FFFFFF, D_RX),                     /* -1 */
        MVI(0x0FFFFFF, D_PL),                     /* +16777215 */
        ALU(A_XOR),                               /* ACL 0 ^ PL: Z 0, S 0 */
        MVIC(0x7FFFF, 0, C_NZ),                   /* taken: -1 to RAM0[0] */
        MVIC(5, 0, C_Z),                          /* not taken */
        MVIC(6, 0, C_NZS),                        /* taken */
        MVIC(7, 0, C_S),                          /* not taken */
        MVI(0x40000, D_LOP),                      /* LOP keeps 12 bits: 0 */
        ENDI,
    };
    dsp_load(mv, 9, 0);
    dsp_go(0, 0);
    CHECK(D->rx == 0xFFFFFFFF && (uint32_t)D->p == 0x00FFFFFF, "MVI 25 bits: rx %08x pl %08x", D->rx, (uint32_t)D->p);
    CHECK(D->data[0][0] == 0xFFFFFFFF && D->data[0][1] == 6 && D->ct[0] == 2 && D->lop == 0, "MVI conditions: %x %x ct %u",
          D->data[0][0], D->data[0][1], D->ct[0]);

    /* JMP and its delay slot */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t jp[] = { JMP(3), MVI(1, 0), MVI(2, 0), MVI(3, 0), ENDI };
    dsp_load(jp, 5, 0);
    e = dsp_go(0, 0);
    CHECK(D->data[0][0] == 1 && D->data[0][1] == 3 && D->ct[0] == 2 && e == 10, "JMP delay slot: %u %u ct %u end %llu",
          D->data[0][0], D->data[0][1], D->ct[0], (unsigned long long)e);
    /* conditional jumps: Z after XOR of equal values, C, NZS */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t jc[] = {
        ALU(A_XOR),                               /* 0: Z = 1 */
        JMPC(C_NZ, 9),                            /* 1: not taken */
        JMPC(C_C, 9),                             /* 2: not taken (C = 0) */
        JMPC(C_ZS, 6),                            /* 3: taken */
        MVI(1, 0),                                /* 4: delay slot */
        MVI(2, 0),                                /* 5: skipped */
        MVI(3, 0),                                /* 6 */
        ENDI,                                     /* 7 */
        ENDI,
        MVI(9, 0),                                /* 9 */
        ENDI,
    };
    dsp_load(jc, 11, 0);
    dsp_go(0, 0);
    CHECK(D->data[0][0] == 1 && D->data[0][1] == 3 && D->ct[0] == 2, "conditional jumps: %u %u", D->data[0][0], D->data[0][1]);

    /* BTM: body LOP + 1 times, its delay slot each time */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t bt[] = { D1I(2, D_LOP), D1I(2, D_TOP), MVI(1, 0), BTM, MVI(2, 1), ENDI };
    dsp_load(bt, 6, 0);
    e = dsp_go(0, 0);
    /* the empty step + 2 + 3 x (body, BTM, slot) + ENDI = 13 */
    CHECK(D->ct[0] == 3 && D->ct[1] == 3 && D->lop == 0xFFF && e == 26, "BTM: ct %u %u lop %u end %llu",
          D->ct[0], D->ct[1], D->lop, (unsigned long long)e);

    /* a subroutine through MVI to PC (figure 4.4): the slot runs twice */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t sb[] = { D1I(1, D_LOP), MVI(5, D_PC), MVI(9, 0), ENDI, ENDI, MVI(4, 1), BTM, MVI(8, 2) };
    dsp_load(sb, 8, 0);
    dsp_go(0, 0);
    CHECK(D->ct[0] == 2 && D->data[0][1] == 9 && D->data[1][0] == 4 && D->data[2][0] == 8 && D->top == 2 && D->lop == 0,
          "subroutine: ct0 %u top %u", D->ct[0], D->top);

    /* in one instruction a D1 write to CT0 wins over the MC0 increment */
    fresh();
    D = &S->st.scu.dsp;
    dram(0, 0, 77);
    const uint32_t ct[] = { XLD(MC0) | D1I(9, D_CT0), D1I(-3, D_PL), ENDI };
    dsp_load(ct, 3, 0);
    dsp_go(0, 0);
    CHECK(D->rx == 77 && D->ct[0] == 9 && (uint32_t)D->p == 0xFFFFFFFD, "CT write wins: ct %u pl %08x", D->ct[0], (uint32_t)D->p);

    /* MUL: signed 32 x 32, low 48 bits */
    fresh();
    D = &S->st.scu.dsp;
    D->rx = 0xFFFFFFFD; D->ry = 5;
    const uint32_t mu[] = { XMUL, ENDI };
    dsp_load(mu, 2, 0);
    dsp_go(0, 0);
    CHECK(D->p == 0xFFFFFFFFFFF1ull, "MUL -3 x 5: %012llx", (unsigned long long)D->p);

    /* END stops without the interrupt */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t en[] = { MVI(1, 0), END };
    dsp_load(en, 2, 0);
    e = dsp_go(0, 100);
    sync(e);
    CHECK(!(sr(0x80) & 0x10000u) && !ist(SCU_DSP_END) && !(sr(0x80) & (1u << 18)), "END: no interrupt");

    /* a program that never ends, stopped by EX = 0; PPD ignored while it runs */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t lp[] = { JMP(0), ALU(A_NOP) };
    dsp_load(lp, 2, 0);
    e = dsp_go(0, 100);
    CHECK(e == SCU_NEVER && (sr(0x80) & 0x10000u), "endless program keeps EX");
    sw(0x84, 0x12345678);
    CHECK(D->prog[0] == JMP(0) && D->prog[1] == ALU(A_NOP), "PPD while running");
    at(200);
    sw(0x80, 0);
    sync(100000);
    CHECK(!(sr(0x80) & 0x10000u) && !ist(SCU_DSP_END), "forced stop");

    /* plans/20: EP (bit 25) pauses, PR (bit 26) goes on where it was */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t ps[] = { MVI(1, 0), MVI(2, 0), MVI(3, 0), MVI(4, 0), ENDI };
    dsp_load(ps, 5, 0);
    dsp_start(0, 100);
    at(106);                                       /* three steps: the empty one and two MVI */
    sw(0x80, 0x2000000);
    sync(1000);
    at(1000);
    CHECK(D->ct[0] == 2 && !(sr(0x80) & 0x10000u) && !ist(SCU_DSP_END), "pause: ct %u", D->ct[0]);
    sw(0x80, 0x4000000);
    CHECK((sr(0x80) & 0x10000u) && D->end == 1006, "going on: end %llu", (unsigned long long)D->end);
    sync(1006);
    CHECK(D->ct[0] == 4 && D->data[0][3] == 4 && ist(SCU_DSP_END), "after the pause: ct %u", D->ct[0]);

    /* plans/20: BTM with a program that loads LOP in the repeated step:
     * only the last time counts */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t ll[] = { D1I(2, D_LOP), LPS, MVI(7, D_LOP), ENDI };
    dsp_load(ll, 4, 0);
    e = dsp_go(0, 0);
    CHECK(D->lop == 7 && e == 14, "LOP written in an LPS loop: %u, end %llu", D->lop, (unsigned long long)e);

    /* ES: one instruction at a time while stopped */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t es[] = { MVI(5, 0), MVI(6, 0), ENDI };
    dsp_load(es, 3, 0);
    sw(0x80, 0x8000);                              /* PC 0 */
    sw(0x80, 0x20000);                             /* the empty step: fetches the first */
    CHECK(D->ct[0] == 0 && (sr(0x80) & 0x1FFu) == 1, "ES first step: ct %u", D->ct[0]);
    sw(0x80, 0x20000);
    CHECK(D->ct[0] == 1 && D->data[0][0] == 5 && (sr(0x80) & 0x1FFu) == 2, "ES one step: pc %x", sr(0x80) & 0xFF);
    sw(0x80, 0x20000);
    sw(0x80, 0x20000);
    CHECK(D->ct[0] == 2 && ist(SCU_DSP_END) && !(sr(0x80) & 0x10000u), "ES to ENDI");
    return group_end("dsp-flow", "samples 1 and 2b, progress while it runs, MVI and conditions, JMP and BTM delay slots, LPS, subroutines, MUL, END/ENDI, times, stop, pause, ES");
}

static int test_dsp_dma(void)
{
    group_start();
    /* D0 to data RAM, add 4 (code 2): RA0 moves on; DMAH keeps it.
     * (The add values are plans/20's, measured on a real machine.) */
    fresh();
    D = &S->st.scu.dsp;
    for (uint32_t i = 0; i < 16; i++) put32(hw(0x06040000u + 4 * i), 0xA0000000u + i);
    const uint32_t r1[] = {
        MVI(0x06040000 >> 2, D_RA0),
        DMAI(2, 0, 0, 0, 4),                      /* RAM0[0..3] */
        DMAI(2, 1, 0, 1, 2),                      /* DMAH: RAM1[0..1] from where RA0 is now */
        DMAI(1, 0, 0, 2, 3),                      /* add 0 (bit 1 clear): the same longword */
        ENDI,
    };
    dsp_load(r1, 5, 0);
    dsp_go(0, 0);
    CHECK(D->data[0][0] == 0xA0000000 && D->data[0][3] == 0xA0000003 && D->ct[0] == 4, "DMA D0,M0: %08x", D->data[0][3]);
    CHECK(D->data[1][0] == 0xA0000004 && D->data[1][1] == 0xA0000005 && D->ct[1] == 2, "DMAH D0,M1: %08x", D->data[1][0]);
    CHECK(D->data[2][0] == 0xA0000004 && D->data[2][1] == 0xA0000004 && D->data[2][2] == 0xA0000004,
          "add 0: %08x %08x", D->data[2][1], D->data[2][2]);
    CHECK(D->ra0 == (0x06040000u >> 2) + 4 + 1, "RA0 after: %08x", D->ra0);
    /* data RAM to work RAM, count from [s] (with its increment) */
    fresh();
    D = &S->st.scu.dsp;
    dram(3, 0, 2);                                /* the count */
    dram(1, 0, 0x11111111); dram(1, 1, 0x22222222);
    const uint32_t w1[] = { MVI(0x06050000 >> 2, D_WA0), DMAS(2, 0, 1, 1, MC3), ENDI };
    dsp_load(w1, 3, 0);
    dsp_go(0, 0);
    CHECK(get32(hw(0x06050000)) == 0x11111111 && get32(hw(0x06050004)) == 0x22222222 && D->ct[3] == 1 &&
          D->wa0 == (0x06050008u >> 2), "DMA M1,D0 [s]: %08x wa0 %08x", get32(hw(0x06050004)), D->wa0);
    /* to the B-bus with add 2: 16-bit halves 4 bytes apart */
    fresh();
    D = &S->st.scu.dsp;
    dram(0, 0, 0xAABBCCDD); dram(0, 1, 0x11223344);
    const uint32_t b1[] = { MVI(0x05E00000 >> 2, D_WA0), DMAI(2, 0, 1, 0, 2), ENDI };
    dsp_load(b1, 3, 0);
    dsp_go(0, 0);
    const uint8_t *v = S->st.vdp2_vram;
    CHECK(v[0] == 0xAA && v[1] == 0xBB && v[2] == 0 && v[4] == 0xCC && v[5] == 0xDD && v[8] == 0x11 && v[12] == 0x33,
          "B-bus halves: %02x %02x %02x %02x", v[0], v[4], v[8], v[12]);
    CHECK(D->wa0 == (0x05E0000Cu >> 2), "WA0 after the B-bus: %08x", D->wa0);
    /* from the B-bus it reads on whatever the add, and RA0 shows the add */
    fresh();
    D = &S->st.scu.dsp;
    for (uint32_t i = 0; i < 4; i++) put32(&S->st.vdp1_vram[4 * i], 0xB0000000u + i);
    const uint32_t b2[] = { MVI(0x05C00000 >> 2, D_RA0), DMAI(0, 0, 0, 0, 3), ENDI };
    dsp_load(b2, 3, 0);
    dsp_go(0, 0);
    CHECK(D->data[0][0] == 0xB0000000 && D->data[0][1] == 0xB0000001 && D->data[0][2] == 0xB0000002 && D->ra0 == (0x05C00000u >> 2) + 1,
          "B-bus read add 0: %08x %08x ra0 %08x", D->data[0][1], D->data[0][2], D->ra0);
    /* into program RAM: stored where the next MVI to PC points; the
     * program goes on at the instruction after it */
    fresh();
    D = &S->st.scu.dsp;
    put32(hw(0x06060000), MVI(42, 0)); put32(hw(0x06060004), ENDI);
    const uint32_t pr[] = { MVI(0x06060000 >> 2, D_RA0), DMAI(2, 0, 0, 4, 2), MVI(0x20, D_PC), JMP(0x20), ALU(A_NOP), ENDI };
    dsp_load(pr, 6, 0);
    dsp_go(0, 0);
    CHECK(D->prog[0x20] == MVI(42, 0) && D->prog[0x21] == ENDI && D->prog[0x22] == 0, "DMA to program RAM: %08x", D->prog[0x20]);
    CHECK(D->data[0][0] == 42 && D->ct[0] == 1, "the loaded program runs");
    /* T0: a JMP T0 loop waits for the transfer (3 longwords: T0 for 3 instructions) */
    fresh();
    D = &S->st.scu.dsp;
    const uint32_t t0[] = { MVI(0x06040000 >> 2, D_RA0), DMAI(2, 0, 0, 0, 3), JMPC(C_T0, 2), ALU(A_NOP), ENDI };
    dsp_load(t0, 5, 0);
    uint64_t e = dsp_go(0, 0);
    CHECK(e == 16, "JMP T0 loop: end %llu", (unsigned long long)e);
    /* a second DMA waits until the first is done */
    fresh();
    D = &S->st.scu.dsp;
    for (uint32_t i = 0; i < 8; i++) put32(hw(0x06040000u + 4 * i), 0xA0000000u + i);
    const uint32_t t1[] = { MVI(0x06040000 >> 2, D_RA0), DMAI(2, 0, 0, 0, 5), DMAI(2, 0, 0, 1, 1), ENDI };
    dsp_load(t1, 4, 0);
    e = dsp_go(0, 0);
    /* empty (1), MVI (2), DMA (3, T0 until 8), the second waits to 8, runs (T0 until 9), ENDI (9) */
    CHECK(e == 18 && D->data[1][0] == 0xA0000005u, "DMA waits for DMA: end %llu", (unsigned long long)e);
    /* a disallowed address moves nothing */
    fresh();
    D = &S->st.scu.dsp;
    S->st.lwram[0] = 0x12;
    const uint32_t bad[] = { MVI(0x00200000 >> 2, D_RA0), DMAI(1, 0, 0, 0, 1), MVI(0x00200000 >> 2, D_WA0), DMAI(1, 0, 1, 0, 1), ENDI };
    dram(0, 0, 0x55);
    dsp_load(bad, 5, 0);
    dsp_go(0, 0);
    CHECK(D->data[0][0] == 0x55 && D->ct[0] == 0 && S->st.lwram[0] == 0x12, "disallowed DSP DMA");
    return group_end("dsp-dma", "DMA and DMAH both ways, add values, [s] counts, B-bus halves, program RAM, T0, waits, disallowed areas");
}

int main(void)
{
    S = calloc(1, sizeof *S);
    if (!S) { printf("FAIL scu-unit: out of memory\n"); return 1; }
    int bad = 0;
    bad += test_registers();
    bad += test_interrupts();
    bad += test_timers();
    bad += test_dma();
    bad += test_factors();
    bad += test_indirect();
    bad += test_dsp_alu();
    bad += test_dsp_flow();
    bad += test_dsp_dma();
    free(S);
    return bad != 0;
}
