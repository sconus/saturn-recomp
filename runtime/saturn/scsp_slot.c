/* SCSP slots: pitch, waveform reading, loops, FM through the sound stack,
 * envelopes, LFOs, levels and the slot sends. See plans/09-scsp-68k.md. */
#include "scsp.h"

/* round(65536 x 2^(-k/128)) */
static const uint32_t pow2[128] = {
    65536, 65182, 64830, 64480, 64132, 63785, 63441, 63098,
    62757, 62419, 62081, 61746, 61413, 61081, 60751, 60423,
    60097, 59772, 59449, 59128, 58809, 58491, 58176, 57861,
    57549, 57238, 56929, 56622, 56316, 56012, 55709, 55408,
    55109, 54811, 54515, 54221, 53928, 53637, 53347, 53059,
    52773, 52488, 52204, 51922, 51642, 51363, 51085, 50810,
    50535, 50262, 49991, 49721, 49452, 49185, 48920, 48655,
    48393, 48131, 47871, 47613, 47356, 47100, 46846, 46593,
    46341, 46091, 45842, 45594, 45348, 45103, 44859, 44617,
    44376, 44137, 43898, 43661, 43425, 43191, 42958, 42726,
    42495, 42265, 42037, 41810, 41584, 41360, 41136, 40914,
    40693, 40473, 40255, 40037, 39821, 39606, 39392, 39180,
    38968, 38757, 38548, 38340, 38133, 37927, 37722, 37518,
    37316, 37114, 36914, 36715, 36516, 36319, 36123, 35928,
    35734, 35541, 35349, 35158, 34968, 34779, 34591, 34405,
    34219, 34034, 33850, 33667, 33486, 33305, 33125, 32946,
};

int32_t scsp_level(int32_t v, unsigned att)
{
    if (att >= 16u * 128u) return 0;
    return (int32_t)(((int64_t)v * pow2[att & 127u]) >> (16 + (att >> 7)));
}

/* ---- envelope ---- */

static const uint8_t eg_pattern[4][8] = {
    {1, 0, 1, 0, 1, 0, 1, 0}, {1, 0, 1, 0, 1, 0, 1, 1},
    {1, 0, 1, 1, 1, 0, 1, 1}, {1, 0, 1, 1, 1, 1, 1, 1},
};
/* rates 0x31-0x3C: attack shift and decay step, by (counter >> 1) & 3 */
static const uint8_t attack_n[12][4] = {
    {3, 4, 4, 4}, {3, 4, 3, 4}, {3, 3, 3, 4}, {3, 3, 3, 3},
    {2, 3, 3, 3}, {2, 3, 2, 3}, {2, 2, 2, 3}, {2, 2, 2, 2},
    {1, 2, 2, 2}, {1, 2, 1, 2}, {1, 1, 1, 2}, {1, 1, 1, 1},
};
static const uint8_t decay_inc[12][4] = {
    {2, 1, 1, 1}, {2, 1, 2, 1}, {2, 2, 2, 1}, {2, 2, 2, 2},
    {4, 2, 2, 2}, {4, 2, 4, 2}, {4, 4, 4, 2}, {4, 4, 4, 4},
    {8, 4, 4, 4}, {8, 4, 8, 4}, {8, 8, 8, 4}, {8, 8, 8, 8},
};

static int oct_of(const uint16_t *r) { return ((int)((r[8] >> 11) & 15u) ^ 8) - 8; }

static int eff_rate(const uint16_t *r, unsigned rate)
{
    unsigned krs = (r[5] >> 10) & 15u;
    int e = krs == 15u ? (int)(2 * rate) : 2 * ((int)krs + oct_of(r) + (int)rate) + (int)((r[8] >> 9) & 1u);
    return e < 0 ? 0 : e > 0x3C ? 0x3C : e;
}

/* does a step happen this sample; *idx: column for rates 0x31 and up */
static int eg_tick(int rate, uint32_t counter, unsigned *idx)
{
    *idx = (counter >> 1) & 3u;
    if (rate >= 0x30) return !(counter & 1u);
    unsigned u = 12u - (unsigned)(rate >> 2);
    if (counter & ((1u << u) - 1u)) return 0;
    return eg_pattern[rate & 3][(counter >> u) & 7u];
}

static void eg_decay(ScspSlot *sl, const uint16_t *r, unsigned rate_field, uint32_t counter)
{
    if (!rate_field) return;
    unsigned idx;
    int rate = eff_rate(r, rate_field);
    if (!eg_tick(rate, counter, &idx)) return;
    unsigned inc = rate <= 0x30 ? 1u : decay_inc[rate - 0x31][idx];
    unsigned eg = sl->eg + inc;
    if (eg > 0x3BFu) { sl->eg = 0x3FF; sl->eg_state = SCSP_EG_OFF; return; }
    sl->eg = (uint16_t)eg;
}

