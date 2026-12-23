/* SCU registers, interrupt routing and timers. See scu.h and
 * plans/08-scu.md. */
#include "scu.h"
#include <string.h>

static const uint8_t level_tab[32] = {
    15, 14, 13, 12, 11, 10, 9, 8, 8, 6, 6, 5, 3, 2, 0, 0,
    7, 7, 7, 7, 4, 4, 4, 4, 1, 1, 1, 1, 1, 1, 1, 1,
};

/* DMA end interrupt of each level */
static const unsigned dma_end_bit[3] = { SCU_DMA0_END, SCU_DMA1_END, SCU_DMA2_END };

unsigned scu_source_level(unsigned bit) { return bit < 32 ? level_tab[bit] : 0; }

unsigned scu_source_vector(unsigned bit)
{
    if (bit < 14) return 0x40u + bit;
    if (bit >= 16 && bit < 32) return 0x50u + (bit - 16);
    return 0;
}

void scu_reset(ScuState *s)
{
    memset(s, 0, sizeof *s);
    s->ims = SCU_IMS_RESET;
    for (int l = 0; l < 3; l++) {
        s->dma[l].ad = 0x101u;
        s->dma[l].md = 7u;
        s->dma[l].end = SCU_NEVER;
    }
    s->aref = 0x10u;
    s->t1_at = SCU_NEVER;
    s->dsp.end = SCU_NEVER;
}

/* IMS bits 0-13 mask one source each, bit 15 masks all A-bus sources,
 * and so does AIACK = 0 */
static uint32_t mask_bits(const ScuState *s)
{
    int abus_off = (s->ims & 0x8000u) || !(s->aiack & 1u);
    return (s->ims & 0x3FFFu) | (abus_off ? 0xFFFF0000u : 0u) | 0xC000u;
}

int scu_unmasked(const ScuState *s, unsigned bit)
{
    return bit < 32 && !(mask_bits(s) & (1u << bit));
}

void scu_raise(ScuState *s, unsigned bit)
{
    if (bit >= 32 || bit == 14 || bit == 15) return;
    s->ist |= 1u << bit;
    s->acked &= ~(1u << bit);
}

int scu_output(const ScuState *s, unsigned *level, unsigned *vector)
{
    uint32_t p = s->ist & ~s->acked & ~mask_bits(s);
    int best = -1;
    unsigned bl = 0;
    for (unsigned b = 0; b < 32; b++)
        if ((p >> b) & 1u && level_tab[b] > bl) { bl = level_tab[b]; best = (int)b; }
    *level = bl;
    *vector = best < 0 ? 0 : scu_source_vector((unsigned)best);
    return best;
}

void scu_ack(ScuState *s)
{
    unsigned l, v;
    int b = scu_output(s, &l, &v);
    if (b < 0) return;
    s->acked |= 1u << b;
    if (b >= 16) s->aiack = 0;      /* the A-bus acknowledge cycle */
}

/* ---- registers ---- */

static uint32_t merge(uint32_t old, uint32_t v, uint32_t mask, uint32_t bits)
{
    return ((old & ~mask) | (v & mask)) & bits;
}

static uint32_t dsp_ppaf(const ScuDsp *d)
{
    return ((uint32_t)d->s << 22) | ((uint32_t)d->z << 21) | ((uint32_t)d->c << 20) |
           ((uint32_t)d->v << 19) | ((uint32_t)d->e << 18) | ((uint32_t)(d->ex && !d->paused) << 16) | d->pc |
           ((uint32_t)(d->steps < d->t0_until) << 23);
}

static void pda_next(ScuDsp *d) { d->pda = (uint8_t)((d->pda & 0xC0u) | ((d->pda + 1u) & 0x3Fu)); }

uint32_t scu_read(ScuState *s, uint32_t off, int side)
{
    off &= 0xFCu;
    if (off < 0x60u && (off & 0x1Fu) < 0x18u) {
        const ScuDmaLevel *d = &s->dma[off >> 5];
        switch (off & 0x1Fu) {
        case 0x00: return d->r;
        case 0x04: return d->w;
        case 0x08: return 0;                 /* write only */
        case 0x0C: return d->ad;
        case 0x10: return d->en & ~SCU_EN_QUEUED;
        default:   return d->md;
        }
    }
    switch (off) {
    case SCU_R_PPAF: {
        uint32_t v = dsp_ppaf(&s->dsp);
        if (side) { s->dsp.v = 0; s->dsp.e = 0; }
        return v;
    }
    case SCU_R_PPD: case SCU_R_PDA: return 0;    /* write only */
    case SCU_R_PDD: {
        ScuDsp *d = &s->dsp;
        if (d->ex && !d->paused) return 0xFFFFFFFFu;     /* its RAM is in use */
        uint32_t v = d->data[d->pda >> 6][d->pda & 0x3Fu];
        if (side) pda_next(d);
        return v;
    }
    case SCU_R_DSTA: {
        /* DMA status: D0MV/D1MV/D2MV while a level runs, D0BK/D1BK while
         * a higher level holds a lower one up (bits as Mednafen's scu.inc) */
        uint32_t v = 0;
        int on[3];
        for (int l = 0; l < 3; l++) {
            on[l] = s->dma[l].end != SCU_NEVER;
            if (on[l]) v |= 0x10u << (4 * l);
        }
        if (on[0] && (on[1] || on[2])) v |= 1u << 16;
        if (on[1] && on[2]) v |= 1u << 17;
        return v;
    }
    case SCU_R_T0C:   return s->t0c;
    case SCU_R_T1S:   return s->t1s;
    case SCU_R_T1MD:  return s->t1md;
    case SCU_R_IMS:   return s->ims;
    case SCU_R_IST:   return s->ist;
    case SCU_R_AIACK: return s->aiack;
    case SCU_R_ASR0:  return s->asr0;
    case SCU_R_ASR1:  return s->asr1;
    case SCU_R_AREF:  return s->aref;
    case SCU_R_RSEL:  return s->rsel;
    case SCU_R_VER:   return SCU_VERSION;
    default:        return s->regs[off >> 2];
    }
}

