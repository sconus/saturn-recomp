/* Exact-value tests of the SH-2 on-chip modules, driven directly from C
 * with chosen cycle times. See plans/03-two-cpus-onchip.md.
 *
 * The FRT is also checked against a plain count-by-count model written
 * here from the description of the timer, over many random settings, so
 * the jumps and period skipping in sh2_onchip.c are compared with
 * something that does neither.
 */
#include "../../runtime/sh2/sh2_onchip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
static char why[512];

#define CHECK(cond, ...) do { if (!(cond) && !why[0]) snprintf(why, sizeof why, __VA_ARGS__); } while (0)

static void report(const char *name, const char *desc)
{
    if (why[0]) { printf("FAIL unit/%s:%s\n", name, why); fails++; }
    else printf("PASS unit/%s: %s\n", name, desc);
    why[0] = 0;
}

/* ---- a small RAM for the external bus ---- */
static uint8_t ram[0x10000];
static uint8_t  r8(void *x, uint32_t a)  { (void)x; return ram[a & 0xFFFF]; }
static uint16_t r16(void *x, uint32_t a) { return (uint16_t)((r8(x, a) << 8) | r8(x, a + 1)); }
static uint32_t r32(void *x, uint32_t a) { return ((uint32_t)r16(x, a) << 16) | r16(x, a + 2); }
static void w8(void *x, uint32_t a, uint8_t v)   { (void)x; ram[a & 0xFFFF] = v; }
static void w16(void *x, uint32_t a, uint16_t v) { w8(x, a, (uint8_t)(v >> 8)); w8(x, a + 1, (uint8_t)v); }
static void w32(void *x, uint32_t a, uint32_t v) { w16(x, a, (uint16_t)(v >> 16)); w16(x, a + 2, (uint16_t)v); }
static const SH2Bus ext = { NULL, r8, r16, r32, w8, w16, w32, NULL, NULL, NULL, NULL, NULL };

static SH2Chip ch;
static void reset(void) { memset(ram, 0, sizeof ram); sh2chip_reset(&ch, &ext, 0); }
static void at(uint64_t t) { ch.cpu.cycles = t; }
static uint32_t rd8(uint32_t a)  { return ch.bus.rd8(&ch, a); }
static uint32_t rd16(uint32_t a) { return ch.bus.rd16(&ch, a); }
static uint32_t rd32(uint32_t a) { return ch.bus.rd32(&ch, a); }
static void wr8(uint32_t a, uint32_t v)  { ch.bus.wr8(&ch, a, (uint8_t)v); }
static void wr16(uint32_t a, uint32_t v) { ch.bus.wr16(&ch, a, (uint16_t)v); }
static void wr32(uint32_t a, uint32_t v) { ch.bus.wr32(&ch, a, v); }

static uint32_t frc(void) { uint32_t h = rd8(0xFFFFFE12); return (h << 8) | rd8(0xFFFFFE13); }
static void set_frc(uint32_t v) { wr8(0xFFFFFE12, v >> 8); wr8(0xFFFFFE13, v & 0xFF); }
static void set_ocr(int b, uint32_t v)
{
    wr8(0xFFFFFE17, b ? 0x10 : 0);
    wr8(0xFFFFFE14, v >> 8);
    wr8(0xFFFFFE15, v & 0xFF);
}

/* ---- count-by-count FRT model ---- */
typedef struct { uint32_t frc, ocra, ocrb, cclra, flags; } Ref;
static void ref_count(Ref *r)
{
    uint32_t v = r->frc;
    r->frc = (r->cclra && v == r->ocra) ? 0 : (v + 1) & 0xFFFF;
    if (v == 0xFFFF) r->flags |= 0x02;
    if (r->frc == r->ocra) r->flags |= 0x08;
    if (r->frc == r->ocrb) r->flags |= 0x04;
}

static uint64_t rng = 88172645463325252ull;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (uint32_t)rng; }
static uint32_t pick16(void)
{
    switch (rnd() % 4) {
    case 0:  return rnd() % 8;
    case 1:  return 0xFFFF - rnd() % 8;
    case 2:  return rnd() % 300;
    default: return rnd() & 0xFFFF;
    }
}

