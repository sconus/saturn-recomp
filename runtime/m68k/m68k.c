/* MC68000 interpreter. See m68k.h and plans/09-scsp-68k.md.
 *
 * Clock counts: M68000 User's Manual section 8 (tables 8-1 to 8-14).
 * Effective address times (table 8-1) are added by the helpers below
 * where the tables say "+".
 */
#include "m68k.h"
#include <setjmp.h>
#include <string.h>

typedef struct {
    M68K *c;
    const M68KBus *b;
    jmp_buf jb;
    uint32_t cyc;          /* clocks of the instruction being run */
    int exc;               /* processing an exception (I/N bit)   */
} X;

#define A24(a) ((a) & 0xFFFFFFu)

/* ---- stack pointers and SR ---- */

void m68k_set_sr(M68K *c, uint16_t sr)
{
    sr &= M68K_SR_MASK;
    if ((sr ^ c->sr) & M68K_SR_S) {
        uint32_t t = c->a[7];
        c->a[7] = c->other_sp;
        c->other_sp = t;
    }
    c->sr = sr;
}

static int super(const M68K *c) { return (c->sr & M68K_SR_S) != 0; }

/* ---- bus access ---- */

static void addr_error(X *x, uint32_t a, int read, int prog)
{
    M68K *c = x->c;
    if (c->in_group0) {            /* double fault: the CPU halts */
        c->halted = 1;
        longjmp(x->jb, 2);
    }
    unsigned fc = (super(c) ? 4u : 0u) | (prog ? 2u : 1u);
    c->fault_addr = A24(a);
    c->fault_status = (uint16_t)((read ? 0x10u : 0u) | (x->exc ? 0x08u : 0u) | fc);
    longjmp(x->jb, 1);
}

static uint8_t rb(X *x, uint32_t a) { return x->b->rd8(x->b->ctx, A24(a)); }
static uint16_t rw(X *x, uint32_t a)
{
    if (a & 1) addr_error(x, a, 1, 0);
    return x->b->rd16(x->b->ctx, A24(a));
}
static uint32_t rl(X *x, uint32_t a)
{
    if (a & 1) addr_error(x, a, 1, 0);
    uint32_t h = x->b->rd16(x->b->ctx, A24(a));
    return (h << 16) | x->b->rd16(x->b->ctx, A24(a + 2));
}
static void wb(X *x, uint32_t a, uint32_t v) { x->b->wr8(x->b->ctx, A24(a), (uint8_t)v); }
static void ww(X *x, uint32_t a, uint32_t v)
{
    if (a & 1) addr_error(x, a, 0, 0);
    x->b->wr16(x->b->ctx, A24(a), (uint16_t)v);
}
static void wl(X *x, uint32_t a, uint32_t v)
{
    if (a & 1) addr_error(x, a, 0, 0);
    x->b->wr16(x->b->ctx, A24(a), (uint16_t)(v >> 16));
    x->b->wr16(x->b->ctx, A24(a + 2), (uint16_t)v);
}

static uint32_t fetch16(X *x)
{
    M68K *c = x->c;
    if (c->pc & 1) addr_error(x, c->pc, 1, 1);
    uint16_t v = x->b->rd16(x->b->ctx, A24(c->pc));
    c->pc += 2;
    return v;
}
static uint32_t fetch32(X *x)
{
    uint32_t h = fetch16(x);
    return (h << 16) | fetch16(x);
}

static uint32_t rsz(X *x, uint32_t a, int sz)
{
    return sz == 1 ? rb(x, a) : sz == 2 ? rw(x, a) : rl(x, a);
}
static void wsz(X *x, uint32_t a, int sz, uint32_t v)
{
    if (sz == 1) wb(x, a, v); else if (sz == 2) ww(x, a, v); else wl(x, a, v);
}

static void push16(X *x, uint32_t v) { x->c->a[7] -= 2; ww(x, x->c->a[7], v); }
static void push32(X *x, uint32_t v) { x->c->a[7] -= 4; wl(x, x->c->a[7], v); }
static uint32_t pop16(X *x) { uint32_t v = rw(x, x->c->a[7]); x->c->a[7] += 2; return v; }
static uint32_t pop32(X *x) { uint32_t v = rl(x, x->c->a[7]); x->c->a[7] += 4; return v; }

/* ---- sizes and flags ---- */

static uint32_t szmask(int sz) { return sz == 1 ? 0xFFu : sz == 2 ? 0xFFFFu : 0xFFFFFFFFu; }
static uint32_t szmsb(int sz) { return sz == 1 ? 0x80u : sz == 2 ? 0x8000u : 0x80000000u; }
static uint32_t sext(uint32_t v, int sz)
{
    return sz == 1 ? (uint32_t)(int32_t)(int8_t)v : sz == 2 ? (uint32_t)(int32_t)(int16_t)v : v;
}

#define CF M68K_SR_C
#define VF M68K_SR_V
#define ZF M68K_SR_Z
#define NF M68K_SR_N
#define XF M68K_SR_X

static void set_ccr(M68K *c, unsigned bits, unsigned which) { c->sr = (uint16_t)((c->sr & ~which) | (bits & which)); }

/* N and Z from a result, V and C cleared (MOVE, AND, ...) */
static void flags_logic(M68K *c, uint32_t r, int sz)
{
    r &= szmask(sz);
    set_ccr(c, (r & szmsb(sz) ? NF : 0) | (r ? 0 : ZF), NF | ZF | VF | CF);
}

static uint32_t do_add(M68K *c, uint32_t s, uint32_t d, int sz, int x, int setx, int keepz)
{
    uint32_t m = szmask(sz), msb = szmsb(sz);
    s &= m; d &= m;
    uint64_t full = (uint64_t)s + d + (uint32_t)x;
    uint32_t r = (uint32_t)full & m;
    unsigned f = 0;
    if (full > m) f |= CF;
    if ((~(s ^ d) & (s ^ r)) & msb) f |= VF;
    if (r & msb) f |= NF;
    unsigned which = NF | VF | CF;
    if (keepz) { if (r) set_ccr(c, 0, ZF); }
    else { if (!r) f |= ZF; which |= ZF; }
    if (setx) { if (f & CF) f |= XF; which |= XF; }
    set_ccr(c, f, which);
    return r;
}

/* d - s - x */
static uint32_t do_sub(M68K *c, uint32_t s, uint32_t d, int sz, int x, int setx, int keepz)
{
    uint32_t m = szmask(sz), msb = szmsb(sz);
    s &= m; d &= m;
    uint32_t r = (d - s - (uint32_t)x) & m;
    unsigned f = 0;
    if ((uint64_t)s + (uint32_t)x > d) f |= CF;
    if (((s ^ d) & (r ^ d)) & msb) f |= VF;
    if (r & msb) f |= NF;
    unsigned which = NF | VF | CF;
    if (keepz) { if (r) set_ccr(c, 0, ZF); }
    else { if (!r) f |= ZF; which |= ZF; }
    if (setx) { if (f & CF) f |= XF; which |= XF; }
    set_ccr(c, f, which);
    return r;
}

