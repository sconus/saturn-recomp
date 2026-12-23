/* SCU DMA levels 0-2. See plans/08-scu.md, "DMA".
 *
 * A transfer is done through the Saturn bus (so every device, and the
 * code-change watch of step 5, sees each write) the moment it starts;
 * the level then counts as running until its end time, when the end
 * interrupt is raised (scu_event).
 */
#include "saturn.h"
#include "../util/prof.h"

static uint32_t rd32(Saturn *s, uint32_t a) { return s->bus.rd32(s, a); }
static uint8_t  rd8(Saturn *s, uint32_t a)  { return s->bus.rd8(s, a); }
static void wr32(Saturn *s, uint32_t a, uint32_t v) { s->bus.wr32(s, a, v); }
static void wr16(Saturn *s, uint32_t a, uint16_t v) { s->bus.wr16(s, a, v); }
static void wr8(Saturn *s, uint32_t a, uint8_t v)   { s->bus.wr8(s, a, v); }

int scu_bus_of(uint32_t a)
{
    a &= SAT_ADDR_MASK;
    if (a >= 0x02000000u && a < 0x05900000u) return SCU_BUS_A;   /* CS0, CS1, dummy, CS2 */
    if (a >= 0x05A00000u && a < 0x05FC0000u) return SCU_BUS_B;   /* sound, VDP1, VDP2 */
    if (a >= 0x06000000u) return SCU_BUS_C;                      /* high work RAM */
    return SCU_BUS_NONE;
}

int scu_is_vdp2(uint32_t a)
{
    a &= SAT_ADDR_MASK;
    return a >= 0x05E00000u && a < 0x05FC0000u;
}

/* figure 2.2 and the precautions of 2.1 */
static int allowed(uint32_t r, uint32_t w)
{
    int br = scu_bus_of(r), bw = scu_bus_of(w);
    return br != SCU_BUS_NONE && bw != SCU_BUS_NONE && br != bw && bw != SCU_BUS_A && !scu_is_vdp2(r);
}

static uint8_t buf[0x100000];

/* the time to move n bytes to w: the sound side of the B-bus is slow */
static uint64_t xfer_cost(uint32_t w, uint32_t n, uint32_t longs)
{
    w &= SAT_ADDR_MASK;
    if (w >= 0x05A00000u && w < 0x05C00000u) return (uint64_t)SCU_DMA_SOUND_WORD_CYCLES * ((n + 1u) / 2u);
    return (uint64_t)SCU_DMA_LONG_CYCLES * longs;
}

static const uint32_t wadd_tab[8] = { 0, 2, 4, 8, 16, 32, 64, 128 };

/* n bytes from *pr to *pw; returns the longwords moved */
static uint32_t transfer(Saturn *s, uint32_t *pr, uint32_t *pw, uint32_t n, int radd, unsigned wcode)
{
    uint32_t r = *pr, w = *pw, i = 0;
    /* the data: longwords where aligned, bytes at the odd ends */
    if (radd || scu_bus_of(r) == SCU_BUS_B) {
        /* the B-bus always reads on: a read add of 0 only keeps the
         * address register (measured by YabauseUT, plans/20) */
        while (i < n) {
            uint32_t a = r + i;
            if (!(a & 3u) && n - i >= 4) {
                uint32_t v = rd32(s, a);
                buf[i] = (uint8_t)(v >> 24); buf[i + 1] = (uint8_t)(v >> 16);
                buf[i + 2] = (uint8_t)(v >> 8); buf[i + 3] = (uint8_t)v;
                i += 4;
            } else {
                buf[i] = rd8(s, a);
                i++;
            }
        }
        if (radd) *pr = (r + n) & SAT_ADDR_MASK;
    } else {
        /* read add 0: the same longword again and again */
        uint32_t v = 0;
        for (i = 0; i < n; i++) {
            if (!(i & 3u)) v = rd32(s, r & ~3u);
            buf[i] = (uint8_t)(v >> (24 - 8 * (i & 3u)));
        }
    }
    uint32_t wa = wadd_tab[wcode & 7u];
    if (scu_bus_of(w) == SCU_BUS_B && wa != 2) {
        /* 16-bit units, the write address moving on wa bytes after each */
        uint32_t k = 0;
        for (i = 0; i < n; i += 2, k++) {
            uint32_t a = w + k * wa;
            if (n - i >= 2) wr16(s, a, (uint16_t)((buf[i] << 8) | buf[i + 1]));
            else wr8(s, a, buf[i]);
        }
        *pw = (w + k * wa) & SAT_ADDR_MASK;
    } else if (wa == 0) {
        /* every longword to the same address */
        for (i = 0; i + 4 <= n; i += 4)
            wr32(s, w & ~3u, ((uint32_t)buf[i] << 24) | ((uint32_t)buf[i + 1] << 16) | ((uint32_t)buf[i + 2] << 8) | buf[i + 3]);
        for (; i < n; i++) wr8(s, w + (i & 3u), buf[i]);
    } else if (scu_bus_of(w) == SCU_BUS_C && wa != 4) {
        /* a B-bus step into work RAM: after the bytes up to a longword
         * boundary, longword k goes to base + k steps, rounded down; with a
         * step of 2, pairs land on each other (measured by YabauseUT, plans/20) */
        uint32_t a = w;
        for (i = 0; i < n && ((w + i) & 3u); i++) { wr8(s, w + i, buf[i]); a = w + i + 1; }
        uint32_t base = a;
        for (uint32_t k = 0; i < n; k++) {
            uint32_t at = (base + wa * k) & ~3u;
            if (n - i >= 4) {
                wr32(s, at, ((uint32_t)buf[i] << 24) | ((uint32_t)buf[i + 1] << 16) | ((uint32_t)buf[i + 2] << 8) | buf[i + 3]);
                i += 4; a = at + 4;
            } else {
                for (a = at; i < n; i++) wr8(s, a++, buf[i]);
            }
        }
        *pw = a & SAT_ADDR_MASK;
    } else {
        /* contiguous: the widest aligned access the bus has */
        int unit = scu_bus_of(w) == SCU_BUS_B ? 2 : 4;
        for (i = 0; i < n;) {
            uint32_t a = w + i;
            if (unit == 4 && !(a & 3u) && n - i >= 4) {
                wr32(s, a, ((uint32_t)buf[i] << 24) | ((uint32_t)buf[i + 1] << 16) | ((uint32_t)buf[i + 2] << 8) | buf[i + 3]);
                i += 4;
            } else if (!(a & 1u) && n - i >= 2) {
                wr16(s, a, (uint16_t)((buf[i] << 8) | buf[i + 1]));
                i += 2;
            } else {
                wr8(s, a, buf[i]);
                i++;
            }
        }
        *pw = (w + n) & SAT_ADDR_MASK;
    }
    return (n + 3u) / 4u;
}