static void test_frt_model(void)
{
    static const unsigned div[3] = { 8, 32, 128 };
    for (int trial = 0; trial < 400 && !why[0]; trial++) {
        reset();
        unsigned cks = rnd() % 3;
        Ref r = { pick16(), pick16(), pick16(), rnd() & 1, 0 };
        at(rnd() % 1000);
        wr8(0xFFFFFE16, cks);
        set_ocr(0, r.ocra);
        set_ocr(1, r.ocrb);
        set_frc(r.frc);
        wr8(0xFFFFFE11, r.cclra);
        uint64_t t = ch.cpu.cycles, tick = t / div[cks];
        for (int step = 0; step < 12 && !why[0]; step++) {
            uint64_t gap = (rnd() % 3 == 0) ? rnd() % 4000000 : rnd() % 3000;
            t += gap;
            uint64_t to = t / div[cks];
            for (; tick < to; tick++) ref_count(&r);
            at(t);
            uint32_t got = frc(), fl = rd8(0xFFFFFE11) & 0x0E;
            CHECK(got == r.frc && fl == r.flags,
                  " trial %d step %d (div %u, ocra %u, ocrb %u, cclra %u): frc %u flags 0x%02x, expected %u 0x%02x",
                  trial, step, div[cks], r.ocra, r.ocrb, r.cclra, got, fl, r.frc, r.flags);
            if (rnd() % 2) { wr8(0xFFFFFE11, r.cclra); r.flags = 0; }   /* clear the flags */
        }
    }
    report("frt-model", "FRT counter and flags equal a count-by-count model over 400 random settings and long gaps");
}

static void test_frt_next_event(void)
{
    static const unsigned div[3] = { 8, 32, 128 };
    for (int trial = 0; trial < 400 && !why[0]; trial++) {
        reset();
        unsigned cks = rnd() % 3, tier = (rnd() % 8) << 1;   /* OVIE, OCIBE, OCIAE */
        Ref r = { pick16(), pick16(), pick16(), rnd() & 1, 0 };
        at(rnd() % 1000);
        wr16(0xFFFFFE60, 0x0300);                            /* FRT level 3 */
        wr8(0xFFFFFE16, cks);
        set_ocr(0, r.ocra);
        set_ocr(1, r.ocrb);
        set_frc(r.frc);
        wr8(0xFFFFFE11, r.cclra);
        wr8(0xFFFFFE10, tier);
        uint64_t t = ch.cpu.cycles, tick = t / div[cks], want = SH2_NEVER;
        uint32_t enabled = ((tier & 0x08) ? 0x08 : 0) | ((tier & 0x04) ? 0x04 : 0) | ((tier & 0x02) ? 0x02 : 0);
        for (uint32_t k = 1; enabled && k <= 3u * 65536u; k++) {
            ref_count(&r);
            if (r.flags & enabled) { want = (tick + k) * div[cks]; break; }
        }
        uint64_t got = sh2chip_next_event(&ch, 1);
        CHECK(got == want, " trial %d (div %u, tier 0x%02x, frc %u, ocra %u, ocrb %u, cclra %u): next event %llu, expected %llu",
              trial, div[cks], tier, r.frc, r.ocra, r.ocrb, r.cclra, (unsigned long long)got, (unsigned long long)want);
    }
    report("frt-next-event", "the time of the next FRT interrupt equals a count-by-count search over 400 random settings");
}

static void test_frt_exact(void)
{
    reset();
    at(0);
    set_frc(0);
    at(800);
    CHECK(frc() == 100, " clock/8: frc %u after 800 cycles, expected 100", frc());
    wr8(0xFFFFFE16, 1);                       /* clock / 32 from here */
    at(800 + 3200);
    CHECK(frc() == 200, " clock/32: frc %u, expected 200", frc());
    /* TEMP: the low byte is latched when the high byte is read */
    set_frc(0x12FF);
    at(4000 + 31);
    uint32_t hi = rd8(0xFFFFFE12);
    at(4000 + 32);                            /* counts to 0x1300 */
    uint32_t lo = rd8(0xFFFFFE13);
    CHECK(hi == 0x12 && lo == 0xFF, " TEMP: read %02x %02x, expected 12 ff", hi, lo);
    CHECK(frc() == 0x1300, " frc %04x, expected 1300", frc());
    /* compare match A with clear: OCRA 9, period 10 */
    reset();
    at(0);
    set_ocr(0, 9);
    wr8(0xFFFFFE11, 1);
    at(8 * 25);
    CHECK(frc() == 5 && (rd8(0xFFFFFE11) & 0x08), " clear: frc %u ftcsr %02x, expected 5 and OCFA", frc(), rd8(0xFFFFFE11));
    /* overflow */
    reset();
    at(0);
    set_frc(0xFFF0);
    at(8 * 15);
    CHECK(frc() == 0xFFFF && !(rd8(0xFFFFFE11) & 0x02), " before overflow: frc %04x ftcsr %02x", frc(), rd8(0xFFFFFE11));
    at(8 * 16);
    CHECK(frc() == 0 && (rd8(0xFFFFFE11) & 0x02), " overflow: frc %04x ftcsr %02x", frc(), rd8(0xFFFFFE11));
    /* input capture copies the counter */
    at(8 * 16 + 8 * 7);
    sh2chip_input_capture(&ch);
    uint32_t fh = rd8(0xFFFFFE18), fl = rd8(0xFFFFFE19);
    CHECK(((fh << 8) | fl) == 7 && (rd8(0xFFFFFE11) & 0x80), " input capture: ficr %u ftcsr %02x", (fh << 8) | fl, rd8(0xFFFFFE11));
    report("frt-exact", "FRT clocks /8 and /32, TEMP latch, clear on match A, overflow, input capture");
}

