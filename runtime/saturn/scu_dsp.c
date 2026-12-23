/* SCU DSP interpreter. See plans/08-scu.md, "DSP", and chapter 4 of the
 * SCU User's Manual.
 *
 * A program runs along with the machine (plans/20), 2 CPU cycles per
 * instruction, SCU_DSP_SLICE instructions behind at most: it is brought
 * up to date when a CPU touches its ports, when it ends, and after every
 * slice. Its DMA moves data the moment the instruction runs. The DSP
 * fetches one instruction ahead: PC is one past the instruction that
 * waits in `next`, and a program starts with one empty step.
 */
#include "saturn.h"
#include "../util/prof.h"

#define M48 0xFFFFFFFFFFFFull

static uint64_t sx32to48(uint32_t v) { return (uint64_t)(int64_t)(int32_t)v & M48; }
static uint32_t sx(uint32_t v, unsigned bits) { uint32_t m = 1u << (bits - 1); v &= (m << 1) - 1u; return (v ^ m) - m; }

static int t0(const ScuDsp *d) { return d->steps < d->t0_until; }

/* status field (6 bits: bit 5 = the value wanted, bits 3-0 = Z S C T0) */
static int cond_ok(const ScuDsp *d, unsigned c)
{
    unsigned f = 0;
    if (c & 1u) f |= d->z;
    if (c & 2u) f |= d->s;
    if (c & 4u) f |= d->c;
    if (c & 8u) f |= (unsigned)t0(d);
    return (f != 0) == ((c >> 5) & 1u);
}

/* ---- the DMA instruction (4.3, 4.5) ---- */

static uint32_t dma_count(ScuDsp *d, uint32_t ins)
{
    if (!(ins & 0x2000u)) return ins & 0xFFu ? ins & 0xFFu : 256u;
    unsigned x = ins & 3u;
    uint32_t v = d->data[x][d->ct[x]] & 0xFFu;
    if (ins & 4u) d->ct[x] = (uint8_t)((d->ct[x] + 1u) & 0x3Fu);
    return v ? v : 256u;
}

/* How far the address moves (plans/20: YabauseUT's results from a real
 * machine, and Mednafen's scu.inc). Writes: 2^code bytes (code 0: none)
 * after each longword, on the B-bus after each 16-bit half. Reads: 4
 * if bit 1 of the code is set, else 0; the B-bus reads on by 4 in any
 * case, but RA0 does not show it. RA0/WA0 end one longword past the last
 * one moved.
 * m = NULL: only the counters and the time move (looking ahead). */
static void dsp_dma(Saturn *m, ScuDsp *d, uint32_t ins)
{
    unsigned code = (ins >> 15) & 7u, ram = (ins >> 8) & 7u;
    int hold = (ins >> 14) & 1u, out = (ins >> 12) & 1u;
    /* a DMA waits for the one before it */
    if (d->steps < d->t0_until) d->steps = d->t0_until;
    uint32_t n = dma_count(d, ins);
    uint32_t a = ((out ? d->wa0 : d->ra0) << 2) & SAT_ADDR_MASK;
    int bus = scu_bus_of(a);
    d->t0_until = d->steps;
    if (bus == SCU_BUS_NONE) return;             /* nothing there: nothing moves */
    uint32_t add = out ? (1u << code) & ~1u : (code & 2u) ? 4u : 0u;
    int sound = a >= 0x05A00000u && a < 0x05C00000u;
    d->t0_until += (uint64_t)n * (sound ? SCU_DMA_SOUND_WORD_CYCLES : 1u);
    if (!out) d->pdma_n = 0;
    uint32_t last = out ? a : a + add * (n - 1u);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t v = 0xFFFFFFFFu;
        if (!out) {
            if (m) v = m->bus.rd32(m, a & ~3u);
            a += bus == SCU_BUS_B ? 4u : add;
            if (ram < 4) { if (m) d->data[ram][d->ct[ram]] = v; }
            else if (ram == 4) d->pdma[d->pdma_n++ & 0xFFu] = v;
        } else {
            if (ram < 4) v = d->data[ram][d->ct[ram]];
            last = a;
            if (bus == SCU_BUS_B) {
                if (m) m->bus.wr16(m, a, (uint16_t)(v >> 16));
                a += add;
                if (m) m->bus.wr16(m, a, (uint16_t)v);
            } else if (m) {
                m->bus.wr32(m, a & ~3u, v);
            }
            a += add;
        }
        if (ram < 4) d->ct[ram] = (uint8_t)((d->ct[ram] + 1u) & 0x3Fu);
    }
    if (!hold) {
        uint32_t next = ((last + 4u) & SAT_ADDR_MASK) >> 2;
        if (out) d->wa0 = next;
        else d->ra0 = next;
    }
}

