/* SH-2 (SH7604) instruction table.
 *
 * Every SH-2 instruction form appears exactly once in sh2_isa_table. The
 * decoder, the disassembler and the assembler are all driven by it, so they
 * cannot disagree with each other.
 *
 * Bit patterns use one character per bit, most significant first:
 *   '0' '1'  fixed bits
 *   'n'      destination register field (Rn)
 *   'm'      source register field (Rm)
 *   'd'      displacement (scaled by the operand size, or a branch offset)
 *   'i'      immediate
 *
 * Operand syntax is a template. Placeholders are Rn, Rm, disp, imm and
 * label; everything else (R0, PC, GBR, SR, "@", "(", "+", ...) is literal.
 */
#ifndef SH2_ISA_H
#define SH2_ISA_H

#include <stdint.h>

typedef enum {
    OP_MOV_I, OP_MOVW_PC, OP_MOVL_PC, OP_MOV,
    OP_MOVB_S, OP_MOVW_S, OP_MOVL_S,          /* Rm,@Rn        */
    OP_MOVB_L, OP_MOVW_L, OP_MOVL_L,          /* @Rm,Rn        */
    OP_MOVB_M, OP_MOVW_M, OP_MOVL_M,          /* Rm,@-Rn       */
    OP_MOVB_P, OP_MOVW_P, OP_MOVL_P,          /* @Rm+,Rn       */
    OP_MOVB_S4, OP_MOVW_S4, OP_MOVL_S4,       /* ...,@(disp,Rn) */
    OP_MOVB_L4, OP_MOVW_L4, OP_MOVL_L4,       /* @(disp,Rm),... */
    OP_MOVB_S0, OP_MOVW_S0, OP_MOVL_S0,       /* Rm,@(R0,Rn)   */
    OP_MOVB_L0, OP_MOVW_L0, OP_MOVL_L0,       /* @(R0,Rm),Rn   */
    OP_MOVB_SG, OP_MOVW_SG, OP_MOVL_SG,       /* R0,@(disp,GBR) */
    OP_MOVB_LG, OP_MOVW_LG, OP_MOVL_LG,       /* @(disp,GBR),R0 */
    OP_MOVA, OP_MOVT, OP_SWAPB, OP_SWAPW, OP_XTRCT,

    OP_ADD, OP_ADD_I, OP_ADDC, OP_ADDV, OP_CMPEQ_I, OP_CMPEQ, OP_CMPHS,
    OP_CMPGE, OP_CMPHI, OP_CMPGT, OP_CMPPZ, OP_CMPPL, OP_CMPSTR, OP_DIV1,
    OP_DIV0S, OP_DIV0U, OP_DMULS, OP_DMULU, OP_DT, OP_EXTSB, OP_EXTSW,
    OP_EXTUB, OP_EXTUW, OP_MACL, OP_MACW, OP_MULL, OP_MULSW, OP_MULUW,
    OP_NEG, OP_NEGC, OP_SUB, OP_SUBC, OP_SUBV,

    OP_AND, OP_AND_I, OP_ANDB, OP_NOT, OP_OR, OP_OR_I, OP_ORB, OP_TAS,
    OP_TST, OP_TST_I, OP_TSTB, OP_XOR, OP_XOR_I, OP_XORB,

    OP_ROTL, OP_ROTR, OP_ROTCL, OP_ROTCR, OP_SHAL, OP_SHAR, OP_SHLL,
    OP_SHLR, OP_SHLL2, OP_SHLR2, OP_SHLL8, OP_SHLR8, OP_SHLL16, OP_SHLR16,

    OP_BF, OP_BFS, OP_BT, OP_BTS, OP_BRA, OP_BRAF, OP_BSR, OP_BSRF,
    OP_JMP, OP_JSR, OP_RTS,

    OP_CLRMAC, OP_CLRT, OP_LDC_SR, OP_LDC_GBR, OP_LDC_VBR,
    OP_LDCL_SR, OP_LDCL_GBR, OP_LDCL_VBR,
    OP_LDS_MACH, OP_LDS_MACL, OP_LDS_PR,
    OP_LDSL_MACH, OP_LDSL_MACL, OP_LDSL_PR,
    OP_NOP, OP_RTE, OP_SETT, OP_SLEEP,
    OP_STC_SR, OP_STC_GBR, OP_STC_VBR,
    OP_STCL_SR, OP_STCL_GBR, OP_STCL_VBR,
    OP_STS_MACH, OP_STS_MACL, OP_STS_PR,
    OP_STSL_MACH, OP_STSL_MACL, OP_STSL_PR,
    OP_TRAPA,

    OP_COUNT
} SH2Op;