static void test_wdt(void)
{
    reset();
    at(10);
    wr16(0xFFFFFEE2, 0x0050);                 /* WDT level 5 */
    wr16(0xFFFFFEE4, 0x4400);                 /* ITI vector 0x44 */
    wr16(0xFFFFFE80, 0x5AFE);                 /* WTCNT = 0xFE */
    wr16(0xFFFFFE80, 0xA520);                 /* TME, interval, clock / 2 */
    CHECK(sh2chip_next_event(&ch, 1) == 14, " next event %llu, expected 14", (unsigned long long)sh2chip_next_event(&ch, 1));
    at(13);
    CHECK(rd8(0xFFFFFE81) == 0xFF && !(rd8(0xFFFFFE80) & 0x80), " at 13: wtcnt %02x", rd8(0xFFFFFE81));
    at(14);
    CHECK(rd8(0xFFFFFE81) == 0 && (rd8(0xFFFFFE80) & 0x80), " at 14: wtcnt %02x wtcsr %02x", rd8(0xFFFFFE81), rd8(0xFFFFFE80));
    CHECK(ch.cpu.irq_level == 5 && ch.cpu.irq_vector == 0x44, " irq %u/%u", ch.cpu.irq_level, ch.cpu.irq_vector);
    wr8(0xFFFFFE80, 0);                       /* byte writes are ignored */
    CHECK(rd8(0xFFFFFE80) == 0xB8, " byte write changed WTCSR: %02x", rd8(0xFFFFFE80));
    wr16(0xFFFFFE80, 0xA520);                 /* write 0 to OVF: cleared */
    CHECK(rd8(0xFFFFFE80) == 0x38 && ch.cpu.irq_level == 0, " clear: wtcsr %02x irq %u", rd8(0xFFFFFE80), ch.cpu.irq_level);
    /* watchdog mode sets WOVF in RSTCSR instead */
    wr16(0xFFFFFE80, 0x5AFF);
    wr16(0xFFFFFE80, 0xA560);
    at(16);
    CHECK((rd8(0xFFFFFE83) & 0x80) && !(rd8(0xFFFFFE80) & 0x80), " watchdog: rstcsr %02x wtcsr %02x", rd8(0xFFFFFE83), rd8(0xFFFFFE80));
    wr16(0xFFFFFE82, 0xA500);
    CHECK(!(rd8(0xFFFFFE83) & 0x80), " WOVF not cleared: %02x", rd8(0xFFFFFE83));
    report("wdt", "WDT keyed writes, interval overflow time and interrupt, watchdog mode WOVF");
}

