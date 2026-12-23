/* SH-2 instruction table, decoder and disassembler. See sh2_isa.h. */
#include "sh2_isa.h"
#include <stdio.h>
#include <string.h>

#define D   SH2F_DELAYED
#define B   SH2F_BRANCH
#define S   SH2F_SIMM
#define C   SH2F_COND
#define SI  SH2F_SLOTILL
#define CL  SH2F_CALL

SH2Insn sh2_isa_table[] = {
    /* data transfer */
    { OP_MOV_I,    "mov",    "#imm,Rn",          "1110nnnniiiiiiii", 1, 0, 1, S, 0, 0 },
    { OP_MOVW_PC,  "mov.w",  "@(disp,PC),Rn",    "1001nnnndddddddd", 1, 0, 2, 0, 0, 0 },
    { OP_MOVL_PC,  "mov.l",  "@(disp,PC),Rn",    "1101nnnndddddddd", 1, 0, 4, 0, 0, 0 },
    { OP_MOV,      "mov",    "Rm,Rn",            "0110nnnnmmmm0011", 1, 0, 4, 0, 0, 0 },
    { OP_MOVB_S,   "mov.b",  "Rm,@Rn",           "0010nnnnmmmm0000", 1, 0, 1, 0, 0, 0 },
    { OP_MOVW_S,   "mov.w",  "Rm,@Rn",           "0010nnnnmmmm0001", 1, 0, 2, 0, 0, 0 },
    { OP_MOVL_S,   "mov.l",  "Rm,@Rn",           "0010nnnnmmmm0010", 1, 0, 4, 0, 0, 0 },
    { OP_MOVB_L,   "mov.b",  "@Rm,Rn",           "0110nnnnmmmm0000", 1, 0, 1, 0, 0, 0 },
    { OP_MOVW_L,   "mov.w",  "@Rm,Rn",           "0110nnnnmmmm0001", 1, 0, 2, 0, 0, 0 },
    { OP_MOVL_L,   "mov.l",  "@Rm,Rn",           "0110nnnnmmmm0010", 1, 0, 4, 0, 0, 0 },
    { OP_MOVB_M,   "mov.b",  "Rm,@-Rn",          "0010nnnnmmmm0100", 1, 0, 1, 0, 0, 0 },
    { OP_MOVW_M,   "mov.w",  "Rm,@-Rn",          "0010nnnnmmmm0101", 1, 0, 2, 0, 0, 0 },
    { OP_MOVL_M,   "mov.l",  "Rm,@-Rn",          "0010nnnnmmmm0110", 1, 0, 4, 0, 0, 0 },
    { OP_MOVB_P,   "mov.b",  "@Rm+,Rn",          "0110nnnnmmmm0100", 1, 0, 1, 0, 0, 0 },
    { OP_MOVW_P,   "mov.w",  "@Rm+,Rn",          "0110nnnnmmmm0101", 1, 0, 2, 0, 0, 0 },
    { OP_MOVL_P,   "mov.l",  "@Rm+,Rn",          "0110nnnnmmmm0110", 1, 0, 4, 0, 0, 0 },
    { OP_MOVB_S4,  "mov.b",  "R0,@(disp,Rn)",    "10000000nnnndddd", 1, 0, 1, 0, 0, 0 },
    { OP_MOVW_S4,  "mov.w",  "R0,@(disp,Rn)",    "10000001nnnndddd", 1, 0, 2, 0, 0, 0 },
    { OP_MOVL_S4,  "mov.l",  "Rm,@(disp,Rn)",    "0001nnnnmmmmdddd", 1, 0, 4, 0, 0, 0 },
    { OP_MOVB_L4,  "mov.b",  "@(disp,Rm),R0",    "10000100mmmmdddd", 1, 0, 1, 0, 0, 0 },
    { OP_MOVW_L4,  "mov.w",  "@(disp,Rm),R0",    "10000101mmmmdddd", 1, 0, 2, 0, 0, 0 },
    { OP_MOVL_L4,  "mov.l",  "@(disp,Rm),Rn",    "0101nnnnmmmmdddd", 1, 0, 4, 0, 0, 0 },
    { OP_MOVB_S0,  "mov.b",  "Rm,@(R0,Rn)",      "0000nnnnmmmm0100", 1, 0, 1, 0, 0, 0 },
    { OP_MOVW_S0,  "mov.w",  "Rm,@(R0,Rn)",      "0000nnnnmmmm0101", 1, 0, 2, 0, 0, 0 },
    { OP_MOVL_S0,  "mov.l",  "Rm,@(R0,Rn)",      "0000nnnnmmmm0110", 1, 0, 4, 0, 0, 0 },
    { OP_MOVB_L0,  "mov.b",  "@(R0,Rm),Rn",      "0000nnnnmmmm1100", 1, 0, 1, 0, 0, 0 },
    { OP_MOVW_L0,  "mov.w",  "@(R0,Rm),Rn",      "0000nnnnmmmm1101", 1, 0, 2, 0, 0, 0 },
    { OP_MOVL_L0,  "mov.l",  "@(R0,Rm),Rn",      "0000nnnnmmmm1110", 1, 0, 4, 0, 0, 0 },
    { OP_MOVB_SG,  "mov.b",  "R0,@(disp,GBR)",   "11000000dddddddd", 1, 0, 1, 0, 0, 0 },
    { OP_MOVW_SG,  "mov.w",  "R0,@(disp,GBR)",   "11000001dddddddd", 1, 0, 2, 0, 0, 0 },
    { OP_MOVL_SG,  "mov.l",  "R0,@(disp,GBR)",   "11000010dddddddd", 1, 0, 4, 0, 0, 0 },
    { OP_MOVB_LG,  "mov.b",  "@(disp,GBR),R0",   "11000100dddddddd", 1, 0, 1, 0, 0, 0 },
    { OP_MOVW_LG,  "mov.w",  "@(disp,GBR),R0",   "11000101dddddddd", 1, 0, 2, 0, 0, 0 },
    { OP_MOVL_LG,  "mov.l",  "@(disp,GBR),R0",   "11000110dddddddd", 1, 0, 4, 0, 0, 0 },
    { OP_MOVA,     "mova",   "@(disp,PC),R0",    "11000111dddddddd", 1, 0, 4, 0, 0, 0 },
    { OP_MOVT,     "movt",   "Rn",               "0000nnnn00101001", 1, 0, 4, 0, 0, 0 },
    { OP_SWAPB,    "swap.b", "Rm,Rn",            "0110nnnnmmmm1000", 1, 0, 4, 0, 0, 0 },
    { OP_SWAPW,    "swap.w", "Rm,Rn",            "0110nnnnmmmm1001", 1, 0, 4, 0, 0, 0 },
    { OP_XTRCT,    "xtrct",  "Rm,Rn",            "0010nnnnmmmm1101", 1, 0, 4, 0, 0, 0 },

    /* arithmetic */
    { OP_ADD,      "add",    "Rm,Rn",            "0011nnnnmmmm1100", 1, 0, 4, 0, 0, 0 },
    { OP_ADD_I,    "add",    "#imm,Rn",          "0111nnnniiiiiiii", 1, 0, 4, S, 0, 0 },
    { OP_ADDC,     "addc",   "Rm,Rn",            "0011nnnnmmmm1110", 1, 0, 4, 0, 0, 0 },
    { OP_ADDV,     "addv",   "Rm,Rn",            "0011nnnnmmmm1111", 1, 0, 4, 0, 0, 0 },
    { OP_CMPEQ_I,  "cmp/eq", "#imm,R0",          "10001000iiiiiiii", 1, 0, 4, S, 0, 0 },
    { OP_CMPEQ,    "cmp/eq", "Rm,Rn",            "0011nnnnmmmm0000", 1, 0, 4, 0, 0, 0 },
    { OP_CMPHS,    "cmp/hs", "Rm,Rn",            "0011nnnnmmmm0010", 1, 0, 4, 0, 0, 0 },
    { OP_CMPGE,    "cmp/ge", "Rm,Rn",            "0011nnnnmmmm0011", 1, 0, 4, 0, 0, 0 },
    { OP_CMPHI,    "cmp/hi", "Rm,Rn",            "0011nnnnmmmm0110", 1, 0, 4, 0, 0, 0 },
    { OP_CMPGT,    "cmp/gt", "Rm,Rn",            "0011nnnnmmmm0111", 1, 0, 4, 0, 0, 0 },
    { OP_CMPPZ,    "cmp/pz", "Rn",               "0100nnnn00010001", 1, 0, 4, 0, 0, 0 },
    { OP_CMPPL,    "cmp/pl", "Rn",               "0100nnnn00010101", 1, 0, 4, 0, 0, 0 },
    { OP_CMPSTR,   "cmp/str","Rm,Rn",            "0010nnnnmmmm1100", 1, 0, 4, 0, 0, 0 },
    { OP_DIV1,     "div1",   "Rm,Rn",            "0011nnnnmmmm0100", 1, 0, 4, 0, 0, 0 },
    { OP_DIV0S,    "div0s",  "Rm,Rn",            "0010nnnnmmmm0111", 1, 0, 4, 0, 0, 0 },
    { OP_DIV0U,    "div0u",  "",                 "0000000000011001", 1, 0, 4, 0, 0, 0 },
    { OP_DMULS,    "dmuls.l","Rm,Rn",            "0011nnnnmmmm1101", 2, 0, 4, 0, 0, 0 },
    { OP_DMULU,    "dmulu.l","Rm,Rn",            "0011nnnnmmmm0101", 2, 0, 4, 0, 0, 0 },
    { OP_DT,       "dt",     "Rn",               "0100nnnn00010000", 1, 0, 4, 0, 0, 0 },
    { OP_EXTSB,    "exts.b", "Rm,Rn",            "0110nnnnmmmm1110", 1, 0, 4, 0, 0, 0 },
    { OP_EXTSW,    "exts.w", "Rm,Rn",            "0110nnnnmmmm1111", 1, 0, 4, 0, 0, 0 },
    { OP_EXTUB,    "extu.b", "Rm,Rn",            "0110nnnnmmmm1100", 1, 0, 4, 0, 0, 0 },
    { OP_EXTUW,    "extu.w", "Rm,Rn",            "0110nnnnmmmm1101", 1, 0, 4, 0, 0, 0 },
    { OP_MACL,     "mac.l",  "@Rm+,@Rn+",        "0000nnnnmmmm1111", 3, 0, 4, 0, 0, 0 },
    { OP_MACW,     "mac.w",  "@Rm+,@Rn+",        "0100nnnnmmmm1111", 3, 0, 2, 0, 0, 0 },
    { OP_MULL,     "mul.l",  "Rm,Rn",            "0000nnnnmmmm0111", 2, 0, 4, 0, 0, 0 },
    { OP_MULSW,    "muls.w", "Rm,Rn",            "0010nnnnmmmm1111", 1, 0, 4, 0, 0, 0 },
    { OP_MULUW,    "mulu.w", "Rm,Rn",            "0010nnnnmmmm1110", 1, 0, 4, 0, 0, 0 },
    { OP_NEG,      "neg",    "Rm,Rn",            "0110nnnnmmmm1011", 1, 0, 4, 0, 0, 0 },
    { OP_NEGC,     "negc",   "Rm,Rn",            "0110nnnnmmmm1010", 1, 0, 4, 0, 0, 0 },
    { OP_SUB,      "sub",    "Rm,Rn",            "0011nnnnmmmm1000", 1, 0, 4, 0, 0, 0 },
    { OP_SUBC,     "subc",   "Rm,Rn",            "0011nnnnmmmm1010", 1, 0, 4, 0, 0, 0 },
    { OP_SUBV,     "subv",   "Rm,Rn",            "0011nnnnmmmm1011", 1, 0, 4, 0, 0, 0 },

    /* logic */
    { OP_AND,      "and",    "Rm,Rn",            "0010nnnnmmmm1001", 1, 0, 4, 0, 0, 0 },
    { OP_AND_I,    "and",    "#imm,R0",          "11001001iiiiiiii", 1, 0, 4, 0, 0, 0 },
    { OP_ANDB,     "and.b",  "#imm,@(R0,GBR)",   "11001101iiiiiiii", 3, 0, 1, 0, 0, 0 },
    { OP_NOT,      "not",    "Rm,Rn",            "0110nnnnmmmm0111", 1, 0, 4, 0, 0, 0 },
    { OP_OR,       "or",     "Rm,Rn",            "0010nnnnmmmm1011", 1, 0, 4, 0, 0, 0 },
    { OP_OR_I,     "or",     "#imm,R0",          "11001011iiiiiiii", 1, 0, 4, 0, 0, 0 },
    { OP_ORB,      "or.b",   "#imm,@(R0,GBR)",   "11001111iiiiiiii", 3, 0, 1, 0, 0, 0 },
    { OP_TAS,      "tas.b",  "@Rn",              "0100nnnn00011011", 4, 0, 1, 0, 0, 0 },
    { OP_TST,      "tst",    "Rm,Rn",            "0010nnnnmmmm1000", 1, 0, 4, 0, 0, 0 },
    { OP_TST_I,    "tst",    "#imm,R0",          "11001000iiiiiiii", 1, 0, 4, 0, 0, 0 },
    { OP_TSTB,     "tst.b",  "#imm,@(R0,GBR)",   "11001100iiiiiiii", 3, 0, 1, 0, 0, 0 },
    { OP_XOR,      "xor",    "Rm,Rn",            "0010nnnnmmmm1010", 1, 0, 4, 0, 0, 0 },
    { OP_XOR_I,    "xor",    "#imm,R0",          "11001010iiiiiiii", 1, 0, 4, 0, 0, 0 },
    { OP_XORB,     "xor.b",  "#imm,@(R0,GBR)",   "11001110iiiiiiii", 3, 0, 1, 0, 0, 0 },

    /* shifts */
    { OP_ROTL,     "rotl",   "Rn",               "0100nnnn00000100", 1, 0, 4, 0, 0, 0 },
    { OP_ROTR,     "rotr",   "Rn",               "0100nnnn00000101", 1, 0, 4, 0, 0, 0 },
    { OP_ROTCL,    "rotcl",  "Rn",               "0100nnnn00100100", 1, 0, 4, 0, 0, 0 },
    { OP_ROTCR,    "rotcr",  "Rn",               "0100nnnn00100101", 1, 0, 4, 0, 0, 0 },
    { OP_SHAL,     "shal",   "Rn",               "0100nnnn00100000", 1, 0, 4, 0, 0, 0 },
    { OP_SHAR,     "shar",   "Rn",               "0100nnnn00100001", 1, 0, 4, 0, 0, 0 },
    { OP_SHLL,     "shll",   "Rn",               "0100nnnn00000000", 1, 0, 4, 0, 0, 0 },
    { OP_SHLR,     "shlr",   "Rn",               "0100nnnn00000001", 1, 0, 4, 0, 0, 0 },
    { OP_SHLL2,    "shll2",  "Rn",               "0100nnnn00001000", 1, 0, 4, 0, 0, 0 },
    { OP_SHLR2,    "shlr2",  "Rn",               "0100nnnn00001001", 1, 0, 4, 0, 0, 0 },
    { OP_SHLL8,    "shll8",  "Rn",               "0100nnnn00011000", 1, 0, 4, 0, 0, 0 },
    { OP_SHLR8,    "shlr8",  "Rn",               "0100nnnn00011001", 1, 0, 4, 0, 0, 0 },
    { OP_SHLL16,   "shll16", "Rn",               "0100nnnn00101000", 1, 0, 4, 0, 0, 0 },
    { OP_SHLR16,   "shlr16", "Rn",               "0100nnnn00101001", 1, 0, 4, 0, 0, 0 },

    /* branches */
    { OP_BF,       "bf",     "label",            "10001011dddddddd", 1, 3, 2, B|C|SI, 0, 0 },
    { OP_BFS,      "bf/s",   "label",            "10001111dddddddd", 1, 2, 2, B|C|D|SI, 0, 0 },
    { OP_BT,       "bt",     "label",            "10001001dddddddd", 1, 3, 2, B|C|SI, 0, 0 },
    { OP_BTS,      "bt/s",   "label",            "10001101dddddddd", 1, 2, 2, B|C|D|SI, 0, 0 },
    { OP_BRA,      "bra",    "label",            "1010dddddddddddd", 2, 0, 2, B|D|SI, 0, 0 },
    { OP_BRAF,     "braf",   "Rm",               "0000mmmm00100011", 2, 0, 4, B|D|SI, 0, 0 },
    { OP_BSR,      "bsr",    "label",            "1011dddddddddddd", 2, 0, 2, B|D|SI|CL, 0, 0 },
    { OP_BSRF,     "bsrf",   "Rm",               "0000mmmm00000011", 2, 0, 4, B|D|SI|CL, 0, 0 },
    { OP_JMP,      "jmp",    "@Rm",              "0100mmmm00101011", 2, 0, 4, B|D|SI, 0, 0 },
    { OP_JSR,      "jsr",    "@Rm",              "0100mmmm00001011", 2, 0, 4, B|D|SI|CL, 0, 0 },
    { OP_RTS,      "rts",    "",                 "0000000000001011", 2, 0, 4, B|D|SI, 0, 0 },

    /* system */
    { OP_CLRMAC,   "clrmac", "",                 "0000000000101000", 1, 0, 4, 0, 0, 0 },
    { OP_CLRT,     "clrt",   "",                 "0000000000001000", 1, 0, 4, 0, 0, 0 },
    { OP_LDC_SR,   "ldc",    "Rm,SR",            "0100mmmm00001110", 1, 0, 4, 0, 0, 0 },
    { OP_LDC_GBR,  "ldc",    "Rm,GBR",           "0100mmmm00011110", 1, 0, 4, 0, 0, 0 },
    { OP_LDC_VBR,  "ldc",    "Rm,VBR",           "0100mmmm00101110", 1, 0, 4, 0, 0, 0 },
    { OP_LDCL_SR,  "ldc.l",  "@Rm+,SR",          "0100mmmm00000111", 3, 0, 4, 0, 0, 0 },
    { OP_LDCL_GBR, "ldc.l",  "@Rm+,GBR",         "0100mmmm00010111", 3, 0, 4, 0, 0, 0 },
    { OP_LDCL_VBR, "ldc.l",  "@Rm+,VBR",         "0100mmmm00100111", 3, 0, 4, 0, 0, 0 },
    { OP_LDS_MACH, "lds",    "Rm,MACH",          "0100mmmm00001010", 1, 0, 4, 0, 0, 0 },
    { OP_LDS_MACL, "lds",    "Rm,MACL",          "0100mmmm00011010", 1, 0, 4, 0, 0, 0 },
    { OP_LDS_PR,   "lds",    "Rm,PR",            "0100mmmm00101010", 1, 0, 4, 0, 0, 0 },
    { OP_LDSL_MACH,"lds.l",  "@Rm+,MACH",        "0100mmmm00000110", 1, 0, 4, 0, 0, 0 },
    { OP_LDSL_MACL,"lds.l",  "@Rm+,MACL",        "0100mmmm00010110", 1, 0, 4, 0, 0, 0 },
    { OP_LDSL_PR,  "lds.l",  "@Rm+,PR",          "0100mmmm00100110", 1, 0, 4, 0, 0, 0 },
    { OP_NOP,      "nop",    "",                 "0000000000001001", 1, 0, 4, 0, 0, 0 },
    { OP_RTE,      "rte",    "",                 "0000000000101011", 4, 0, 4, B|D|SI, 0, 0 },
    { OP_SETT,     "sett",   "",                 "0000000000011000", 1, 0, 4, 0, 0, 0 },
    { OP_SLEEP,    "sleep",  "",                 "0000000000011011", 3, 0, 4, 0, 0, 0 },
    { OP_STC_SR,   "stc",    "SR,Rn",            "0000nnnn00000010", 1, 0, 4, 0, 0, 0 },
    { OP_STC_GBR,  "stc",    "GBR,Rn",           "0000nnnn00010010", 1, 0, 4, 0, 0, 0 },
    { OP_STC_VBR,  "stc",    "VBR,Rn",           "0000nnnn00100010", 1, 0, 4, 0, 0, 0 },
    { OP_STCL_SR,  "stc.l",  "SR,@-Rn",          "0100nnnn00000011", 2, 0, 4, 0, 0, 0 },
    { OP_STCL_GBR, "stc.l",  "GBR,@-Rn",         "0100nnnn00010011", 2, 0, 4, 0, 0, 0 },
    { OP_STCL_VBR, "stc.l",  "VBR,@-Rn",         "0100nnnn00100011", 2, 0, 4, 0, 0, 0 },
    { OP_STS_MACH, "sts",    "MACH,Rn",          "0000nnnn00001010", 1, 0, 4, 0, 0, 0 },
    { OP_STS_MACL, "sts",    "MACL,Rn",          "0000nnnn00011010", 1, 0, 4, 0, 0, 0 },
    { OP_STS_PR,   "sts",    "PR,Rn",            "0000nnnn00101010", 1, 0, 4, 0, 0, 0 },
    { OP_STSL_MACH,"sts.l",  "MACH,@-Rn",        "0100nnnn00000010", 1, 0, 4, 0, 0, 0 },
    { OP_STSL_MACL,"sts.l",  "MACL,@-Rn",        "0100nnnn00010010", 1, 0, 4, 0, 0, 0 },
    { OP_STSL_PR,  "sts.l",  "PR,@-Rn",          "0100nnnn00100010", 1, 0, 4, 0, 0, 0 },
    { OP_TRAPA,    "trapa",  "#imm",             "11000011iiiiiiii", 8, 0, 4, SI, 0, 0 },
};

