/* SCSP registers, interrupts, timers, DMA, the mixer and the order of one
 * sample. See scsp.h and plans/09-scsp-68k.md. */
#include "scsp.h"
#include "../util/prof.h"
#include <string.h>

static int32_t sext(int32_t v, int bits) { return (int32_t)((uint32_t)v << (32 - bits)) >> (32 - bits); }

void scsp_reset(ScspState *s)
{
    memset(s, 0, sizeof *s);
    for (int i = 0; i < 32; i++) {
        s->slot[i].eg = 0x3FF;
        s->slot[i].eg_state = SCSP_EG_OFF;
    }
    s->lfsr = 1;
    m68k_hold(&s->cpu);
}

/* ---- interrupts ---- */

unsigned scsp_cpu_level(const ScspState *s)
{
    unsigned pend = s->scipd & s->scieb & 0x7FFu, level = 0;
    for (unsigned b = 0; b < 11; b++) {
        if (!(pend & (1u << b))) continue;
        unsigned k = b < 7 ? b : 7;
        unsigned l = ((s->scilv[0] >> k) & 1u) | (((s->scilv[1] >> k) & 1u) << 1) | (((s->scilv[2] >> k) & 1u) << 2);
        if (l > level) level = l;
    }
    return level;
}

static void cpu_irq(ScspState *s) { m68k_set_ipl(&s->cpu, scsp_cpu_level(s)); }

/* the main interrupt output: returns 1 on a 0 -> 1 change */
static int main_irq(ScspState *s)
{
    uint8_t on = (s->mcipd & s->mcieb & 0x7FFu) != 0;
    int edge = on && !s->main_out;
    s->main_out = on;
    return edge;
}

static void cause(ScspState *s, unsigned bit)
{
    s->scipd |= (uint16_t)(1u << bit);
    s->mcipd |= (uint16_t)(1u << bit);
}

/* ---- registers ---- */

/* readable bits of the 12 slot words (write-only KYONEX reads 0) */
static const uint16_t slot_mask[12] = {
    0x0FFF, 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x7FFF, 0x03FF, 0xFFFF, 0x7BFF, 0xFFFF, 0x007F, 0xFFFF
};

/* 24-bit (TEMP, MEMS) and 20-bit (MIXS) values as two words */
static uint16_t split_read(int32_t v, int low_bits, int word)
{
    return word ? (uint16_t)((uint32_t)v >> low_bits) : (uint16_t)((uint32_t)v & ((1u << low_bits) - 1u));
}

static int32_t split_write(int32_t v, int low_bits, int bits, int word, uint16_t w)
{
    uint32_t lo_mask = (1u << low_bits) - 1u;
    uint32_t u = (uint32_t)v;
    if (word) u = (u & lo_mask) | ((uint32_t)w << low_bits);
    else u = (u & ~lo_mask) | (w & lo_mask);
    return sext((int32_t)u, bits);
}

uint16_t scsp_read(ScspState *s, uint32_t a)
{
    a &= 0xFFEu;
    if (a < 0x400u) {
        unsigned off = (a & 0x1Fu) >> 1;
        return off < 12 ? (uint16_t)(s->reg[a >> 1] & slot_mask[off]) : 0;
    }
    switch (a) {
    case 0x404: return 0x0900;                    /* MOEMP, MIEMP: nothing connected */
    case 0x408: {
        unsigned slot = (s->reg[0x408 >> 1] >> 11) & 31u;
        int64_t pos = s->slot[slot].phase >> 18;
        return (uint16_t)((((uint64_t)pos >> 12) & 15u) << 7);
    }
    case 0x416: return (uint16_t)((s->reg[0x416 >> 1] & 0x6000u) | (s->dma_busy ? 0x1000u : 0));
    case 0x41E: return s->scieb;
    case 0x420: return s->scipd;
    case 0x424: case 0x426: case 0x428: return s->scilv[(a - 0x424) >> 1];
    case 0x42A: return s->mcieb;
    case 0x42C: return s->mcipd;
    default: break;
    }
    if (a >= 0x600 && a < 0x680) return (uint16_t)s->sous[(a - 0x600) >> 1];
    if (a >= 0x700 && a < 0x780) return s->coef[(a - 0x700) >> 1];
    if (a >= 0x780 && a < 0x7C0) return s->madrs[(a - 0x780) >> 1];
    if (a >= 0x800 && a < 0xC00) return s->mpro[(a - 0x800) >> 1];
    if (a >= 0xC00 && a < 0xE00) return split_read(s->temp[(a - 0xC00) >> 2], 8, (a >> 1) & 1);
    if (a >= 0xE00 && a < 0xE80) return split_read(s->mems[(a - 0xE00) >> 2], 8, (a >> 1) & 1);
    if (a >= 0xE80 && a < 0xEC0) return split_read(s->mixs[(a - 0xE80) >> 2], 4, (a >> 1) & 1);
    if (a >= 0xEC0 && a < 0xEE0) return (uint16_t)s->efreg[(a - 0xEC0) >> 1];
    if (a >= 0xEE0 && a < 0xEE4) return (uint16_t)s->exts[(a - 0xEE0) >> 1];
    return 0;                                     /* write-only and unused */
}