void scu_dma_start(Saturn *s, unsigned l, uint64_t t)
{
    ScuState *u = &s->st.scu;
    ScuDmaLevel *d = &u->dma[l];
    if (d->end != SCU_NEVER) { d->en |= SCU_EN_QUEUED; return; }
    int pv = prof_to(PROF_SCU);
    int prev_on = s->dev_time_on;
    uint64_t prev_t = s->dev_time;
    s->dev_time_on = 1;
    s->dev_time = t;

    uint64_t cost = SCU_DMA_START_CYCLES;
    int illegal = 0, cbus = 0;
    int radd = (d->ad >> 8) & 1u;
    unsigned wcode = d->ad & 7u;
    uint32_t cmask = l ? 0xFFFu : 0xFFFFFu;
    if (!(d->md & 0x01000000u)) {
        uint32_t r = d->r, w = d->w, n = d->c ? d->c : cmask + 1u;
        if (!allowed(r, w)) illegal = 1;
        else {
            uint32_t w0 = w;
            cbus = scu_bus_of(r) == SCU_BUS_C || scu_bus_of(w) == SCU_BUS_C;
            cost += xfer_cost(w0, n, transfer(s, &r, &w, n, radd, wcode));
            if (d->md & 0x10000u) d->r = r;
            if (d->md & 0x100u) d->w = w;
        }
    } else {
        uint32_t p = d->w;
        for (unsigned guard = 0;; guard++) {
            if (scu_bus_of(p) != SCU_BUS_C || guard >= 0x10000u) { illegal = 1; break; }
            uint32_t n = rd32(s, p) & cmask;
            uint32_t w = rd32(s, p + 4) & SAT_ADDR_MASK;
            uint32_t rr = rd32(s, p + 8);
            uint32_t r = rr & SAT_ADDR_MASK;
            p += 12;
            cost += SCU_DMA_TABLE_CYCLES;
            if (!allowed(r, w)) { illegal = 1; break; }
            uint32_t nn = n ? n : cmask + 1u, w0 = w;
            cbus |= scu_bus_of(r) == SCU_BUS_C || scu_bus_of(w) == SCU_BUS_C;
            cost += xfer_cost(w0, nn, transfer(s, &r, &w, nn, radd, wcode));
            if (rr & 0x88000000u) break;           /* the end code */
        }
        if (!illegal && (d->md & 0x100u)) d->w = p & SAT_ADDR_MASK;
    }
    if (illegal) scu_raise(u, SCU_DMA_ILLEGAL);
    else d->end = t + cost;
    /* work RAM is on the CPUs' own bus: the SCU takes that bus from both,
     * and their next access outside the chip waits for the end (plans/23,
     * Mednafen halts them; Victory Goal writes line after line so) */
    if (!illegal && cbus)
        for (int i = 0; i < 2; i++)
            if (s->d.chip[i].st.bus_free < d->end) s->d.chip[i].st.bus_free = d->end;

    s->dev_time_on = prev_on;
    s->dev_time = prev_t;
    prof_to(pv);
}
