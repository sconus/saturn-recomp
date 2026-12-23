/* Exact-value tests of the Saturn memory map, SMPC and SCU routing,
 * called from C without a CPU program. See plans/04-memory-map-smpc.md.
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
    if (fails_in_group) printf("FAIL saturn-unit/%s: %d problem(s); first: %s\n", name, fails_in_group, first_fail);
    else printf("PASS saturn-unit/%s: %s\n", name, desc);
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
static void fresh(void) { saturn_init(S, 16); }
/* The SMPC and stand-in tests count machine events exactly: push the VDP2
 * display timing (step 6) out of their way. */
static void fresh_quiet(void) { saturn_init(S, 16); S->st.vdp2.next = SH2_NEVER; }
static void at(uint64_t t) { S->d.running = 0; S->d.chip[0].cpu.cycles = t; }

/* ---- 1. the map, case by case ---- */
static int test_map(void)
{
    group_start();
    fresh();
    static const struct { int ww; uint32_t wa, wv; int rw; uint32_t ra, want; const char *what; } c[] = {
        { 4, 0x00200000, 0x01020304, 4, 0x00300000, 0x01020304, "low work RAM mirror" },
        { 4, 0x002FFFFC, 0xA1A2A3A4, 2, 0x003FFFFE, 0xA3A4,     "low work RAM top" },
        { 1, 0x06000005, 0x77,       4, 0x07F00004, 0x00770000, "high work RAM, last mirror" },
        { 2, 0x060FFFFE, 0xBEEF,     2, 0x061FFFFE, 0xBEEF,     "high work RAM top" },
        { 4, 0x26000010, 0x11223344, 1, 0x06000013, 0x44,       "cache-through address" },
        { 4, 0x0E000020, 0x55667788, 4, 0x06000020, 0x55667788, "27 address lines" },
        { 4, 0x00000100, 0xFFFFFFFF, 4, 0x00080100, 0,          "BIOS area ignores writes, mirror" },
        { 1, 0x00180001, 0x5A,       1, 0x001F0001, 0x5A,       "backup RAM odd byte, mirror" },
        { 1, 0x00180002, 0x33,       1, 0x00180002, 0xFF,       "backup RAM even byte" },
        { 2, 0x00180010, 0x1234,     2, 0x00180010, 0xFF34,     "backup RAM word" },
        { 4, 0x00180020, 0x11223344, 4, 0x00180020, 0xFF22FF44, "backup RAM long" },
        { 2, 0x0018FFFE, 0x00AB,     1, 0x0018FFFF, 0xAB,       "backup RAM last byte" },
        { 4, 0x02000000, 0,          4, 0x04FFFFFC, 0xFFFFFFFF, "no cartridge" },
        { 2, 0x0589000C, 0x4321,     2, 0x05890F4C, 0x4321,     "CD block mask register, mirror" },
        { 1, 0x0589000D, 0x99,       2, 0x0589000C, 0x4321,     "CD block byte write ignored" },
        { 2, 0x05801008, 0x1234,     2, 0x05801008, 0xFFFF,     "CS2 address with bit 12 set: not the CD block" },
        { 4, 0x05A00000, 0x0A0B0C0D, 4, 0x05A80000, 0x0A0B0C0D, "sound RAM mirror" },
        { 1, 0x05B00003, 0x5C,       2, 0x05B01002, 0x005C,     "SCSP registers mirror, byte write" },
        { 4, 0x05C7FFFC, 0x10203040, 4, 0x05C7FFFC, 0x10203040, "VDP1 VRAM top" },
        { 2, 0x05C80002, 0x7FFF,     2, 0x05CC0002, 0x7FFF,     "VDP1 framebuffer mirror" },
        { 2, 0x05D00020, 0x0003,     2, 0x05D00036, 0x1003,     "VDP1 register mirror (TVMR seen in MODR)" },
        { 1, 0x05D00001, 0xFF,       2, 0x05D00016, 0x1003,     "VDP1 register byte write ignored" },
        { 2, 0x05D00006, 0x1234,     2, 0x05D00006, 0x0000,     "VDP1 write-only register reads 0" },
        { 1, 0x05E00001, 0x42,       2, 0x05E80000, 0x0042,     "VDP2 VRAM mirror, byte write" },
        { 4, 0x05F00FFC, 0x12345678, 2, 0x05F01FFE, 0x5678,     "colour RAM mirror" },
        { 1, 0x05F00FFC, 0x9A,       4, 0x05F00FFC, 0x9A345678, "colour RAM byte write" },
        { 4, 0x05F80000, 0xAAAA5555, 2, 0x05F80202, 0x5555,     "VDP2 registers mirror, long split" },
        { 1, 0x05F80001, 0x00,       2, 0x05F80000, 0xAAAA,     "VDP2 register byte write ignored" },
        { 4, 0x05FE0000, 0xDEADBEEF, 4, 0x05FE0100, 0x06ADBEEF, "SCU register mirror (D0R keeps 27 bits)" },
        { 1, 0x05FE0002, 0x00,       4, 0x05FE0000, 0x06AD00EF, "SCU byte write merges" },
        { 2, 0x05FE0000, 0x1111,     2, 0x05FE0002, 0x00EF,     "SCU word write merges" },
        { 4, 0x05FE00C8, 0,          4, 0x05FE00C8, 4,          "SCU version is read-only" },
        { 4, 0x00400000, 1,          4, 0x00400000, 0,          "nothing mapped" },
        { 4, 0x05000000, 1,          4, 0x05900000, 0,          "nothing mapped (A-bus dummy, CS2 gap)" },
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        W(c[i].ww, c[i].wa, c[i].wv);
        uint32_t got = R(c[i].rw, c[i].ra);
        CHECK(got == c[i].want, "%s: read%d 0x%08x = 0x%x, expected 0x%x", c[i].what, 8 * c[i].rw, c[i].ra, got, c[i].want);
    }
    /* VDP2 registers: a long write is two word writes, high half first,
     * landing on consecutive registers */
    CHECK(S->st.vdp2_regs[0] == 0xAA && S->st.vdp2_regs[3] == 0x55, "VDP2 long write bytes %02x %02x",
          S->st.vdp2_regs[0], S->st.vdp2_regs[3]);
    CHECK(S->st.bad_width_writes == 3, "byte writes to 16-bit devices counted: %u, expected 3", S->st.bad_width_writes);
    CHECK(S->st.unmapped_reads == 2 && S->st.unmapped_writes == 2, "unmapped counted: %u reads %u writes",
          S->st.unmapped_reads, S->st.unmapped_writes);
    CHECK(S->st.first_unmapped == 0x00400000, "first unmapped 0x%08x", S->st.first_unmapped);
    /* colour RAM mode 0: a byte goes to both halves, as a word does */
    W(2, 0x05F8000E, 0);
    W(1, 0x05F00011, 0x66);
    CHECK(R(1, 0x05F00811) == 0x66 && R(1, 0x05F00810) == 0, "colour RAM byte, mode 0: %02x", R(1, 0x05F00811));
    /* instruction fetch and peek have no side effects */
    uint32_t before = S->st.unmapped_reads;
    uint16_t f = S->d.ext.fetch16(S->d.ext.ctx, 0x00400000);
    CHECK(f == 0 && S->st.unmapped_reads == before, "fetch from unmapped space counted");
    CHECK(saturn_peek8(S, 0x06000005) == 0x77 && saturn_peek8(S, 0x00180000) == 0xFF, "peek");
    /* loading only goes to plain memory */
    uint8_t img[4] = { 1, 2, 3, 4 };
    CHECK(saturn_load(S, 0x06004000, img, 4) == 0 && R(4, 0x06004000) == 0x01020304, "load to work RAM");
    CHECK(saturn_load(S, 0x00100000, img, 4) == -1, "load into the SMPC accepted");
    return group_end("map", "every region read back, mirrors, widths, ignored writes, counters");
}