static void test_divu(void)
{
    static const struct { int64_t n; int32_t d; int wide; uint32_t q, r, ovf; } c[] = {
        { 100, 7, 0, 14, 2, 0 },
        { -100, 7, 0, 0xFFFFFFF2u, 0xFFFFFFFEu, 0 },
        { 100, -7, 0, 0xFFFFFFF2u, 2, 0 },
        { -100, -7, 0, 14, 0xFFFFFFFEu, 0 },
        /* an overflow leaves the dividend after three division steps (plans/20) */
        { 5, 0, 0, 0x7FFFFFFFu, 0, 1 },
        { -5, 0, 0, 0x80000000u, 0xFFFFFFFFu, 1 },
        { 0x70000000, 0, 0, 0x7FFFFFFFu, 3, 1 },
        { INT32_MIN, -1, 0, 0x80000000u, 0, 0 },          /* fits: no overflow */
        { -0x80000000ll * 2, 2, 1, 0x80000000u, 0xFFFFFFFCu, 1 },
        { -0x80000000ll * 2, -2, 1, 0x80000000u, 0, 0 },
        { 0x100000000ll, 7, 1, 0x24924924u, 4, 0 },
        { -10, 3, 1, 0xFFFFFFFDu, 0xFFFFFFFFu, 0 },
        { 0x7FFFFFFFll * 3, 3, 1, 0x7FFFFFFFu, 0, 0 },
        { 0x100000000ll, 1, 1, 0x7FFFFFFFu, 0xFFFFFFFEu, 1 },
    };
    for (unsigned i = 0; i < sizeof c / sizeof c[0] && !why[0]; i++) {
        reset();
        wr32(0xFFFFFF00, (uint32_t)c[i].d);
        if (c[i].wide) {
            wr32(0xFFFFFF10, (uint32_t)((uint64_t)c[i].n >> 32));
            wr32(0xFFFFFF14, (uint32_t)c[i].n);
        } else {
            wr32(0xFFFFFF04, (uint32_t)c[i].n);
        }
        uint32_t q = rd32(0xFFFFFF14), r = rd32(0xFFFFFF10), o = rd32(0xFFFFFF08) & 1;
        CHECK(q == c[i].q && r == c[i].r && o == c[i].ovf, " case %u: q %08x r %08x ovf %u, expected %08x %08x %u",
              i, q, r, o, c[i].q, c[i].r, c[i].ovf);
        CHECK(rd32(0xFFFFFF04) == q && rd32(0xFFFFFF34) == q && rd32(0xFFFFFF1C) == q && rd32(0xFFFFFF18) == r, " case %u: mirrors differ", i);
    }
    /* 0x18 and 0x1C are copies: writing them starts nothing, and writing a
     * dividend leaves them until the division is done */
    reset();
    wr32(0xFFFFFF00, 10);
    wr32(0xFFFFFF04, 1234);
    wr32(0xFFFFFF1C, 77); wr32(0xFFFFFF18, 78);
    CHECK(rd32(0xFFFFFF14) == 123 && rd32(0xFFFFFF10) == 4 && rd32(0xFFFFFF1C) == 77 && rd32(0xFFFFFF18) == 78, " copies: %u %u",
          rd32(0xFFFFFF1C), rd32(0xFFFFFF18));
    /* with the overflow interrupt on the quotient is not saturated: the
     * partial result shows (5 / 0: the dividend shifted three times) */
    reset();
    wr32(0xFFFFFF08, 2);
    wr32(0xFFFFFF04, 5);
    CHECK(rd32(0xFFFFFF14) == ((5u << 3) | 7u) && rd32(0xFFFFFF10) == 0 && (rd32(0xFFFFFF08) & 1), " OVFIE: q %08x r %08x",
          rd32(0xFFFFFF14), rd32(0xFFFFFF10));
    report("divu", "DIVU quotients, remainders and overflow for 32/32 and 64/32 with every sign, and the mirrors");
}

/* plans/20: a flag goes only if it was read after it was set */
static void test_flags_read(void)
{
    reset();
    at(0);
    set_frc(0xFFFF);
    at(8);
    wr8(0xFFFFFE11, 0);                       /* never read */
    CHECK(rd8(0xFFFFFE11) & 0x02, " FTCSR: an unread flag was cleared");
    wr8(0xFFFFFE11, 0);
    CHECK(!(rd8(0xFFFFFE11) & 0x02), " FTCSR: a read flag stays");
    wr16(0xFFFFFE80, 0x5AFF);
    wr16(0xFFFFFE80, 0xA520);
    at(10);
    wr16(0xFFFFFE80, 0xA520);
    CHECK(rd8(0xFFFFFE80) & 0x80, " WTCSR: an unread flag was cleared");
    wr16(0xFFFFFE80, 0xA520);
    CHECK(!(rd8(0xFFFFFE80) & 0x80), " WTCSR: a read flag stays");
    wr32(0xFFFFFF80, 0x1000);
    wr32(0xFFFFFF84, 0x2000);
    wr32(0xFFFFFF88, 1);
    wr32(0xFFFFFFB0, 1);
    wr32(0xFFFFFF8C, 0x5A01);
    at(100);
    wr32(0xFFFFFF8C, 0x5A00);
    CHECK(rd32(0xFFFFFF8C) & 2, " CHCR: an unread TE was cleared");
    wr32(0xFFFFFF8C, 0x5A00);
    CHECK(!(rd32(0xFFFFFF8C) & 2), " CHCR: a read TE stays");
    report("flags-read", "FRT, WDT and DMA flags are cleared only after they were read");
}