/* flags */
#define SH2F_DELAYED   0x01  /* has a delay slot                          */
#define SH2F_BRANCH    0x02  /* changes the flow of control               */
#define SH2F_SIMM      0x04  /* immediate is signed                       */
#define SH2F_COND      0x08  /* conditional branch                        */
#define SH2F_SLOTILL   0x10  /* illegal in a delay slot                   */
#define SH2F_CALL      0x20  /* writes PR (bsr, bsrf, jsr)                */
#define SH2F_MEM       0x40  /* reads or writes memory through the bus,
                                not counting PC-relative literal loads
                                (set by sh2_isa_init; see plans/03)       */

typedef struct {
    SH2Op       op;
    const char *mnem;
    const char *syntax;
    const char *bits;
    uint8_t     cycles;   /* issue cycles; for conditional branches: not taken */
    uint8_t     taken;    /* cycles when a conditional branch is taken (0 = n/a) */
    uint8_t     size;     /* operand size in bytes used to scale disp (1/2/4)   */
    uint8_t     flags;
    uint16_t    mask;     /* filled by sh2_isa_init() */
    uint16_t    match;
} SH2Insn;

extern SH2Insn sh2_isa_table[];
extern const int sh2_isa_count;

/* Build masks and the 64K decode table. Safe to call more than once. */
void sh2_isa_init(void);

/* Decode one opcode; NULL if it is not a valid SH-2 instruction. */
const SH2Insn *sh2_decode(uint16_t opcode);

/* Field helpers */
static inline int sh2_n(uint16_t op) { return (op >> 8) & 15; }
static inline int sh2_m(uint16_t op) { return (op >> 4) & 15; }

/* Value of the field marked by letter c ('d' or 'i') in the given entry,
 * as raw unsigned bits, and its width in bits. */
uint32_t sh2_field(const SH2Insn *in, uint16_t op, char c, int *width);

/* Disassemble. pc is the address of the instruction (used for branch
 * targets). Output can be fed back to the assembler at the same address. */
void sh2_disasm(uint16_t op, uint32_t pc, char *buf, int buflen);

/* Pipeline (plans/18): a register loaded from memory and used by the very
 * next instruction costs 1 more cycle (SH7604). sh2_loads gives the
 * general register an instruction loads from memory (-1: none);
 * sh2_reads the general registers it reads, one bit each. */
static inline int sh2_loads(const SH2Insn *in, uint16_t op)
{
    switch (in->op) {
    case OP_MOVW_PC: case OP_MOVL_PC:
    case OP_MOVB_L: case OP_MOVW_L: case OP_MOVL_L:
    case OP_MOVB_P: case OP_MOVW_P: case OP_MOVL_P:
    case OP_MOVL_L4: case OP_MOVB_L0: case OP_MOVW_L0: case OP_MOVL_L0:
        return sh2_n(op);
    case OP_MOVB_L4: case OP_MOVW_L4:
    case OP_MOVB_LG: case OP_MOVW_LG: case OP_MOVL_LG:
        return 0;
    default:
        return -1;
    }
}

