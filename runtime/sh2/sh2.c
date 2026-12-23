/* SH-2 reference interpreter. See sh2.h and plans/01-sh2-core.md. */
#include "sh2.h"
#include "sh2_isa.h"
#include <string.h>

uint32_t *sh2_coverage;

#define R    (c->r)
#define T    (c->sr & SR_T)
#define RD8(a)     c->bus->rd8(c->bus->ctx, (a))
#define RD16(a)    c->bus->rd16(c->bus->ctx, (a))
#define RD32(a)    c->bus->rd32(c->bus->ctx, (a))
#define WR8(a, v)  c->bus->wr8(c->bus->ctx, (a), (uint8_t)(v))
#define WR16(a, v) c->bus->wr16(c->bus->ctx, (a), (uint16_t)(v))
#define WR32(a, v) c->bus->wr32(c->bus->ctx, (a), (uint32_t)(v))
#define FETCH(a)   (c->bus->fetch16 ? c->bus->fetch16(c->bus->ctx, (a)) : RD16(a))

/* A misaligned access aborts the instruction before anything changes. */
#define ALIGNED(a, sz) do { if ((a) & ((sz) - 1u)) return 1; } while (0)

static inline void set_t(SH2 *c, int t) { c->sr = (c->sr & ~SR_T) | (t ? SR_T : 0); }
static inline int  get_q(SH2 *c) { return (c->sr & SR_Q) != 0; }
static inline int  get_m(SH2 *c) { return (c->sr & SR_M) != 0; }
static inline void set_q(SH2 *c, int q) { c->sr = (c->sr & ~SR_Q) | (q ? SR_Q : 0); }
static inline void set_m(SH2 *c, int m) { c->sr = (c->sr & ~SR_M) | (m ? SR_M : 0); }

static inline uint32_t sx8(uint32_t v)  { return (uint32_t)(int32_t)(int8_t)v; }
static inline uint32_t sx16(uint32_t v) { return (uint32_t)(int32_t)(int16_t)v; }

void sh2_reset(SH2 *c, const SH2Bus *bus)
{
    memset(c, 0, sizeof *c);
    c->bus = bus;
    c->sr = 0x000000F0;
    c->yield_at = UINT64_MAX;
    c->idle_lim = UINT64_MAX;
    c->fetch_unit = SH2_NO_UNIT;
    c->fetch_mask = ~3u;
}

static void exception(SH2 *c, int vec, uint32_t saved_pc)
{
    R[15] -= 4; WR32(R[15] & ~3u, c->sr);
    R[15] -= 4; WR32(R[15] & ~3u, saved_pc);
    c->pc = RD32((c->vbr + (uint32_t)vec * 4u) & ~3u);
    c->cycles += 5;
    c->ev = 1;
    c->ldreg = 0;
}

int sh2_event_point(SH2 *c)
{
    if (c->cycles >= c->yield_at) { c->ev = 1; return 1; }
    if (c->irq_level > ((c->sr & SR_IMASK) >> 4)) {
        unsigned level = c->irq_level, vec = c->irq_vector;
        if (c->irq_taken) c->irq_taken(c);
        R[15] -= 4; WR32(R[15] & ~3u, c->sr);
        R[15] -= 4; WR32(R[15] & ~3u, c->pc);
        /* an NMI (level 16) sets the mask to 15 */
        c->sr = (c->sr & ~SR_IMASK) | ((level > 15u ? 15u : level) << 4);
        c->pc = RD32((c->vbr + vec * 4u) & ~3u);
        c->cycles += SH2_IRQ_CYCLES;
        c->ev = 1;
        c->ldreg = 0;
        return 2;
    }
    return 0;
}

int sh2_trap(SH2 *c)
{
    if (!(c->ev && c->bus->trap && c->bus->trap(c->bus->ctx, c))) return 0;
    c->ldreg = 0;
    return 1;
}

/* plans/18: 1 cycle if the instruction reads the register the one before
 * it loaded from memory; the note is used up either way */
