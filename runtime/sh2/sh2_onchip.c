/* SH-2 on-chip modules and cache. See sh2_onchip.h and
 * plans/03-two-cpus-onchip.md. */
#include "sh2_onchip.h"
#include <stddef.h>
#include <string.h>

/* FRT */
#define TIER_ICIE  0x80
#define TIER_OCIAE 0x08
#define TIER_OCIBE 0x04
#define TIER_OVIE  0x02
#define FT_ICF     0x80
#define FT_OCFA    0x08
#define FT_OCFB    0x04
#define FT_OVF     0x02
#define FT_CCLRA   0x01
#define TOCR_OCRS  0x10
/* WDT */
#define WT_OVF     0x80
#define WT_WTIT    0x40
#define WT_TME     0x20
#define RST_WOVF   0x80
/* DIVU */
#define DV_OVF     0x01
#define DV_OVFIE   0x02
/* DMAC */
#define CH_DE      0x0001
#define CH_TE      0x0002
#define CH_IE      0x0004
#define CH_AR      0x0200
#define OR_DME     0x01
#define OR_NMIF    0x02
#define OR_AE      0x04
/* ICR bit 14 is not a hardware bit: it holds an NMI that has come in and
 * not been taken yet (kept here so the machine's saved state keeps its
 * size). Reads never show it and writes never change it. */
#define ICR_NMI_PENDING 0x4000
/* cache */
#define CCR_CE     0x01
#define CCR_ID     0x02
#define CCR_OD     0x04
#define CCR_TW     0x08
#define CCR_CP     0x10

#define PHYS(a) ((a) & 0x1FFFFFFFu)

static uint64_t min64(uint64_t a, uint64_t b) { return a < b ? a : b; }

/* ------------------------------------------------------------------ */
/* interrupt controller                                                */

static void update_irq(SH2Chip *ch)
{
    const SH2OnChip *s = &ch->st;
    unsigned best = 0, vec = 0;
    /* Sources in the SH7604's fixed order for equal levels: the first
     * one listed wins a tie. */
#define SRC(active, level, vector) do { unsigned l_ = (level); \
        if ((active) && l_ > best) { best = l_; vec = (vector) & 0x7Fu; } } while (0)
    /* NMI: level 16, above every mask (SH7604 manual, 5.2) */
    SRC(s->icr & ICR_NMI_PENDING, 16u, SH2_VEC_NMI);
    SRC(s->irl, s->irl, (s->icr & 1) ? s->irl_vector : 64u + s->irl / 2u);
    SRC((s->dvcr & DV_OVF) && (s->dvcr & DV_OVFIE), (s->ipra >> 12) & 15u, s->vcrdiv);
    SRC((s->dma[0].chcr & CH_TE) && (s->dma[0].chcr & CH_IE), (s->ipra >> 8) & 15u, s->dma[0].vcr);
    SRC((s->dma[1].chcr & CH_TE) && (s->dma[1].chcr & CH_IE), (s->ipra >> 8) & 15u, s->dma[1].vcr);
    SRC(!(s->wtcsr & WT_WTIT) && (s->wtcsr & WT_OVF), (s->ipra >> 4) & 15u, s->vcrwdt >> 8);
    SRC((s->ftcsr & FT_ICF) && (s->tier & TIER_ICIE), (s->iprb >> 8) & 15u, s->vcrc >> 8);
    SRC(((s->ftcsr & FT_OCFA) && (s->tier & TIER_OCIAE)) || ((s->ftcsr & FT_OCFB) && (s->tier & TIER_OCIBE)),
        (s->iprb >> 8) & 15u, s->vcrc);
    SRC((s->ftcsr & FT_OVF) && (s->tier & TIER_OVIE), (s->iprb >> 8) & 15u, s->vcrd >> 8);
#undef SRC
    ch->cpu.irq_level = best;
    ch->cpu.irq_vector = vec;
}

/* ------------------------------------------------------------------ */
/* free-running timer                                                  */

static const unsigned frt_div[4] = { 8, 32, 128, 0 };   /* 0: external clock */

typedef struct { uint16_t frc, ocra, ocrb; uint8_t ftcsr; } FrtCnt;

/* One count. Returns 1 if the counter wrapped or was cleared. */
static int frt_tick(FrtCnt *f)
{
    uint16_t v = f->frc;
    int wrap = 0;
    if ((f->ftcsr & FT_CCLRA) && v == f->ocra) { f->frc = 0; wrap = 1; }
    else f->frc = (uint16_t)(v + 1);
    if (v == 0xFFFF) { f->ftcsr |= FT_OVF; wrap = 1; }
    if (f->frc == f->ocra) f->ftcsr |= FT_OCFA;
    if (f->frc == f->ocrb) f->ftcsr |= FT_OCFB;
    return wrap;
}

/* Advance n counts, jumping over counts where nothing happens. With stop
 * flags, return right after the count that newly sets one of them.
 * Returns the counts used (n if it did not stop). */
static uint64_t frt_advance(FrtCnt *f, uint64_t n, uint8_t stop)
{
    uint64_t used = 0, period = 0;
    int seen_wrap = 0;
    uint8_t flags_at_wrap = 0;
    while (used < n) {
        uint16_t v = f->frc;
        uint32_t k = 0x10000u - v;                       /* overflow */
        uint32_t ja = (uint16_t)(f->ocra - v); if (!ja) ja = 0x10000u;
        uint32_t jb = (uint16_t)(f->ocrb - v); if (!jb) jb = 0x10000u;
        if (ja < k) k = ja;
        if (jb < k) k = jb;
        if (f->ftcsr & FT_CCLRA) {
            uint32_t jc = (uint32_t)(uint16_t)(f->ocra - v) + 1u;   /* clear */
            if (jc < k) k = jc;
        }
        if (n - used < k) { f->frc = (uint16_t)(v + (n - used)); return n; }
        f->frc = (uint16_t)(v + k - 1);
        uint8_t before = f->ftcsr;
        int w = frt_tick(f);
        used += k;
        period += k;
        if (stop && (f->ftcsr & ~before & stop)) return used;
        if (w) {
            /* a whole period with no flag change repeats forever */
            if (seen_wrap && f->ftcsr == flags_at_wrap) {
                uint64_t left = n - used;
                used += left - left % period;
            }
            seen_wrap = 1;
            flags_at_wrap = f->ftcsr;
            period = 0;
        }
    }
    return used;
}