static uint16_t ram16(const uint8_t *ram, uint32_t a)
{
    a &= SCSP_RAM_MASK & ~1u;
    return (uint16_t)(ram[a] << 8 | ram[a + 1]);
}

/* DEXE: the whole transfer at once; it ends at the next sample */
static void dma(ScspState *s, uint8_t *ram)
{
    uint32_t mem = ((uint32_t)(s->reg[0x414 >> 1] >> 12) << 16) | (s->reg[0x412 >> 1] & 0xFFFEu);
    uint32_t rga = s->reg[0x414 >> 1] & 0x0FFEu;
    uint32_t len = s->reg[0x416 >> 1] & 0x0FFEu;     /* bytes */
    int gate = (s->reg[0x416 >> 1] >> 14) & 1, to_ram = (s->reg[0x416 >> 1] >> 13) & 1;
    s->dma_busy = 1;
    for (uint32_t k = 0; k < len; k += 2) {
        uint32_t ma = (mem + k) & SCSP_RAM_MASK, ra = (rga + k) & 0xFFEu;
        if (to_ram) {
            uint16_t v = gate ? 0 : scsp_read(s, ra);
            ram[ma] = (uint8_t)(v >> 8);
            ram[ma + 1] = (uint8_t)v;
        } else {
            scsp_write(s, ram, ra, gate ? 0 : ram16(ram, ma), 0xFFFF, 0);
        }
    }
}

int scsp_write(ScspState *s, uint8_t *ram, uint32_t a, uint16_t v, uint16_t mask, int from_main)
{
    a &= 0xFFEu;
    uint16_t m = v & mask;
    if (a < 0x400u) {
        unsigned off = (a & 0x1Fu) >> 1;
        if (off >= 12) return 0;
        uint16_t *r = &s->reg[a >> 1];
        *r = (uint16_t)((*r & ~mask) | m);
        if (off == 0) {
            int kx = (*r >> 12) & 1;
            *r &= 0xEFFFu;                        /* KYONEX is not kept */
            if (kx) scsp_key(s);
        }
        return 0;
    }
    if (a < 0x418u) {
        uint16_t *r = &s->reg[a >> 1];
        *r = (uint16_t)((*r & ~mask) | m);
        if (a == 0x416 && (m & 0x1000u) && !s->dma_busy) dma(s, ram);
        return 0;
    }
    int irq = 0;
    switch (a) {
    case 0x418: case 0x41A: case 0x41C: {
        unsigned i = (a - 0x418) >> 1;
        if (mask & 0x00FFu) { s->timer[i] = (uint8_t)v; s->timer_pre[i] = 0; }
        if (mask & 0xFF00u) s->timer_ctl[i] = (uint8_t)((v >> 8) & 7u);
        return 0;
    }
    case 0x41E: s->scieb = (uint16_t)(((s->scieb & ~mask) | m) & 0x7FFu); irq = 1; break;
    case 0x420: s->scipd |= m & 0x20u; irq = 1; break;
    case 0x422: s->scipd &= (uint16_t)~(m & 0x7FFu); irq = 1; break;
    case 0x424: case 0x426: case 0x428: {
        uint8_t *l = &s->scilv[(a - 0x424) >> 1];
        *l = (uint8_t)((*l & ~mask) | m);
        irq = 1;
        break;
    }
    case 0x42A: s->mcieb = (uint16_t)(((s->mcieb & ~mask) | m) & 0x7FFu); break;
    case 0x42C: s->mcipd |= m & 0x20u; break;
    case 0x42E: s->mcipd &= (uint16_t)~(m & 0x7FFu); break;
    default:
        if (a >= 0x600 && a < 0x680) {
            int16_t *w = &s->sous[(a - 0x600) >> 1];
            *w = (int16_t)(((uint16_t)*w & ~mask) | m);
        } else if (a >= 0x700 && a < 0x780) {
            uint16_t *w = &s->coef[(a - 0x700) >> 1];
            *w = (uint16_t)(((*w & ~mask) | m) & 0xFFF8u);
        } else if (a >= 0x780 && a < 0x7C0) {
            uint16_t *w = &s->madrs[(a - 0x780) >> 1];
            *w = (uint16_t)((*w & ~mask) | m);
        } else if (a >= 0x800 && a < 0xC00) {
            uint16_t *w = &s->mpro[(a - 0x800) >> 1];
            *w = (uint16_t)((*w & ~mask) | m);
        } else if (a >= 0xC00 && a < 0xEC0) {
            int32_t *p;
            int low, bits;
            if (a < 0xE00) { p = &s->temp[(a - 0xC00) >> 2]; low = 8; bits = 24; }
            else if (a < 0xE80) { p = &s->mems[(a - 0xE00) >> 2]; low = 8; bits = 24; }
            else { p = &s->mixs[(a - 0xE80) >> 2]; low = 4; bits = 20; }
            int word = (a >> 1) & 1;
            uint16_t cur = split_read(*p, low, word);
            *p = split_write(*p, low, bits, word, (uint16_t)((cur & ~mask) | m));
        } else if (a >= 0xEC0 && a < 0xEE0) {
            int16_t *w = &s->efreg[(a - 0xEC0) >> 1];
            *w = (int16_t)(((uint16_t)*w & ~mask) | m);
        } else if (a >= 0xEE0 && a < 0xEE4) {
            int16_t *w = &s->exts[(a - 0xEE0) >> 1];
            *w = (int16_t)(((uint16_t)*w & ~mask) | m);
        }
        return 0;
    }
    if (irq) cpu_irq(s);
    return from_main ? main_irq(s) : 0;
}

