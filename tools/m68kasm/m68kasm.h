/* m68kasm: a small two-pass MC68000 assembler for our own test programs.
 * See plans/09-scsp-68k.md.
 *
 * Motorola syntax, lower or upper case:
 *   move.w d0,(a1)+     add.l #5,d2     lea (8,a0),a1   lea 8(a0),a1
 *   move.b (2,a0,d1.w),d3   move.l (a0,a1.l),d0   move.w $1234.w,d0
 *   movem.l d0-d3/a0,-(sp)   bra.s label   dbf d0,loop   move #$2700,sr
 *   labels        name:
 *   comments      ; to end of line (or a line starting with *)
 *   directives    .base .org .byte .word .long .align .space .equ name,value
 *   numbers       123  $7b  0x7b  %1111011  0b1111011
 *   expressions   + - * / % & | ^ << >> ~ ( ), "." is the current address
 *   absolute      expr is absolute long; expr.w is absolute short
 *   PC-relative   (label,pc) and label(pc): the expression is the target
 *                 address; the assembler works out the displacement
 *   branches      Bcc/BRA/BSR without a size are word branches; .s / .b
 *                 make a byte branch
 *   no size       means .w where the instruction has sizes
 * The assembler does not choose short forms on its own (add #1 stays
 * ADDI; use addq), so every instruction's size is known in pass 1.
 */
#ifndef M68KASM_H
#define M68KASM_H

#include <stdint.h>

typedef struct {
    char     name[64];
    uint32_t value;
} M68KAsmSym;

typedef struct {
    uint8_t    *image;
    uint32_t    size;
    uint32_t    base;
    M68KAsmSym *syms;
    int         nsyms;
    char        error[256];
} M68KAsmOut;

int  m68kasm_assemble(const char *src, M68KAsmOut *out);
void m68kasm_free(M68KAsmOut *out);
int  m68kasm_symbol(const M68KAsmOut *out, const char *name, uint32_t *value);

/* Assemble one instruction at address pc into words; returns the number
 * of words, or -1 with an error message. */
int  m68kasm_one(const char *text, uint32_t pc, uint16_t *words, char *err, int errlen);

#endif