static FrtCnt frt_get(const SH2OnChip *s)
{
    FrtCnt f = { s->frc, s->ocra, s->ocrb, s->ftcsr };
    return f;
}

static void frt_sync(SH2OnChip *s, uint64_t t)
{
    if (t <= s->frt_time) return;
    unsigned div = frt_div[s->tcr & 3];
    if (div) {
        FrtCnt f = frt_get(s);
        f.ftcsr &= FT_CCLRA;                         /* a flag set again counts as new */
        frt_advance(&f, t / div - s->frt_time / div, 0);
        s->frc = f.frc;
        s->ftcsr |= f.ftcsr;
        s->ftcsr_new |= f.ftcsr & 0x8E;
    }
    s->frt_time = t;
}

static uint64_t frt_next(const SH2OnChip *s, unsigned min_level)
{
    unsigned level = (s->iprb >> 8) & 15u, div = frt_div[s->tcr & 3];
    if (!level || level < min_level || !div) return SH2_NEVER;
    uint8_t stop = 0;
    if ((s->tier & TIER_OCIAE) && !(s->ftcsr & FT_OCFA)) stop |= FT_OCFA;
    if ((s->tier & TIER_OCIBE) && !(s->ftcsr & FT_OCFB)) stop |= FT_OCFB;
    if ((s->tier & TIER_OVIE) && !(s->ftcsr & FT_OVF)) stop |= FT_OVF;
    if (!stop) return SH2_NEVER;
    FrtCnt f = frt_get(s);
    const uint64_t far = (uint64_t)1 << 40;
    uint64_t used = frt_advance(&f, far, stop);
    if (used >= far) return SH2_NEVER;
    return (s->frt_time / div + used) * div;
}

/* ------------------------------------------------------------------ */
/* watchdog timer                                                      */

static const unsigned wdt_div[8] = { 2, 64, 128, 256, 512, 1024, 4096, 8192 };

static void wdt_sync(SH2OnChip *s, uint64_t t)
{
    if (t <= s->wdt_time) return;
    if (s->wtcsr & WT_TME) {
        unsigned div = wdt_div[s->wtcsr & 7];
        uint64_t total = s->wtcnt + (t / div - s->wdt_time / div);
        if (total >= 256) {
            if (s->wtcsr & WT_WTIT) s->rstcsr |= RST_WOVF;   /* the reset itself is not modelled */
            else { s->wtcsr |= WT_OVF; s->wtcsr_new |= WT_OVF; }
        }
        s->wtcnt = (uint8_t)total;
    }
    s->wdt_time = t;
}

static uint64_t wdt_next(const SH2OnChip *s, unsigned min_level)
{
    unsigned level = (s->ipra >> 4) & 15u;
    if (!level || level < min_level) return SH2_NEVER;
    if (!(s->wtcsr & WT_TME) || (s->wtcsr & WT_WTIT) || (s->wtcsr & WT_OVF)) return SH2_NEVER;
    unsigned div = wdt_div[s->wtcsr & 7];
    return (s->wdt_time / div + (256u - s->wtcnt)) * div;
}

/* ------------------------------------------------------------------ */
/* division unit                                                       */

/* The division takes 39 cycles, an overflow 6 (SH7604 ch. 10); an
 * access to the unit before then waits (div_wait). Both return the time. */
#define DIV_CYCLES 39u
#define DIV_OVF_CYCLES 6u

/* An overflow stops the division after its first three steps and leaves
 * what they made: the remainder register keeps it, and so does the
 * quotient when the overflow interrupt is on (else it is saturated).
 * A step is the SH-2's DIV1 on the 64-bit dividend. (plans/20: checked
 * on hardware by YabauseUT, and Mednafen's sh7095.inc) */
static uint64_t div_steps3(uint64_t n, uint32_t d)
{
    unsigned m = d >> 31, q = (unsigned)(n >> 63);
    for (int i = 0; i < 3; i++) {
        uint64_t dh = (uint64_t)d << 32;
        n = q == m ? n - dh : n + dh;
        q = (unsigned)(n >> 63);
        n = n << 1 | (q == m);
    }
    return n;
}

static unsigned div_end(SH2OnChip *s, uint32_t q, uint32_t r, unsigned cycles)
{
    s->dvdnt = s->dvdntl = s->dvdntl_copy = q;
    s->dvdnth = s->dvdnth_copy = r;
    return cycles;
}

static unsigned div_overflow(SH2OnChip *s, uint64_t n)
{
    uint64_t part = div_steps3(n, s->dvsr);
    uint32_t sat = ((uint32_t)(n >> 32) ^ s->dvsr) >> 31 ? 0x80000000u : 0x7FFFFFFFu;
    s->dvcr |= DV_OVF;
    return div_end(s, (s->dvcr & DV_OVFIE) ? (uint32_t)part : sat, (uint32_t)(part >> 32), DIV_OVF_CYCLES);
}

static unsigned div32(SH2OnChip *s, uint32_t v)
{
    int32_t n = (int32_t)v, d = (int32_t)s->dvsr;
    if (d == 0) return div_overflow(s, (uint64_t)(int64_t)n);
    if (n == INT32_MIN && d == -1) return div_end(s, 0x80000000u, 0, DIV_CYCLES);   /* no overflow */
    return div_end(s, (uint32_t)(n / d), (uint32_t)(n % d), DIV_CYCLES);
}

static unsigned div64(SH2OnChip *s)
{
    uint64_t un = ((uint64_t)s->dvdnth << 32) | s->dvdntl;
    int64_t n = (int64_t)un;
    int32_t d = (int32_t)s->dvsr;
    if (d == 0 || (d == -1 && n == INT64_MIN)) return div_overflow(s, un);
    int64_t q = n / d;
    /* 0x80000000 fits only as the exact quotient of a negative divisor */
    int exact = q == 0x80000000ll && d < 0 && n % d == 0;
    if (!exact && (q > INT32_MAX || q < -(int64_t)INT32_MAX)) return div_overflow(s, un);
    return div_end(s, (uint32_t)q, (uint32_t)(n % d), DIV_CYCLES);
}