/* ---- 2. plain memories against an independent model ---- */
typedef struct { uint32_t start, end, size; int odd; uint8_t *arr; } Model;

static int test_random(void)
{
    group_start();
    fresh();
    SaturnState *st = &S->st;
    const Model m[] = {
        { 0x00200000, 0x003FFFFF, 0x100000, 0, st->lwram },
        { 0x06000000, 0x07FFFFFF, 0x100000, 0, st->hwram },
        { 0x05A00000, 0x05AFFFFF, 0x80000,  0, st->sound },
        { 0x05C00000, 0x05C7FFFF, 0x80000,  0, st->vdp1_vram },
        { 0x05C80000, 0x05CFFFFF, 0x40000,  0, st->vdp1_fb[0] },   /* the one drawn after power on */
        { 0x05E00000, 0x05EFFFFF, 0x80000,  0, st->vdp2_vram },
        { 0x00180000, 0x001FFFFF, 0x10000,  1, st->backup },
    };
    const int nm = sizeof m / sizeof m[0];
    static uint8_t model[7][0x100000];
    memset(model, 0, sizeof model);
    srand(4);
    for (int i = 0; i < 200000; i++) {
        int k = rand() % nm;
        int w = 1 << (rand() % 3);
        uint32_t span = m[k].end - m[k].start + 1;
        uint32_t a = m[k].start + ((uint32_t)rand() * 7919u + (uint32_t)rand()) % span;
        /* small windows so reads hit earlier writes through other mirrors */
        a = m[k].start + (a - m[k].start) % span;
        a &= ~(uint32_t)(w - 1);
        if (rand() & 1) a |= 0x20000000u;           /* cache-through form */
        if (rand() % 3) a = (a & ~0xFF0u) | 0x100u;  /* crowd into a few lines */
        a &= ~(uint32_t)(w - 1);
        uint32_t off = ((a & 0x07FFFFFF) - m[k].start) % m[k].size;
        if (rand() & 1) {
            uint32_t v = (uint32_t)rand() ^ ((uint32_t)rand() << 16);
            W(w, a, v);
            for (int b = 0; b < w; b++) {
                uint32_t o = off + (uint32_t)b;
                uint8_t byte = (uint8_t)(v >> (8 * (w - 1 - b)));
                if (!m[k].odd) model[k][o] = byte;
                else if (o & 1) model[k][o >> 1] = byte;
            }
        } else {
            uint32_t got = R(w, a), want = 0;
            for (int b = 0; b < w; b++) {
                uint32_t o = off + (uint32_t)b;
                uint8_t byte = !m[k].odd ? model[k][o] : (o & 1) ? model[k][o >> 1] : 0xFF;
                want = (want << 8) | byte;
            }
            CHECK(got == want, "read%d 0x%08x = 0x%x, model says 0x%x", 8 * w, a, got, want);
        }
    }
    return group_end("random", "200000 random accesses to the plain memories match an independent model");
}

/* ---- 3. SMPC commands ---- */
static void smpc_w(uint32_t reg, uint8_t v) { W(1, 0x20100000u + reg, v); }
static uint8_t smpc_r(uint32_t reg) { return (uint8_t)R(1, 0x20100000u + reg); }
#define IREG(n) (0x01u + 2u * (n))
#define OREG(n) (0x21u + 2u * (n))
#define COMREG 0x1Fu
#define SR_    0x61u
#define SF_    0x63u

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

/* a command's time in the current clock mode (plans/18) */
static uint64_t smpc_time(unsigned clk)
{
    return SMPC_CLOCKS_TO_CYCLES(clk, S->st.smpc.dotsel ? SMPC_HZ_352 : SMPC_HZ_320);
}