const int sh2_isa_count = (int)(sizeof sh2_isa_table / sizeof sh2_isa_table[0]);

static const SH2Insn *decode_table[65536];
static int isa_ready;

/* Instructions that use the data bus. These are the memory event points
 * of plans/03-two-cpus-onchip.md. */
static int sh2_op_is_mem(SH2Op op)
{
    switch (op) {
    case OP_MOVB_S: case OP_MOVW_S: case OP_MOVL_S:
    case OP_MOVB_L: case OP_MOVW_L: case OP_MOVL_L:
    case OP_MOVB_M: case OP_MOVW_M: case OP_MOVL_M:
    case OP_MOVB_P: case OP_MOVW_P: case OP_MOVL_P:
    case OP_MOVB_S4: case OP_MOVW_S4: case OP_MOVL_S4:
    case OP_MOVB_L4: case OP_MOVW_L4: case OP_MOVL_L4:
    case OP_MOVB_S0: case OP_MOVW_S0: case OP_MOVL_S0:
    case OP_MOVB_L0: case OP_MOVW_L0: case OP_MOVL_L0:
    case OP_MOVB_SG: case OP_MOVW_SG: case OP_MOVL_SG:
    case OP_MOVB_LG: case OP_MOVW_LG: case OP_MOVL_LG:
    case OP_ANDB: case OP_ORB: case OP_TSTB: case OP_XORB: case OP_TAS:
    case OP_MACL: case OP_MACW:
    case OP_LDCL_SR: case OP_LDCL_GBR: case OP_LDCL_VBR:
    case OP_LDSL_MACH: case OP_LDSL_MACL: case OP_LDSL_PR:
    case OP_STCL_SR: case OP_STCL_GBR: case OP_STCL_VBR:
    case OP_STSL_MACH: case OP_STSL_MACL: case OP_STSL_PR:
    case OP_TRAPA: case OP_RTE:
        return 1;
    default:
        return 0;
    }
}