static int cond(const M68K *c, unsigned cc)
{
    unsigned s = c->sr;
    int C = !!(s & CF), V = !!(s & VF), Z = !!(s & ZF), N = !!(s & NF);
    switch (cc & 15) {
    case 0: return 1;
    case 1: return 0;
    case 2: return !C && !Z;        /* HI */
    case 3: return C || Z;          /* LS */
    case 4: return !C;              /* CC */
    case 5: return C;               /* CS */
    case 6: return !Z;              /* NE */
    case 7: return Z;               /* EQ */
    case 8: return !V;              /* VC */
    case 9: return V;               /* VS */
    case 10: return !N;             /* PL */
    case 11: return N;              /* MI */
    case 12: return N == V;         /* GE */
    case 13: return N != V;         /* LT */
    case 14: return !Z && N == V;   /* GT */
    default: return Z || N != V;    /* LE */
    }
}

/* ---- effective addresses ---- */

enum { EA_D, EA_A, EA_MEM, EA_IMM };
typedef struct { int kind, reg; uint32_t addr, imm; } EA;

/* table 8-1: clocks to compute the address and fetch the operand */
static uint32_t ea_time(int mode, int reg, int sz)
{
    int l = sz == 4;
    switch (mode) {
    case 0: case 1: return 0;
    case 2: case 3: return l ? 8 : 4;
    case 4: return l ? 10 : 6;
    case 5: return l ? 12 : 8;
    case 6: return l ? 14 : 10;
    default:
        switch (reg) {
        case 0: return l ? 12 : 8;      /* abs.w */
        case 1: return l ? 16 : 12;     /* abs.l */
        case 2: return l ? 12 : 8;      /* d16(PC) */
        case 3: return l ? 14 : 10;     /* d8(PC,Xn) */
        default: return l ? 8 : 4;      /* #imm */
        }
    }
}

static uint32_t index_ext(X *x, uint32_t base)
{
    M68K *c = x->c;
    uint32_t ext = fetch16(x);
    uint32_t xn = (ext & 0x8000) ? c->a[(ext >> 12) & 7] : c->d[(ext >> 12) & 7];
    if (!(ext & 0x0800)) xn = (uint32_t)(int32_t)(int16_t)xn;
    return base + xn + (uint32_t)(int32_t)(int8_t)ext;
}

/* An postincrement/predecrement step: A7 keeps word alignment for bytes */
static uint32_t step_of(int reg, int sz) { return (sz == 1 && reg == 7) ? 2u : (uint32_t)sz; }

/* compute the effective address (consumes extension words, does the
 * increment/decrement); fetches an immediate */
static void ea_get(X *x, int mode, int reg, int sz, EA *e)
{
    M68K *c = x->c;
    e->reg = reg;
    switch (mode) {
    case 0: e->kind = EA_D; return;
    case 1: e->kind = EA_A; return;
    case 2: e->kind = EA_MEM; e->addr = c->a[reg]; return;
    case 3: e->kind = EA_MEM; e->addr = c->a[reg]; c->a[reg] += step_of(reg, sz); return;
    case 4: e->kind = EA_MEM; c->a[reg] -= step_of(reg, sz); e->addr = c->a[reg]; return;
    case 5: e->kind = EA_MEM; e->addr = c->a[reg] + (uint32_t)(int32_t)(int16_t)fetch16(x); return;
    case 6: e->kind = EA_MEM; e->addr = index_ext(x, c->a[reg]); return;
    default:
        switch (reg) {
        case 0: e->kind = EA_MEM; e->addr = (uint32_t)(int32_t)(int16_t)fetch16(x); return;
        case 1: e->kind = EA_MEM; e->addr = fetch32(x); return;
        case 2: { uint32_t pc = c->pc; e->kind = EA_MEM; e->addr = pc + (uint32_t)(int32_t)(int16_t)fetch16(x); return; }
        case 3: { uint32_t pc = c->pc; e->kind = EA_MEM; e->addr = index_ext(x, pc); return; }
        default:
            e->kind = EA_IMM;
            if (sz == 4) e->imm = fetch32(x);
            else { uint32_t w = fetch16(x); e->imm = sz == 1 ? (w & 0xFF) : w; }
            return;
        }
    }
}

static uint32_t ea_read(X *x, const EA *e, int sz)
{
    M68K *c = x->c;
    switch (e->kind) {
    case EA_D: return c->d[e->reg] & szmask(sz);
    case EA_A: return c->a[e->reg] & szmask(sz);
    case EA_IMM: return e->imm;
    default: return rsz(x, e->addr, sz);
    }
}

static void ea_write(X *x, const EA *e, int sz, uint32_t v)
{
    M68K *c = x->c;
    switch (e->kind) {
    case EA_D: c->d[e->reg] = (c->d[e->reg] & ~szmask(sz)) | (v & szmask(sz)); return;
    case EA_A: c->a[e->reg] = v; return;
    default: wsz(x, e->addr, sz, v); return;
    }
}

/* addressing mode classes (bits: which modes are allowed) */
#define M_DN    0x0001u
#define M_AN    0x0002u
#define M_IND   0x0004u
#define M_POST  0x0008u
#define M_PRE   0x0010u
#define M_D16   0x0020u
#define M_IDX   0x0040u
#define M_ABSW  0x0080u
#define M_ABSL  0x0100u
#define M_PC16  0x0200u
#define M_PCIX  0x0400u
#define M_IMM   0x0800u
#define C_ALL      0x0FFFu
#define C_DATA     (C_ALL & ~M_AN)
#define C_MEMALT   (M_IND | M_POST | M_PRE | M_D16 | M_IDX | M_ABSW | M_ABSL)
#define C_DATAALT  (M_DN | C_MEMALT)
#define C_ALT      (M_DN | M_AN | C_MEMALT)
#define C_CTRL     (M_IND | M_D16 | M_IDX | M_ABSW | M_ABSL | M_PC16 | M_PCIX)

static unsigned mode_bit(int mode, int reg)
{
    if (mode < 7) return 1u << mode;
    return reg <= 4 ? (0x80u << reg) : 0;
}

/* ---- exceptions ---- */

static void exception(X *x, unsigned vec, uint32_t pc, uint32_t clocks)
{
    M68K *c = x->c;
    uint16_t old = c->sr;
    x->exc = 1;
    m68k_set_sr(c, (uint16_t)((c->sr | M68K_SR_S) & ~M68K_SR_T));
    push32(x, pc);
    push16(x, old);
    c->pc = rl(x, vec * 4u);
    x->exc = 0;
    c->stopped = 0;
    c->exceptions++;
    x->cyc += clocks;
}

static void interrupt(X *x, unsigned level)
{
    M68K *c = x->c;
    uint16_t old = c->sr;
    x->exc = 1;
    m68k_set_sr(c, (uint16_t)(((c->sr | M68K_SR_S) & ~M68K_SR_T & ~M68K_SR_I) | (level << 8)));
    push32(x, c->pc);
    push16(x, old);
    c->pc = rl(x, (M68K_VEC_AUTOVECTOR + level) * 4u);
    x->exc = 0;
    c->stopped = 0;
    c->exceptions++;
    x->cyc += 44;
}

