/* --profile: where the real time of a run goes (plans/15-stress-tests.md).
 *
 * The run is split into parts; at any time exactly one part is "current"
 * and the clock time since the last switch is charged to it, so the parts
 * always add up to the whole run. Switching is a clock read when profiling
 * is on, and one test of a flag when it is off.
 *
 * Header only: prof_state is a weak definition, so every program that
 * includes this file shares one copy without another object to link.
 */
#ifndef PROF_H
#define PROF_H

#include <stdint.h>
#include <stdio.h>
#include <mach/mach_time.h>

enum {
    PROF_FRONT,         /* the front end: window, pads, rewind, waiting  */
    PROF_SCHED,         /* machine events and switching between the CPUs */
    PROF_MASTER_RC,     /* master SH-2, recompiled code                  */
    PROF_MASTER_INT,    /* master SH-2, interpreted                      */
    PROF_SLAVE_RC,      /* slave SH-2, recompiled code                   */
    PROF_SLAVE_INT,     /* slave SH-2, interpreted                       */
    PROF_VDP1,          /* VDP1 drawing                                  */
    PROF_VDP2,          /* VDP2 picture                                  */
    PROF_M68K,          /* the sound 68000                               */
    PROF_SLOTS,         /* SCSP slots and mixer                          */
    PROF_SDSP,          /* SCSP DSP                                      */
    PROF_SCU,           /* SCU DMA and DSP                               */
    PROF_CD,            /* CD block                                      */
    PROF_N
};

typedef struct {
    int      on, cur;
    uint64_t last, start;
    uint64_t t[PROF_N];
} ProfState;

__attribute__((weak)) ProfState prof_state;

/* make part id current; returns the part that was (to switch back) */
static inline int prof_to(int id)
{
    ProfState *p = &prof_state;
    if (!p->on) return id;
    int old = p->cur;
    if (old == id) return old;
    uint64_t n = mach_absolute_time();
    p->t[old] += n - p->last;
    p->last = n;
    p->cur = id;
    return old;
}

static inline void prof_begin(void)
{
    ProfState *p = &prof_state;
    for (int i = 0; i < PROF_N; i++) p->t[i] = 0;
    p->cur = PROF_FRONT;
    p->start = p->last = mach_absolute_time();
    p->on = 1;
}

/* "PROFILE part seconds percent" for every part, then the total */
static inline void prof_print(FILE *f)
{
    static const char *const name[PROF_N] = {
        "front-end", "scheduling", "master-recompiled", "master-interpreted", "slave-recompiled",
        "slave-interpreted", "vdp1", "vdp2", "68000", "scsp-slots", "scsp-dsp", "scu", "cd-block",
    };
    ProfState *p = &prof_state;
    if (!p->on) return;
    prof_to(p->cur == PROF_FRONT ? PROF_SCHED : PROF_FRONT);   /* charge the time up to now */
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    uint64_t sum = 0, all = mach_absolute_time() - p->start;
    for (int i = 0; i < PROF_N; i++) sum += p->t[i];
    double k = (double)tb.numer / tb.denom / 1e9;
    for (int i = 0; i < PROF_N; i++)
        fprintf(f, "PROFILE %-19s %8.3f s %5.1f%%\n", name[i], p->t[i] * k, all ? 100.0 * p->t[i] / all : 0.0);
    fprintf(f, "PROFILE total %8.3f s, parts add up to %8.3f s\n", all * k, sum * k);
}

#endif