/* A DMA to program RAM is stored, from PC on, when the program changes
 * PC (MVI) or uses RA0/WA0 again, or ends; it goes on at TOP. */
static void pdma_store(ScuDsp *d)
{
    if (d->steps < d->t0_until) d->steps = d->t0_until;
    for (uint32_t i = 0; i < d->pdma_n; i++) d->prog[d->pc++] = d->pdma[i & 0xFFu];
    d->pdma_n = 0;
    d->pc = d->top;
    d->next = 0;
    d->looped = 0;
}

/* ---- operation instructions ---- */

/* a write to LOP by the instruction LPS repeats counts the last time only */
static void set_lop(ScuDsp *d, uint32_t v, int looped)
{
    if (!looped || d->lop == 0xFFFu) d->lop = (uint16_t)(v & 0xFFFu);
}

typedef struct {
    uint8_t inc[4];          /* CTx to move on after this instruction */
    uint8_t rd[4];           /* RAM x is read: a write to it is lost */
    int     ctset[4];        /* a D1 write to CTx, or -1 */
} Moves;

static uint32_t src_read(const ScuDsp *d, unsigned code, Moves *mv)
{
    unsigned x = code & 3u;
    mv->rd[x] = 1;
    if (code & 4u) mv->inc[x] = 1;
    return d->data[x][d->ct[x]];
}