#define ILLEGAL() do { exception(x, M68K_VEC_ILLEGAL, c->inst_pc, 34); return; } while (0)
#define PRIV() do { if (!super(c)) { exception(x, M68K_VEC_PRIVILEGE, c->inst_pc, 34); return; } } while (0)
#define NEED(cls) do { if (!(mode_bit(mode, reg) & (cls))) ILLEGAL(); } while (0)

/* ---- instruction groups ---- */

static int size2(unsigned bits) { return bits == 0 ? 1 : bits == 1 ? 2 : bits == 2 ? 4 : 0; }

/* ORI ANDI SUBI ADDI EORI CMPI, to <ea>, CCR or SR */
static void op_imm(X *x, unsigned op)
{
    M68K *c = x->c;
    unsigned kind = (op >> 9) & 7;
    int mode = (op >> 3) & 7, reg = op & 7;
    int sz = size2((op >> 6) & 3);
    if (!sz) ILLEGAL();
    if ((kind == 0 || kind == 1 || kind == 5) && mode == 7 && reg == 4) {
        /* to CCR (byte) or SR (word) */
        if (sz == 4) ILLEGAL();
        uint32_t imm = fetch16(x);
        uint16_t sr = c->sr, v;
        if (sz == 2) { PRIV(); v = (uint16_t)imm; }
        else v = (uint16_t)(imm & 0xFF) | (sr & 0xFF00);
        if (sz == 1) {
            uint16_t lo = (uint16_t)(sr & 0xFF);
            uint16_t r = kind == 0 ? (lo | v) : kind == 1 ? (lo & v) : (lo ^ v);
            m68k_set_sr(c, (uint16_t)((sr & 0xFF00) | (r & 0xFF)));
        } else {
            uint16_t r = kind == 0 ? (sr | v) : kind == 1 ? (sr & v) : (sr ^ v);
            m68k_set_sr(c, r);
        }
        x->cyc += 20;
        return;
    }
    if (kind == 7 || kind == 4) ILLEGAL();
    if (!(mode_bit(mode, reg) & C_DATAALT)) ILLEGAL();
    uint32_t imm = sz == 4 ? fetch32(x) : (sz == 2 ? fetch16(x) : (fetch16(x) & 0xFF));
    EA e;
    ea_get(x, mode, reg, sz, &e);
    uint32_t d = ea_read(x, &e, sz), r;
    int is_reg = mode == 0;
    switch (kind) {
    case 0: r = d | imm; flags_logic(c, r, sz); break;
    case 1: r = d & imm; flags_logic(c, r, sz); break;
    case 2: r = do_sub(c, imm, d, sz, 0, 1, 0); break;
    case 3: r = do_add(c, imm, d, sz, 0, 1, 0); break;
    case 5: r = d ^ imm; flags_logic(c, r, sz); break;
    default: /* CMPI */
        do_sub(c, imm, d, sz, 0, 0, 0);
        if (is_reg) x->cyc += sz == 4 ? 14 : 8;
        else x->cyc += (sz == 4 ? 12 : 8) + ea_time(mode, reg, sz);
        return;
    }
    ea_write(x, &e, sz, r);
    if (is_reg) x->cyc += sz == 4 ? (kind == 1 ? 14 : 16) : 8;
    else x->cyc += (sz == 4 ? 20 : 12) + ea_time(mode, reg, sz);
}

/* BTST BCHG BCLR BSET, dynamic (Dn) or static (#) */
static void op_bit(X *x, unsigned op, int dynamic)
{
    M68K *c = x->c;
    int mode = (op >> 3) & 7, reg = op & 7;
    unsigned kind = (op >> 6) & 3;
    uint32_t bit = dynamic ? c->d[(op >> 9) & 7] : (fetch16(x) & 0xFF);
    if (kind == 0) { if (!(mode_bit(mode, reg) & (dynamic ? C_DATA : (C_DATA & ~M_IMM)))) ILLEGAL(); }
    else if (!(mode_bit(mode, reg) & C_DATAALT)) ILLEGAL();
    if (mode == 0) {
        bit &= 31;
        uint32_t v = c->d[reg], m = 1u << bit;
        set_ccr(c, (v & m) ? 0 : ZF, ZF);
        switch (kind) {
        case 1: c->d[reg] = v ^ m; break;
        case 2: c->d[reg] = v & ~m; break;
        case 3: c->d[reg] = v | m; break;
        }
        static const uint32_t dyn[4] = { 6, 8, 10, 8 }, st[4] = { 10, 12, 14, 12 };
        x->cyc += dynamic ? dyn[kind] : st[kind];
        return;
    }
    bit &= 7;
    EA e;
    ea_get(x, mode, reg, 1, &e);
    uint32_t v = ea_read(x, &e, 1), m = 1u << bit;
    set_ccr(c, (v & m) ? 0 : ZF, ZF);
    if (kind) {
        uint32_t r = kind == 1 ? (v ^ m) : kind == 2 ? (v & ~m) : (v | m);
        ea_write(x, &e, 1, r);
    }
    x->cyc += (kind == 0 ? (dynamic ? 4 : 8) : (dynamic ? 8 : 12)) + ea_time(mode, reg, 1);
}

static void op_movep(X *x, unsigned op)
{
    M68K *c = x->c;
    int dn = (op >> 9) & 7, an = op & 7;
    uint32_t a = c->a[an] + (uint32_t)(int32_t)(int16_t)fetch16(x);
    unsigned opm = (op >> 6) & 7;
    switch (opm) {
    case 4: c->d[dn] = (c->d[dn] & 0xFFFF0000u) | (rb(x, a) << 8) | rb(x, a + 2); x->cyc += 16; break;
    case 5: c->d[dn] = (rb(x, a) << 24) | (rb(x, a + 2) << 16) | (rb(x, a + 4) << 8) | rb(x, a + 6); x->cyc += 24; break;
    case 6: wb(x, a, c->d[dn] >> 8); wb(x, a + 2, c->d[dn]); x->cyc += 16; break;
    default: wb(x, a, c->d[dn] >> 24); wb(x, a + 2, c->d[dn] >> 16); wb(x, a + 4, c->d[dn] >> 8); wb(x, a + 6, c->d[dn]); x->cyc += 24; break;
    }
}

/* destination time of MOVE (tables 8-2, 8-3 = 4 + source EA time + this) */
static uint32_t move_dst_time(int mode, int reg, int sz)
{
    int l = sz == 4;
    switch (mode) {
    case 0: case 1: return 0;
    case 2: case 3: case 4: return l ? 8 : 4;
    case 5: return l ? 12 : 8;
    case 6: return l ? 14 : 10;
    default: return reg == 0 ? (l ? 12 : 8) : (l ? 16 : 12);
    }
}