static void eg_run(ScspSlot *sl, const uint16_t *r, uint32_t counter)
{
    unsigned dl = (r[5] >> 5) & 31u;
    switch (sl->eg_state) {
    case SCSP_EG_ATTACK: {
        unsigned ar = r[4] & 31u, idx;
        if (ar) {
            int rate = eff_rate(r, ar);
            if (eg_tick(rate, counter, &idx)) {
                unsigned n = rate <= 0x30 ? 4u : attack_n[rate - 0x31][idx];
                int eg = (int)sl->eg - (int)(sl->eg >> n) - 1;
                sl->eg = (uint16_t)(eg < 0 ? 0 : eg);
            }
        }
        if (sl->eg == 0 && (!((r[5] >> 14) & 1u) || sl->looped)) sl->eg_state = SCSP_EG_DECAY1;
        break;
    }
    case SCSP_EG_DECAY1:
        eg_decay(sl, r, (r[4] >> 6) & 31u, counter);
        if (sl->eg_state == SCSP_EG_DECAY1 && (sl->eg >> 5) >= dl) sl->eg_state = SCSP_EG_DECAY2;
        break;
    case SCSP_EG_DECAY2:
        eg_decay(sl, r, (r[4] >> 11) & 31u, counter);
        break;
    case SCSP_EG_RELEASE:
        eg_decay(sl, r, r[5] & 31u, counter);
        break;
    default:
        break;
    }
}

void scsp_key(ScspState *s)
{
    for (int i = 0; i < 32; i++) {
        ScspSlot *sl = &s->slot[i];
        int kb = (s->reg[i * 16] >> 11) & 1;
        if (kb && (sl->eg_state == SCSP_EG_OFF || sl->eg_state == SCSP_EG_RELEASE)) {
            sl->phase = 0;
            sl->eg = 0x280;
            sl->eg_state = SCSP_EG_ATTACK;
            sl->backward = 0;
            sl->looped = 0;
        } else if (!kb && sl->eg_state != SCSP_EG_OFF) {
            sl->eg_state = SCSP_EG_RELEASE;
        }
    }
}

/* ---- LFO ---- */

static const uint32_t lfo_period[32] = {
    0x3FC00, 0x37C00, 0x2FC00, 0x27C00, 0x1FC00, 0x1BC00, 0x17C00, 0x13C00,
    0x0FC00, 0x0DC00, 0x0BC00, 0x09C00, 0x07C00, 0x06C00, 0x05C00, 0x04C00,
    0x03C00, 0x03400, 0x02C00, 0x02400, 0x01C00, 0x01800, 0x01400, 0x01000,
    0x00C00, 0x00A00, 0x00800, 0x00600, 0x00400, 0x00300, 0x00200, 0x00100,
};

/* amplitude shape, 0 (top) .. 255 */
static unsigned lfo_shape(unsigned ws, unsigned pos, uint32_t lfsr)
{
    switch (ws & 3u) {
    case 0: return pos;
    case 1: return pos < 128u ? 0u : 255u;
    case 2: return pos < 128u ? 2u * pos : 511u - 2u * pos;
    default: return lfsr & 0xFFu;
    }
}

/* ---- waveform ---- */

static int32_t wave(const ScspState *s, const uint8_t *ram, const uint16_t *r, int64_t i)
{
    unsigned ssctl = (r[0] >> 7) & 3u;
    int16_t v;
    if (ssctl == 1u) v = (int16_t)(uint16_t)s->lfsr;
    else if (ssctl) v = 0;
    else {
        uint32_t sa = ((uint32_t)(r[0] & 15u) << 16) | r[1];
        int pcm8 = (r[0] >> 4) & 1;
        uint32_t a = (uint32_t)((int64_t)sa + i * (pcm8 ? 1 : 2)) & 0xFFFFFu & SCSP_RAM_MASK;
        if (pcm8) v = (int16_t)(uint16_t)(ram[a] << 8);
        else { a &= ~1u; v = (int16_t)(uint16_t)(ram[a] << 8 | ram[a + 1]); }
    }
    uint16_t u = (uint16_t)v;
    if (r[0] & 0x200u) u ^= 0x7FFFu;
    if (r[0] & 0x400u) u ^= 0x8000u;
    return (int16_t)u;
}

static int64_t wrap_loop(int64_t i, int64_t lsa, int64_t len)
{
    int64_t m = (i - lsa) % len;
    return lsa + (m < 0 ? m + len : m);
}

/* move the position one sample on; may end the slot (loop off) */
static void advance(ScspSlot *sl, const uint16_t *r, int64_t step)
{
    const int64_t one = (int64_t)1 << 18;
    int64_t lsa = r[2], lea = r[3], len = lea - lsa;
    unsigned mode = (r[0] >> 5) & 3u;
    if (mode && len <= 0) { sl->phase = lsa * one; sl->looped = 1; return; }
    if (sl->backward) {
        sl->phase -= step;
        if (sl->phase < lsa * one) {
            if (mode == 3u) { sl->phase = 2 * lsa * one - sl->phase; sl->backward = 0; }
            else sl->phase += ((lsa * one - sl->phase + len * one - 1) / (len * one)) * len * one;
        }
        return;
    }
    sl->phase += step;
    if (sl->phase >= lsa * one) {
        sl->looped = 1;
        if (mode == 2u) {           /* reverse: from LSA on, play LEA down */
            int64_t over = sl->phase - lsa * one;
            sl->phase = lea * one - over % (len * one);
            sl->backward = 1;
            return;
        }
    }
    if (sl->phase < lea * one) return;
    switch (mode) {
    case 0:
        sl->eg = 0x3FF;
        sl->eg_state = SCSP_EG_OFF;
        break;
    case 1:
        sl->phase -= ((sl->phase - lea * one) / (len * one) + 1) * len * one;
        break;
    case 3: {
        int64_t over = (sl->phase - lea * one) % (len * one);
        sl->phase = lea * one - over;
        sl->backward = 1;
        break;
    }
    default: break;
    }
}