/* ------------------------------------------------------------------ */
/* DMA controller                                                      */

static uint32_t dma_unit(uint32_t chcr)
{
    static const uint32_t sz[4] = { 1, 2, 4, 16 };
    return sz[(chcr >> 10) & 3];
}
static uint64_t dma_cost(uint32_t chcr) { return dma_unit(chcr) == 16 ? 8 : 2; }
static uint64_t dma_units(uint32_t chcr, uint32_t tcr)
{
    uint64_t t = tcr & 0xFFFFFFu;
    if (!t) t = 0x1000000u;
    return dma_unit(chcr) == 16 ? (t + 3) / 4 : t;
}

static uint32_t ext_rd(const SH2Bus *e, uint32_t a, uint32_t sz)
{
    a = PHYS(a);
    return sz == 1 ? e->rd8(e->ctx, a) : sz == 2 ? e->rd16(e->ctx, a) : e->rd32(e->ctx, a);
}
static void ext_wr(const SH2Bus *e, uint32_t a, uint32_t sz, uint32_t v)
{
    a = PHYS(a);
    if (sz == 1) e->wr8(e->ctx, a, (uint8_t)v);
    else if (sz == 2) e->wr16(e->ctx, a, (uint16_t)v);
    else e->wr32(e->ctx, a, v);
}

/* What one CPU access to external memory costs (plans/18): the wait for
 * the bus, then the area's own wait (SH2Bus.wait), plus `more` (a cache
 * line's burst). Notes how long the bus stays busy afterwards. The caller
 * adds the time after the access, so devices see the access at the time
 * it started, as before (machine events are handled at event points). */
static uint64_t ext_cost(SH2Chip *ch, uint32_t a, uint32_t sz, int write, uint32_t more)
{
    const SH2Bus *e = ch->ext;
    if (!e->wait) return 0;
    uint32_t w = e->wait(e->ctx, PHYS(a), sz, write);
    SH2OnChip *s = &ch->st;
    uint64_t t = ch->cpu.cycles, ready = s->bus_free;
    if ((w & SH2_WAIT_BBUS) && s->bbus_free > ready) ready = s->bbus_free;
    uint64_t end = (ready > t ? ready : t) + (w & 0xFFu) + more;
    uint32_t busy = (w >> 8) & 0xFFu;
    if (busy) *((w & SH2_WAIT_BBUS) ? &s->bbus_free : &s->bus_free) = end + busy;
    return end - t;
}

/* A DMA copies while the CPU goes on: bring it up to date before the CPU
 * looks at or changes memory (plans/23: Virtua Fighter 2 reads the first
 * bytes of a block right after starting its DMA). */
static void dma_progress(SH2Chip *ch, uint64_t t);
#define DMA_NOW(ch) do { if ((ch)->st.dma[0].active | (ch)->st.dma[1].active) dma_progress((ch), (ch)->cpu.cycles); } while (0)

static uint32_t cpu_rd(SH2Chip *ch, uint32_t a, uint32_t sz)
{
    DMA_NOW(ch);
    uint64_t c = ext_cost(ch, a, sz, 0, 0);
    uint32_t v = ext_rd(ch->ext, a, sz);
    ch->cpu.cycles += c;
    return v;
}
static void cpu_wr(SH2Chip *ch, uint32_t a, uint32_t sz, uint32_t v)
{
    DMA_NOW(ch);
    uint64_t c = ext_cost(ch, a, sz, 1, 0);
    ext_wr(ch->ext, a, sz, v);
    ch->cpu.cycles += c;
}

/* Copy `units` units of channel i and update its registers. The DMAC
 * does not go through the CPU cache. */
static void dma_copy(SH2Chip *ch, int i, uint64_t units)
{
    SH2OnChip *s = &ch->st;
    uint32_t chcr = s->dma[i].chcr, sz = dma_unit(chcr);
    int dm = (chcr >> 14) & 3, sm = (chcr >> 12) & 3;
    for (uint64_t u = 0; u < units; u++) {
        if (sz == 16) {
            for (uint32_t k = 0; k < 16; k += 4)
                ext_wr(ch->ext, s->dma[i].dar + k, 4, ext_rd(ch->ext, s->dma[i].sar + k, 4));
        } else {
            ext_wr(ch->ext, s->dma[i].dar, sz, ext_rd(ch->ext, s->dma[i].sar, sz));
        }
        if (sm == 1) s->dma[i].sar += sz; else if (sm == 2) s->dma[i].sar -= sz;
        if (dm == 1) s->dma[i].dar += sz; else if (dm == 2) s->dma[i].dar -= sz;
    }
    uint32_t dec = (uint32_t)(sz == 16 ? units * 4 : units);
    s->dma[i].tcr = (s->dma[i].tcr - dec) & 0xFFFFFFu;
}

/* the units due at time t; start moves on with them, so that what is left
 * always takes from start to end. The last unit belongs to dma_finish. */
static void dma_progress(SH2Chip *ch, uint64_t t)
{
    SH2OnChip *s = &ch->st;
    for (int i = 0; i < 2; i++) {
        if (!s->dma[i].active || t <= s->dma[i].start) continue;
        uint64_t cost = dma_cost(s->dma[i].chcr), left = dma_units(s->dma[i].chcr, s->dma[i].tcr);
        uint64_t due = (t - s->dma[i].start) / cost;
        if (due >= left) due = left - 1;
        if (!due) continue;
        s->dma[i].start += due * cost;
        dma_copy(ch, i, due);
    }
}

static int dma_may_run(const SH2OnChip *s, int i)
{
    uint32_t c = s->dma[i].chcr;
    return (c & CH_DE) && (c & CH_AR) && !(c & CH_TE) &&
           (s->dmaor & OR_DME) && !(s->dmaor & (OR_NMIF | OR_AE));
}

static void dma_finish(SH2Chip *ch, int i)
{
    SH2OnChip *s = &ch->st;
    dma_copy(ch, i, dma_units(s->dma[i].chcr, s->dma[i].tcr));
    s->dma[i].tcr = 0;
    s->dma[i].chcr |= CH_TE;
    s->te_new |= (uint8_t)(1u << i);
    s->dma[i].active = 0;
}

