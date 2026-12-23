/* Dispatcher for recompiled code. See rc_runtime.h. */
#include "rc_runtime.h"
#include "../util/prof.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The blocks by address in a hash table (plans/14): one or two probes
 * instead of a binary search over every block. Built on first use;
 * slots hold block index + 1, 0 = empty. */
static uint32_t *rc_table;
static uint32_t rc_table_mask;

static uint32_t rc_slot(uint32_t pc) { uint32_t x = (pc >> 1) * 0x9E3779B1u; return x ^ (x >> 16); }

static int rc_search(uint32_t pc)
{
    unsigned lo = 0, hi = rc_block_count;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        if (rc_blocks[mid].addr < pc) lo = mid + 1;
        else hi = mid;
    }
    if (lo < rc_block_count && rc_blocks[lo].addr == pc && rc_blocks[lo].fn) return (int)lo;
    return -1;
}

static void rc_build_table(void)
{
    uint32_t size = 64;
    while (size < 2u * rc_block_count) size <<= 1;
    uint32_t *t = calloc(size, sizeof *t);
    if (!t) { rc_table_mask = 0; return; }
    for (unsigned i = 0; i < rc_block_count; i++) {
        if (!rc_blocks[i].fn || rc_search(rc_blocks[i].addr) != (int)i) continue;   /* the one the search finds */
        uint32_t h = rc_slot(rc_blocks[i].addr) & (size - 1);
        while (t[h]) h = (h + 1) & (size - 1);
        t[h] = i + 1;
    }
    rc_table_mask = size - 1;
    rc_table = t;
}

int rc_lookup_entry(uint32_t pc)
{
    if (!rc_table) {
        rc_build_table();
        if (!rc_table) return rc_search(pc);
    }
    for (uint32_t h = rc_slot(pc) & rc_table_mask;; h = (h + 1) & rc_table_mask) {
        uint32_t e = rc_table[h];
        if (!e) return -1;
        if (rc_blocks[e - 1].addr == pc) return (int)(e - 1);
    }
}

RcFn rc_lookup(uint32_t pc)
{
    int e = rc_lookup_entry(pc);
    return e < 0 ? 0 : rc_blocks[e].fn;
}

void rc_reset_checks(void)
{
    memset(rc_func_state, 0, rc_func_count * sizeof rc_func_state[0]);
}

static uint16_t fetch(const SH2 *c, uint32_t a)
{
    const SH2Bus *b = c->bus;
    return b->fetch16 ? b->fetch16(b->ctx, a) : b->rd16(b->ctx, a);
}

uint32_t rc_func_hash(const SH2 *c, uint32_t f)
{
    uint32_t h = RC_FNV_INIT;
    const RcFunc *fn = &rc_funcs[f];
    for (uint32_t i = 0; i < fn->nranges; i++)
        for (uint32_t a = fn->ranges[i].start; a < fn->ranges[i].end; a += 2) {
            uint16_t w = fetch(c, a);
            h = (h ^ (uint8_t)(w >> 8)) * RC_FNV_PRIME;
            h = (h ^ (uint8_t)w) * RC_FNV_PRIME;
        }
    return h;
}

/* Add pc to a list once. The recompiler follows straight code by itself,
 * so rc_run only notes where an interpreted stretch is entered or jumps. */
static void note(uint32_t *list, unsigned *n, uint16_t *seen, uint32_t pc)
{
    for (uint32_t h = rc_slot(pc) & (RC_SEEN - 1);; h = (h + 1) & (RC_SEEN - 1)) {
        uint32_t e = seen[h];
        if (!e) {
            if (*n < RC_MAX_MISSES) { list[(*n)++] = pc; seen[h] = (uint16_t)*n; }
            return;
        }
        if (list[e - 1] == pc) return;
    }
}

/* Does function f still match memory? Re-hashed only when something
 * wrote to a page holding recompiled code since the last check. */
static int func_ok(SH2 *c, RcStats *st, uint32_t f)
{
    if (!st->code_gen) return 1;
    RcFuncState *fs = &rc_func_state[f];
    uint32_t gen = *st->code_gen + (st->cache_gen ? *st->cache_gen : 0u);
    int u = st->cpu & 1;
    if (!fs->checked[u] || fs->checked_gen[u] != gen) {
        fs->checked[u] = 1;
        fs->checked_gen[u] = gen;
        fs->stale[u] = rc_func_hash(c, f) != rc_funcs[f].hash;
        st->hash_checks++;
    }
    return !fs->stale[u];
}