static int test_smpc_cmds(void)
{
    group_start();
    fresh_quiet();
    put32(&S->st.bios[0], 0x06010000);
    put32(&S->st.bios[4], 0x06002000);
    CHECK(smpc_r(0x00) == 0xFF && smpc_r(0x80 + 0x63) == 0, "even byte / mirror");
    at(1000);
    smpc_w(SF_, 1);
    smpc_w(COMREG, SMPC_SSHON);
    CHECK(smpc_r(SF_) == 1, "SF set while running");
    CHECK(saturn_next_event(S, 0) == 1000 + SMPC_CMD_CYCLES, "SSHON ends at %llu",
          (unsigned long long)saturn_next_event(S, 0));
    saturn_sync(S, 1000 + SMPC_CMD_CYCLES - 1);
    CHECK(!S->d.slave_on && smpc_r(SF_) == 1, "slave on too early");
    saturn_sync(S, 1000 + SMPC_CMD_CYCLES);
    SH2 *sl = &S->d.chip[1].cpu;
    CHECK(S->d.slave_on && sl->pc == 0x06010000 && sl->r[15] == 0x06002000 && sl->cycles == 1000 + SMPC_CMD_CYCLES
          && sl->sr == 0xF0 && sl->vbr == 0,
          "SSHON: on=%d pc=0x%08x r15=0x%08x cycles=%llu", S->d.slave_on, sl->pc, sl->r[15], (unsigned long long)sl->cycles);
    CHECK(smpc_r(SF_) == 0 && smpc_r(OREG(31)) == SMPC_SSHON, "SSHON: SF %d OREG31 %02x", smpc_r(SF_), smpc_r(OREG(31)));
    CHECK(S->d.chip[1].st.frt_time == sl->cycles, "slave FRT does not start at the reset time");
    /* SSHON again resets the slave: registers cleared */
    sl->r[3] = 77; sl->pc = 0x06020000; sl->cycles = 5000;
    at(3000);
    smpc_w(COMREG, SMPC_SSHON);
    saturn_sync(S, 3000 + SMPC_CMD_CYCLES);
    CHECK(sl->r[3] == 0 && sl->pc == 0x06010000 && sl->cycles == 5000, "second SSHON: r3=%u pc=0x%08x cycles=%llu",
          sl->r[3], sl->pc, (unsigned long long)sl->cycles);
    at(6000);
    smpc_w(COMREG, SMPC_SSHOFF);
    saturn_sync(S, 6000 + SMPC_CMD_CYCLES);
    CHECK(!S->d.slave_on && sl->pc == 0x06010000, "SSHOFF");
    /* plans/20: a command written while one runs waits for its turn, the
     * last one written wins, and it takes its own time */
    at(7000);
    smpc_w(SF_, 1);
    smpc_w(COMREG, SMPC_SNDON);
    smpc_w(COMREG, SMPC_SNDON);
    smpc_w(SF_, 1);
    smpc_w(COMREG, SMPC_SSHON);
    CHECK(S->st.smpc.queued && S->st.smpc.cmd == SMPC_SNDON, "a command while busy is not kept");
    saturn_sync(S, 7000 + SMPC_CMD_CYCLES);
    CHECK(S->st.smpc.sound_on && !S->d.slave_on && S->st.smpc.busy && S->st.smpc.cmd == SMPC_SSHON,
          "the kept command does not start after the first");
    saturn_sync(S, 7000 + 2 * SMPC_CMD_CYCLES - 1);
    CHECK(!S->d.slave_on, "the kept command takes no time");
    saturn_sync(S, 7000 + 2 * SMPC_CMD_CYCLES);
    CHECK(S->d.slave_on && !S->st.smpc.busy && smpc_r(SF_) == 0 && smpc_r(OREG(31)) == SMPC_SSHON, "the kept command did not run");
    at(8000);
    smpc_w(COMREG, SMPC_SSHOFF);
    saturn_sync(S, 8000 + SMPC_CMD_CYCLES);
    /* flags reported by INTBACK */
    /* (a clock change turns the sound CPU off, plans/17: SNDON after it) */
    static const uint8_t cmds[] = { SMPC_CDOFF, SMPC_RESDISA, SMPC_CKCHG352, SMPC_SNDON, SMPC_SYSRES, SMPC_NMIREQ };
    uint64_t t = 10000;
    for (size_t i = 0; i < sizeof cmds; i++) {
        at(t);
        t += smpc_time(SMPC_CLK_CMD);       /* in the mode before the command */
        smpc_w(COMREG, cmds[i]);
        saturn_sync(S, t);
        CHECK(smpc_r(OREG(31)) == cmds[i], "command %02x OREG31 %02x", cmds[i], smpc_r(OREG(31)));
    }
    CHECK(S->st.smpc.sound_on && !S->st.smpc.cd_on && S->st.smpc.resd && S->st.smpc.dotsel &&
          S->st.smpc.sysres_req && S->st.smpc.nmi_req, "command flags");
    /* step 17: NMIREQ (and the clock change) leave an NMI for the master */
    CHECK(S->d.chip[0].cpu.irq_level == 16 && S->d.chip[0].cpu.irq_vector == 11, "NMI pending: level %u vector %u",
          S->d.chip[0].cpu.irq_level, S->d.chip[0].cpu.irq_vector);
    /* SETSMEM and SETTIME */
    at(t);
    for (int i = 0; i < 4; i++) smpc_w(IREG(i), (uint8_t)(0xA0 + i));
    smpc_w(COMREG, SMPC_SETSMEM);
    t += smpc_time(SMPC_CLK_SETSMEM);
    saturn_sync(S, t);
    CHECK(!memcmp(S->st.smpc.smem, "\xA0\xA1\xA2\xA3", 4), "SETSMEM");
    static const uint8_t when[7] = { 0x20, 0x24, 0x42, 0x29, 0x23, 0x59, 0x58 };   /* 2024-02-29 23:59:58 */
    at(t);
    for (int i = 0; i < 7; i++) smpc_w(IREG(i), when[i]);
    smpc_w(COMREG, SMPC_SETTIME);
    t += smpc_time(SMPC_CLK_SETTIME);
    saturn_sync(S, t);
    /* status only, three seconds later */
    t += 3u * SMPC_CPU_HZ;
    at(t);
    smpc_w(IREG(0), 0x01);
    smpc_w(IREG(1), 0x00);
    smpc_w(IREG(2), 0xF0);
    smpc_w(COMREG, SMPC_INTBACK);
    t += smpc_time(SMPC_CLK_STATUS);
    saturn_sync(S, t);
    static const uint8_t want[16] = { 0xC0, 0x20, 0x24, 0x53, 0x01, 0x00, 0x00, 0x01,
                                      0x00, 0x04, 0x74, 0x40, 0xA0, 0xA1, 0xA2, 0xA3 };
    /* note the clock is read when the status is ready: 23:59:58 + 3 s
     * (rounded down from the cycle count) = 2024-03-01 00:00:01, Friday */
    for (int i = 0; i < 16; i++)
        CHECK(smpc_r(OREG(i)) == want[i], "INTBACK status OREG%d = %02x, expected %02x", i, smpc_r(OREG(i)), want[i]);
    CHECK(smpc_r(SR_) == 0x4F && smpc_r(SF_) == 0 && smpc_r(OREG(31)) == 0x10, "status SR %02x SF %d",
          smpc_r(SR_), smpc_r(SF_));
    /* the clock change above restarts VDP2 timing, so blank bits may be
     * set too: only the SMPC bit matters here */
    CHECK(S->st.scu.ist & (1u << SCU_SMPC), "INTBACK raises the SMPC interrupt: IST %08x", S->st.scu.ist);
    return group_end("smpc-commands", "SSHON/SSHOFF with reset vector and timing, busy, flags, SETSMEM, SETTIME, status");
}