static inline void load_use(SH2 *c, const SH2Insn *in, uint16_t op)
{
    uint32_t lu = c->ldreg;
    c->ldreg = 0;
    if (lu && ((sh2_reads(in, op) >> (lu - 1u)) & 1u)) c->cycles++;
}
static inline void note_load(SH2 *c, const SH2Insn *in, uint16_t op)
{
    c->ldreg = (uint32_t)(sh2_loads(in, op) + 1);
}

void sh2_run(SH2 *c)
{
    while (!c->sleeping && sh2_step(c)) { }
}

static void div1(SH2 *c, int n, int m)
{
    uint32_t tmp0, tmp2;
    int old_q = get_q(c), q, tmp1;
    q = (R[n] & 0x80000000u) != 0;
    tmp2 = R[m];
    R[n] = (R[n] << 1) | T;
    if (!old_q) {
        if (!get_m(c)) {
            tmp0 = R[n]; R[n] -= tmp2; tmp1 = R[n] > tmp0;
            q = q ? (tmp1 == 0) : tmp1;
        } else {
            tmp0 = R[n]; R[n] += tmp2; tmp1 = R[n] < tmp0;
            q = q ? tmp1 : (tmp1 == 0);
        }
    } else {
        if (!get_m(c)) {
            tmp0 = R[n]; R[n] += tmp2; tmp1 = R[n] < tmp0;
            q = q ? (tmp1 == 0) : tmp1;
        } else {
            tmp0 = R[n]; R[n] -= tmp2; tmp1 = R[n] > tmp0;
            q = q ? tmp1 : (tmp1 == 0);
        }
    }
    set_q(c, q);
    set_t(c, q == get_m(c));
}

static void mac_l(SH2 *c, int64_t a, int64_t b)
{
    int64_t mul = a * b;
    if (c->sr & SR_S) {
        /* MAC is a 48-bit signed accumulator that saturates */
        int64_t mac = (int64_t)(((uint64_t)(c->mach & 0xFFFF) << 32) | c->macl);
        mac = (mac << 16) >> 16;
        int64_t sum = mac + mul;
        const int64_t hi = 0x00007FFFFFFFFFFFLL, lo = -0x0000800000000000LL;
        if (sum > hi) sum = hi;
        if (sum < lo) sum = lo;
        c->mach = (uint32_t)((uint64_t)sum >> 32);
        c->macl = (uint32_t)sum;
    } else {
        uint64_t mac = ((uint64_t)c->mach << 32) | c->macl;
        mac += (uint64_t)mul;
        c->mach = (uint32_t)(mac >> 32);
        c->macl = (uint32_t)mac;
    }
}

static void mac_w(SH2 *c, int32_t a, int32_t b)
{
    int64_t mul = (int64_t)a * b;
    if (c->sr & SR_S) {
        int64_t sum = (int64_t)(int32_t)c->macl + mul;
        if (sum > 0x7FFFFFFFLL)      { c->macl = 0x7FFFFFFFu; c->mach |= 1; }
        else if (sum < -0x80000000LL) { c->macl = 0x80000000u; c->mach |= 1; }
        else c->macl = (uint32_t)sum;
    } else {
        uint64_t mac = ((uint64_t)c->mach << 32) | c->macl;
        mac += (uint64_t)mul;
        c->mach = (uint32_t)(mac >> 32);
        c->macl = (uint32_t)mac;
    }
}

/* Register fields: n is bits 11-8 and m is bits 7-4, except that LDC, LDS,
 * JMP, JSR, BRAF and BSRF keep their Rm in bits 11-8, and MOV.B/MOV.W
 * R0,@(disp,Rn) keep their Rn in bits 7-4. */

/* Execute a non-branch instruction located at pc. Returns 1 on an address
 * error (nothing changed), 0 otherwise. */