static void dma_sync(SH2Chip *ch, uint64_t t)
{
    SH2OnChip *s = &ch->st;
    for (;;) {
        int pick = -1;
        for (int i = 0; i < 2; i++)
            if (s->dma[i].active && s->dma[i].end <= t && (pick < 0 || s->dma[i].end < s->dma[pick].end))
                pick = i;
        if (pick < 0) { dma_progress(ch, t); return; }
        dma_finish(ch, pick);
    }
}

/* After a write to a DMA register at time now: start or stop channels. */
static void dma_update(SH2Chip *ch, uint64_t now)
{
    SH2OnChip *s = &ch->st;
    for (int i = 0; i < 2; i++) {
        if (s->dma[i].active && !dma_may_run(s, i)) {
            /* stopped part way: what was done so far stays done */
            dma_copy(ch, i, (now - s->dma[i].start) / dma_cost(s->dma[i].chcr));
            s->dma[i].active = 0;
        } else if (!s->dma[i].active && dma_may_run(s, i)) {
            uint32_t sz = dma_unit(s->dma[i].chcr);
            if ((s->dma[i].sar | s->dma[i].dar) & (sz - 1)) { s->dmaor |= OR_AE; continue; }
            s->dma[i].active = 1;
            s->dma[i].start = now;
            s->dma[i].end = now + dma_units(s->dma[i].chcr, s->dma[i].tcr) * dma_cost(s->dma[i].chcr);
        }
    }
}

/* ------------------------------------------------------------------ */
/* chip-wide                                                           */

void sh2chip_sync(SH2Chip *ch, uint64_t t)
{
    frt_sync(&ch->st, t);
    wdt_sync(&ch->st, t);
    dma_sync(ch, t);
    update_irq(ch);
}

uint64_t sh2chip_next_event(const SH2Chip *ch, unsigned min_level)
{
    const SH2OnChip *s = &ch->st;
    uint64_t t = min64(frt_next(s, min_level), wdt_next(s, min_level));
    for (int i = 0; i < 2; i++)
        if (s->dma[i].active) t = min64(t, s->dma[i].end);
    return t;
}

void sh2chip_update_yield(SH2Chip *ch)
{
    ch->cpu.yield_at = min64(ch->sched_limit, sh2chip_next_event(ch, 1));
}

void sh2chip_input_capture(SH2Chip *ch)
{
    sh2chip_sync(ch, ch->cpu.cycles);
    ch->st.ficr = ch->st.frc;
    ch->st.ftcsr |= FT_ICF;
    ch->st.ftcsr_new |= FT_ICF;
    update_irq(ch);
}

void sh2chip_nmi(SH2Chip *ch)
{
    ch->st.icr |= ICR_NMI_PENDING;
    update_irq(ch);
}

void sh2chip_set_irl(SH2Chip *ch, unsigned level, unsigned vector)
{
    ch->st.irl = (uint8_t)(level & 15u);
    ch->st.irl_vector = (uint8_t)vector;
    update_irq(ch);
}

/* ------------------------------------------------------------------ */
/* registers 0xFFFFFE00-0xFFFFFEFF: byte and word registers            */

static uint16_t *fe_word(SH2OnChip *s, uint32_t off)
{
    switch (off & ~1u) {
    case 0x60: return &s->iprb;
    case 0x62: return &s->vcra;
    case 0x64: return &s->vcrb;
    case 0x66: return &s->vcrc;
    case 0x68: return &s->vcrd;
    case 0xE0: return &s->icr;
    case 0xE2: return &s->ipra;
    case 0xE4: return &s->vcrwdt;
    default:   return NULL;
    }
}

static uint16_t fe_word_mask(uint32_t off)
{
    switch (off & ~1u) {
    case 0x60: return 0xFF00;   /* IPRB: SCI, FRT */
    case 0x62: case 0x64: case 0x66: case 0xE4: return 0x7F7F;
    case 0x68: return 0x7F00;
    case 0xE0: return 0x0101;   /* ICR: NMIE, VECMD */
    case 0xE2: return 0xFFF0;   /* IPRA: DIVU, DMAC, WDT */
    default:   return 0xFFFF;
    }
}

/* Registers of 8 bits whose word accesses we know (Mednafen's sh7095.inc,
 * plans/23): the timer, DRCR1 and CCR with its read mirrors. A word at the
 * register's address carries the value in its low byte and does not reach
 * the next register; a word read of CCR gives it in both bytes. S.C.I.
 * purges the second CPU's cache with a word read and write of CCR. */
static int fe_byte_reg(uint32_t off) { return (off >= 0x10 && off < 0x1A) || off == 0x72 || (off >= 0x92 && off < 0xA0); }

static uint8_t fe_read8(SH2Chip *ch, uint32_t off)
{
    SH2OnChip *s = &ch->st;
    uint16_t *w = fe_word(s, off);
    if (w) {
        uint16_t x = (off & ~1u) == 0xE0 ? (uint16_t)(*w & ~ICR_NMI_PENDING) : *w;
        return (uint8_t)((off & 1) ? x : x >> 8);
    }
    switch (off) {
    case 0x10: return s->tier | 0x01;
    case 0x11: s->ftcsr_new = 0; return s->ftcsr;
    case 0x12: s->temp = (uint8_t)s->frc; return (uint8_t)(s->frc >> 8);
    case 0x13: return s->temp;
    case 0x14: return (uint8_t)(((s->tocr & TOCR_OCRS) ? s->ocrb : s->ocra) >> 8);
    case 0x15: return (uint8_t)((s->tocr & TOCR_OCRS) ? s->ocrb : s->ocra);
    case 0x16: return s->tcr;
    case 0x17: return s->tocr | 0xE0;
    case 0x18: s->temp = (uint8_t)s->ficr; return (uint8_t)(s->ficr >> 8);
    case 0x19: return s->temp;
    case 0x80: s->wtcsr_new = 0; return s->wtcsr | 0x18;
    case 0x81: return s->wtcnt;
    case 0x83: return s->rstcsr | 0x1F;
    default:   return off >= 0x92 && off < 0xA0 ? s->ccr : s->plain[off];
    }
}