void sh2_isa_init(void)
{
    if (isa_ready) return;
    for (int i = 0; i < sh2_isa_count; i++) {
        SH2Insn *in = &sh2_isa_table[i];
        uint16_t mask = 0, match = 0;
        for (int b = 0; b < 16; b++) {
            char c = in->bits[b];
            uint16_t bit = (uint16_t)(1u << (15 - b));
            if (c == '0') mask |= bit;
            else if (c == '1') { mask |= bit; match |= bit; }
        }
        in->mask = mask;
        in->match = match;
        if (sh2_op_is_mem(in->op)) in->flags |= SH2F_MEM;
    }
    for (uint32_t op = 0; op < 65536; op++) {
        decode_table[op] = NULL;
        for (int i = 0; i < sh2_isa_count; i++) {
            const SH2Insn *in = &sh2_isa_table[i];
            if ((op & in->mask) == in->match) { decode_table[op] = in; break; }
        }
    }
    isa_ready = 1;
}

const SH2Insn *sh2_decode(uint16_t opcode)
{
    return decode_table[opcode];
}

uint32_t sh2_field(const SH2Insn *in, uint16_t op, char c, int *width)
{
    uint32_t v = 0;
    int w = 0;
    for (int b = 0; b < 16; b++) {
        if (in->bits[b] == c) {
            v = (v << 1) | ((op >> (15 - b)) & 1u);
            w++;
        }
    }
    if (width) *width = w;
    return v;
}