/* direct mode: the program drives TH/TR and reads the pad's nibble
 * itself (step 12: the 480P mode demo reads its pad this way) */
static int test_smpc_direct(void)
{
    group_start();
    fresh_quiet();
    smpc_set_pad(&S->st.smpc, 0, 1, PAD_UP | PAD_C | PAD_L);
    smpc_set_pad(&S->st.smpc, 1, 0, 0);
    smpc_w(0x79, 0x60);                          /* DDR1: TH, TR out */
    smpc_w(0x75, 0x20);
    CHECK(smpc_r(0x75) == 0x20, "IOSEL clear: PDR1 reads %02x, not what was written", smpc_r(0x75));
    smpc_w(0x7D, 0x01);                          /* IOSEL: port 1 direct */
    static const struct { uint8_t pdr, want; } t[] = {
        { 0x00, 0x1F },     /* Z Y X R: none pressed */
        { 0x20, 0x3E },     /* Up Down Left Right: Up (D0) low */
        { 0x40, 0x5D },     /* B C A Start: C (D1) low */
        { 0x60, 0x74 },     /* 0 0 1 L: ID bits, L (D3) low */
    };
    for (int i = 0; i < 4; i++) {
        smpc_w(0x75, t[i].pdr);
        CHECK(smpc_r(0x75) == t[i].want, "TH/TR %02x: read %02x, expected %02x", t[i].pdr, smpc_r(0x75), t[i].want);
    }
    smpc_w(0x79, 0x7F);                          /* every line an output */
    smpc_w(0x75, 0x5A);
    CHECK(smpc_r(0x75) == 0x5A, "all outputs: read %02x, expected 5A", smpc_r(0x75));
    smpc_w(0x7D, 0x03);                          /* port 2 direct, no pad */
    smpc_w(0x7B, 0x60);
    smpc_w(0x77, 0x00);
    CHECK(smpc_r(0x77) == 0x1F, "no pad on port 2: read %02x, expected 1F", smpc_r(0x77));
    return group_end("smpc-direct", "direct pad mode: the four TH/TR nibbles, outputs read back, no pad");
}