static void ccr_write(SH2OnChip *s, uint8_t v)
{
    SH2Chip *ch = (SH2Chip *)((char *)s - offsetof(SH2Chip, st));
    ch->cache_gen++;
    ch->cpu.fetch_unit = SH2_NO_UNIT;     /* plans/18: the next fetch looks again */
    s->ccr = v & (uint8_t)~CCR_CP;
    if (v & CCR_CP) {             /* purge: invalidate every line */
        memset(s->valid, 0, sizeof s->valid);
        memset(s->lru, 0, sizeof s->lru);
    }
}

static void fe_write8(SH2Chip *ch, uint32_t off, uint8_t v)
{
    SH2OnChip *s = &ch->st;
    uint16_t *w = fe_word(s, off);
    if (w) {
        uint16_t x = (off & 1) ? (uint16_t)((*w & 0xFF00) | v) : (uint16_t)((*w & 0x00FF) | (v << 8));
        uint16_t keep = (off & ~1u) == 0xE0 ? (uint16_t)(*w & ICR_NMI_PENDING) : 0;
        *w = (uint16_t)((x & fe_word_mask(off)) | keep);
        return;
    }
    switch (off) {
    case 0x10: s->tier = v & 0x8E; break;
    case 0x11: s->ftcsr = (uint8_t)((s->ftcsr & (v | s->ftcsr_new) & 0x8E) | (v & FT_CCLRA)); break;  /* flags: read, then write 0 to clear */
    case 0x12: s->temp = v; break;
    case 0x13: s->frc = (uint16_t)((s->temp << 8) | v); break;
    case 0x14: s->temp = v; break;
    case 0x15:
        if (s->tocr & TOCR_OCRS) s->ocrb = (uint16_t)((s->temp << 8) | v);
        else s->ocra = (uint16_t)((s->temp << 8) | v);
        break;
    case 0x16: s->tcr = v & 0x83; break;
    case 0x17: s->tocr = v & 0x13; break;
    case 0x18: case 0x19: break;                       /* FICR is read-only */
    case 0x80: case 0x81: case 0x82: case 0x83: break; /* WDT: word writes only */
    case 0x92: ccr_write(s, v); break;
    default:   s->plain[off] = v; break;
    }
}

static uint16_t fe_read16(SH2Chip *ch, uint32_t off)
{
    uint16_t *w = fe_word(&ch->st, off);
    if (w && !(off & 1)) return off == 0xE0 ? (uint16_t)(*w & ~ICR_NMI_PENDING) : *w;
    if (fe_byte_reg(off)) {
        uint8_t v = fe_read8(ch, off);
        return off >= 0x92 ? (uint16_t)(v << 8 | v) : v;
    }
    return (uint16_t)((fe_read8(ch, off) << 8) | fe_read8(ch, off + 1));
}

static void fe_write16(SH2Chip *ch, uint32_t off, uint16_t v)
{
    SH2OnChip *s = &ch->st;
    uint8_t key = (uint8_t)(v >> 8), lo = (uint8_t)v;
    if (off == 0x80) {                       /* WTCSR / WTCNT, keyed */
        if (key == 0xA5) {
            s->wtcsr = (uint8_t)((s->wtcsr & (lo | s->wtcsr_new) & WT_OVF) | (lo & 0x67));
            if (!(s->wtcsr & WT_TME)) s->wtcnt = 0;
        } else if (key == 0x5A) {
            s->wtcnt = lo;
        }
        return;
    }
    if (off == 0x82) {                       /* RSTCSR, keyed */
        if (key == 0xA5) { if (!(lo & RST_WOVF)) s->rstcsr &= (uint8_t)~RST_WOVF; }
        else if (key == 0x5A) s->rstcsr = (uint8_t)((s->rstcsr & RST_WOVF) | (lo & 0x60));
        return;
    }
    uint16_t *w = fe_word(s, off);
    if (w && !(off & 1)) {
        uint16_t keep = off == 0xE0 ? (uint16_t)(*w & ICR_NMI_PENDING) : 0;
        *w = (uint16_t)((v & fe_word_mask(off)) | keep);
        return;
    }
    if (fe_byte_reg(off)) { fe_write8(ch, off, lo); return; }
    fe_write8(ch, off, key);
    fe_write8(ch, off + 1, lo);
}

/* ------------------------------------------------------------------ */
/* registers 0xFFFFFF00-0xFFFFFFFF: long registers                     */

static uint32_t ff_read32(SH2Chip *ch, uint32_t off)
{
    SH2OnChip *s = &ch->st;
    if (off < 0x140) {                       /* DIVU and its mirror */
        switch (off & 0x1F) {
        case 0x00: return s->dvsr;
        case 0x04: return s->dvdnt;
        case 0x08: return s->dvcr;
        case 0x0C: return s->vcrdiv;
        case 0x10: return s->dvdnth;
        case 0x14: return s->dvdntl;
        case 0x18: return s->dvdnth_copy;
        default:   return s->dvdntl_copy;
        }
    }
    switch (off) {
    case 0x180: return s->dma[0].sar;
    case 0x184: return s->dma[0].dar;
    case 0x188: return s->dma[0].tcr;
    case 0x18C: s->te_new &= 2u; return s->dma[0].chcr;
    case 0x190: return s->dma[1].sar;
    case 0x194: return s->dma[1].dar;
    case 0x198: return s->dma[1].tcr;
    case 0x19C: s->te_new &= 1u; return s->dma[1].chcr;
    case 0x1A0: return s->dma[0].vcr;
    case 0x1A8: return s->dma[1].vcr;
    case 0x1B0: return s->dmaor;
    case 0x1E0: return (s->bcr1 & 0x7FFF) | (ch->is_slave ? 0x8000u : 0);
    case 0x1E4: return s->bcr2;
    case 0x1E8: return s->wcr;
    case 0x1EC: return s->mcr;
    case 0x1F0: return s->rtcsr;
    case 0x1F4: return s->rtcnt;
    case 0x1F8: return s->rtcor;
    default:
        return ((uint32_t)s->plain[off] << 24) | ((uint32_t)s->plain[off + 1] << 16) |
               ((uint32_t)s->plain[off + 2] << 8) | s->plain[off + 3];
    }
}