static void op_move(X *x, unsigned op)
{
    M68K *c = x->c;
    unsigned s = op >> 12;
    int sz = s == 1 ? 1 : s == 3 ? 2 : 4;
    int smode = (op >> 3) & 7, sreg = op & 7;
    int dmode = (op >> 6) & 7, dreg = (op >> 9) & 7;
    if (!mode_bit(smode, sreg) || (sz == 1 && smode == 1)) ILLEGAL();
    if (dmode == 1) {
        /* MOVEA */
        if (sz == 1) ILLEGAL();
        EA e;
        ea_get(x, smode, sreg, sz, &e);
        uint32_t v = ea_read(x, &e, sz);
        c->a[dreg] = sext(v, sz);
        x->cyc += 4 + ea_time(smode, sreg, sz);
        return;
    }
    if (!(mode_bit(dmode, dreg) & C_DATAALT)) ILLEGAL();
    EA e, d;
    ea_get(x, smode, sreg, sz, &e);
    uint32_t v = ea_read(x, &e, sz);
    ea_get(x, dmode, dreg, sz, &d);
    flags_logic(c, v, sz);
    ea_write(x, &d, sz, v);
    x->cyc += 4 + ea_time(smode, sreg, sz) + move_dst_time(dmode, dreg, sz);
}

/* times of JMP, JSR, LEA, PEA (table 8-10) by control mode */
static uint32_t ctrl_time(int mode, int reg, const uint32_t t[7])
{
    /* t: (An) d16(An) d8(An,Xn) abs.w abs.l d16(PC) d8(PC,Xn) */
    switch (mode) {
    case 2: return t[0];
    case 5: return t[1];
    case 6: return t[2];
    default: return reg == 0 ? t[3] : reg == 1 ? t[4] : reg == 2 ? t[5] : t[6];
    }
}

static const uint32_t T_JMP[7] = { 8, 10, 14, 10, 12, 10, 14 };
static const uint32_t T_JSR[7] = { 16, 18, 22, 18, 20, 18, 22 };
static const uint32_t T_LEA[7] = { 4, 8, 12, 8, 12, 8, 12 };
static const uint32_t T_PEA[7] = { 12, 16, 20, 16, 20, 16, 20 };

static void op_movem(X *x, unsigned op)
{
    M68K *c = x->c;
    int to_reg = (op >> 10) & 1;
    int sz = (op & 0x40) ? 4 : 2;
    int mode = (op >> 3) & 7, reg = op & 7;
    uint32_t mask = fetch16(x);
    unsigned per = sz == 4 ? 8 : 4;
    unsigned n = 0;
    if (to_reg) {
        if (!(mode_bit(mode, reg) & (C_CTRL | M_POST))) ILLEGAL();
        uint32_t a;
        if (mode == 3) a = c->a[reg];
        else { EA e; ea_get(x, mode, reg, sz, &e); a = e.addr; }
        for (int i = 0; i < 16; i++) {
            if (!(mask & (1u << i))) continue;
            uint32_t v = sz == 4 ? rl(x, a) : (uint32_t)(int32_t)(int16_t)rw(x, a);
            if (i < 8) c->d[i] = v; else c->a[i - 8] = v;
            a += (uint32_t)sz;
            n++;
        }
        if (mode == 3) c->a[reg] = a;
        static const uint32_t base[7] = { 12, 16, 18, 16, 20, 16, 18 };
        x->cyc += (mode == 3 ? 12 : ctrl_time(mode, reg, base)) + per * n;
    } else {
        if (!(mode_bit(mode, reg) & ((C_CTRL & C_MEMALT) | M_PRE))) ILLEGAL();
        if (mode == 4) {
            /* -(An): the list is reversed (bit 0 = A7); An is stored with
             * its value before the instruction */
            uint32_t start = c->a[reg], a = start;
            for (int i = 0; i < 16; i++) {
                if (!(mask & (1u << i))) continue;
                int r = 15 - i;
                uint32_t v = r < 8 ? c->d[r] : (r - 8 == reg ? start : c->a[r - 8]);
                a -= (uint32_t)sz;
                wsz(x, a, sz, v);
                n++;
            }
            c->a[reg] = a;
            x->cyc += 8 + per * n;
        } else {
            EA e;
            ea_get(x, mode, reg, sz, &e);
            uint32_t a = e.addr;
            for (int i = 0; i < 16; i++) {
                if (!(mask & (1u << i))) continue;
                wsz(x, a, sz, i < 8 ? c->d[i] : c->a[i - 8]);
                a += (uint32_t)sz;
                n++;
            }
            static const uint32_t base[7] = { 8, 12, 14, 12, 16, 0, 0 };
            x->cyc += ctrl_time(mode, reg, base) + per * n;
        }
    }
}

static uint32_t bcd_add(M68K *c, uint32_t s, uint32_t d)
{
    unsigned xb = (c->sr & XF) ? 1 : 0;
    unsigned lo = (s & 15) + (d & 15) + xb;
    unsigned r = (s & 0xF0) + (d & 0xF0) + lo;
    if (lo > 9) r += 6;
    int carry = 0;
    if (r > 0x99) { r += 0x60; carry = 1; }
    r &= 0xFF;
    unsigned f = (carry ? (CF | XF) : 0) | (r & 0x80 ? NF : 0);
    set_ccr(c, f, CF | XF | NF | VF);
    if (r) set_ccr(c, 0, ZF);
    return r;
}

/* d - s - X */
static uint32_t bcd_sub(M68K *c, uint32_t s, uint32_t d)
{
    unsigned xb = (c->sr & XF) ? 1 : 0;
    int lo = (int)(d & 15) - (int)(s & 15) - (int)xb;
    int r = (int)(d & 0xF0) - (int)(s & 0xF0) + lo;
    if (lo < 0) r -= 6;
    int borrow = 0;
    if (r < 0) { r -= 0x60; borrow = 1; }
    r &= 0xFF;
    unsigned f = (borrow ? (CF | XF) : 0) | (r & 0x80 ? NF : 0);
    set_ccr(c, f, CF | XF | NF | VF);
    if (r) set_ccr(c, 0, ZF);
    return (uint32_t)r;
}