/* ---- one sample ---- */

/* send level (DISDL, EFSDL: 0 off, 7 = 0 dB, 6 dB a step) and pan
 * (bit 4: which side is lowered; 3 dB a step; 0xF: that side off) */
void scsp_send(int32_t v, unsigned sdl, unsigned pan, int32_t *l, int32_t *r)
{
    if (!sdl || !v) return;
    unsigned base = (7u - sdl) * 128u, p = pan & 15u;
    unsigned side = p == 15u ? 0x10000u : p * 64u;      /* 0x10000: off */
    unsigned al = base + ((pan & 0x10u) ? 0 : side), ar = base + ((pan & 0x10u) ? side : 0);
    if (al < 0x10000u) *l += scsp_level(v, al);
    if (ar < 0x10000u) *r += scsp_level(v, ar);
}

static int16_t clip16(int32_t v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }

int scsp_sample(ScspState *s, uint8_t *ram, int16_t out[2])
{
    if (s->dma_busy) { s->dma_busy = 0; cause(s, SCSP_INT_DMA); }

    int32_t l = 0, r = 0;
    memset(s->mixs, 0, sizeof s->mixs);
    int pv = prof_to(PROF_SLOTS);
    scsp_slots(s, ram, &l, &r);
    prof_to(PROF_SDSP);
    scsp_dsp(s, ram);
    prof_to(pv);

    for (int n = 0; n < 18; n++) {
        uint16_t w = s->reg[(n * 0x20 + 0x16) >> 1];
        int32_t v = n < 16 ? s->efreg[n] : s->exts[n - 16];
        scsp_send(v, (w >> 5) & 7u, w & 31u, &l, &r);
    }
    unsigned mvol = s->reg[0x400 >> 1] & 15u;
    if (!mvol) l = r = 0;
    else { l = scsp_level(l, (15u - mvol) * 64u); r = scsp_level(r, (15u - mvol) * 64u); }
    out[0] = clip16(l);
    out[1] = clip16(r);
    s->last_l = out[0];
    s->last_r = out[1];

    for (unsigned i = 0; i < 3; i++) {
        if (++s->timer_pre[i] < (1u << s->timer_ctl[i])) continue;
        s->timer_pre[i] = 0;
        if (++s->timer[i] == 0xFF) cause(s, SCSP_INT_TIMER_A + i);
    }
    cause(s, SCSP_INT_MIDI_OUT);                  /* output always empty */
    cause(s, SCSP_INT_SAMPLE);

    s->eg_counter++;
    /* noise: 32-bit Galois LFSR, x^32 + x^22 + x^2 + x + 1 */
    s->lfsr = (s->lfsr >> 1) ^ ((s->lfsr & 1u) ? 0x80200003u : 0u);

    cpu_irq(s);
    return main_irq(s);
}
