/* sh2asm: a small two-pass SH-2 assembler, driven by the shared
 * instruction table in runtime/sh2/sh2_isa.c.
 *
 * Syntax is GNU-style SH: "mov r1,r2" copies r1 into r2.
 *   labels        name:
 *   comments      ; to end of line
 *   directives    .base .org .byte .word .long .align .space .equ name,value
 *   .base ADDR    the image starts at ADDR (default 0); must come first
 *   numbers       123  0x7b  0b1111011
 *   expressions   + - * / % & | ^ << >> ~ ( ), "." is the current address
 *   displacements are in bytes: mov.l @(8,r1),r2 ; mov.w @(2,gbr),r0
 *   PC-relative   mov.l label,rN / mov.w label,rN / mova label,r0
 *                 (or the explicit @(disp,pc) form with a byte displacement)
 *   .align N      pads with zeros up to a multiple of N bytes (power of 2)
 */
#ifndef SH2ASM_H
#define SH2ASM_H

#include <stdint.h>

typedef struct {
    char     name[64];
    uint32_t value;
} SH2AsmSym;

typedef struct {
    uint8_t   *image;      /* bytes from address base up to base + size */
    uint32_t   size;
    uint32_t   base;
    SH2AsmSym *syms;
    int        nsyms;
    char       error[256]; /* "line N: message" when assembly fails */
} SH2AsmOut;

/* Assemble a whole source text. Returns 0 on success, -1 on error. */
int  sh2asm_assemble(const char *src, SH2AsmOut *out);
void sh2asm_free(SH2AsmOut *out);
int  sh2asm_symbol(const SH2AsmOut *out, const char *name, uint32_t *value);

/* Assemble one instruction (no labels) as if it were at address pc. */
int  sh2asm_one(const char *text, uint32_t pc, uint16_t *opcode, char *err, int errlen);

#endif
