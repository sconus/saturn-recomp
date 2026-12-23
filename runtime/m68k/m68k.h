/* MC68000 interpreter (the Saturn's sound CPU, an MC68EC000).
 * See plans/09-scsp-68k.md.
 *
 * Instructions, flags and exceptions follow Motorola's M68000
 * Programmer's Reference Manual; clock counts follow section 8 of the
 * M68000 User's Manual (every bus access 4 clocks, no wait states).
 *
 * The state is plain data (no pointers), so two machines can be compared
 * with memcmp. Memory goes through an M68KBus given to every call.
 * Addresses are 24 bits; word and long accesses must be even (otherwise
 * an address error); a long access is two word accesses, high first.
 */
#ifndef M68K_H
#define M68K_H

#include <stdint.h>

typedef struct {
    void     *ctx;
    uint8_t  (*rd8)(void *ctx, uint32_t a);
    uint16_t (*rd16)(void *ctx, uint32_t a);
    void     (*wr8)(void *ctx, uint32_t a, uint8_t v);
    void     (*wr16)(void *ctx, uint32_t a, uint16_t v);
    int      reset_loop;    /* RESET's line is wired back to the CPU: it restarts it */
} M68KBus;

/* SR bits */
#define M68K_SR_C 0x0001u
#define M68K_SR_V 0x0002u
#define M68K_SR_Z 0x0004u
#define M68K_SR_N 0x0008u
#define M68K_SR_X 0x0010u
#define M68K_SR_I 0x0700u
#define M68K_SR_S 0x2000u
#define M68K_SR_T 0x8000u
#define M68K_SR_MASK 0xA71Fu

/* exception vector numbers */
enum {
    M68K_VEC_RESET_SSP = 0, M68K_VEC_RESET_PC = 1, M68K_VEC_BUS_ERROR = 2,
    M68K_VEC_ADDR_ERROR = 3, M68K_VEC_ILLEGAL = 4, M68K_VEC_ZERO_DIVIDE = 5,
    M68K_VEC_CHK = 6, M68K_VEC_TRAPV = 7, M68K_VEC_PRIVILEGE = 8,
    M68K_VEC_TRACE = 9, M68K_VEC_LINE_A = 10, M68K_VEC_LINE_F = 11,
    M68K_VEC_SPURIOUS = 24, M68K_VEC_AUTOVECTOR = 24, M68K_VEC_TRAP = 32
};

typedef struct {
    uint32_t d[8];
    uint32_t a[8];          /* a[7] is the stack pointer in use          */
    uint32_t other_sp;      /* USP while in supervisor mode, SSP in user  */
    uint32_t pc;
    uint16_t sr;
    uint16_t ir;            /* first word of the instruction being run    */
    uint32_t inst_pc;       /* its address                                */
    uint64_t cycles;        /* clocks since power on                      */
    uint8_t  stopped;       /* STOP: waiting for an interrupt or trace    */
    uint8_t  halted;        /* double address error, or held in reset     */
    uint8_t  ipl;           /* interrupt level on the IPL pins (0-7)      */
    uint8_t  nmi;           /* level 7 edge seen, not yet taken           */
    /* where an address error came from (for its stack frame) */
    uint32_t fault_addr;
    uint16_t fault_status;
    uint8_t  in_group0;     /* processing an address error                */
    uint8_t  pad[3];
    uint32_t exceptions;    /* counts, for tests                          */
} M68K;

/* Power on / reset: SSP from 0, PC from 4, supervisor, mask 7 (40 clocks). */
void m68k_reset(M68K *c, const M68KBus *b);

/* Hold the CPU in reset (halted) without changing anything else. */
void m68k_hold(M68K *c);

/* The interrupt level on the IPL pins (0 = none). A change to 7 from
 * below 7 is the non-maskable edge. */
void m68k_set_ipl(M68K *c, unsigned level);

/* Run whole instructions until cycles >= until (the last one may go
 * past). A stopped or halted CPU just has its clock moved to until. */
void m68k_run(M68K *c, const M68KBus *b, uint64_t until);

/* Run exactly one instruction (or take one exception). Returns clocks. */
uint32_t m68k_step(M68K *c, const M68KBus *b);

/* SR as the program sees it, and a write to it (stack swap on S). */
void m68k_set_sr(M68K *c, uint16_t sr);

#endif