static void test_dma(void)
{
    reset();
    for (int i = 0; i < 64; i++) ram[0x1000 + i] = (uint8_t)(i + 1);
    at(100);
    wr32(0xFFFFFF80, 0x1000);
    wr32(0xFFFFFF84, 0x2000);
    wr32(0xFFFFFF88, 10);
    wr32(0xFFFFFFB0, 1);
    wr32(0xFFFFFF8C, 0x5A01);                 /* long, both incrementing: 10 x 2 cycles */
    CHECK(sh2chip_next_event(&ch, 1) == 120, " end at %llu, expected 120", (unsigned long long)sh2chip_next_event(&ch, 1));
    at(119);
    CHECK(!(rd32(0xFFFFFF8C) & 2), " finished early");
    /* plans/23: it copies while the CPU goes on: 9 of 10 units after 19 of 20 cycles */
    CHECK(rd32(0xFFFFFF80) == 0x1024 && rd32(0xFFFFFF88) == 1 && rd32(0x2020) == 0x21222324 && rd32(0x2024) == 0,
          " at 119: sar %08x tcr %u %08x %08x", rd32(0xFFFFFF80), rd32(0xFFFFFF88), rd32(0x2020), rd32(0x2024));
    at(120);
    CHECK((rd32(0xFFFFFF8C) & 2) && ram[0x2000] == 1 && ram[0x2027] == 40 && ram[0x2028] == 0,
          " not finished at 120: chcr %08x", rd32(0xFFFFFF8C));
    CHECK(rd32(0xFFFFFF80) == 0x1028 && rd32(0xFFFFFF84) == 0x2028 && rd32(0xFFFFFF88) == 0,
          " registers after: %08x %08x %08x", rd32(0xFFFFFF80), rd32(0xFFFFFF84), rd32(0xFFFFFF88));
    /* stopped half way by clearing DE: the first units stay copied */
    memset(ram + 0x3000, 0, 64);
    wr32(0xFFFFFF8C, 0);
    wr32(0xFFFFFF80, 0x1000);
    wr32(0xFFFFFF84, 0x3000);
    wr32(0xFFFFFF88, 16);
    at(200);
    wr32(0xFFFFFF8C, 0x5601);                 /* word, both incrementing */
    at(210);
    wr32(0xFFFFFF8C, 0x5600);                 /* DE off after 5 units */
    CHECK(rd32(0xFFFFFF88) == 11 && !(rd32(0xFFFFFF8C) & 2), " abort: tcr %u chcr %08x", rd32(0xFFFFFF88), rd32(0xFFFFFF8C));
    CHECK(ram[0x3009] == 10 && ram[0x300A] == 0, " abort copied %u %u", ram[0x3009], ram[0x300A]);
    /* the CPU reads a unit as soon as it is there, and not earlier (Virtua
     * Fighter 2); what it writes ahead of the copy is copied, what it
     * writes behind it stays */
    wr32(0xFFFFFF8C, 0);
    memset(ram + 0x3000, 0, 64);
    wr32(0xFFFFFF80, 0x1000);
    wr32(0xFFFFFF84, 0x3000);
    wr32(0xFFFFFF88, 16);
    at(300);
    wr32(0xFFFFFF8C, 0x5A01);
    at(305);
    CHECK(rd32(0x20003004) == 0x05060708 && ch.cpu.cycles == 305 && ram[0x3008] == 0, " unit 2 at cycle 5: %08x", rd32(0x20003004));
    at(309);                                  /* units 3 and 4 are due: copied before this write */
    wr32(0x20001008, 0xAAAAAAAA);
    wr32(0x20001010, 0xBBBBBBBB);
    at(332);
    (void)rd32(0xFFFFFF8C);
    CHECK(ram[0x3008] == 9 && ram[0x3010] == 0xBB && ram[0x303F] == 64, " writes during a DMA: %02x %02x %02x", ram[0x3008], ram[0x3010], ram[0x303F]);
    /* misaligned addresses: address error flag, no transfer */
    wr32(0xFFFFFF8C, 0);
    wr32(0xFFFFFF80, 0x1001);
    wr32(0xFFFFFF8C, 0x5A01);
    CHECK((rd32(0xFFFFFFB0) & 4) && sh2chip_next_event(&ch, 1) == SH2_NEVER, " no AE: dmaor %08x", rd32(0xFFFFFFB0));
    report("dma", "DMA end time, units copied as their time comes, registers on the way and after, stop part way, address error");
}