static void ff_write32(SH2Chip *ch, uint32_t off, uint32_t v)
{
    SH2OnChip *s = &ch->st;
    uint64_t now = ch->cpu.cycles;
    if (off < 0x140) {
        switch (off & 0x1F) {
        case 0x00: s->dvsr = v; break;
        case 0x04: s->div_end = now + div32(s, v); break;
        case 0x08: s->dvcr = v & 3u; break;
        case 0x0C: s->vcrdiv = v & 0xFFFFu; break;   /* 7 bits used, 16 kept */
        case 0x10: s->dvdnth = v; break;
        case 0x14: s->dvdntl = v; s->div_end = now + div64(s); break;
        case 0x18: s->dvdnth_copy = v; break;        /* starts nothing */
        default:   s->dvdntl_copy = v; break;
        }
        return;
    }
    if (off >= 0x180 && off < 0x1B4) {
        int i = (off >= 0x190 && off < 0x1A0) || off == 0x1A8;
        switch (off) {
        case 0x180: case 0x190: s->dma[i].sar = v; break;
        case 0x184: case 0x194: s->dma[i].dar = v; break;
        case 0x188: case 0x198: s->dma[i].tcr = v & 0xFFFFFFu; break;
        case 0x18C: case 0x19C:
            s->dma[i].chcr = (v & 0xFFFDu) | (s->dma[i].chcr & (v | (s->te_new >> i & 1u) << 1) & CH_TE);   /* TE: read, then write 0 to clear */
            break;
        case 0x1A0: case 0x1A8: s->dma[i].vcr = v & 0x7Fu; break;
        case 0x1B0:
            s->dmaor = (v & 0x09u) | (s->dmaor & v & (OR_NMIF | OR_AE));     /* flags: write 0 to clear */
            break;
        default: break;
        }
        dma_update(ch, now);
        return;
    }
    if (off >= 0x1E0 && off < 0x1FC) {
        if ((v >> 16) != 0xA55Au) return;     /* bus state controller: keyed writes only */
        v &= 0xFFFF;
        switch (off) {
        case 0x1E0: s->bcr1 = v & 0x1FF7; break;
        case 0x1E4: s->bcr2 = v & 0xFC; break;
        case 0x1E8: s->wcr = v; break;
        case 0x1EC: s->mcr = v & 0xFEFC; break;
        case 0x1F0: s->rtcsr = v & 0xF8; break;
        case 0x1F4: s->rtcnt = v & 0xFF; break;
        case 0x1F8: s->rtcor = v & 0xFF; break;
        default: break;
        }
        return;
    }
    s->plain[off] = (uint8_t)(v >> 24);
    s->plain[off + 1] = (uint8_t)(v >> 16);
    s->plain[off + 2] = (uint8_t)(v >> 8);
    s->plain[off + 3] = (uint8_t)v;
}

/* an access to the division unit while it divides waits for the end */
static uint64_t div_wait(const SH2Chip *ch, uint32_t off)
{
    uint64_t t = ch->cpu.cycles;
    return off >= 0x100 && off < 0x140 && ch->st.div_end > t ? ch->st.div_end - t : 0;
}

static uint32_t reg_read(SH2Chip *ch, uint32_t off, uint32_t sz)
{
    uint64_t w = div_wait(ch, off);
    ch->cpu.cycles += w;
    sh2chip_sync(ch, ch->cpu.cycles);
    if (off >= 0x100) {
        uint32_t v = ff_read32(ch, off & ~3u);
        if (sz == 4) return v;
        if (sz == 2) return (v >> (16 - 8 * (off & 2))) & 0xFFFF;
        return (v >> (24 - 8 * (off & 3))) & 0xFF;
    }
    if (sz == 4) return ((uint32_t)fe_read16(ch, off) << 16) | fe_read16(ch, off + 2);
    if (sz == 2) return fe_read16(ch, off);
    return fe_read8(ch, off);
}

static void reg_write(SH2Chip *ch, uint32_t off, uint32_t sz, uint32_t v)
{
    ch->cpu.cycles += div_wait(ch, off);
    sh2chip_sync(ch, ch->cpu.cycles);
    if (off >= 0x100) {
        uint32_t a = off & ~3u;
        if (sz != 4) {
            uint32_t cur = ff_read32(ch, a);
            uint32_t sh = sz == 2 ? 16 - 8 * (off & 2) : 24 - 8 * (off & 3);
            uint32_t m = (sz == 2 ? 0xFFFFu : 0xFFu) << sh;
            v = (cur & ~m) | ((v << sh) & m);
        }
        ff_write32(ch, a, v);
    } else if (sz == 4) {
        fe_write16(ch, off, (uint16_t)(v >> 16));
        fe_write16(ch, off + 2, (uint16_t)v);
    } else if (sz == 2) {
        fe_write16(ch, off, (uint16_t)v);
    } else {
        fe_write8(ch, off, (uint8_t)v);
    }
    update_irq(ch);
    sh2chip_update_yield(ch);
}

/* ------------------------------------------------------------------ */
/* cache                                                               */

static int cache_find(const SH2OnChip *s, uint32_t a)
{
    uint32_t e = (a >> 4) & 63, tag = (a >> 10) & 0x7FFFF;
    for (int w = (s->ccr & CCR_TW) ? 2 : 0; w < 4; w++)
        if (s->valid[e][w] && s->tag[e][w] == tag) return w;
    return -1;
}

/* LRU bits per entry (SH7604): 5: way 0/1, 4: 0/2, 3: 0/3, 2: 1/2,
 * 1: 1/3, 0: 2/3. A set bit means the second way was used more recently. */
static void lru_use(SH2OnChip *s, uint32_t e, int w)
{
    uint8_t l = s->lru[e];
    switch (w) {
    case 0:  l &= (uint8_t)~0x38; break;
    case 1:  l = (uint8_t)((l | 0x20) & ~0x06); break;
    case 2:  l = (uint8_t)((l | 0x14) & ~0x01); break;
    default: l |= 0x0B; break;
    }
    s->lru[e] = l & 0x3F;
}