static unsigned dma_write(ScuState *s, uint32_t off, uint32_t v, uint32_t mask)
{
    unsigned l = off >> 5;
    ScuDmaLevel *d = &s->dma[l];
    /* a running transfer has its own copy of these: Victory Goal writes the
     * next line's addresses and GO while the last line is still going */
    switch (off & 0x1Fu) {
    case 0x00: d->r = merge(d->r, v, mask, 0x07FFFFFFu); break;
    case 0x04: d->w = merge(d->w, v, mask, 0x07FFFFFFu); break;
    case 0x08: d->c = merge(d->c, v, mask, l == 0 ? 0xFFFFFu : 0xFFFu); break;
    case 0x0C: d->ad = merge(d->ad, v, mask, 0x107u); break;
    case 0x10:
        d->en = merge(d->en, v, mask, 0x100u) | (d->en & SCU_EN_QUEUED);
        if ((v & mask & 1u) && (d->en & 0x100u) && (d->md & 7u) == SCU_F_GO) return SCU_ACT_DMA(l);
        break;
    default:   d->md = merge(d->md, v, mask, 0x01010107u); break;
    }
    return 0;
}

static unsigned ppaf_write(ScuState *s, uint32_t v, uint32_t mask)
{
    ScuDsp *d = &s->dsp;
    unsigned act = 0;
    v &= mask;
    if (v & 0x2000000u) { d->paused = 1; d->end = SCU_NEVER; }                  /* EP */
    else if (v & 0x4000000u) { d->paused = 0; if (d->ex) act |= SCU_ACT_DSP_START; } /* PR */
    else if (mask & 0x10000u) {
        if (v & 0x10000u) { if (!d->ex) act |= SCU_ACT_DSP_START; }
        else if (d->ex) { d->ex = 0; d->end = SCU_NEVER; }   /* forced stop */
    }
    if ((v & 0x20000u) && !d->ex && !d->paused && !act) act |= SCU_ACT_DSP_STEP; /* ES */
    if (v & 0x8000u) {                                           /* LE: the fetched instruction is dropped */
        d->pc = (uint8_t)v;
        d->next = 0;
        d->looped = 0;
        d->pdma_n = 0;
    }
    return act;
}

unsigned scu_write(ScuState *s, uint32_t off, uint32_t v, uint32_t mask)
{
    off &= 0xFCu;
    if (off < 0x60u && (off & 0x1Fu) < 0x18u) return dma_write(s, off, v, mask);
    ScuDsp *d = &s->dsp;
    switch (off) {
    case SCU_R_PPAF: return ppaf_write(s, v, mask);
    case SCU_R_PPD:
        if (!d->ex) { d->prog[d->pc] = merge(d->prog[d->pc], v, mask, 0xFFFFFFFFu); d->pc++; }
        break;
    case SCU_R_PDA:
        if (mask & 0xFFu) d->pda = (uint8_t)v;
        break;
    case SCU_R_PDD:
        if (!d->ex) {
            uint32_t *w = &d->data[d->pda >> 6][d->pda & 0x3Fu];
            *w = merge(*w, v, mask, 0xFFFFFFFFu);
            pda_next(d);
        }
        break;
    case SCU_R_T0C:  s->t0c = merge(s->t0c, v, mask, 0x3FFu); break;
    case SCU_R_T1S:  s->t1s = merge(s->t1s, v, mask, 0x1FFu); break;
    case SCU_R_T1MD:
        s->t1md = merge(s->t1md, v, mask, 0x101u);
        if (!(s->t1md & 1u)) s->t1_at = SCU_NEVER;
        break;
    case SCU_R_IMS:
        s->ims = merge(s->ims, v, mask, SCU_IMS_RESET);
        break;
    case SCU_R_IST:
        /* writing 0 clears a status bit, writing 1 leaves it */
        s->ist &= v | ~mask;
        s->acked &= s->ist;
        break;
    case SCU_R_AIACK: s->aiack = merge(s->aiack, v, mask, 1u); break;
    case SCU_R_ASR0:  s->asr0 = merge(s->asr0, v, mask, 0x7FFD7FFDu); break;
    case SCU_R_ASR1:  s->asr1 = merge(s->asr1, v, mask, 0x700D7FFDu); break;
    case SCU_R_AREF:  s->aref = merge(s->aref, v, mask, 0x1Fu); break;
    case SCU_R_RSEL:  s->rsel = merge(s->rsel, v, mask, 1u); break;
    case SCU_R_VER:   break;
    case SCU_R_DSTA:  break;               /* read only */
    default:
        s->regs[off >> 2] = (s->regs[off >> 2] & ~mask) | (v & mask);
        break;
    }
    return 0;
}