static void test_cache_lru(void)
{
    reset();
    wr8(0xFFFFFE92, 0x11);                    /* enable, purge */
    /* five lines that share entry 0: tags A..E */
    uint32_t a[5] = { 0x0000, 0x0400, 0x0800, 0x0C00, 0x1000 };
    for (int i = 0; i < 4; i++) rd32(a[i]);
    CHECK(ch.st.tag[0][3] == 0 && ch.st.tag[0][2] == 1 && ch.st.tag[0][1] == 2 && ch.st.tag[0][0] == 3,
          " fill order: ways hold tags %u %u %u %u", ch.st.tag[0][0], ch.st.tag[0][1], ch.st.tag[0][2], ch.st.tag[0][3]);
    rd32(a[4]);                               /* replaces A, the least recently used */
    CHECK(ch.st.tag[0][3] == 4, " E went to way %d", ch.st.tag[0][3] == 4 ? 3 : -1);
    rd32(a[1]);                               /* B used again: C is now the oldest */
    rd32(a[0]);                               /* A comes back in C's way (1) */
    CHECK(ch.st.tag[0][1] == 0 && ch.st.tag[0][2] == 1, " after B, A: ways %u %u %u %u",
          ch.st.tag[0][0], ch.st.tag[0][1], ch.st.tag[0][2], ch.st.tag[0][3]);
    /* random accesses to six lines of one entry: the cache must always
     * hold exactly the four most recently used */
    wr8(0xFFFFFE92, 0x11);
    uint32_t recent[6], nrecent = 0;
    for (int k = 0; k < 2000 && !why[0]; k++) {
        uint32_t tag = rnd() % 6;
        rd32(tag << 10);
        uint32_t j = 0;
        while (j < nrecent && recent[j] != tag) j++;
        if (j == nrecent) nrecent++;
        for (; j > 0; j--) recent[j] = recent[j - 1];
        recent[0] = tag;
        for (uint32_t i = 0; i < nrecent && i < 4; i++) {
            int found = 0;
            for (int w = 0; w < 4; w++) if (ch.st.valid[0][w] && ch.st.tag[0][w] == recent[i]) found = 1;
            CHECK(found, " access %d: line %u, used %u accesses ago, is not cached", k, recent[i], i);
        }
    }
    /* two-way mode uses ways 2 and 3 only, alternately */
    wr8(0xFFFFFE92, 0x19);
    rd32(a[0]); rd32(a[1]); rd32(a[2]);
    CHECK(ch.st.valid[0][0] == 0 && ch.st.valid[0][1] == 0 && ch.st.tag[0][3] == 2 && ch.st.tag[0][2] == 1,
          " two-way: ways 2 and 3 hold %u/%u %u/%u", ch.st.tag[0][2], ch.st.valid[0][2], ch.st.tag[0][3], ch.st.valid[0][3]);
    report("cache-lru", "cache replacement keeps the four most recently used lines (2000 random accesses), and two-way mode only replaces ways 2 and 3");
}