static int test_intback(void)
{
    group_start();
    fresh_quiet();
    smpc_set_pad(&S->st.smpc, 0, 1, PAD_RIGHT | PAD_START | PAD_A);
    smpc_set_pad(&S->st.smpc, 1, 1, PAD_L | PAD_Z | PAD_B);
    at(500);
    smpc_w(SF_, 1);
    smpc_w(IREG(0), 0x01);
    smpc_w(IREG(1), 0x08);
    smpc_w(IREG(2), 0xF0);
    smpc_w(COMREG, SMPC_INTBACK);
    saturn_sync(S, 500 + SMPC_STATUS_CYCLES);
    CHECK(smpc_r(SR_) == 0x6F && smpc_r(OREG(0)) == 0x00 && smpc_r(OREG(3)) == 0x61 && smpc_r(OREG(10)) == 0x35,
          "status batch: SR %02x OREG0 %02x OREG3 %02x OREG10 %02x", smpc_r(SR_), smpc_r(OREG(0)), smpc_r(OREG(3)), smpc_r(OREG(10)));
    CHECK(saturn_next_event(S, 0) == SH2_NEVER, "waiting for continue, but an event is pending");
    CHECK(S->st.smpc.busy && S->st.smpc.waiting, "not waiting");
    /* continue: pad data */
    at(20000);
    smpc_w(IREG(0), 0x80);
    CHECK(saturn_next_event(S, 0) == 20000 + SMPC_PERIPH_CYCLES, "pad batch time");
    saturn_sync(S, 20000 + SMPC_PERIPH_CYCLES);
    static const uint8_t pads[10] = { 0xF1, 0x02, 0x73, 0xFF, 0xF1, 0x02, 0xFE, 0xE7, 0x00, 0x00 };
    for (int i = 0; i < 10; i++)
        CHECK(smpc_r(OREG(i)) == pads[i], "pad OREG%d = %02x, expected %02x", i, smpc_r(OREG(i)), pads[i]);
    CHECK(smpc_r(SR_) == 0xC0 && smpc_r(SF_) == 0 && !S->st.smpc.busy, "after pads SR %02x SF %d busy %d",
          smpc_r(SR_), smpc_r(SF_), S->st.smpc.busy);
    /* pads only, port 2 in 0-byte mode, port 1 nothing connected */
    smpc_set_pad(&S->st.smpc, 0, 0, 0);
    at(40000);
    smpc_w(IREG(0), 0x00);
    smpc_w(IREG(1), 0x08 | 0xC0);
    smpc_w(COMREG, SMPC_INTBACK);
    saturn_sync(S, 40000 + SMPC_PERIPH_CYCLES);
    CHECK(smpc_r(OREG(0)) == 0xF0 && smpc_r(OREG(1)) == 0x00 && smpc_r(SR_) == 0xCC, "pads only: %02x %02x SR %02x",
          smpc_r(OREG(0)), smpc_r(OREG(1)), smpc_r(SR_));
    /* status then break */
    at(60000);
    smpc_w(IREG(0), 0x01);
    smpc_w(IREG(1), 0x08);
    smpc_w(COMREG, SMPC_INTBACK);
    saturn_sync(S, 60000 + SMPC_STATUS_CYCLES);
    smpc_w(IREG(0), 0x40);
    CHECK(!S->st.smpc.busy && smpc_r(SF_) == 0 && saturn_next_event(S, 0) == SH2_NEVER, "break");
    /* plans/20: V-blank IN ends the pad part; a finished batch stays */
    at(80000);
    smpc_w(IREG(0), 0x01);
    smpc_w(IREG(1), 0x08);
    smpc_w(COMREG, SMPC_INTBACK);
    smpc_vblank_in(&S->st.smpc, 80010, 0);          /* while the status is made */
    saturn_sync(S, 80000 + SMPC_STATUS_CYCLES);
    CHECK(smpc_r(OREG(31)) == SMPC_INTBACK && S->st.smpc.busy && !S->st.smpc.waiting && S->st.smpc.phase == 3, "V-blank during the status");
    saturn_sync(S, 80000 + 2 * SMPC_STATUS_CYCLES);
    CHECK(!S->st.smpc.busy && smpc_r(SF_) == 0, "still busy after the stop");
    at(100000);
    smpc_w(IREG(0), 0x00);
    smpc_w(COMREG, SMPC_INTBACK);
    smpc_w(0x7F, 0);
    uint8_t before = smpc_r(OREG(0));
    smpc_set_pad(&S->st.smpc, 0, 1, PAD_A);
    smpc_vblank_in(&S->st.smpc, 100010, 0);         /* while the pads are read */
    CHECK(S->st.smpc.done_at < 100000 + SMPC_PERIPH_CYCLES + 10, "the stop takes as long as the pads");
    saturn_sync(S, 100000 + 2 * SMPC_PERIPH_CYCLES);
    CHECK(!S->st.smpc.busy && smpc_r(OREG(0)) == before, "pads given after V-blank IN");
    return group_end("smpc-intback", "status, continue, two pads (exact bytes), port modes, nothing connected, break, V-blank IN stop");
}

/* plans/23: the pads are read after V-blank OUT, and with the time
 * optimization late in the frame */
static int test_pad_time(void)
{
    enum { F = 448000, VB = 40 * 1704 };         /* a frame, its V-blank */
    const uint32_t early = SMPC_CLOCKS_TO_CYCLES(SMPC_CLK_PADS + SMPC_CLK_MARGIN, SMPC_HZ_320);
    SmpcState *p = &S->st.smpc;
    group_start();
    fresh_quiet();
    /* what is asked for, and when the pads come after V-blank IN */
    static const struct { uint8_t ireg1; int late, stop; const char *what; } f[] = {
        { 0x08, 0, 0, "the first frame" },
        { 0x08, 1, 0, "after a frame with a read" },
        { 0x0A, 0, 0, "optimization off" },
        { 0x08, 1, 1, "asked for at the end of the frame" },
        { 0x08, 0, 0, "after a frame without a read" },
        { 0x08, 1, 0, "again after a read" },
    };
    for (unsigned i = 0; i < sizeof f / sizeof *f; i++) {
        uint64_t t = (uint64_t)(i + 1) * F;
        smpc_vblank_in(p, t, F);
        at(t + 100);
        if (f[i].stop) {
            /* no read in this frame: too late for it */
            smpc_vblank_out(p, t + VB);
            at(t + F - 1000);
            smpc_w(IREG(0), 0x00);
            smpc_w(IREG(1), 0x08);
            smpc_w(COMREG, SMPC_INTBACK);
            CHECK(smpc_next(p) == t + F - 1000 + SMPC_PERIPH_CYCLES, "%s: the read waits", f[i].what);
            smpc_vblank_in(p, t + F, F);
            saturn_sync(S, t + F + SMPC_STATUS_CYCLES);
            CHECK(!p->busy && p->opt == 0, "%s: busy %d opt %d", f[i].what, p->busy, p->opt);
            continue;
        }
        smpc_w(IREG(0), 0x01);
        smpc_w(IREG(1), f[i].ireg1);
        smpc_w(COMREG, SMPC_INTBACK);
        saturn_sync(S, t + 100 + SMPC_STATUS_CYCLES);
        CHECK(p->waiting, "%s: no status", f[i].what);
        at(t + 10000);
        smpc_w(IREG(0), 0x80);
        CHECK(p->busy && !p->waiting && smpc_r(SF_) == 1 && smpc_next(p) == SMPC_NEVER, "%s: the pads do not wait for V-blank OUT", f[i].what);
        smpc_vblank_out(p, t + VB);
        uint64_t want = f[i].late ? t + F - early + SMPC_PERIPH_CYCLES : t + VB + SMPC_PERIPH_CYCLES;
        CHECK(smpc_next(p) == want, "%s: the pads come at +%lld, expected +%lld", f[i].what, (long long)(smpc_next(p) - t), (long long)(want - t));
        saturn_sync(S, want);
        CHECK(!p->busy && smpc_r(OREG(0)) == 0xF1 && smpc_r(SF_) == 0, "%s: no pads", f[i].what);
    }
    return group_end("smpc-pad-time", "pads wait for V-blank OUT; time optimization: read late after a frame with a read, not when off or after a frame without one; V-blank IN ends it");
}

