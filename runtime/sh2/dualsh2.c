/* Two-CPU test machine and scheduler. See dualsh2.h. */
#include "dualsh2.h"
#include <string.h>
#include "../util/prof.h"

static int signal_line(DualSH2 *d, uint32_t a)
{
    if (a >= 0x01000000u && a < 0x01800000u) { sh2chip_input_capture(&d->chip[1]); return 1; }
    if (a >= 0x01800000u && a < 0x02000000u) { sh2chip_input_capture(&d->chip[0]); return 1; }
    return 0;
}

static uint8_t ext_rd8(void *x, uint32_t a)
{
    DualSH2 *d = x;
    return d->ram[a & DUAL_RAM_MASK];
}
static uint16_t ext_rd16(void *x, uint32_t a)
{
    return (uint16_t)((ext_rd8(x, a) << 8) | ext_rd8(x, a + 1));
}
static uint32_t ext_rd32(void *x, uint32_t a)
{
    return ((uint32_t)ext_rd16(x, a) << 16) | ext_rd16(x, a + 2);
}
static void ext_wr8(void *x, uint32_t a, uint8_t v)
{
    DualSH2 *d = x;
    if (signal_line(d, a)) return;
    d->ram[a & DUAL_RAM_MASK] = v;
}
static void ext_wr16(void *x, uint32_t a, uint16_t v)
{
    DualSH2 *d = x;
    if (signal_line(d, a)) return;
    d->ram[a & DUAL_RAM_MASK] = (uint8_t)(v >> 8);
    d->ram[(a + 1) & DUAL_RAM_MASK] = (uint8_t)v;
}
static void ext_wr32(void *x, uint32_t a, uint32_t v)
{
    DualSH2 *d = x;
    if (signal_line(d, a)) return;
    for (uint32_t i = 0; i < 4; i++) d->ram[(a + i) & DUAL_RAM_MASK] = (uint8_t)(v >> (24 - 8 * i));
}

void dual_init(DualSH2 *d, uint8_t *ram, int slave_on, uint64_t quantum)
{
    memset(d, 0, sizeof *d);
    d->ram = ram;
    d->slave_on = slave_on;
    d->quantum = quantum ? quantum : 1;
    d->ext.ctx = d;
    d->ext.rd8 = ext_rd8; d->ext.rd16 = ext_rd16; d->ext.rd32 = ext_rd32;
    d->ext.wr8 = ext_wr8; d->ext.wr16 = ext_wr16; d->ext.wr32 = ext_wr32;
    d->ext.fetch16 = NULL;
    sh2chip_reset(&d->chip[0], &d->ext, 0);
    sh2chip_reset(&d->chip[1], &d->ext, 1);
}

void dual_init_ext(DualSH2 *d, const SH2Bus *ext, int slave_on, uint64_t quantum)
{
    memset(d, 0, sizeof *d);
    d->slave_on = slave_on;
    d->quantum = quantum ? quantum : 1;
    d->ext = *ext;
    sh2chip_reset(&d->chip[0], &d->ext, 0);
    sh2chip_reset(&d->chip[1], &d->ext, 1);
}

static uint64_t mnext(const DualSH2 *d, unsigned min_level)
{
    return d->mnext ? d->mnext(d->mctx, min_level) : SH2_NEVER;
}

static unsigned imask(const SH2 *c) { return (c->sr >> 4) & 15u; }
static int irq_ok(const SH2 *c) { return c->irq_level > imask(c); }

int dual_cpu_done(const DualSH2 *d, int i)
{
    if (i == 1 && !d->slave_on) return 1;
    const SH2Chip *ch = &d->chip[i];
    return ch->cpu.sleeping && !irq_ok(&ch->cpu) &&
           sh2chip_next_event(ch, imask(&ch->cpu) + 1) == SH2_NEVER &&
           (i == 1 ? ch->st.irl_max <= imask(&ch->cpu) : mnext(d, imask(&ch->cpu) + 1) == SH2_NEVER);
}

int dual_run(DualSH2 *d, uint64_t limit)
{
    for (;;) {
        int done[2];
        if (d->msync) d->msync(d->mctx, d->chip[0].cpu.cycles);
        for (int i = 0; i < 2; i++) {
            if (i == 1 && !d->slave_on) { done[i] = 1; continue; }
            sh2chip_sync(&d->chip[i], d->chip[i].cpu.cycles);
            done[i] = dual_cpu_done(d, i);
        }
        if (done[0] && done[1]) return 1;

        /* run the CPU that is further behind; the master wins a tie */
        int x = done[0] ? 1 : done[1] ? 0 : (d->chip[1].cpu.cycles < d->chip[0].cpu.cycles);
        int y = 1 - x;
        SH2Chip *cx = &d->chip[x];
        SH2 *c = &cx->cpu;
        if (c->cycles >= limit) return 0;

        uint64_t other = done[y] ? SH2_NEVER : d->chip[y].cpu.cycles;
        uint64_t bound = limit;
        if (other != SH2_NEVER && other + d->quantum < bound) bound = other + d->quantum;
        /* the master stops at the next machine event */
        if (x == 0) { uint64_t e = mnext(d, 0); if (e < bound) bound = e; }

        if (c->sleeping) {
            if (irq_ok(c)) { c->sleeping = 0; c->ev = 1; continue; }
            /* idle until something happens */
            uint64_t t = sh2chip_next_event(cx, 1);
            if (bound < t) t = bound;
            if (t <= c->cycles) t = c->cycles + 1;
            c->cycles = t;
            continue;
        }

        cx->sched_limit = bound;
        sh2chip_update_yield(cx);
        d->running = x;
        int pv = prof_to(x ? (d->run ? PROF_SLAVE_RC : PROF_SLAVE_INT) : (d->run ? PROF_MASTER_RC : PROF_MASTER_INT));
        if (d->run) d->run(c, x, d->run_ctx);
        else sh2_run(c);
        prof_to(pv);
        d->switches++;

        /* a finished CPU idles along with the one that runs */
        if (done[y] && (y == 0 || d->slave_on) && d->chip[y].cpu.cycles < c->cycles)
            d->chip[y].cpu.cycles = c->cycles;
    }
}