static void op_group4(X *x, unsigned op)
{
    M68K *c = x->c;
    int mode = (op >> 3) & 7, reg = op & 7;
    unsigned b11_8 = (op >> 8) & 15, b7_6 = (op >> 6) & 3;

    if (op & 0x100) {
        if (b7_6 == 3) {                       /* LEA */
            NEED(C_CTRL);
            EA e; ea_get(x, mode, reg, 4, &e);
            c->a[(op >> 9) & 7] = e.addr;
            x->cyc += ctrl_time(mode, reg, T_LEA);
            return;
        }
        if (b7_6 == 2) {                       /* CHK.W */
            NEED(C_DATA);
            EA e; ea_get(x, mode, reg, 2, &e);
            int32_t bound = (int16_t)ea_read(x, &e, 2);
            int32_t v = (int16_t)c->d[(op >> 9) & 7];
            uint32_t et = ea_time(mode, reg, 2);
            if (v < 0) { set_ccr(c, NF, NF); exception(x, M68K_VEC_CHK, c->pc, 40 + et); return; }
            if (v > bound) { set_ccr(c, 0, NF); exception(x, M68K_VEC_CHK, c->pc, 40 + et); return; }
            x->cyc += 10 + et;
            return;
        }
        ILLEGAL();
    }

    switch (b11_8) {
    case 0x0: case 0x2: case 0x4: case 0x6: {
        if (b7_6 == 3) {
            if (b11_8 == 0x0) {                /* MOVE from SR */
                NEED(C_DATAALT);
                EA e; ea_get(x, mode, reg, 2, &e);
                ea_write(x, &e, 2, c->sr);
                x->cyc += mode == 0 ? 6 : 8 + ea_time(mode, reg, 2);
                return;
            }
            if (b11_8 == 0x2) ILLEGAL();
            NEED(C_DATA);                      /* MOVE to CCR / SR */
            if (b11_8 == 0x6) PRIV();
            EA e; ea_get(x, mode, reg, 2, &e);
            uint32_t v = ea_read(x, &e, 2);
            if (b11_8 == 0x4) m68k_set_sr(c, (uint16_t)((c->sr & 0xFF00) | (v & 0xFF)));
            else m68k_set_sr(c, (uint16_t)v);
            x->cyc += 12 + ea_time(mode, reg, 2);
            return;
        }
        int sz = size2(b7_6);
        NEED(C_DATAALT);
        EA e; ea_get(x, mode, reg, sz, &e);
        uint32_t d = ea_read(x, &e, sz), r;
        switch (b11_8) {
        case 0x0: r = do_sub(c, d, 0, sz, (c->sr & XF) ? 1 : 0, 1, 1); break;   /* NEGX */
        case 0x2: r = 0; set_ccr(c, ZF, NF | ZF | VF | CF); break;               /* CLR */
        case 0x4: r = do_sub(c, d, 0, sz, 0, 1, 0); break;                        /* NEG */
        default: r = ~d; flags_logic(c, r, sz); break;                            /* NOT */
        }
        ea_write(x, &e, sz, r);
        if (mode == 0) x->cyc += sz == 4 ? 6 : 4;
        else x->cyc += (sz == 4 ? 12 : 8) + ea_time(mode, reg, sz);
        return;
    }
    case 0x8:
        if (b7_6 == 0) {                       /* NBCD */
            NEED(C_DATAALT);
            EA e; ea_get(x, mode, reg, 1, &e);
            uint32_t r = bcd_sub(c, ea_read(x, &e, 1), 0);
            ea_write(x, &e, 1, r);
            x->cyc += mode == 0 ? 6 : 8 + ea_time(mode, reg, 1);
            return;
        }
        if (b7_6 == 1) {
            if (mode == 0) {                   /* SWAP */
                uint32_t v = c->d[reg];
                v = (v >> 16) | (v << 16);
                c->d[reg] = v;
                flags_logic(c, v, 4);
                x->cyc += 4;
                return;
            }
            NEED(C_CTRL);                      /* PEA */
            EA e; ea_get(x, mode, reg, 4, &e);
            push32(x, e.addr);
            x->cyc += ctrl_time(mode, reg, T_PEA);
            return;
        }
        if (mode == 0) {                       /* EXT */
            if (b7_6 == 2) {
                uint32_t v = (uint32_t)(int32_t)(int8_t)c->d[reg] & 0xFFFF;
                c->d[reg] = (c->d[reg] & 0xFFFF0000u) | v;
                flags_logic(c, v, 2);
            } else {
                c->d[reg] = (uint32_t)(int32_t)(int16_t)c->d[reg];
                flags_logic(c, c->d[reg], 4);
            }
            x->cyc += 4;
            return;
        }
        op_movem(x, op);
        return;
    case 0xA:
        if (op == 0x4AFC) ILLEGAL();
        if (b7_6 == 3) {                       /* TAS */
            NEED(C_DATAALT);
            EA e; ea_get(x, mode, reg, 1, &e);
            uint32_t v = ea_read(x, &e, 1);
            flags_logic(c, v, 1);
            ea_write(x, &e, 1, v | 0x80);
            x->cyc += mode == 0 ? 4 : 14 + ea_time(mode, reg, 1);
            return;
        }
        {                                      /* TST */
            int sz = size2(b7_6);
            NEED(C_DATAALT);
            EA e; ea_get(x, mode, reg, sz, &e);
            flags_logic(c, ea_read(x, &e, sz), sz);
            x->cyc += 4 + ea_time(mode, reg, sz);
            return;
        }
    case 0xC:
        if (b7_6 >= 2) { op_movem(x, op); return; }
        ILLEGAL();
    case 0xE:
        if (b7_6 == 1) {
            unsigned sub = (op >> 3) & 7;
            switch (sub) {
            case 0: case 1:                    /* TRAP #n */
                exception(x, M68K_VEC_TRAP + (op & 15), c->pc, 34);
                return;
            case 2: {                          /* LINK */
                int32_t disp = (int16_t)fetch16(x);
                push32(x, c->a[reg]);
                c->a[reg] = c->a[7];
                c->a[7] += (uint32_t)disp;
                x->cyc += 16;
                return;
            }
            case 3:                            /* UNLK */
                c->a[7] = c->a[reg];
                c->a[reg] = pop32(x);
                x->cyc += 12;
                return;
            case 4: PRIV(); c->other_sp = c->a[reg]; x->cyc += 4; return;   /* MOVE An,USP */
            case 5: PRIV(); c->a[reg] = c->other_sp; x->cyc += 4; return;   /* MOVE USP,An */
            case 6:
                switch (reg) {
                case 0: PRIV(); x->cyc += 132; return;                     /* RESET */
                case 1: x->cyc += 4; return;                               /* NOP */
                case 2: {                                                  /* STOP */
                    PRIV();
                    uint32_t v = fetch16(x);
                    m68k_set_sr(c, (uint16_t)v);
                    c->stopped = 1;
                    x->cyc += 4;
                    return;
                }
                case 3: {                                                  /* RTE */
                    PRIV();
                    uint16_t sr = (uint16_t)pop16(x);
                    uint32_t pc = pop32(x);
                    m68k_set_sr(c, sr);
                    c->pc = pc;
                    x->cyc += 20;
                    return;
                }
                case 5: c->pc = pop32(x); x->cyc += 16; return;            /* RTS */
                case 6:                                                    /* TRAPV */
                    if (c->sr & VF) { exception(x, M68K_VEC_TRAPV, c->pc, 34); return; }
                    x->cyc += 4;
                    return;
                case 7: {                                                  /* RTR */
                    uint16_t ccr = (uint16_t)pop16(x);
                    c->pc = pop32(x);
                    m68k_set_sr(c, (uint16_t)((c->sr & 0xFF00) | (ccr & 0x1F)));
                    x->cyc += 20;
                    return;
                }
                default: ILLEGAL();
                }
            default: ILLEGAL();
            }
        }
        if (b7_6 == 2 || b7_6 == 3) {           /* JSR / JMP */
            NEED(C_CTRL);
            EA e; ea_get(x, mode, reg, 4, &e);
            if (b7_6 == 2) { push32(x, c->pc); x->cyc += ctrl_time(mode, reg, T_JSR); }
            else x->cyc += ctrl_time(mode, reg, T_JMP);
            c->pc = e.addr;
            return;
        }
        ILLEGAL();
    default:
        ILLEGAL();
    }
}