static int test_clock(void)
{
    group_start();
    SmpcState s;
    smpc_reset(&s);
    static const struct { int y, mo, d, h, mi, se; uint32_t add; int wy, wmo, wd, wwd, wh, wmi, wse; } c[] = {
        { 1999, 12, 31, 23, 59, 59, 1,      2000, 1, 1, 6, 0, 0, 0 },
        { 2024, 2, 28, 23, 59, 59, 1,       2024, 2, 29, 4, 0, 0, 0 },
        { 2023, 2, 28, 12, 0, 0, 86400,     2023, 3, 1, 3, 12, 0, 0 },
        { 2100, 2, 28, 0, 0, 0, 86400,      2100, 3, 1, 1, 0, 0, 0 },
        { 2000, 2, 28, 0, 0, 0, 86400,      2000, 2, 29, 2, 0, 0, 0 },
        { 2024, 4, 30, 23, 0, 0, 3600,      2024, 5, 1, 3, 0, 0, 0 },
        { 1994, 11, 22, 9, 30, 0, 59,       1994, 11, 22, 2, 9, 30, 59 },
        { 2024, 12, 31, 0, 0, 0, 0,         2024, 12, 31, 2, 0, 0, 0 },
    };
    for (size_t i = 0; i < sizeof c / sizeof c[0]; i++) {
        smpc_set_clock(&s, c[i].y, c[i].mo, c[i].d, c[i].h, c[i].mi, c[i].se, 1000);
        int y, mo, d, wd, h, mi, se;
        uint64_t t = 1000 + (uint64_t)c[i].add * SMPC_CPU_HZ + SMPC_CPU_HZ - 1;  /* just before the next second */
        smpc_clock(&s, t, &y, &mo, &d, &wd, &h, &mi, &se);
        CHECK(y == c[i].wy && mo == c[i].wmo && d == c[i].wd && wd == c[i].wwd && h == c[i].wh && mi == c[i].wmi && se == c[i].wse,
              "%04d-%02d-%02d %02d:%02d:%02d + %us = %04d-%02d-%02d (day %d) %02d:%02d:%02d",
              c[i].y, c[i].mo, c[i].d, c[i].h, c[i].mi, c[i].se, c[i].add, y, mo, d, wd, h, mi, se);
    }
    return group_end("clock", "seconds, month and year ends, leap years (2000, 2024, not 2100), day of week");
}

/* ---- 4. SCU routing ---- */
static int test_scu(void)
{
    group_start();
    fresh();
    const SH2OnChip *m = &S->d.chip[0].st;
    saturn_raise(S, SCU_HBLANK_IN);
    CHECK(m->irl == 0, "masked after reset, but IRL = %u", m->irl);
    W(4, 0x25FE00A0, 0);                          /* unmask all */
    CHECK(m->irl == 13 && m->irl_vector == 0x42, "H-blank: level %u vector %02x", m->irl, m->irl_vector);
    saturn_raise(S, SCU_VBLANK_IN);
    CHECK(m->irl == 15 && m->irl_vector == 0x40, "V-blank IN wins: level %u vector %02x", m->irl, m->irl_vector);
    W(4, 0x25FE00A0, 1);                          /* mask V-blank IN */
    CHECK(m->irl == 13, "IMS bit 0 ignored");
    W(4, 0x25FE00A0, 0);
    /* acknowledge: the delivered source stops driving, the next shows */
    S->d.chip[0].irl_ack(S->d.chip[0].irl_ack_ctx, &S->d.chip[0]);
    CHECK(m->irl == 13 && m->irl_vector == 0x42 && (S->st.scu.ist & 1), "after ack: level %u, IST %08x",
          m->irl, S->st.scu.ist);
    saturn_raise(S, SCU_VBLANK_IN);               /* raised again: drives again */
    CHECK(m->irl == 15, "re-raise does not drive");
    /* writing 0 clears status, 1 leaves it */
    W(4, 0x25FE00A4, ~1u);
    CHECK(S->st.scu.ist == (1u << SCU_HBLANK_IN) && m->irl == 13, "IST write: %08x", S->st.scu.ist);
    W(1, 0x25FE00A7, 0xFB);                       /* byte write clears bit 2 */
    CHECK(S->st.scu.ist == 0 && m->irl == 0, "IST byte write: %08x", S->st.scu.ist);
    /* equal levels: SMPC (bit 7) before pad (bit 8) */
    saturn_raise(S, SCU_PAD);
    saturn_raise(S, SCU_SMPC);
    CHECK(m->irl == 8 && m->irl_vector == 0x47, "tie: vector %02x", m->irl_vector);
    W(4, 0x25FE00A4, 0);
    /* A-bus sources: all masked by IMS bit 15, and by AIACK = 0 (step 8) */
    saturn_raise(S, 20);
    CHECK(m->irl == 0, "A-bus with AIACK 0: level %u", m->irl);
    W(4, 0x25FE00A8, 1);
    CHECK(m->irl == 4 && m->irl_vector == 0x54, "A-bus 4: level %u vector %02x", m->irl, m->irl_vector);
    W(4, 0x25FE00A0, 0x8000);
    CHECK(m->irl == 0, "IMS bit 15 ignored");
    W(4, 0x25FE00A0, 0x0000);
    saturn_raise(S, 16);
    CHECK(m->irl == 7 && m->irl_vector == 0x50, "A-bus 0");
    W(4, 0x25FE00A0, 0xFFFFFFFF);
    CHECK(R(4, 0x25FE00A0) == 0xBFFF && m->irl == 0, "IMS bits: %08x", R(4, 0x25FE00A0));
    for (unsigned b = 0; b < 14; b++) {
        static const unsigned lv[14] = { 15, 14, 13, 12, 11, 10, 9, 8, 8, 6, 6, 5, 3, 2 };
        CHECK(scu_source_level(b) == lv[b] && scu_source_vector(b) == 0x40 + b, "source %u table", b);
    }
    return group_end("scu", "priority, ties, IMS (incl. A-bus bit 15), IST clearing, acknowledge and re-raise");
}