static int exec(SH2 *c, const SH2Insn *in, uint16_t op, uint32_t pc)
{
    int n = sh2_n(op), m = sh2_m(op);
    uint32_t d4 = op & 0xF, d8 = op & 0xFF, i8 = op & 0xFF, a, v;

    switch (in->op) {
    case OP_MOV_I:   R[n] = sx8(i8); break;
    case OP_MOVW_PC: R[n] = sx16(RD16(pc + 4 + d8 * 2)); break;
    case OP_MOVL_PC: R[n] = RD32(((pc + 4) & ~3u) + d8 * 4); break;
    case OP_MOV:     R[n] = R[m]; break;

    case OP_MOVB_S:  WR8(R[n], R[m]); break;
    case OP_MOVW_S:  ALIGNED(R[n], 2); WR16(R[n], R[m]); break;
    case OP_MOVL_S:  ALIGNED(R[n], 4); WR32(R[n], R[m]); break;
    case OP_MOVB_L:  R[n] = sx8(RD8(R[m])); break;
    case OP_MOVW_L:  ALIGNED(R[m], 2); R[n] = sx16(RD16(R[m])); break;
    case OP_MOVL_L:  ALIGNED(R[m], 4); R[n] = RD32(R[m]); break;

    case OP_MOVB_M:  a = R[n] - 1; WR8(a, R[m]); R[n] = a; break;
    case OP_MOVW_M:  a = R[n] - 2; ALIGNED(a, 2); WR16(a, R[m]); R[n] = a; break;
    case OP_MOVL_M:  a = R[n] - 4; ALIGNED(a, 4); WR32(a, R[m]); R[n] = a; break;

    case OP_MOVB_P:  a = R[m]; v = sx8(RD8(a)); if (n != m) R[m] = a + 1; R[n] = v; break;
    case OP_MOVW_P:  a = R[m]; ALIGNED(a, 2); v = sx16(RD16(a)); if (n != m) R[m] = a + 2; R[n] = v; break;
    case OP_MOVL_P:  a = R[m]; ALIGNED(a, 4); v = RD32(a); if (n != m) R[m] = a + 4; R[n] = v; break;

    case OP_MOVB_S4: a = R[m] + d4;     WR8(a, R[0]); break;   /* n field is in m position */
    case OP_MOVW_S4: a = R[m] + d4 * 2; ALIGNED(a, 2); WR16(a, R[0]); break;
    case OP_MOVL_S4: a = R[n] + d4 * 4; ALIGNED(a, 4); WR32(a, R[m]); break;
    case OP_MOVB_L4: a = R[m] + d4;     R[0] = sx8(RD8(a)); break;
    case OP_MOVW_L4: a = R[m] + d4 * 2; ALIGNED(a, 2); R[0] = sx16(RD16(a)); break;
    case OP_MOVL_L4: a = R[m] + d4 * 4; ALIGNED(a, 4); R[n] = RD32(a); break;

    case OP_MOVB_S0: a = R[0] + R[n]; WR8(a, R[m]); break;
    case OP_MOVW_S0: a = R[0] + R[n]; ALIGNED(a, 2); WR16(a, R[m]); break;
    case OP_MOVL_S0: a = R[0] + R[n]; ALIGNED(a, 4); WR32(a, R[m]); break;
    case OP_MOVB_L0: a = R[0] + R[m]; R[n] = sx8(RD8(a)); break;
    case OP_MOVW_L0: a = R[0] + R[m]; ALIGNED(a, 2); R[n] = sx16(RD16(a)); break;
    case OP_MOVL_L0: a = R[0] + R[m]; ALIGNED(a, 4); R[n] = RD32(a); break;

    case OP_MOVB_SG: a = c->gbr + d8;     WR8(a, R[0]); break;
    case OP_MOVW_SG: a = c->gbr + d8 * 2; ALIGNED(a, 2); WR16(a, R[0]); break;
    case OP_MOVL_SG: a = c->gbr + d8 * 4; ALIGNED(a, 4); WR32(a, R[0]); break;
    case OP_MOVB_LG: a = c->gbr + d8;     R[0] = sx8(RD8(a)); break;
    case OP_MOVW_LG: a = c->gbr + d8 * 2; ALIGNED(a, 2); R[0] = sx16(RD16(a)); break;
    case OP_MOVL_LG: a = c->gbr + d8 * 4; ALIGNED(a, 4); R[0] = RD32(a); break;

    case OP_MOVA:    R[0] = ((pc + 4) & ~3u) + d8 * 4; break;
    case OP_MOVT:    R[n] = T; break;
    case OP_SWAPB:   R[n] = (R[m] & 0xFFFF0000u) | ((R[m] & 0xFF) << 8) | ((R[m] >> 8) & 0xFF); break;
    case OP_SWAPW:   R[n] = (R[m] >> 16) | (R[m] << 16); break;
    case OP_XTRCT:   R[n] = (R[n] >> 16) | (R[m] << 16); break;

    case OP_ADD:     R[n] += R[m]; break;
    case OP_ADD_I:   R[n] += sx8(i8); break;
    case OP_ADDC: {
        uint32_t tmp0 = R[n], tmp1 = R[n] + R[m];
        R[n] = tmp1 + T;
        set_t(c, tmp0 > tmp1 || tmp1 > R[n]);
        break;
    }
    case OP_ADDV: {
        uint32_t x = R[n], y = R[m], r = x + y;
        R[n] = r;
        set_t(c, ((~(x ^ y)) & (x ^ r)) >> 31);
        break;
    }
    case OP_CMPEQ_I: set_t(c, R[0] == sx8(i8)); break;
    case OP_CMPEQ:   set_t(c, R[n] == R[m]); break;
    case OP_CMPHS:   set_t(c, R[n] >= R[m]); break;
    case OP_CMPGE:   set_t(c, (int32_t)R[n] >= (int32_t)R[m]); break;
    case OP_CMPHI:   set_t(c, R[n] > R[m]); break;
    case OP_CMPGT:   set_t(c, (int32_t)R[n] > (int32_t)R[m]); break;
    case OP_CMPPZ:   set_t(c, (int32_t)R[n] >= 0); break;
    case OP_CMPPL:   set_t(c, (int32_t)R[n] > 0); break;
    case OP_CMPSTR: {
        uint32_t x = R[n] ^ R[m];
        set_t(c, !(x & 0xFF000000u) || !(x & 0x00FF0000u) || !(x & 0x0000FF00u) || !(x & 0xFFu));
        break;
    }
    case OP_DIV1:    div1(c, n, m); break;
    case OP_DIV0S: {
        int q = R[n] >> 31, mm = R[m] >> 31;
        set_q(c, q); set_m(c, mm); set_t(c, q != mm);
        break;
    }
    case OP_DIV0U:   c->sr &= ~(SR_Q | SR_M | SR_T); break;
    case OP_DMULS: {
        int64_t r = (int64_t)(int32_t)R[n] * (int64_t)(int32_t)R[m];
        c->mach = (uint32_t)((uint64_t)r >> 32); c->macl = (uint32_t)r;
        break;
    }
    case OP_DMULU: {
        uint64_t r = (uint64_t)R[n] * (uint64_t)R[m];
        c->mach = (uint32_t)(r >> 32); c->macl = (uint32_t)r;
        break;
    }
    case OP_DT:      R[n]--; set_t(c, R[n] == 0); break;
    case OP_EXTSB:   R[n] = sx8(R[m]); break;
    case OP_EXTSW:   R[n] = sx16(R[m]); break;
    case OP_EXTUB:   R[n] = R[m] & 0xFF; break;
    case OP_EXTUW:   R[n] = R[m] & 0xFFFF; break;
    case OP_MACL: {
        ALIGNED(R[n], 4); ALIGNED(R[m], 4);
        int32_t x = (int32_t)RD32(R[n]); R[n] += 4;
        int32_t y = (int32_t)RD32(R[m]); R[m] += 4;
        mac_l(c, x, y);
        break;
    }
    case OP_MACW: {
        ALIGNED(R[n], 2); ALIGNED(R[m], 2);
        int32_t x = (int16_t)RD16(R[n]); R[n] += 2;
        int32_t y = (int16_t)RD16(R[m]); R[m] += 2;
        mac_w(c, x, y);
        break;
    }
    case OP_MULL:    c->macl = R[n] * R[m]; break;
    case OP_MULSW:   c->macl = (uint32_t)((int32_t)(int16_t)R[n] * (int32_t)(int16_t)R[m]); break;
    case OP_MULUW:   c->macl = (R[n] & 0xFFFF) * (R[m] & 0xFFFF); break;
    case OP_NEG:     R[n] = 0u - R[m]; break;
    case OP_NEGC: {
        uint32_t tmp = 0u - R[m];
        R[n] = tmp - T;
        set_t(c, 0 < tmp || tmp < R[n]);
        break;
    }
    case OP_SUB:     R[n] -= R[m]; break;
    case OP_SUBC: {
        uint32_t tmp0 = R[n], tmp1 = R[n] - R[m];
        R[n] = tmp1 - T;
        set_t(c, tmp0 < tmp1 || tmp1 < R[n]);
        break;
    }
    case OP_SUBV: {
        uint32_t x = R[n], y = R[m], r = x - y;
        R[n] = r;
        set_t(c, ((x ^ y) & (x ^ r)) >> 31);
        break;
    }

    case OP_AND:     R[n] &= R[m]; break;
    case OP_AND_I:   R[0] &= i8; break;
    case OP_ANDB:    a = c->gbr + R[0]; WR8(a, RD8(a) & i8); break;
    case OP_NOT:     R[n] = ~R[m]; break;
    case OP_OR:      R[n] |= R[m]; break;
    case OP_OR_I:    R[0] |= i8; break;
    case OP_ORB:     a = c->gbr + R[0]; WR8(a, RD8(a) | i8); break;
    case OP_TAS:     v = RD8(R[n]); set_t(c, v == 0); WR8(R[n], v | 0x80); break;
    case OP_TST:     set_t(c, (R[n] & R[m]) == 0); break;
    case OP_TST_I:   set_t(c, (R[0] & i8) == 0); break;
    case OP_TSTB:    a = c->gbr + R[0]; set_t(c, (RD8(a) & i8) == 0); break;
    case OP_XOR:     R[n] ^= R[m]; break;
    case OP_XOR_I:   R[0] ^= i8; break;
    case OP_XORB:    a = c->gbr + R[0]; WR8(a, RD8(a) ^ i8); break;

    case OP_ROTL:    set_t(c, R[n] >> 31); R[n] = (R[n] << 1) | (R[n] >> 31); break;
    case OP_ROTR:    set_t(c, R[n] & 1); R[n] = (R[n] >> 1) | (R[n] << 31); break;
    case OP_ROTCL:   v = T; set_t(c, R[n] >> 31); R[n] = (R[n] << 1) | v; break;
    case OP_ROTCR:   v = T; set_t(c, R[n] & 1); R[n] = (R[n] >> 1) | (v << 31); break;
    case OP_SHAL:
    case OP_SHLL:    set_t(c, R[n] >> 31); R[n] <<= 1; break;
    case OP_SHAR:    set_t(c, R[n] & 1); R[n] = (uint32_t)((int32_t)R[n] >> 1); break;
    case OP_SHLR:    set_t(c, R[n] & 1); R[n] >>= 1; break;
    case OP_SHLL2:   R[n] <<= 2; break;
    case OP_SHLR2:   R[n] >>= 2; break;
    case OP_SHLL8:   R[n] <<= 8; break;
    case OP_SHLR8:   R[n] >>= 8; break;
    case OP_SHLL16:  R[n] <<= 16; break;
    case OP_SHLR16:  R[n] >>= 16; break;

    case OP_CLRMAC:  c->mach = c->macl = 0; break;
    case OP_CLRT:    c->sr &= ~SR_T; break;
    case OP_LDC_SR:  c->sr = R[n] & SR_MASK; break;
    case OP_LDC_GBR: c->gbr = R[n]; break;
    case OP_LDC_VBR: c->vbr = R[n]; break;
    case OP_LDCL_SR:  ALIGNED(R[n], 4); c->sr  = RD32(R[n]) & SR_MASK; R[n] += 4; break;
    case OP_LDCL_GBR: ALIGNED(R[n], 4); c->gbr = RD32(R[n]); R[n] += 4; break;
    case OP_LDCL_VBR: ALIGNED(R[n], 4); c->vbr = RD32(R[n]); R[n] += 4; break;
    case OP_LDS_MACH: c->mach = R[n]; break;
    case OP_LDS_MACL: c->macl = R[n]; break;
    case OP_LDS_PR:   c->pr = R[n]; break;
    case OP_LDSL_MACH: ALIGNED(R[n], 4); c->mach = RD32(R[n]); R[n] += 4; break;
    case OP_LDSL_MACL: ALIGNED(R[n], 4); c->macl = RD32(R[n]); R[n] += 4; break;
    case OP_LDSL_PR:   ALIGNED(R[n], 4); c->pr   = RD32(R[n]); R[n] += 4; break;
    case OP_NOP:     break;
    case OP_SETT:    c->sr |= SR_T; break;
    case OP_SLEEP:   c->sleeping = 1; break;
    case OP_STC_SR:  R[n] = c->sr; break;
    case OP_STC_GBR: R[n] = c->gbr; break;
    case OP_STC_VBR: R[n] = c->vbr; break;
    case OP_STCL_SR:  a = R[n] - 4; ALIGNED(a, 4); WR32(a, c->sr);  R[n] = a; break;
    case OP_STCL_GBR: a = R[n] - 4; ALIGNED(a, 4); WR32(a, c->gbr); R[n] = a; break;
    case OP_STCL_VBR: a = R[n] - 4; ALIGNED(a, 4); WR32(a, c->vbr); R[n] = a; break;
    case OP_STS_MACH: R[n] = c->mach; break;
    case OP_STS_MACL: R[n] = c->macl; break;
    case OP_STS_PR:   R[n] = c->pr; break;
    case OP_STSL_MACH: a = R[n] - 4; ALIGNED(a, 4); WR32(a, c->mach); R[n] = a; break;
    case OP_STSL_MACL: a = R[n] - 4; ALIGNED(a, 4); WR32(a, c->macl); R[n] = a; break;
    case OP_STSL_PR:   a = R[n] - 4; ALIGNED(a, 4); WR32(a, c->pr);   R[n] = a; break;
    default:
        break; /* branches and TRAPA are handled by sh2_step */
    }
    return 0;
}