static void op_group5(X *x, unsigned op)
{
    M68K *c = x->c;
    int mode = (op >> 3) & 7, reg = op & 7;
    unsigned b7_6 = (op >> 6) & 3;
    if (b7_6 == 3) {
        unsigned cc = (op >> 8) & 15;
        if (mode == 1) {                         /* DBcc */
            int32_t disp = (int16_t)fetch16(x);
            uint32_t base = c->pc - 2;
            if (cond(c, cc)) { x->cyc += 12; return; }
            uint16_t cnt = (uint16_t)(c->d[reg] - 1);
            c->d[reg] = (c->d[reg] & 0xFFFF0000u) | cnt;
            if (cnt == 0xFFFF) { x->cyc += 14; return; }
            c->pc = base + (uint32_t)disp;
            x->cyc += 10;
            return;
        }
        NEED(C_DATAALT);                         /* Scc */
        EA e; ea_get(x, mode, reg, 1, &e);
        int t = cond(c, cc);
        if (mode != 0) (void)ea_read(x, &e, 1);   /* the 68000 reads before it writes */
        ea_write(x, &e, 1, t ? 0xFF : 0);
        x->cyc += mode == 0 ? (t ? 6 : 4) : 8 + ea_time(mode, reg, 1);
        return;
    }
    int sz = size2(b7_6);
    uint32_t q = (op >> 9) & 7;
    if (!q) q = 8;
    int sub = (op >> 8) & 1;
    if (mode == 1) {
        if (sz == 1) ILLEGAL();
        c->a[reg] = sub ? c->a[reg] - q : c->a[reg] + q;   /* no flags, whole register */
        x->cyc += 8;
        return;
    }
    NEED(C_DATAALT);
    EA e; ea_get(x, mode, reg, sz, &e);
    uint32_t d = ea_read(x, &e, sz);
    uint32_t r = sub ? do_sub(c, q, d, sz, 0, 1, 0) : do_add(c, q, d, sz, 0, 1, 0);
    ea_write(x, &e, sz, r);
    if (mode == 0) x->cyc += sz == 4 ? 8 : 4;
    else x->cyc += (sz == 4 ? 12 : 8) + ea_time(mode, reg, sz);
}

static void op_branch(X *x, unsigned op)
{
    M68K *c = x->c;
    unsigned cc = (op >> 8) & 15;
    uint32_t base = c->pc;
    int32_t disp = (int8_t)(op & 0xFF);
    int word = disp == 0;
    if (word) disp = (int16_t)fetch16(x);
    if (cc == 1) {                               /* BSR */
        push32(x, c->pc);
        c->pc = base + (uint32_t)disp;
        x->cyc += 18;
        return;
    }
    if (cond(c, cc)) { c->pc = base + (uint32_t)disp; x->cyc += 10; }
    else x->cyc += word ? 12 : 8;
}

/* OR/AND/ADD/SUB/CMP/EOR families with a data register */
static void op_alu(X *x, unsigned op, unsigned family)
{
    /* family: 0 OR, 1 AND, 2 ADD, 3 SUB, 4 CMP, 5 EOR */
    M68K *c = x->c;
    int mode = (op >> 3) & 7, reg = op & 7;
    int dn = (op >> 9) & 7;
    int sz = size2((op >> 6) & 3);
    int to_mem = (op >> 8) & 1;
    if (family == 4) to_mem = 0;
    if (family == 5) to_mem = 1;
    if (!to_mem) {
        unsigned ok = (family == 0 || family == 1) ? C_DATA : C_ALL;
        NEED(ok);
        if (sz == 1 && mode == 1) ILLEGAL();
        EA e; ea_get(x, mode, reg, sz, &e);
        uint32_t s = ea_read(x, &e, sz), d = c->d[dn], r;
        switch (family) {
        case 0: r = (d | s); flags_logic(c, r, sz); break;
        case 1: r = (d & s); flags_logic(c, r, sz); break;
        case 2: r = do_add(c, s, d, sz, 0, 1, 0); break;
        case 3: r = do_sub(c, s, d, sz, 0, 1, 0); break;
        default:
            do_sub(c, s, d, sz, 0, 0, 0);
            x->cyc += (sz == 4 ? 6 : 4) + ea_time(mode, reg, sz);
            return;
        }
        c->d[dn] = (d & ~szmask(sz)) | (r & szmask(sz));
        if (sz == 4) x->cyc += ((mode == 0 || mode == 1 || (mode == 7 && reg == 4)) ? 8 : 6) + ea_time(mode, reg, sz);
        else x->cyc += 4 + ea_time(mode, reg, sz);
        return;
    }
    if (family == 5) {
        if (!(mode_bit(mode, reg) & C_DATAALT)) ILLEGAL();
    } else if (!(mode_bit(mode, reg) & C_MEMALT)) ILLEGAL();
    EA e; ea_get(x, mode, reg, sz, &e);
    uint32_t d = ea_read(x, &e, sz), s = c->d[dn], r;
    switch (family) {
    case 0: r = d | s; flags_logic(c, r, sz); break;
    case 1: r = d & s; flags_logic(c, r, sz); break;
    case 2: r = do_add(c, s, d, sz, 0, 1, 0); break;
    case 3: r = do_sub(c, s, d, sz, 0, 1, 0); break;
    default: r = d ^ s; flags_logic(c, r, sz); break;
    }
    ea_write(x, &e, sz, r);
    if (mode == 0) x->cyc += sz == 4 ? 8 : 4;                 /* EOR Dn,Dn */
    else x->cyc += (sz == 4 ? 12 : 8) + ea_time(mode, reg, sz);
}

/* ADDA SUBA CMPA */
static void op_addr(X *x, unsigned op, unsigned family)
{
    M68K *c = x->c;
    int mode = (op >> 3) & 7, reg = op & 7;
    int an = (op >> 9) & 7;
    int sz = (op & 0x100) ? 4 : 2;
    if (!mode_bit(mode, reg)) ILLEGAL();
    EA e; ea_get(x, mode, reg, sz, &e);
    uint32_t s = sext(ea_read(x, &e, sz), sz);
    uint32_t et = ea_time(mode, reg, sz);
    if (family == 4) {                               /* CMPA: 32-bit compare */
        do_sub(c, s, c->a[an], 4, 0, 0, 0);
        x->cyc += 6 + et;
        return;
    }
    c->a[an] = family == 2 ? c->a[an] + s : c->a[an] - s;
    if (sz == 2) x->cyc += 8 + et;
    else x->cyc += ((mode == 0 || mode == 1 || (mode == 7 && reg == 4)) ? 8 : 6) + et;
}

