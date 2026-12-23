/* Two SH-2 chips sharing 1 MB of RAM, and the scheduler that interleaves
 * them. See plans/03-two-cpus-onchip.md.
 *
 * External bus (address bits 31-29 already cleared by the chip):
 *   0x01000000-0x017FFFFF  write: pulse the slave's FRT input capture
 *   0x01800000-0x01FFFFFF  write: pulse the master's FRT input capture
 *                          (the Saturn's MINIT/SINIT, seen at 0x21000000 /
 *                          0x21800000 through the cache-through area)
 *   everything else        RAM, 1 MB, mirrored
 * The Saturn machine (runtime/saturn/saturn.h) uses the same scheduler
 * with its own external bus and machine hooks (dual_init_ext).
 */
#ifndef DUALSH2_H
#define DUALSH2_H

#include "sh2_onchip.h"

#define DUAL_RAM_SIZE 0x100000u
#define DUAL_RAM_MASK 0x0FFFFFu

typedef struct DualSH2 DualSH2;

/* Runs one CPU until it sleeps or stops at an event point. */
typedef void (*DualRunFn)(SH2 *c, int which, void *ctx);

struct DualSH2 {
    SH2Chip   chip[2];         /* 0 = master, 1 = slave */
    int       slave_on;
    uint64_t  quantum;         /* how far one CPU may run ahead */
    DualRunFn run;             /* NULL: the interpreter */
    void     *run_ctx;
    uint64_t  switches;        /* times a CPU was run */
    int       running;         /* the CPU being run (0 master, 1 slave) */
    SH2Bus    ext;
    uint8_t  *ram;             /* DUAL_RAM_SIZE bytes, owned by the caller */

    /* Machine hooks (NULL on the test machine). Machine time is the
     * master's cycle count. msync processes every machine event due at or
     * before t; mnext gives the time of the next machine event that could
     * raise a master interrupt of level >= min_level, or that changes
     * state in another way (min_level 0: every event). The master never
     * runs past the next machine event. */
    void     *mctx;
    void    (*msync)(void *mctx, uint64_t t);
    uint64_t (*mnext)(void *mctx, unsigned min_level);
};

void dual_init(DualSH2 *d, uint8_t *ram, int slave_on, uint64_t quantum);

/* The same with another external bus (copied into d->ext); no RAM. */
void dual_init_ext(DualSH2 *d, const SH2Bus *ext, int slave_on, uint64_t quantum);

/* Is CPU i finished: off, or asleep with nothing that could wake it? */
int  dual_cpu_done(const DualSH2 *d, int i);

/* Run until both CPUs are finished or every running CPU has reached
 * cycle_limit. Returns 1 if both finished. */
int  dual_run(DualSH2 *d, uint64_t cycle_limit);

#endif