static void count(const SH2Insn *in)
{
    if (sh2_coverage) sh2_coverage[in ? (int)(in - sh2_isa_table) : sh2_isa_count]++;
}

int sh2_step(SH2 *c)
{
    uint64_t start = c->cycles;
    uint32_t pc = c->pc;

    if (pc & 1) {                       /* odd instruction fetch */
        if (c->ev) {
            int e = sh2_event_point(c);
            if (e == 1) return 0;
            if (e == 2) return (int)(c->cycles - start);
        }
        exception(c, SH2_VEC_ADDR_ERROR, pc);
        return (int)(c->cycles - start);
    }
    uint16_t op = FETCH(pc);
    const SH2Insn *in = sh2_decode(op);

    /* event point? (see plans/03-two-cpus-onchip.md) */
    int event = c->ev || (in && (in->flags & SH2F_MEM));
    if (in && !event && (in->flags & SH2F_DELAYED)) {
        const SH2Insn *s = sh2_decode(FETCH(pc + 2));
        event = s && !(s->flags & SH2F_SLOTILL) && (s->flags & SH2F_MEM);
    }
    if (event) {
        int e = sh2_event_point(c);
        if (e == 1) return 0;
        if (e == 2) return (int)(c->cycles - start);
        if (sh2_trap(c)) return (int)(c->cycles - start);
        c->ev = 0;
    }

    sh2_ifetch(c, pc);
    count(in);
    if (!in) {
        exception(c, SH2_VEC_ILLEGAL, pc);
        return (int)(c->cycles - start);
    }

    load_use(c, in, op);
    if (!(in->flags & SH2F_BRANCH)) {
        if (in->op == OP_TRAPA) {
            uint32_t imm = op & 0xFF;
            c->cycles += in->cycles;
            R[15] -= 4; WR32(R[15] & ~3u, c->sr);
            R[15] -= 4; WR32(R[15] & ~3u, pc + 2);
            c->pc = RD32((c->vbr + imm * 4) & ~3u);
            c->ev = 1;
        } else if (exec(c, in, op, pc)) {
            exception(c, SH2_VEC_ADDR_ERROR, pc + 2);
        } else {
            c->cycles += in->cycles;
            c->pc = pc + 2;
            note_load(c, in, op);
        }
        return (int)(c->cycles - start);
    }

    if (!(in->flags & SH2F_DELAYED)) {  /* BT / BF */
        int take = (in->op == OP_BT) ? (int)T : !T;
        if (take) { c->cycles += in->taken; c->pc = sh2_branch_target(in, op, pc); c->ev = 1; }
        else      { c->cycles += in->cycles; c->pc = pc + 2; }
        return (int)(c->cycles - start);
    }

    /* delayed branch: check the slot first */
    uint32_t spc = pc + 2;
    uint16_t sop = FETCH(spc);
    const SH2Insn *sin = sh2_decode(sop);
    if (!sin || (sin->flags & SH2F_SLOTILL)) {
        count(sin);
        exception(c, SH2_VEC_SLOT_ILLEGAL, pc);
        return (int)(c->cycles - start);
    }

    int m = sh2_n(op), take = 1; /* JMP, JSR, BRAF, BSRF keep Rm in bits 11-8 */
    uint32_t target = 0;
    switch (in->op) {
    case OP_BFS:  take = !T; target = sh2_branch_target(in, op, pc); break;
    case OP_BTS:  take = (int)T; target = sh2_branch_target(in, op, pc); break;
    case OP_BRA:  target = sh2_branch_target(in, op, pc); break;
    case OP_BSR:  target = sh2_branch_target(in, op, pc); c->pr = pc + 4; break;
    case OP_BRAF: target = pc + 4 + R[m]; break;
    case OP_BSRF: target = pc + 4 + R[m]; c->pr = pc + 4; break;
    case OP_JMP:  target = R[m]; break;
    case OP_JSR:  target = R[m]; c->pr = pc + 4; break;
    case OP_RTS:  target = c->pr; break;
    case OP_RTE:
        if (R[15] & 3) { exception(c, SH2_VEC_ADDR_ERROR, pc + 2); return (int)(c->cycles - start); }
        target = RD32(R[15]); R[15] += 4;
        c->sr = RD32(R[15]) & SR_MASK; R[15] += 4;
        break;
    default: break;
    }
    if (in->flags & SH2F_COND) c->cycles += take ? in->taken : in->cycles;
    else c->cycles += in->cycles;

    sh2_ifetch(c, spc);
    count(sin);
    if (exec(c, sin, sop, spc)) {
        exception(c, SH2_VEC_ADDR_ERROR, spc + 2);
        return (int)(c->cycles - start);
    }
    c->cycles += sin->cycles;
    note_load(c, sin, sop);
    c->pc = take ? target : pc + 4;
    if (take) c->ev = 1;
    return (int)(c->cycles - start);
}