/* ADDX SUBX ABCD SBCD (register or -(An) pairs) and CMPM */
static void op_x(X *x, unsigned op, unsigned family)
{
    /* family: 2 ADDX, 3 SUBX, 6 ABCD, 7 SBCD */
    M68K *c = x->c;
    int ry = op & 7, rx = (op >> 9) & 7;
    int mem = (op >> 3) & 1;
    int sz = (family >= 6) ? 1 : size2((op >> 6) & 3);
    uint32_t s, d, r;
    unsigned xb = (c->sr & XF) ? 1 : 0;
    if (!mem) {
        s = c->d[ry] & szmask(sz);
        d = c->d[rx] & szmask(sz);
    } else {
        c->a[ry] -= step_of(ry, sz);
        s = rsz(x, c->a[ry], sz);
        c->a[rx] -= step_of(rx, sz);
        d = rsz(x, c->a[rx], sz);
    }
    switch (family) {
    case 2: r = do_add(c, s, d, sz, (int)xb, 1, 1); break;
    case 3: r = do_sub(c, s, d, sz, (int)xb, 1, 1); break;
    case 6: r = bcd_add(c, s, d); break;
    default: r = bcd_sub(c, s, d); break;
    }
    if (!mem) {
        c->d[rx] = (c->d[rx] & ~szmask(sz)) | (r & szmask(sz));
        x->cyc += family >= 6 ? 6 : (sz == 4 ? 8 : 4);
    } else {
        wsz(x, c->a[rx], sz, r);
        x->cyc += family >= 6 ? 18 : (sz == 4 ? 30 : 18);
    }
}

static void op_cmpm(X *x, unsigned op)
{
    M68K *c = x->c;
    int ay = op & 7, ax = (op >> 9) & 7;
    int sz = size2((op >> 6) & 3);
    uint32_t s = rsz(x, c->a[ay], sz);
    c->a[ay] += step_of(ay, sz);
    uint32_t d = rsz(x, c->a[ax], sz);
    c->a[ax] += step_of(ax, sz);
    do_sub(c, s, d, sz, 0, 0, 0);
    x->cyc += sz == 4 ? 20 : 12;
}

static unsigned popcount16(uint32_t v)
{
    unsigned n = 0;
    for (v &= 0xFFFF; v; v &= v - 1) n++;
    return n;
}

static void op_mul(X *x, unsigned op, int sign)
{
    M68K *c = x->c;
    int mode = (op >> 3) & 7, reg = op & 7, dn = (op >> 9) & 7;
    NEED(C_DATA);
    EA e; ea_get(x, mode, reg, 2, &e);
    uint32_t s = ea_read(x, &e, 2), r;
    unsigned n;
    if (sign) {
        r = (uint32_t)((int32_t)(int16_t)s * (int32_t)(int16_t)c->d[dn]);
        n = popcount16((s ^ (s << 1)) & 0xFFFF);   /* 10 or 01 pairs in s:0 */
    } else {
        r = (s & 0xFFFF) * (c->d[dn] & 0xFFFF);
        n = popcount16(s);
    }
    c->d[dn] = r;
    flags_logic(c, r, 4);
    x->cyc += 38 + 2 * n + ea_time(mode, reg, 2);
}

static void op_div(X *x, unsigned op, int sign)
{
    M68K *c = x->c;
    int mode = (op >> 3) & 7, reg = op & 7, dn = (op >> 9) & 7;
    NEED(C_DATA);
    EA e; ea_get(x, mode, reg, 2, &e);
    uint32_t s = ea_read(x, &e, 2);
    uint32_t et = ea_time(mode, reg, 2);
    if ((s & 0xFFFF) == 0) {
        set_ccr(c, 0, CF);
        exception(x, M68K_VEC_ZERO_DIVIDE, c->pc, 38 + et);
        return;
    }
    if (sign) {
        int32_t dv = (int32_t)c->d[dn], sv = (int16_t)s;
        int64_t q = (int64_t)dv / sv, rm = (int64_t)dv % sv;
        if (q > 32767 || q < -32768) set_ccr(c, NF | VF, NF | ZF | VF | CF);
        else {
            c->d[dn] = ((uint32_t)rm << 16) | ((uint32_t)q & 0xFFFF);
            flags_logic(c, (uint32_t)q, 2);
        }
        x->cyc += 158 + et;
    } else {
        uint32_t dv = c->d[dn], sv = s & 0xFFFF;
        uint32_t q = dv / sv, rm = dv % sv;
        if (q > 0xFFFF) set_ccr(c, NF | VF, NF | ZF | VF | CF);
        else {
            c->d[dn] = (rm << 16) | q;
            flags_logic(c, q, 2);
        }
        x->cyc += 140 + et;
    }
}

static void op_exg(X *x, unsigned op)
{
    M68K *c = x->c;
    int rx = (op >> 9) & 7, ry = op & 7;
    unsigned m = (op >> 3) & 0x1F;
    uint32_t t;
    if (m == 0x08) { t = c->d[rx]; c->d[rx] = c->d[ry]; c->d[ry] = t; }
    else if (m == 0x09) { t = c->a[rx]; c->a[rx] = c->a[ry]; c->a[ry] = t; }
    else if (m == 0x11) { t = c->d[rx]; c->d[rx] = c->a[ry]; c->a[ry] = t; }
    else { exception(x, M68K_VEC_ILLEGAL, c->inst_pc, 34); return; }
    x->cyc += 6;
}

/* one shift/rotate of v (size sz) by cnt; kind 0 AS, 1 LS, 2 ROX, 3 RO */
static uint32_t shift(M68K *c, unsigned kind, int left, uint32_t v, int sz, unsigned cnt)
{
    uint32_t m = szmask(sz), msb = szmsb(sz);
    unsigned bits = (unsigned)sz * 8;
    v &= m;
    unsigned f = c->sr & XF;
    unsigned xb = (c->sr & XF) ? 1 : 0;
    int carry = 0, vflag = 0;
    if (cnt == 0) {
        unsigned cf = (kind == 2 && xb) ? CF : 0;
        set_ccr(c, cf | (v & msb ? NF : 0) | (v ? 0 : ZF), NF | ZF | VF | CF);
        return v;
    }
    for (unsigned i = 0; i < cnt; i++) {
        if (left) {
            carry = (v & msb) != 0;
            uint32_t in = kind == 2 ? xb : kind == 3 ? (uint32_t)carry : 0;
            uint32_t nv = ((v << 1) | in) & m;
            if (kind == 0 && ((nv ^ v) & msb)) vflag = 1;
            v = nv;
        } else {
            carry = v & 1;
            uint32_t in;
            if (kind == 0) in = v & msb;
            else if (kind == 1) in = 0;
            else if (kind == 2) in = xb ? msb : 0;
            else in = carry ? msb : 0;
            v = ((v >> 1) | in) & m;
        }
        if (kind == 2) xb = (unsigned)carry;
    }
    (void)bits;
    f = 0;
    if (carry) f |= CF;
    unsigned which = NF | ZF | VF | CF;
    if (kind != 3) { which |= XF; if (carry) f |= XF; }
    if (vflag) f |= VF;
    if (v & msb) f |= NF;
    if (!v) f |= ZF;
    set_ccr(c, f, which);
    return v;
}