static int is_ident_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

void sh2_disasm(uint16_t op, uint32_t pc, char *buf, int buflen)
{
    const SH2Insn *in = sh2_decode(op);
    if (!in) { snprintf(buf, (size_t)buflen, ".word 0x%04x", op); return; }
    char out[96];
    int o = snprintf(out, sizeof out, "%s", in->mnem);
    if (in->syntax[0]) out[o++] = ' ';
    const char *s = in->syntax;
    while (*s && o < (int)sizeof out - 24) {
        if (!strncmp(s, "Rn", 2) && !is_ident_char(s[2])) {
            o += snprintf(out + o, sizeof out - (size_t)o, "r%u", sh2_field(in, op, 'n', NULL)); s += 2;
        } else if (!strncmp(s, "Rm", 2) && !is_ident_char(s[2])) {
            o += snprintf(out + o, sizeof out - (size_t)o, "r%u", sh2_field(in, op, 'm', NULL)); s += 2;
        } else if (!strncmp(s, "disp", 4)) {
            uint32_t d = sh2_field(in, op, 'd', NULL);
            o += snprintf(out + o, sizeof out - (size_t)o, "%u", d * in->size); s += 4;
        } else if (!strncmp(s, "imm", 3)) {
            uint32_t v = sh2_field(in, op, 'i', NULL);
            if (in->flags & SH2F_SIMM) o += snprintf(out + o, sizeof out - (size_t)o, "%d", (int)(int8_t)v);
            else o += snprintf(out + o, sizeof out - (size_t)o, "%u", v);
            s += 3;
        } else if (!strncmp(s, "label", 5)) {
            o += snprintf(out + o, sizeof out - (size_t)o, "0x%08x", sh2_branch_target(in, op, pc)); s += 5;
        } else {
            char c = *s++;
            if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
            out[o++] = c;
        }
    }
    out[o] = 0;
    snprintf(buf, (size_t)buflen, "%s", out);
}