static void operation(ScuDsp *d, uint32_t ins, int looped)
{
    Moves mv = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, { -1, -1, -1, -1 } };
    uint64_t A = d->a, P = d->p;
    uint32_t acl = (uint32_t)A, pl = (uint32_t)P;
    uint64_t hi = A & 0xFFFF00000000ull;

    /* ALU: the result goes to A only through MOV ALU,A (or ALL/ALH) */
    uint64_t alu = A;
    uint32_t r;
    int flags = 1;
    switch ((ins >> 26) & 15u) {
    case 1: r = acl & pl; alu = hi | r; d->c = 0; break;
    case 2: r = acl | pl; alu = hi | r; d->c = 0; break;
    case 3: r = acl ^ pl; alu = hi | r; d->c = 0; break;
    case 4: {
        uint64_t sum = (uint64_t)acl + pl;
        r = (uint32_t)sum; alu = hi | r;
        d->c = (uint8_t)((sum >> 32) & 1u);
        d->v |= (uint8_t)(((~(acl ^ pl) & (acl ^ r)) >> 31) & 1u);
        break;
    }
    case 5: {
        uint64_t dif = (uint64_t)acl - pl;
        r = (uint32_t)dif; alu = hi | r;
        d->c = (uint8_t)((dif >> 32) & 1u);
        d->v |= (uint8_t)((((acl ^ pl) & (acl ^ r)) >> 31) & 1u);
        break;
    }
    case 6: {
        uint64_t sum = (A & M48) + (P & M48);
        alu = sum & M48;
        d->c = (uint8_t)((sum >> 48) & 1u);
        d->v |= (uint8_t)(((~(A ^ P) & (A ^ alu)) >> 47) & 1u);
        d->s = (uint8_t)((alu >> 47) & 1u);
        d->z = alu == 0;
        flags = 0;
        r = 0;
        break;
    }
    case 8:  r = (uint32_t)((int32_t)acl >> 1); d->c = acl & 1u; alu = hi | r; break;
    case 9:  r = (acl >> 1) | (acl << 31);       d->c = acl & 1u; alu = hi | r; break;
    case 10: r = acl << 1;                       d->c = acl >> 31; alu = hi | r; break;
    case 11: r = (acl << 1) | (acl >> 31);       d->c = acl >> 31; alu = hi | r; break;
    case 15: r = (acl << 8) | (acl >> 24);       d->c = (acl >> 24) & 1u; alu = hi | r; break;
    default: flags = 0; r = 0; break;            /* NOP and the unused codes */
    }
    if (flags) { d->s = (uint8_t)(r >> 31); d->z = r == 0; }

    uint32_t rx = d->rx, ry = d->ry;
    uint64_t np = P, na = A;
    /* X bus */
    unsigned xs = (ins >> 20) & 7u;
    if (ins & (1u << 25)) rx = src_read(d, xs, &mv);
    switch ((ins >> 23) & 3u) {
    case 2: np = (uint64_t)((int64_t)(int32_t)d->rx * (int64_t)(int32_t)d->ry) & M48; break;
    case 3: np = sx32to48(src_read(d, xs, &mv)); break;
    default: break;
    }
    /* Y bus */
    unsigned ys = (ins >> 14) & 7u;
    if (ins & (1u << 19)) ry = src_read(d, ys, &mv);
    switch ((ins >> 17) & 3u) {
    case 1: na = 0; break;
    case 2: na = alu; break;
    case 3: na = sx32to48(src_read(d, ys, &mv)); break;
    default: break;
    }
    /* D1 bus */
    unsigned d1 = (ins >> 12) & 3u, dst = (ins >> 8) & 15u;
    int wr = 0;
    uint32_t val = 0;
    if (d1 == 1) { val = sx(ins & 0xFFu, 8); wr = 1; }
    else if (d1 == 3) {
        unsigned sc = ins & 15u;
        val = 0xFFFFFFFFu;                       /* the unused codes */
        if (sc < 8) {
            uint8_t inc = mv.inc[sc & 3u];
            val = src_read(d, sc, &mv);
            if (dst == (sc & 3u)) mv.inc[dst] = inc;   /* MCx to itself: no move */
        }
        else if (sc == 9) val = (uint32_t)alu;
        else if (sc == 10) val = (uint32_t)(alu >> 16);
        wr = 1;
    }
    /* all writes */
    d->rx = rx; d->ry = ry; d->p = np; d->a = na;
    if (wr) {
        switch (dst) {
        case 0: case 1: case 2: case 3:
            if (!mv.rd[dst]) { d->data[dst][d->ct[dst]] = val; mv.inc[dst] = 1; }
            break;
        case 4:  d->rx = val; break;
        case 5:  d->p = sx32to48(val); break;
        case 6:  d->ra0 = val; break;
        case 7:  d->wa0 = val; break;
        case 10: set_lop(d, val, looped); break;
        case 11: d->top = (uint8_t)val; break;
        case 12: case 13: case 14: case 15: mv.ctset[dst - 12] = (int)(val & 0x3Fu); break;
        default: break;
        }
    }
    for (int x = 0; x < 4; x++) {
        if (mv.inc[x]) d->ct[x] = (uint8_t)((d->ct[x] + 1u) & 0x3Fu);
        if (mv.ctset[x] >= 0) d->ct[x] = (uint8_t)mv.ctset[x];
    }
}

static void mvi(ScuDsp *d, uint32_t ins, int looped)
{
    uint32_t imm;
    if (ins & (1u << 25)) {
        if (!cond_ok(d, (ins >> 19) & 0x3Fu)) return;
        imm = sx(ins & 0x7FFFFu, 19);
    } else {
        imm = sx(ins & 0x1FFFFFFu, 25);
    }
    unsigned dst = (ins >> 26) & 15u;
    if (d->pdma_n && (dst == 6 || dst == 7)) { d->pc--; pdma_store(d); }
    switch (dst) {
    case 0: case 1: case 2: case 3:
        d->data[dst][d->ct[dst]] = imm;
        d->ct[dst] = (uint8_t)((d->ct[dst] + 1u) & 0x3Fu);
        break;
    case 4:  d->rx = imm; break;
    case 5:  d->p = sx32to48(imm); break;
    case 6:  d->ra0 = imm; break;
    case 7:  d->wa0 = imm; break;
    case 10: set_lop(d, imm, looped); break;
    case 12:
        d->top = (uint8_t)(d->pc - 1u);          /* the delay slot, already fetched */
        d->pc = (uint8_t)imm;
        if (d->pdma_n) pdma_store(d);
        break;
    default: break;
    }
}

