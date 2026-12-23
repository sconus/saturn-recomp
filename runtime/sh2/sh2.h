/* SH-2 CPU state and the reference interpreter.
 *
 * The interpreter is the oracle for every recompiler test and the fallback
 * for code the recompiler did not see. Recompiled code works on the same
 * SH2 struct, so the two can hand over to each other at any instruction
 * boundary.
 */
#ifndef SH2_H
#define SH2_H

#include <stdint.h>

struct SH2;

/* Memory goes through this interface. Big-endian, like the SH-2.
 * Alignment is checked by the CPU before calling the bus. */
typedef struct SH2Bus {
    void     *ctx;
    uint8_t  (*rd8)(void *ctx, uint32_t a);
    uint16_t (*rd16)(void *ctx, uint32_t a);
    uint32_t (*rd32)(void *ctx, uint32_t a);
    void     (*wr8)(void *ctx, uint32_t a, uint8_t v);
    void     (*wr16)(void *ctx, uint32_t a, uint16_t v);
    void     (*wr32)(void *ctx, uint32_t a, uint32_t v);
    /* Instruction fetch. Must have no side effects (no cache fills), so
     * the interpreter, which fetches, and recompiled code, which does not,
     * leave the machine in the same state. NULL: use rd16. */
    uint16_t (*fetch16)(void *ctx, uint32_t a);
    /* Optional trap points (plans/05-loader-hle-bios.md): called at an
     * event point reached by a taken jump (ev set), before the
     * instruction at c->pc. Returns 1 if c->pc was a trap point and the
     * host did the work instead (it then sets pc, cycles and ev itself),
     * 0 to run the instruction. NULL: no trap points. */
    int      (*trap)(void *ctx, struct SH2 *c);
    /* Optional (plans/14, waiting loops): the time until which a read at
     * a returns the value it returns now, as long as only this CPU runs
     * and writes nothing: SH2_NEVER for plain memory, the time of the
     * next change for a status that changes by itself, 0 if not known.
     * NULL: nothing is known to stay the same. */
    uint64_t (*stable)(void *ctx, uint32_t a);
    /* Optional (plans/18, memory speed): what one CPU access of sz bytes
     * to the external address a (physical) costs, as SH2_WAIT(pay, busy)
     * plus SH2_WAIT_BBUS for the buffered B-bus: the CPU waits pay
     * cycles, then the bus stays busy for busy cycles (the next access
     * waits for it). NULL: every access is free. Only the chip calls it,
     * for CPU accesses that miss the cache (never for DMA). */
    uint32_t (*wait)(void *ctx, uint32_t a, uint32_t sz, int write);
    /* Optional (plans/18, instruction fetches): called through sh2_ifetch
     * before an instruction at pc runs, when pc is outside the fetch unit
     * last looked up (c->fetch_unit). It looks the unit up (through the
     * cache: a 16-byte line, filled on a miss; past it: 4 bytes), charges
     * its time and sets c->fetch_unit. NULL: fetches are free. */
    void     (*ifetch)(void *ctx, struct SH2 *c, uint32_t pc);
} SH2Bus;

#define SH2_WAIT(pay, busy) ((uint32_t)(pay) | (uint32_t)(busy) << 8)
#define SH2_WAIT_BBUS 0x10000u

/* SR bits */
#define SR_T     0x001u
#define SR_S     0x002u
#define SR_IMASK 0x0F0u
#define SR_Q     0x100u
#define SR_M     0x200u
#define SR_MASK  0x3F3u

/* exception vector numbers */
#define SH2_VEC_ILLEGAL      4
#define SH2_VEC_SLOT_ILLEGAL 6
#define SH2_VEC_ADDR_ERROR   9
#define SH2_VEC_NMI          11

typedef struct SH2 {
    uint32_t r[16];
    uint32_t sr, gbr, vbr, mach, macl, pr, pc;
    uint64_t cycles;
    int      sleeping;       /* set by SLEEP */
    uint32_t ldreg;          /* plans/18: 1 + the general register the last
                                instruction loaded from memory, 0 = none
                                (the next one waits 1 cycle if it reads it) */
    uint32_t fetch_unit;     /* plans/18: the instruction fetch unit (cache
                                line or 4 bytes) last looked up; SH2_NO_UNIT
                                after reset and any cache change */
    uint32_t fetch_mask;     /* ~15 (a cache line) or ~3 (4 bytes): the
                                size of fetch_unit */
    const SH2Bus *bus;

    /* Event points (plans/03-two-cpus-onchip.md). At an event point the
     * CPU stops if cycles >= yield_at, and otherwise takes a pending
     * interrupt whose level is above the SR mask. */
    uint64_t yield_at;       /* UINT64_MAX after reset: never stop        */
    int      ev;             /* the next instruction boundary is an event
                                point (after a taken jump, or a stop)     */
    unsigned irq_level;      /* highest pending interrupt, 0 = none; set by
                                the on-chip interrupt controller          */
    unsigned irq_vector;     /* its vector number                         */
    void   (*irq_taken)(struct SH2 *c);  /* optional, called on entry    */
    void    *owner;          /* the chip this CPU belongs to             */

    /* used by the recompiled-code runtime */
    int      replay;         /* 1: run the next instruction in the interpreter */
    /* Waiting loops (plans/14): the registers at the last pass of a loop
     * without stores, and when it was; the reads' stable time in this
     * pass. Never compared, saved or relied on outside one run of a
     * recompiled function. */
    uint32_t idle_pc;        /* the loop's start, 0 = none */
    uint32_t idle_regs[23];
    uint32_t idle_fills;
    uint64_t idle_cycles;
    uint64_t idle_lim;
    uint64_t idle_skipped;   /* passes skipped (statistics) */
    uint32_t cache_fills;    /* cache lines filled, bumped by the chip */
} SH2;

#define SH2_NO_UNIT 0xFFFFFFFFu

/* Instruction fetch (plans/18): look up pc's fetch unit unless it is the
 * one looked up last. Only a line change can cost anything, so the
 * interpreter and recompiled code call this before every instruction. */
static inline void sh2_ifetch(SH2 *c, uint32_t pc)
{
    if ((pc & c->fetch_mask) != c->fetch_unit && c->bus->ifetch) c->bus->ifetch(c->bus->ctx, c, pc);
}

/* cycles used to enter an interrupt handler */
#define SH2_IRQ_CYCLES 13

/* Optional coverage counters: if non-NULL, the interpreter adds one to
 * sh2_coverage[i] for each executed table entry i, and to
 * sh2_coverage[sh2_isa_count] for each illegal opcode it meets. */
extern uint32_t *sh2_coverage;

void sh2_reset(SH2 *c, const SH2Bus *bus);

/* Execute one instruction. A delayed branch and its delay slot run as one
 * step. Returns the number of cycles used, or 0 if the CPU stopped at an
 * event point without executing anything (cycles >= yield_at). Taking an
 * interrupt counts as one step. */
int sh2_step(SH2 *c);

/* Handle an event point: returns 1 if the CPU must stop (and sets ev so
 * the check happens again on resume), 2 if it entered an interrupt
 * handler, 0 if it may go on. Shared by the interpreter and the
 * dispatcher for recompiled code. */
int sh2_event_point(SH2 *c);

/* At an event point reached by a taken jump: let the bus's trap point
 * handler run if c->pc is one. Returns 1 if it did. Shared by the
 * interpreter and the dispatcher for recompiled code. */
int sh2_trap(SH2 *c);

/* Run in the interpreter until SLEEP or a stop at an event point. */
void sh2_run(SH2 *c);

#endif