static int lru_victim(const SH2OnChip *s, uint32_t e)
{
    uint8_t l = s->lru[e];
    if (s->ccr & CCR_TW) return (l & 0x01) ? 2 : 3;
    if ((l & 0x38) == 0x38) return 0;
    if ((l & 0x26) == 0x06) return 1;
    if ((l & 0x15) == 0x01) return 2;
    return 3;
}

static uint32_t get_be(const uint8_t *p, uint32_t sz)
{
    uint32_t v = 0;
    for (uint32_t i = 0; i < sz; i++) v = (v << 8) | p[i];
    return v;
}
static void put_be(uint8_t *p, uint32_t sz, uint32_t v)
{
    for (uint32_t i = sz; i-- > 0; v >>= 8) p[i] = (uint8_t)v;
}

/* fill the line of a (a miss) and return its way */
static int fill_line(SH2Chip *ch, uint32_t a)
{
    SH2OnChip *s = &ch->st;
    uint32_t e = (a >> 4) & 63;
    int w = lru_victim(s, e);
    uint8_t *line = &s->data[((uint32_t)w << 10) | (e << 4)];
    DMA_NOW(ch);
    /* the line fill: one long read, then three burst reads of 1 */
    uint64_t cost = ext_cost(ch, a & ~15u, 4, 0, 3);
    for (uint32_t k = 0; k < 16; k += 4) put_be(line + k, 4, ext_rd(ch->ext, (a & ~15u) + k, 4));
    ch->cpu.cycles += cost;
    s->tag[e][w] = (a >> 10) & 0x7FFFF;
    s->valid[e][w] = 1;
    ch->cpu.cache_fills++;
    return w;
}

static uint32_t cached_read(SH2Chip *ch, uint32_t a, uint32_t sz)
{
    SH2OnChip *s = &ch->st;
    uint32_t e = (a >> 4) & 63;
    int w = cache_find(s, a);
    if (w < 0) {
        if (s->ccr & CCR_OD) return cpu_rd(ch, a, sz);        /* no replacement */
        w = fill_line(ch, a);
    }
    lru_use(s, e, w);
    return get_be(&s->data[((uint32_t)w << 10) | (e << 4) | (a & 15)], sz);
}

static void cached_write(SH2Chip *ch, uint32_t a, uint32_t sz, uint32_t v)
{
    SH2OnChip *s = &ch->st;
    cpu_wr(ch, a, sz, v);                                      /* write-through */
    int w = cache_find(s, a);
    if (w >= 0) {
        uint32_t e = (a >> 4) & 63;
        put_be(&s->data[((uint32_t)w << 10) | (e << 4) | (a & 15)], sz, v);
        lru_use(s, e, w);
    }
}

static uint32_t addr_array_read(SH2Chip *ch, uint32_t a)
{
    const SH2OnChip *s = &ch->st;
    uint32_t e = (a >> 4) & 63, w = s->ccr >> 6;
    return (s->tag[e][w] << 10) | ((uint32_t)s->lru[e] << 4) | ((uint32_t)s->valid[e][w] << 2);
}

static void addr_array_write(SH2Chip *ch, uint32_t a, uint32_t v)
{
    ch->cache_gen++;
    ch->cpu.fetch_unit = SH2_NO_UNIT;     /* plans/18: the next fetch looks again */
    SH2OnChip *s = &ch->st;
    uint32_t e = (a >> 4) & 63, w = s->ccr >> 6;
    s->tag[e][w] = (v >> 10) & 0x7FFFF;
    s->valid[e][w] = (uint8_t)((v >> 2) & 1);
    s->lru[e] = (uint8_t)((v >> 4) & 0x3F);
}

static void purge(SH2Chip *ch, uint32_t a)
{
    ch->cache_gen++;
    ch->cpu.fetch_unit = SH2_NO_UNIT;     /* plans/18: the next fetch looks again */
    SH2OnChip *s = &ch->st;
    uint32_t e = (a >> 4) & 63, tag = (a >> 10) & 0x7FFFF;
    for (int w = 0; w < 4; w++)
        if (s->tag[e][w] == tag) s->valid[e][w] = 0;
}

/* ------------------------------------------------------------------ */
/* the CPU's bus                                                       */

static uint32_t chip_read(SH2Chip *ch, uint32_t a, uint32_t sz)
{
    switch (a >> 29) {
    case 0:
        if (ch->st.ccr & CCR_CE) return cached_read(ch, a, sz);
        return cpu_rd(ch, a, sz);
    case 2:
        return 0;                                  /* purge area */
    case 3: {
        uint32_t v = addr_array_read(ch, a & ~3u);
        if (sz == 4) return v;
        if (sz == 2) return (v >> (16 - 8 * (a & 2))) & 0xFFFF;
        return (v >> (24 - 8 * (a & 3))) & 0xFF;
    }
    case 6:
        return get_be(&ch->st.data[a & 0xFFF], sz);
    case 7:
        if (a >= 0xFFFFFE00u) return reg_read(ch, a & 0x1FF, sz);
        return 0;
    default:
        return cpu_rd(ch, a, sz);                  /* cache-through and the rest */
    }
}

static void chip_write(SH2Chip *ch, uint32_t a, uint32_t sz, uint32_t v)
{
    switch (a >> 29) {
    case 0:
        if (ch->st.ccr & CCR_CE) cached_write(ch, a, sz, v);
        else cpu_wr(ch, a, sz, v);
        return;
    case 2:
        purge(ch, a);
        return;
    case 3:
        if (sz == 4) addr_array_write(ch, a, v);
        return;
    case 6:
        put_be(&ch->st.data[a & 0xFFF], sz, v);
        return;
    case 7:
        if (a >= 0xFFFFFE00u) reg_write(ch, a & 0x1FF, sz, v);
        return;
    default:
        cpu_wr(ch, a, sz, v);
        return;
    }
}

/* Instruction fetch time (plans/18, SH2Bus.ifetch): through the cache a
 * 16-byte line is looked up (a miss fills it, as a data read does);
 * past the cache the CPU fetches 32 bits at a time, each costing the
 * area's read wait. On-chip addresses are free. */