/* plans/23: words at 8-bit registers */
static void test_word_access(void)
{
    reset();
    wr8(0xFFFFFE92, 0x01);
    w32(NULL, 0x0100, 0x11111111);
    rd32(0x0100);
    w32(NULL, 0x0100, 0x22222222);            /* memory changes behind the cache */
    CHECK(rd32(0x0100) == 0x11111111, " the line is not cached");
    CHECK(rd16(0xFFFFFE92) == 0x0101, " CCR as a word: %04x, expected 0101", rd16(0xFFFFFE92));
    CHECK(rd8(0xFFFFFE93) == 0x01 && rd8(0xFFFFFE9F) == 0x01, " CCR mirrors: %02x %02x", rd8(0xFFFFFE93), rd8(0xFFFFFE9F));
    wr8(0xFFFFFE93, 0x10);                    /* the mirrors are for reading only */
    wr16(0xFFFFFE92, 0x1001);                 /* the high byte does not count */
    CHECK(rd32(0x0100) == 0x11111111, " purged by a mirror or by the high byte");
    wr16(0xFFFFFE92, rd16(0xFFFFFE92) | 0x10);
    CHECK(rd32(0x0100) == 0x22222222, " a word write with CP set does not purge the cache");
    CHECK(rd8(0xFFFFFE92) == 0x01, " CCR after the purge: %02x", rd8(0xFFFFFE92));
    wr32(0xFFFFFE90, 0x00000000);
    CHECK(rd8(0xFFFFFE92) == 0x00, " CCR after a long write of 0: %02x", rd8(0xFFFFFE92));
    /* the timer: the low byte, and the next register stays */
    wr8(0xFFFFFE16, 0x01);
    wr8(0xFFFFFE17, 0x10);
    wr16(0xFFFFFE16, 0x8302);
    CHECK(rd8(0xFFFFFE16) == 0x02 && rd8(0xFFFFFE17) == 0xF0, " TCR, TOCR after a word at TCR: %02x %02x", rd8(0xFFFFFE16), rd8(0xFFFFFE17));
    CHECK(rd16(0xFFFFFE16) == 0x0002, " TCR as a word: %04x", rd16(0xFFFFFE16));
    /* 16-bit registers are not touched by the rule */
    wr16(0xFFFFFE60, 0x1200);
    CHECK(rd16(0xFFFFFE60) == 0x1200, " IPRB as a word: %04x", rd16(0xFFFFFE60));
    report("word-access", "words at 8-bit registers: the low byte counts, a word write of CCR purges the cache, CCR mirrors, the timer's neighbour stays");
}

static void test_intc(void)
{
    reset();
    wr16(0xFFFFFEE2, 0xFFFF);
    CHECK(rd16(0xFFFFFEE2) == 0xFFF0, " IPRA reads %04x, expected fff0", rd16(0xFFFFFEE2));
    wr16(0xFFFFFEE2, 0x5000);                 /* DIVU level 5 */
    wr16(0xFFFFFE60, 0x0500);                 /* FRT level 5 */
    wr32(0xFFFFFF0C, 0x41);                   /* VCRDIV */
    wr16(0xFFFFFE68, 0x4200);                 /* FRT OVI vector */
    wr8(0xFFFFFE10, 0x02);                    /* OVIE */
    set_frc(0xFFFF);
    at(8);                                    /* FRT overflows */
    rd8(0xFFFFFE11);
    CHECK(ch.cpu.irq_level == 5 && ch.cpu.irq_vector == 0x42, " FRT alone: %u/%02x", ch.cpu.irq_level, ch.cpu.irq_vector);
    wr32(0xFFFFFF08, 2);
    wr32(0xFFFFFF00, 0);
    wr32(0xFFFFFF04, 1);                      /* DIVU overflow, same level */
    CHECK(ch.cpu.irq_level == 5 && ch.cpu.irq_vector == 0x41, " tie: %u/%02x, expected DIVU", ch.cpu.irq_level, ch.cpu.irq_vector);
    sh2chip_set_irl(&ch, 5, 0x70);            /* external, same level, auto vector */
    CHECK(ch.cpu.irq_level == 5 && ch.cpu.irq_vector == 66, " IRL auto vector: %u/%u", ch.cpu.irq_level, ch.cpu.irq_vector);
    wr16(0xFFFFFEE0, 0x0001);                 /* VECMD: external vector */
    CHECK(ch.cpu.irq_vector == 0x70, " IRL external vector: %02x", ch.cpu.irq_vector);
    wr16(0xFFFFFE60, 0x0600);                 /* FRT up to 6: now it wins */
    CHECK(ch.cpu.irq_level == 6 && ch.cpu.irq_vector == 0x42, " FRT at 6: %u/%02x", ch.cpu.irq_level, ch.cpu.irq_vector);
    report("intc", "interrupt levels, the fixed order on a tie, IRL auto and external vectors, register masks");
}

int main(void)
{
    test_intc();
    test_frt_model();
    test_frt_next_event();
    test_frt_exact();
    test_wdt();
    test_divu();
    test_flags_read();
    test_dma();
    test_cache_lru();
    test_word_access();
    return fails ? 1 : 0;
}