static int32_t clip20(int32_t v) { return v > 0x7FFFF ? 0x7FFFF : v < -0x80000 ? -0x80000 : v; }

static void stack_write(ScspState *s, uint32_t n, unsigned slot, int16_t v)
{
    s->sous[(32u * n + slot) & 63u] = v;
}

void scsp_slots(ScspState *s, const uint8_t *ram, int32_t *left, int32_t *right)
{
    uint32_t n = s->eg_counter;     /* the sample number */
    for (unsigned c = 0; c < 32; c++) {
        /* the stack words written up to this slot time */
        if (c < 5) {
            if (s->pend_wr[c]) stack_write(s, n - 1u, 27u + c, s->pend_out[c]);
        } else if (!((s->reg[(c - 5) * 16 + 6] >> 9) & 1u)) {
            stack_write(s, n, c - 5, s->slot[c - 5].out);
        }

        ScspSlot *sl = &s->slot[c];
        const uint16_t *r = &s->reg[c * 16];

        /* LFO */
        unsigned plfos = (r[9] >> 5) & 7u, alfos = r[9] & 7u;
        unsigned apos = lfo_shape((r[9] >> 3) & 3u, sl->lfo_pos, s->lfsr);
        int plfo = 127 - (int)lfo_shape((r[9] >> 8) & 3u, sl->lfo_pos, s->lfsr);
        if (r[9] & 0x8000u) { sl->lfo_pos = 0; sl->lfo_cnt = 0; }
        else if (++sl->lfo_cnt >= lfo_period[(r[9] >> 10) & 31u] >> 8) { sl->lfo_cnt = 0; sl->lfo_pos++; }

        if (sl->eg_state == SCSP_EG_OFF) { sl->out = 0; continue; }

        /* read position, FM */
        int64_t i = sl->phase >> 18;
        if (i >= r[2]) sl->looped = 1;
        unsigned mdl = (r[7] >> 12) & 15u;
        if (mdl >= 5u) {
            int32_t x = s->sous[(32u * n + c + ((r[7] >> 6) & 63u)) & 63u];
            int32_t y = s->sous[(32u * n + c + (r[7] & 63u)) & 63u];
            int32_t zd = (x + y) >> 1;
            int32_t d = (int32_t)(((int64_t)zd << mdl) >> 15) % 1024;
            i += sl->backward ? -d : d;
            int64_t lsa = r[2], len = (int64_t)r[3] - lsa;
            if (((r[0] >> 5) & 3u) && sl->looped && len > 0) i = wrap_loop(i, lsa, len);
        }
        int32_t s0 = wave(s, ram, r, i), s1 = wave(s, ram, r, i + 1);
        uint32_t frac = (uint32_t)(sl->phase & 0x3FFFF) >> 6;
        int32_t smp = s0 + (int32_t)(((int64_t)(s1 - s0) * frac) >> 12);

        /* pitch */
        int64_t step = (int64_t)(0x400u + (r[8] & 0x3FFu)) << (oct_of(r) + 8);
        if (plfos) step += (step * plfo) >> (16 - plfos);
        advance(sl, r, step);

        eg_run(sl, r, s->eg_counter);

        /* level */
        int32_t out;
        if ((r[6] >> 8) & 1u) out = smp;
        else {
            unsigned eg = (sl->eg_state == SCSP_EG_ATTACK && ((r[4] >> 5) & 1u)) ? 0u : sl->eg;
            unsigned alfo = alfos ? (apos << (alfos + 2)) >> 8 : 0u;
            out = scsp_level(smp, eg + (r[6] & 0xFFu) * 8u + alfo);
        }
        sl->out = (int16_t)out;

        /* sends */
        scsp_send(out, (r[11] >> 13) & 7u, (r[11] >> 8) & 31u, left, right);
        unsigned imxl = r[10] & 7u;
        if (imxl) {
            int32_t *m = &s->mixs[(r[10] >> 3) & 15u];
            *m = clip20(*m + (scsp_level(out, (7u - imxl) * 128u) << 4));
        }
    }
    for (unsigned k = 0; k < 5; k++) {
        s->pend_out[k] = s->slot[27 + k].out;
        s->pend_wr[k] = !((s->reg[(27 + k) * 16 + 6] >> 9) & 1u);
    }
}