/* One instruction; returns 1 if the program ended with END, 2 with ENDI,
 * else 0. The one after it is fetched first, so a change of PC acts after
 * the delay slot. m = NULL: looking ahead, no memory is touched. */
static int step(Saturn *m, ScuDsp *d)
{
    uint32_t ins = d->next;
    int looped = d->looped;
    if (!looped || !d->lop) {
        d->next = d->prog[d->pc++];
        d->looped = 0;
    }
    if (looped) d->lop = (uint16_t)((d->lop - 1u) & 0xFFFu);
    d->steps++;
    switch (ins >> 28) {
    case 0x0: case 0x1: case 0x2: case 0x3:
        operation(d, ins, looped); return 0;
    case 0x8: case 0x9: case 0xA: case 0xB:
        mvi(d, ins, looped); return 0;
    case 0xC:
        dsp_dma(m, d, ins); return 0;
    case 0xD:
        if (!(ins & (1u << 25)) || cond_ok(d, (ins >> 19) & 0x3Fu)) d->pc = (uint8_t)ins;
        return 0;
    case 0xE:
        if (ins & (1u << 27)) { d->looped = 1; return 0; }   /* LPS: the fetched one LOP + 1 times */
        if (d->lop) d->pc = d->top;                          /* BTM */
        d->lop = (uint16_t)((d->lop - 1u) & 0xFFFu);
        return 0;
    case 0xF: {
        int r = (ins & (1u << 27)) ? 2 : 1;
        if (!d->pdma_n) return r;
        if (r == 2 && m) { d->e = 1; scu_raise(&m->st.scu, SCU_DSP_END); }
        pdma_store(d);                           /* the program goes on */
        return 0;
    }
    default:
        return 0;                                /* 0x4-0x7: not an instruction */
    }
}

static void with_time(Saturn *s, uint64_t t, int on, uint64_t *pt, int *pon)
{
    *pon = s->dev_time_on; *pt = s->dev_time;
    s->dev_time_on = on; s->dev_time = t;
}

/* the next time to look: when the program ends, if that comes within a
 * slice (found by running a copy that touches no memory) */
static void look_ahead(ScuDsp *d)
{
    ScuDsp c = *d;
    uint64_t start = c.steps;
    while (c.steps - start < SCU_DSP_SLICE) if (step(NULL, &c)) break;
    d->end = d->run_t + SCU_DSP_STEP_CYCLES * (c.steps - start);
}

void scu_dsp_sync(Saturn *s, uint64_t t)
{
    ScuDsp *d = &s->st.scu.dsp;
    if (!d->ex || d->paused) {                   /* only T0 goes on */
        if (t > d->run_t) { d->steps += (t - d->run_t) / SCU_DSP_STEP_CYCLES; d->run_t = t; }
        return;
    }
    if (d->run_t + SCU_DSP_STEP_CYCLES > t) return;
    int pon; uint64_t pt;
    with_time(s, d->run_t, 1, &pt, &pon);
    int pv = prof_to(PROF_SCU), ended = 0;
    while (!ended && d->run_t + SCU_DSP_STEP_CYCLES <= t) {
        uint64_t before = d->steps;
        s->dev_time = d->run_t;
        ended = step(s, d);
        d->run_t += SCU_DSP_STEP_CYCLES * (d->steps - before);
    }
    if (ended) {
        d->ex = 0;
        d->end = SCU_NEVER;
        if (ended == 2) { d->e = 1; scu_raise(&s->st.scu, SCU_DSP_END); }
    } else look_ahead(d);
    prof_to(pv);
    with_time(s, pt, pon, &pt, &pon);
}

void scu_dsp_start(Saturn *s, uint64_t t)
{
    ScuDsp *d = &s->st.scu.dsp;
    d->ex = 1;
    if (d->run_t < t) d->run_t = t;
    if (!d->paused) look_ahead(d);
}

void scu_dsp_step(Saturn *s, uint64_t t)
{
    ScuDsp *d = &s->st.scu.dsp;
    int pon; uint64_t pt;
    with_time(s, t, 1, &pt, &pon);
    if (step(s, d) == 2) { d->e = 1; scu_raise(&s->st.scu, SCU_DSP_END); }
    with_time(s, pt, pon, &pt, &pon);
}