/* ---- timers ---- */

int scu_timer_vblank_out(ScuState *s)
{
    s->t0count = 0;
    return (s->t1md & 1u) && s->t0c == 0;
}

int scu_timer_hblank_in(ScuState *s, uint64_t t)
{
    s->t0count = (s->t0count + 1u) & 0x3FFu;
    int match = s->t0count == s->t0c;
    if ((s->t1md & 1u) && s->t1_at == SCU_NEVER && (!(s->t1md & 0x100u) || match))
        s->t1_at = t + (uint64_t)(s->t1s ? s->t1s : 512u) * SCU_T1_CYCLES;
    return match && (s->t1md & 1u);
}

/* ---- events ---- */

uint64_t scu_next(const ScuState *s)
{
    uint64_t t = s->t1_at;
    for (int l = 0; l < 3; l++) if (s->dma[l].end < t) t = s->dma[l].end;
    if (s->dsp.end < t) t = s->dsp.end;
    return t;
}

unsigned scu_event(ScuState *s)
{
    uint64_t t = scu_next(s);
    if (t == SCU_NEVER) return 0;
    if (s->t1_at == t) {
        s->t1_at = SCU_NEVER;
        scu_raise(s, SCU_TIMER1);
        return SCU_EV_TIMER1;
    }
    for (int l = 0; l < 3; l++)
        if (s->dma[l].end == t) {
            s->dma[l].end = SCU_NEVER;
            scu_raise(s, dma_end_bit[l]);
            if (!(s->dma[l].en & SCU_EN_QUEUED)) return 0;
            s->dma[l].en &= ~SCU_EN_QUEUED;
            return SCU_EV_DMA(l);
        }
    s->dsp.end = SCU_NEVER;
    return SCU_EV_DSP;
}

int scu_dma_waits(const ScuState *s, unsigned l, unsigned f)
{
    const ScuDmaLevel *d = &s->dma[l];
    return (d->en & 0x100u) && (d->md & 7u) == f;
}

static int rel(const ScuState *s, unsigned bit, unsigned min_level)
{
    return scu_unmasked(s, bit) && level_tab[bit] >= min_level;
}

/* an enabled level whose end interrupt matters */
static int dma_rel(const ScuState *s, unsigned l, unsigned min_level)
{
    return (s->dma[l].en & 0x100u) && rel(s, dma_end_bit[l], min_level);
}

uint64_t scu_next_relevant(const ScuState *s, unsigned min_level)
{
    if (min_level == 0) return scu_next(s);
    uint64_t t = SCU_NEVER;
    int t1 = rel(s, SCU_TIMER1, min_level);
    for (unsigned l = 0; l < 3; l++) {
        if ((s->dma[l].md & 7u) == SCU_F_TIMER1 && dma_rel(s, l, min_level)) t1 = 1;
        if (s->dma[l].end < t && ((s->dma[l].en & SCU_EN_QUEUED) || rel(s, dma_end_bit[l], min_level))) t = s->dma[l].end;
    }
    if (t1 && s->t1_at < t) t = s->t1_at;
    if (s->dsp.end < t && rel(s, SCU_DSP_END, min_level)) t = s->dsp.end;
    return t;
}

int scu_needs_blank(const ScuState *s, unsigned min_level)
{
    if ((s->t1md & 1u) && (rel(s, SCU_TIMER0, min_level) || rel(s, SCU_TIMER1, min_level))) return 1;
    for (unsigned l = 0; l < 3; l++)
        if ((s->dma[l].md & 7u) <= SCU_F_TIMER1 && dma_rel(s, l, min_level)) return 1;
    return 0;
}

int scu_needs_sprite_end(const ScuState *s, unsigned min_level)
{
    for (unsigned l = 0; l < 3; l++)
        if ((s->dma[l].md & 7u) == SCU_F_SPRITE && dma_rel(s, l, min_level)) return 1;
    return 0;
}

int scu_needs_sound(const ScuState *s, unsigned min_level)
{
    for (unsigned l = 0; l < 3; l++)
        if ((s->dma[l].md & 7u) == SCU_F_SOUND && dma_rel(s, l, min_level)) return 1;
    return 0;
}