/* ---- 5. machine events ---- */
/* run the machine's events until the slave's line has that level (or a
 * frame and a half has gone by) */
static void until_irl(unsigned level)
{
    for (int i = 0; i < 1200 && S->d.chip[1].st.irl != level; i++) {
        uint64_t e = saturn_next_event(S, 0);
        if (e == SH2_NEVER) return;
        saturn_sync(S, e);
    }
}

/* plans/20: the slave's lines: 6 in V-blank, 2 in H-blank, not acknowledged */
static int test_slave_lines(void)
{
    group_start();
    fresh();
    put32(&S->st.bios[0], 0x06010000);
    put32(&S->st.bios[4], 0x06002000);
    const SH2OnChip *c = &S->d.chip[1].st;
    uint64_t t = 1000;
    at(t);
    smpc_w(COMREG, SMPC_SSHON);
    saturn_sync(S, t + SMPC_CMD_CYCLES);
    unsigned v6 = 0, h2 = 0, none = 0, wrong = 0;
    t += SMPC_CMD_CYCLES;
    for (int i = 0; i < 1200; i++) {
        uint64_t e = saturn_next_event(S, 0);
        if (e == SH2_NEVER) break;
        saturn_sync(S, e);
        const Vdp2Timing *v = &S->st.vdp2;
        unsigned want = v->line >= v->shown ? 6 : v->hblank ? 2 : 0;
        if (c->irl != want) wrong++;
        if (want == 6) v6++; else if (want == 2) h2++; else none++;
    }
    CHECK(!wrong && v6 && h2 && none, "%u wrong levels (%u V-blank, %u H-blank, %u none)", wrong, v6, h2, none);
    until_irl(6);
    S->d.chip[1].cpu.sr = 0;
    sh2chip_update_yield(&S->d.chip[1]);
    CHECK(S->d.chip[1].cpu.irq_level == 6 && S->d.chip[1].cpu.irq_vector == 0x43, "V-blank: level %u vector %02x",
          S->d.chip[1].cpu.irq_level, S->d.chip[1].cpu.irq_vector);
    until_irl(2);
    CHECK(S->d.chip[1].cpu.irq_level == 2 && S->d.chip[1].cpu.irq_vector == 0x41, "H-blank: level %u vector %02x",
          S->d.chip[1].cpu.irq_level, S->d.chip[1].cpu.irq_vector);
    /* a sleeping slave that lets them in is not done */
    S->d.chip[1].cpu.sleeping = 1;
    until_irl(0);
    CHECK(!dual_cpu_done(&S->d, 1), "the slave counts as done while blanking can wake it");
    S->d.chip[1].cpu.sr = 0xF0;
    CHECK(dual_cpu_done(&S->d, 1), "the slave is never done");
    return group_end("slave-lines", "the second CPU gets level 6 in V-blank (vector 0x43) and 2 in H-blank (0x41)");
}