static void op_shift(X *x, unsigned op)
{
    M68K *c = x->c;
    int left = (op >> 8) & 1;
    if (((op >> 6) & 3) == 3) {
        /* memory, word, by one */
        int mode = (op >> 3) & 7, reg = op & 7;
        unsigned kind = (op >> 9) & 7;
        if (kind > 3) ILLEGAL();
        NEED(C_MEMALT);
        EA e; ea_get(x, mode, reg, 2, &e);
        uint32_t r = shift(c, kind, left, ea_read(x, &e, 2), 2, 1);
        ea_write(x, &e, 2, r);
        x->cyc += 8 + ea_time(mode, reg, 2);
        return;
    }
    int sz = size2((op >> 6) & 3);
    unsigned kind = (op >> 3) & 3;
    int dn = op & 7;
    unsigned cnt = (op >> 9) & 7;
    if (op & 0x20) cnt = c->d[cnt] & 63;
    else if (!cnt) cnt = 8;
    uint32_t r = shift(c, kind, left, c->d[dn], sz, cnt);
    c->d[dn] = (c->d[dn] & ~szmask(sz)) | r;
    x->cyc += (sz == 4 ? 8 : 6) + 2 * cnt;
}

static void execute(X *x, unsigned op)
{
    M68K *c = x->c;
    switch (op >> 12) {
    case 0x0:
        if (op & 0x100) {
            if (((op >> 3) & 7) == 1) op_movep(x, op);
            else op_bit(x, op, 1);
        } else if (((op >> 9) & 7) == 4) op_bit(x, op, 0);
        else op_imm(x, op);
        return;
    case 0x1: case 0x2: case 0x3: op_move(x, op); return;
    case 0x4: op_group4(x, op); return;
    case 0x5: op_group5(x, op); return;
    case 0x6: op_branch(x, op); return;
    case 0x7:
        if (op & 0x100) ILLEGAL();
        c->d[(op >> 9) & 7] = (uint32_t)(int32_t)(int8_t)op;
        flags_logic(c, c->d[(op >> 9) & 7], 4);
        x->cyc += 4;
        return;
    case 0x8:
        if ((op & 0x1C0) == 0x0C0) op_div(x, op, 0);
        else if ((op & 0x1C0) == 0x1C0) op_div(x, op, 1);
        else if ((op & 0x1F0) == 0x100) op_x(x, op, 7);
        else op_alu(x, op, 0);
        return;
    case 0x9: case 0xD: {
        unsigned fam = (op >> 12) == 0xD ? 2 : 3;
        if ((op & 0xC0) == 0xC0) op_addr(x, op, fam);
        else if ((op & 0x130) == 0x100) op_x(x, op, fam);
        else op_alu(x, op, fam);
        return;
    }
    case 0xA: exception(x, M68K_VEC_LINE_A, c->inst_pc, 34); return;
    case 0xB:
        if ((op & 0xC0) == 0xC0) op_addr(x, op, 4);
        else if (op & 0x100) {
            if (((op >> 3) & 7) == 1) op_cmpm(x, op);
            else op_alu(x, op, 5);
        } else op_alu(x, op, 4);
        return;
    case 0xC:
        if ((op & 0x1C0) == 0x0C0) op_mul(x, op, 0);
        else if ((op & 0x1C0) == 0x1C0) op_mul(x, op, 1);
        else if ((op & 0x1F0) == 0x100) op_x(x, op, 6);
        else if ((op & 0x130) == 0x100) op_exg(x, op);
        else op_alu(x, op, 1);
        return;
    case 0xE: op_shift(x, op); return;
    default: exception(x, M68K_VEC_LINE_F, c->inst_pc, 34); return;
    }
}

/* ---- running ---- */

static void group0(X *x)
{
    M68K *c = x->c;
    uint16_t old = c->sr;
    c->in_group0 = 1;
    x->exc = 1;
    m68k_set_sr(c, (uint16_t)((c->sr | M68K_SR_S) & ~M68K_SR_T));
    push32(x, c->inst_pc + 2);
    push16(x, old);
    push16(x, c->ir);
    push32(x, c->fault_addr);
    push16(x, c->fault_status);
    c->pc = rl(x, M68K_VEC_ADDR_ERROR * 4u);
    /* the handler's first fetch is part of the exception: an odd handler
     * address is a second address error, and the CPU halts */
    if (c->pc & 1) { c->halted = 1; c->in_group0 = 0; x->exc = 0; c->exceptions++; return; }
    c->in_group0 = 0;
    x->exc = 0;
    c->stopped = 0;
    c->exceptions++;
}

uint32_t m68k_step(M68K *c, const M68KBus *b)
{
    X x;
    x.c = c; x.b = b; x.cyc = 0; x.exc = 0;
    if (c->halted) return 0;
    int r = _setjmp(x.jb);
    if (r == 2) { c->in_group0 = 0; return x.cyc; }   /* halted */
    if (r == 1) {
        x.cyc = 50;
        x.exc = 1;
        if (_setjmp(x.jb)) { c->in_group0 = 0; c->halted = 1; return x.cyc; }
        group0(&x);
        c->cycles += x.cyc;
        return x.cyc;
    }
    /* interrupts are taken between instructions */
    unsigned mask = (c->sr >> 8) & 7;
    if (c->nmi || c->ipl > mask) {
        unsigned level = c->nmi ? 7 : c->ipl;
        c->nmi = 0;
        c->inst_pc = c->pc;
        interrupt(&x, level);
        c->cycles += x.cyc;
        return x.cyc;
    }
    if (c->stopped) return 0;
    int trace = (c->sr & M68K_SR_T) != 0;
    c->inst_pc = c->pc;
    c->ir = (uint16_t)fetch16(&x);
    uint32_t before = c->exceptions;
    execute(&x, c->ir);
    /* RESET where its line also resets the CPU (the Saturn's sound board) */
    if (c->ir == 0x4E70 && b->reset_loop && c->exceptions == before) {
        c->cycles += x.cyc;
        m68k_reset(c, b);
        return x.cyc + 40;
    }
    /* trace after an instruction that did not itself take an exception
     * (TRAP, CHK, ... are traced after their handler's first state) */
    if (trace && c->exceptions == before) exception(&x, M68K_VEC_TRACE, c->pc, 34);
    c->cycles += x.cyc;
    return x.cyc;
}

void m68k_run(M68K *c, const M68KBus *b, uint64_t until)
{
    while (c->cycles < until) {
        if (c->halted) { c->cycles = until; return; }
        uint32_t n = m68k_step(c, b);
        if (!n) {
            /* stopped with no interrupt to take */
            c->cycles = until;
            return;
        }
    }
}

void m68k_set_ipl(M68K *c, unsigned level)
{
    level &= 7;
    if (level == 7 && c->ipl != 7) c->nmi = 1;
    c->ipl = (uint8_t)level;
}

void m68k_hold(M68K *c)
{
    c->halted = 1;
    c->stopped = 0;
}

void m68k_reset(M68K *c, const M68KBus *b)
{
    uint64_t cyc = c->cycles;
    uint8_t ipl = c->ipl;
    uint32_t exc = c->exceptions;
    memset(c, 0, sizeof *c);
    c->cycles = cyc;
    c->ipl = ipl;
    c->exceptions = exc;
    c->sr = 0x2700;
    X x;
    x.c = c; x.b = b; x.cyc = 0; x.exc = 1;
    if (_setjmp(x.jb)) { c->halted = 1; return; }
    c->in_group0 = 1;         /* an address error here halts */
    c->a[7] = rl(&x, 0);
    c->pc = rl(&x, 4);
    c->in_group0 = 0;
    c->cycles += 40;
}