static inline uint32_t sh2_reads(const SH2Insn *in, uint16_t op)
{
    uint32_t n = 1u << sh2_n(op), m = 1u << sh2_m(op), r0 = 1u;
    switch (in->op) {
    case OP_MOV_I: case OP_MOVW_PC: case OP_MOVL_PC: case OP_MOVA: case OP_MOVT:
    case OP_MOVB_LG: case OP_MOVW_LG: case OP_MOVL_LG:
    case OP_DIV0U: case OP_CLRMAC: case OP_CLRT: case OP_SETT: case OP_NOP: case OP_SLEEP:
    case OP_STC_SR: case OP_STC_GBR: case OP_STC_VBR:
    case OP_STS_MACH: case OP_STS_MACL: case OP_STS_PR:
    case OP_BF: case OP_BFS: case OP_BT: case OP_BTS: case OP_BRA: case OP_BSR: case OP_RTS:
        return 0;
    case OP_MOV: case OP_SWAPB: case OP_SWAPW: case OP_EXTSB: case OP_EXTSW: case OP_EXTUB:
    case OP_EXTUW: case OP_NEG: case OP_NOT:
    case OP_MOVB_L: case OP_MOVW_L: case OP_MOVL_L: case OP_MOVB_P: case OP_MOVW_P: case OP_MOVL_P:
    case OP_MOVB_L4: case OP_MOVW_L4: case OP_MOVL_L4:
        return m;
    case OP_NEGC:
        return m;
    case OP_MOVB_S4: case OP_MOVW_S4:             /* R0,@(disp,Rn): Rn in the m field */
        return m | r0;
    case OP_MOVB_S0: case OP_MOVW_S0: case OP_MOVL_S0:
        return n | m | r0;
    case OP_MOVB_L0: case OP_MOVW_L0: case OP_MOVL_L0:
        return m | r0;
    case OP_MOVB_SG: case OP_MOVW_SG: case OP_MOVL_SG:
    case OP_CMPEQ_I: case OP_AND_I: case OP_OR_I: case OP_XOR_I: case OP_TST_I:
    case OP_ANDB: case OP_ORB: case OP_XORB: case OP_TSTB:
        return r0;
    case OP_ADD_I: case OP_DT: case OP_CMPPZ: case OP_CMPPL: case OP_TAS:
    case OP_ROTL: case OP_ROTR: case OP_ROTCL: case OP_ROTCR: case OP_SHAL: case OP_SHAR:
    case OP_SHLL: case OP_SHLR: case OP_SHLL2: case OP_SHLR2: case OP_SHLL8: case OP_SHLR8:
    case OP_SHLL16: case OP_SHLR16:
    case OP_BRAF: case OP_BSRF: case OP_JMP: case OP_JSR:          /* Rm in the n field */
    case OP_LDC_SR: case OP_LDC_GBR: case OP_LDC_VBR: case OP_LDCL_SR: case OP_LDCL_GBR:
    case OP_LDCL_VBR: case OP_LDS_MACH: case OP_LDS_MACL: case OP_LDS_PR: case OP_LDSL_MACH:
    case OP_LDSL_MACL: case OP_LDSL_PR:
    case OP_STCL_SR: case OP_STCL_GBR: case OP_STCL_VBR: case OP_STSL_MACH: case OP_STSL_MACL:
    case OP_STSL_PR:
        return n;
    case OP_RTE: case OP_TRAPA:
        return 1u << 15;
    default:                                       /* two-register forms */
        return n | m;
    }
}

/* Effective address computations shared by tools (not the interpreter). */
static inline uint32_t sh2_branch_target(const SH2Insn *in, uint16_t op, uint32_t pc)
{
    int w; uint32_t d = sh2_field(in, op, 'd', &w);
    int32_t s = (int32_t)(d << (32 - w)) >> (32 - w);
    return pc + 4 + (uint32_t)(s * 2);
}

#endif