void rc_run(SH2 *c, RcStats *st)
{
    /* --profile: interpreted stretches go to the part after the CPU's
     * recompiled one (PROF_MASTER_INT, PROF_SLAVE_INT) */
    int prc = prof_state.cur, pint = prc == PROF_MASTER_RC || prc == PROF_SLAVE_RC ? prc + 1 : prc;
    while (!c->sleeping) {
        if (c->replay) {
            c->replay = 0;
            sh2_step(c);
            st->replays++;
            continue;
        }
        if (c->ev) {
            int e = sh2_event_point(c);
            if (e == 1) return;          /* stop: cycles reached yield_at */
            if (e == 2) continue;        /* entered an interrupt handler  */
            if (sh2_trap(c)) { st->traps++; continue; }   /* host routine */
            c->ev = 0;
        }
        int e = (c->pc & 1) ? -1 : rc_lookup_entry(c->pc);
        if (e >= 0 && func_ok(c, st, rc_blocks[e].func)) {
            st->in_stale = 0;
            st->calls++;
            st->last_interp = 1;         /* odd: no address follows it */
            prof_to(prc);
            c->idle_pc = 0;              /* a waiting loop's passes count within one call */
            c->idle_lim = UINT64_MAX;
            rc_blocks[e].fn(c);
        } else {
            /* changed code: the entry, and what runs on from it until a
             * valid entry is reached, is logged as changed, not missing */
            if (e >= 0) st->in_stale = 1;
            if (c->pc != st->last_interp + 2) {
                if (st->in_stale) note(st->changed, &st->nchanged, st->changed_seen, c->pc);
                else note(st->misses, &st->nmisses, st->miss_seen, c->pc);
            }
            st->last_interp = c->pc;
            prof_to(pint);
            uint64_t c0 = c->cycles;
            int ok = sh2_step(c);
            st->interp_cycles += c->cycles - c0;
            if (!ok) { prof_to(prc); return; }
            if (st->in_stale) st->stale_steps++;
            st->interp_steps++;
        }
    }
}

void rc_idle(SH2 *c, uint32_t head)
{
    uint32_t regs[23];
    memcpy(regs, c->r, sizeof c->r);
    regs[16] = c->sr; regs[17] = c->gbr; regs[18] = c->vbr; regs[19] = c->mach;
    regs[20] = c->macl; regs[21] = c->pr; regs[22] = 0;
    uint64_t lim = c->idle_lim;
    c->idle_lim = UINT64_MAX;
    if (c->idle_pc == head && c->idle_fills == c->cache_fills && lim &&
        !memcmp(regs, c->idle_regs, sizeof regs)) {
        /* the same pass again: the reads gave what they gave last time
         * and keep doing so until lim; nothing else runs before yield_at */
        uint64_t len = c->cycles - c->idle_cycles;
        uint64_t stop = c->yield_at < lim ? c->yield_at : lim;
        if (len && stop > c->cycles && stop - c->cycles >= len) {
            uint64_t k = (stop - c->cycles) / len;
            c->cycles += k * len;
            c->idle_skipped += k;
        }
    }
    c->idle_pc = head;
    memcpy(c->idle_regs, regs, sizeof regs);
    c->idle_fills = c->cache_fills;
    c->idle_cycles = c->cycles;
}

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

int rc_write_log(const char *path, const RcStats *const *runs, int nruns)
{
    unsigned n = 0, cap = 0;
    uint32_t *all = NULL;
    for (int r = 0; r < nruns; r++) {
        unsigned need = n + runs[r]->nmisses + runs[r]->nchanged;
        if (need > cap) { cap = need; all = realloc(all, (cap ? cap : 1) * sizeof *all); }
        memcpy(all + n, runs[r]->misses, runs[r]->nmisses * sizeof *all); n += runs[r]->nmisses;
        memcpy(all + n, runs[r]->changed, runs[r]->nchanged * sizeof *all); n += runs[r]->nchanged;
    }
    if (n) qsort(all, n, sizeof *all, cmp_u32);
    FILE *f = fopen(path, "w");
    if (!f) { free(all); return -1; }
    fprintf(f, "# addresses the recompiled run had to interpret (missing or changed code)\n");
    for (unsigned i = 0; i < n; i++)
        if (i == 0 || all[i] != all[i - 1]) fprintf(f, "0x%08x\n", all[i]);
    fclose(f);
    free(all);
    return 0;
}