static void chip_ifetch(void *x, SH2 *c, uint32_t pc)
{
    SH2Chip *ch = x;
    SH2OnChip *s = &ch->st;
    uint32_t area = pc >> 29;
    if (area == 0 && (s->ccr & CCR_CE)) {
        uint32_t unit = pc & ~15u;
        if (unit == c->fetch_unit) return;
        c->fetch_unit = unit;
        c->fetch_mask = ~15u;
        uint32_t e = (pc >> 4) & 63;
        int w = cache_find(s, pc);
        if (w < 0) {
            if (s->ccr & CCR_ID) { c->cycles += ext_cost(ch, pc, 4, 0, 0); return; }   /* no replacement */
            w = fill_line(ch, pc);
        }
        lru_use(s, e, w);
        return;
    }
    uint32_t unit = pc & ~3u;
    if (unit == c->fetch_unit) return;
    c->fetch_unit = unit;
    c->fetch_mask = ~3u;
    if (area == 0 || area == 1 || area == 5) c->cycles += ext_cost(ch, pc, 4, 0, 0);
}

/* Instruction fetch: no side effects on the cache. */
static uint16_t chip_fetch16(void *x, uint32_t a)
{
    SH2Chip *ch = x;
    switch (a >> 29) {
    case 0:
        if (ch->st.ccr & CCR_CE) {
            int w = cache_find(&ch->st, a);
            if (w >= 0) return (uint16_t)get_be(&ch->st.data[((uint32_t)w << 10) | (((a >> 4) & 63) << 4) | (a & 15)], 2);
        }
        return (uint16_t)ext_rd(ch->ext, a, 2);
    case 2: case 3: case 7:
        return 0;
    case 6:
        return (uint16_t)get_be(&ch->st.data[a & 0xFFF], 2);
    default:
        return (uint16_t)ext_rd(ch->ext, a, 2);
    }
}

/* How long a read at a keeps its value while only this CPU runs and
 * writes nothing (SH2Bus.stable, plans/14). */
static uint64_t chip_stable(void *x, uint32_t a)
{
    SH2Chip *ch = x;
    switch (a >> 29) {
    case 2: case 3: case 6:
        return SH2_NEVER;                          /* purge area, address and data arrays */
    case 7: {
        if (a < 0xFFFFFE00u) return SH2_NEVER;     /* reads as 0 */
        if ((a & 0x1FFu) != 0x11u) return 0;
        /* FTCSR: its flags change when the FRT sets OVF, OCFA or OCFB
         * (ICF only by the other CPU) */
        const SH2OnChip *s = &ch->st;
        unsigned div = frt_div[s->tcr & 3];
        uint8_t stop = (uint8_t)(~s->ftcsr & (FT_OVF | FT_OCFA | FT_OCFB));
        if (!div || !stop) return SH2_NEVER;
        FrtCnt f = frt_get(s);
        const uint64_t far = (uint64_t)1 << 40;
        uint64_t used = frt_advance(&f, far, stop);
        if (used >= far) return SH2_NEVER;
        return (s->frt_time / div + used) * div;
    }
    default:
        if (ch->st.dma[0].active | ch->st.dma[1].active) return 0;   /* a DMA may be writing it */
        return ch->ext->stable ? ch->ext->stable(ch->ext->ctx, a) : 0;
    }
}

static uint8_t  b_rd8(void *x, uint32_t a)  { return (uint8_t)chip_read(x, a, 1); }
static uint16_t b_rd16(void *x, uint32_t a) { return (uint16_t)chip_read(x, a, 2); }
static uint32_t b_rd32(void *x, uint32_t a) { return chip_read(x, a, 4); }
static void b_wr8(void *x, uint32_t a, uint8_t v)   { chip_write(x, a, 1, v); }
static void b_wr16(void *x, uint32_t a, uint16_t v) { chip_write(x, a, 2, v); }
static void b_wr32(void *x, uint32_t a, uint32_t v) { chip_write(x, a, 4, v); }

/* IRL is the first source in update_irq, so it wins a tie: the accepted
 * interrupt came from the IRL lines if its level is the IRL level. */
static void chip_irq_taken(SH2 *c)
{
    SH2Chip *ch = c->owner;
    if (c->irq_level == 16) {
        /* the NMI is taken; NMIF stops the DMA controller (9.3.4) */
        ch->st.icr &= (uint16_t)~ICR_NMI_PENDING;
        ch->st.dmaor |= OR_NMIF;
        update_irq(ch);
        return;
    }
    if (ch->st.irl && c->irq_level == ch->st.irl && ch->irl_ack) ch->irl_ack(ch->irl_ack_ctx, ch);
}

/* trap points belong to the external bus (the host machine) */
static int chip_trap(void *x, SH2 *c)
{
    SH2Chip *ch = x;
    return ch->ext->trap ? ch->ext->trap(ch->ext->ctx, c) : 0;
}

void sh2chip_reset(SH2Chip *ch, const SH2Bus *ext, int is_slave)
{
    uint32_t cache_gen = ch->cache_gen;
    memset(ch, 0, sizeof *ch);
    ch->cache_gen = cache_gen + 1;      /* the cache is emptied: never back to an old count */
    ch->ext = ext;
    ch->is_slave = is_slave;
    ch->bus.ctx = ch;
    ch->bus.rd8 = b_rd8; ch->bus.rd16 = b_rd16; ch->bus.rd32 = b_rd32;
    ch->bus.wr8 = b_wr8; ch->bus.wr16 = b_wr16; ch->bus.wr32 = b_wr32;
    ch->bus.fetch16 = chip_fetch16;
    ch->bus.trap = chip_trap;
    ch->bus.ifetch = chip_ifetch;
    ch->bus.stable = chip_stable;
    sh2_reset(&ch->cpu, &ch->bus);
    ch->cpu.owner = ch;
    ch->cpu.irq_taken = chip_irq_taken;
    ch->sched_limit = SH2_NEVER;

    SH2OnChip *s = &ch->st;
    s->ocra = s->ocrb = 0xFFFF;
    s->bcr1 = 0x03F0;
    s->bcr2 = 0x00FC;
    s->wcr = 0xAAFF;
    update_irq(ch);
}
