/* The SCSP effect DSP: 128 steps every sample. See plans/09-scsp-68k.md
 * (instruction fields, the shifter, the ring buffer, the memory pipeline). */
#include "scsp.h"

static int32_t sx(int32_t v, int bits) { return (int32_t)((uint32_t)v << (32 - bits)) >> (32 - bits); }

/* 16-bit float: sign (15), exponent (14-11) = how many bits below the sign
 * repeat it (at most 12), mantissa (10-0) = the 11 bits after the first
 * bit that differs (that bit is not stored; with exponent 12, bits 10-0). */
uint16_t scsp_int_to_float(int32_t v)
{
    v = sx(v, 24);
    unsigned sign = ((uint32_t)v >> 23) & 1u, e = 0;
    while (e < 12u && (((uint32_t)v >> (22 - e)) & 1u) == sign) e++;
    unsigned mant = e < 12u ? ((uint32_t)v >> (11 - e)) & 0x7FFu : (uint32_t)v & 0x7FFu;
    return (uint16_t)(sign << 15 | e << 11 | mant);
}

int32_t scsp_float_to_int(uint16_t f)
{
    unsigned sign = f >> 15, e = (f >> 11) & 15u, mant = f & 0x7FFu;
    if (e >= 12u) return sx((int32_t)(sign ? 0xFFFFF800u | mant : mant), 24);
    uint32_t u = (sign << 23) | ((sign ^ 1u) << 22) | (mant << 11);
    int32_t v = sx((int32_t)u, 24);            /* bits 23, 22, mantissa */
    return v >> e;                              /* the sign comes back down */
}

static int32_t sat24(int32_t v) { return v > 0x7FFFFF ? 0x7FFFFF : v < -0x800000 ? -0x800000 : v; }

static const uint32_t ring_mask[4] = { 0x1FFF, 0x3FFF, 0x7FFF, 0xFFFF };

void scsp_dsp(ScspState *s, uint8_t *ram)
{
    unsigned rbl = (s->reg[0x402 >> 1] >> 7) & 3u, rbp = s->reg[0x402 >> 1] & 0x7Fu;
    int32_t shifted = 0;

    for (unsigned step = 0; step < 128; step++) {
        const uint16_t *w = &s->mpro[step * 4];
        unsigned tra = (w[0] >> 8) & 0x7Fu, twt = (w[0] >> 7) & 1u, twa = w[0] & 0x7Fu;
        unsigned xsel = (w[1] >> 15) & 1u, ysel = (w[1] >> 13) & 3u, ira = (w[1] >> 6) & 63u;
        unsigned iwt = (w[1] >> 5) & 1u, iwa = w[1] & 31u;
        unsigned table = (w[2] >> 15) & 1u, mwt = (w[2] >> 14) & 1u, mrd = (w[2] >> 13) & 1u;
        unsigned ewt = (w[2] >> 12) & 1u, ewa = (w[2] >> 8) & 15u, adrl = (w[2] >> 7) & 1u;
        unsigned frcl = (w[2] >> 6) & 1u, shft = (w[2] >> 4) & 3u, yrl = (w[2] >> 3) & 1u;
        unsigned negb = (w[2] >> 2) & 1u, zero = (w[2] >> 1) & 1u, bsel = w[2] & 1u;
        unsigned nofl = (w[3] >> 15) & 1u, cra = (w[3] >> 9) & 63u, masa = (w[3] >> 2) & 31u;
        unsigned adreb = (w[3] >> 1) & 1u, nxadr = w[3] & 1u;

        /* the memory read pipeline: a read two steps ago reaches the latch */
        if (s->mrd_valid[1]) { s->mem_latch = s->mrd_val[1]; s->mem_latch_nofl = s->mrd_nofl[1]; }
        s->mrd_val[1] = s->mrd_val[0]; s->mrd_nofl[1] = s->mrd_nofl[0]; s->mrd_valid[1] = s->mrd_valid[0];
        s->mrd_valid[0] = 0;

        /* inputs */
        int32_t inputs;
        if (ira < 32u) inputs = s->mems[ira];
        else if (ira < 48u) inputs = s->mixs[ira - 32u] * 16;
        else if (ira < 50u) inputs = s->exts[ira - 48u] * 256;
        else inputs = 0;
        inputs = sx(inputs, 24);

        if (iwt)
            s->mems[iwa] = s->mem_latch_nofl ? sx((int32_t)s->mem_latch << 8, 24)
                                             : scsp_float_to_int(s->mem_latch);

        int32_t temp = s->temp[(tra + s->mdec_ct) & 127u];
        int32_t b = 0;
        if (!zero) {
            b = bsel ? s->acc : temp;
            if (negb) b = -b;
        }
        int32_t x = xsel ? inputs : temp;
        int32_t y;
        switch (ysel) {
        case 0: y = sx(s->frc, 13); break;
        case 1: y = sx(s->coef[cra] >> 3, 13); break;
        case 2: y = sx(s->yreg >> 11, 13); break;
        default: y = (s->yreg >> 4) & 0xFFF; break;
        }
        if (yrl) s->yreg = inputs;

        /* the shifter works on the result of the step before */
        switch (shft) {
        case 0: shifted = sat24(s->acc); break;
        case 1: shifted = sat24(s->acc * 2); break;
        case 2: shifted = sx(s->acc * 2, 24); break;
        default: shifted = sx(s->acc, 24); break;
        }

        s->acc = sx((int32_t)(((int64_t)x * y) >> 12) + b, 26);

        if (twt) s->temp[(twa + s->mdec_ct) & 127u] = shifted;
        if (frcl) s->frc = (uint16_t)(shft == 3u ? shifted & 0xFFF : (shifted >> 11) & 0x1FFF);

        if (mrd || mwt) {
            uint32_t a = s->madrs[masa];
            if (!table) a += s->mdec_ct;
            if (adreb) a += s->adrs & 0xFFFu;
            if (nxadr) a++;
            a &= table ? 0xFFFFu : ring_mask[rbl];
            uint32_t byte = (a * 2u + rbp * 8192u) & SCSP_RAM_MASK;
            if (mrd) {
                s->mrd_val[0] = (uint16_t)(ram[byte] << 8 | ram[byte + 1]);
                s->mrd_nofl[0] = (uint8_t)nofl;
                s->mrd_valid[0] = 1;
            }
            if (mwt) {
                uint16_t v = nofl ? (uint16_t)(shifted >> 8) : scsp_int_to_float(shifted);
                ram[byte] = (uint8_t)(v >> 8);
                ram[byte + 1] = (uint8_t)v;
            }
        }

        if (adrl) s->adrs = (uint16_t)((shft == 3u ? (shifted >> 12) : (inputs >> 16)) & 0xFFF);
        if (ewt) s->efreg[ewa] = (int16_t)(shifted >> 8);
    }
    s->mdec_ct--;
}