static int test_events(void)
{
    group_start();
    fresh_quiet();
    at(0);
    saturn_set_blank(S, 100, 4, 3);
    CHECK(saturn_next_event(S, 0) == 100 && saturn_next_event(S, 1) == SH2_NEVER, "masked blanking still wakes: %llu",
          (unsigned long long)saturn_next_event(S, 1));
    W(4, 0x25FE00A0, ~(1u << SCU_HBLANK_IN));
    CHECK(saturn_next_event(S, 13) == 100 && saturn_next_event(S, 14) == SH2_NEVER, "level filter");
    saturn_sync(S, 299);
    CHECK(S->st.blank.line == 2 && S->st.scu.ist == (1u << SCU_HBLANK_IN), "two lines: line %u IST %08x",
          S->st.blank.line, S->st.scu.ist);
    saturn_sync(S, 400);
    CHECK(S->st.blank.line == 0 && S->st.scu.ist == 7u, "frame end: line %u IST %08x", S->st.blank.line, S->st.scu.ist);
    CHECK(saturn_next_event(S, 0) == 500, "next line at %llu", (unsigned long long)saturn_next_event(S, 0));
    /* an SMPC command lowers the running master's stop point */
    fresh_quiet();
    at(1000);
    S->d.chip[0].sched_limit = 50000;
    sh2chip_update_yield(&S->d.chip[0]);
    smpc_w(COMREG, SMPC_CDON);
    CHECK(S->d.chip[0].cpu.yield_at == 1000 + SMPC_CMD_CYCLES, "yield_at %llu",
          (unsigned long long)S->d.chip[0].cpu.yield_at);
    /* a write by the slave uses the slave's time */
    saturn_sync(S, 1000 + SMPC_CMD_CYCLES);
    S->d.chip[1].cpu.cycles = 7000;
    S->d.running = 1;
    smpc_w(COMREG, SMPC_CDOFF);
    CHECK(saturn_next_event(S, 0) == 7000 + SMPC_CMD_CYCLES, "slave write time");
    /* MINIT and SINIT */
    fresh_quiet();
    W(2, 0x21000000, 0);
    CHECK((S->d.chip[1].st.ftcsr & 0x80) && !(S->d.chip[0].st.ftcsr & 0x80), "MINIT goes to the slave");
    W(4, 0x21800000, 0);
    CHECK(S->d.chip[0].st.ftcsr & 0x80, "SINIT goes to the master");
    /* clock change stops the slave */
    fresh_quiet();
    S->d.slave_on = 1;
    at(0);
    smpc_w(COMREG, SMPC_CKCHG320);
    saturn_sync(S, SMPC_CMD_CYCLES);
    CHECK(!S->d.slave_on && !S->st.smpc.dotsel, "CKCHG320");
    /* the sound chip is reset, its time goes on from the change */
    fresh_quiet();
    at(5000000);
    smpc_w(COMREG, SMPC_CKCHG352);
    saturn_sync(S, 5000000 + SMPC_CMD_CYCLES);
    CHECK(S->st.smpc.dotsel && sound_next(&S->st.snd) > 5000000 && sound_next(&S->st.snd) < 5000000 + SMPC_CMD_CYCLES + 1000,
          "CKCHG352: the next sound sample is at %llu", (unsigned long long)sound_next(&S->st.snd));
    return group_end("events", "blanking stand-in, event filter by level, stop point, writer time, MINIT/SINIT, clock change");
}

/* ---- the RAM cartridge (plans/23) ---- */
static uint64_t cart_cost(uint32_t a, int write)
{
    SH2Chip *c = &S->d.chip[0];
    const SH2Bus *b = &c->bus;
    c->cpu.cycles = c->st.bus_free + 1000;
    uint64_t t = c->cpu.cycles;
    if (write) b->wr16(b->ctx, a, 0); else (void)b->rd16(b->ctx, a);
    uint64_t t1 = c->cpu.cycles;
    return t1 - t;
}
static int test_cart(void)
{
    group_start();
    fresh();
    W(4, 0x22400000, 0x12345678);
    CHECK(R(4, 0x22400000) == 0xFFFFFFFF && R(1, 0x24FFFFFF) == 0xFF, "no cartridge: %08x id %02x", R(4, 0x22400000), R(1, 0x24FFFFFF));
    saturn_set_cart(S, 4);
    CHECK(R(1, 0x24FFFFFF) == 0x5C && R(2, 0x24FFFFFE) == 0xFF5C && R(4, 0x24FFFFFC) == 0xFFFFFF5C, "4 MB id: %08x", R(4, 0x24FFFFFC));
    for (uint32_t k = 0; k < 8; k++) W(4, 0x22400000 + k * 0x80000, 0xC0000000 + k);
    for (uint32_t k = 0; k < 8; k++) CHECK(R(4, 0x22400000 + k * 0x80000) == 0xC0000000 + k, "4 MB, block %u: %08x", k, R(4, 0x22400000 + k * 0x80000));
    W(2, 0x227FFFFE, 0xBEEF); W(1, 0x02400002, 0x99);
    CHECK(R(4, 0x027FFFFC) == 0x0000BEEF && R(4, 0x02400000) == 0xC0009900, "4 MB: %08x %08x", R(4, 0x027FFFFC), R(4, 0x02400000));
    CHECK(R(4, 0x02800000) == 0xFFFFFFFF && R(4, 0x023FFFFC) == 0xFFFFFFFF, "around the cartridge's RAM");
    fresh();
    saturn_set_cart(S, 1);
    CHECK(R(1, 0x24FFFFFF) == 0x5A, "1 MB id: %02x", R(1, 0x24FFFFFF));
    W(4, 0x22400000, 1); W(4, 0x22600000, 2); W(4, 0x2247FFFC, 3); W(4, 0x2267FFFC, 4);
    CHECK(R(4, 0x22480000) == 1 && R(4, 0x22680000) == 2 && R(4, 0x225FFFFC) == 3 && R(4, 0x227FFFFC) == 4, "1 MB: two halves, each repeated");
    /* the waits the program asks for in ASR0 */
    static const struct { uint32_t asr0, rd, wr; } w[] = { { 0, 5, 5 }, { 0x00F00000, 20, 20 }, { 0x23301FF0, 9, 8 }, { 0x40000000, 5, 6 } };
    uint64_t r0 = 0, w0 = 0;
    for (unsigned i = 0; i < 4; i++) {
        W(4, 0x25FE00B0, w[i].asr0);
        uint64_t r = cart_cost(0x22400000, 0), x = cart_cost(0x22400000, 1);
        if (!i) { r0 = r; w0 = x; }
        CHECK(r - r0 == w[i].rd - 5 && x - w0 == w[i].wr - 5 && r0 >= 5, "ASR0 %08x: read %llu write %llu", w[i].asr0,
              (unsigned long long)r, (unsigned long long)x);
    }
    return group_end("cart", "none, 1 MB and 4 MB: number, places, mirrors; the waits of ASR0");
}

int main(void)
{
    S = malloc(sizeof *S);
    int bad = 0;
    bad += test_map();
    bad += test_random();
    bad += test_smpc_cmds();
    bad += test_intback();
    bad += test_pad_time();
    bad += test_smpc_direct();
    bad += test_clock();
    bad += test_scu();
    bad += test_slave_lines();
    bad += test_events();
    bad += test_cart();
    free(S);
    return bad ? 1 : 0;
}
