#define _POSIX_C_SOURCE 200809L
/* Differential test: run one test program in the interpreter and in the
 * recompiled code (linked into this binary), then compare everything.
 *
 *   difftest test.s             PASS/FAIL line for the program
 *   difftest --selftest test.s  checks that the comparison itself notices
 *                               a changed register and a changed byte
 */
#include "testprog.h"
#include "../../runtime/recomp/rc_runtime.h"
#include "../../runtime/sh2/sh2_isa.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Returns the number of differences, describing the first few. */
static int compare(const SH2 *a, const TestRam *ra, const SH2 *b, const TestRam *rb, char *msg, int len)
{
    int bad = 0, used = 0;
    msg[0] = 0;
#define DIFF(name, x, y) do { if ((x) != (y)) { bad++; if (used < len - 80) \
        used += snprintf(msg + used, (size_t)(len - used), " %s interp=0x%llx recomp=0x%llx", name, \
                         (unsigned long long)(x), (unsigned long long)(y)); } } while (0)
    char nm[8];
    for (int i = 0; i < 16; i++) { snprintf(nm, sizeof nm, "r%d", i); DIFF(nm, a->r[i], b->r[i]); }
    DIFF("sr", a->sr, b->sr);
    DIFF("gbr", a->gbr, b->gbr);
    DIFF("vbr", a->vbr, b->vbr);
    DIFF("mach", a->mach, b->mach);
    DIFF("macl", a->macl, b->macl);
    DIFF("pr", a->pr, b->pr);
    DIFF("pc", a->pc, b->pc);
    DIFF("cycles", a->cycles, b->cycles);
    DIFF("sleeping", a->sleeping, b->sleeping);
    DIFF("ev", a->ev, b->ev);
    int membad = 0;
    for (uint32_t i = 0; i < TEST_RAM_SIZE; i++)
        if (ra->mem[i] != rb->mem[i]) {
            if (!membad && used < len - 80)
                used += snprintf(msg + used, (size_t)(len - used), " mem8[0x%05x] interp=0x%02x recomp=0x%02x",
                                 i, ra->mem[i], rb->mem[i]);
            membad++;
        }
    if (membad) {
        bad += membad;
        if (used < len - 40) used += snprintf(msg + used, (size_t)(len - used), " (%d bytes differ)", membad);
    }
    return bad;
}

/* A run that hangs (no cycles counted, so the cycle limit never comes)
 * must still give a FAIL line rather than stopping the whole check. */
static const char *g_name = "?";
static void on_alarm(int sig)
{
    (void)sig;
    char buf[256];
    int n = snprintf(buf, sizeof buf, "FAIL %s: did not finish within 20 seconds (hang)\n", g_name);
    if (n > 0) { ssize_t w = write(1, buf, (size_t)n); (void)w; }
    _exit(1);
}

/* May a run that met nmisses addresses without recompiled code pass? */
static int misses_ok(unsigned nmisses, int allowed)
{
    return (int)nmisses <= allowed;
}

int main(int argc, char **argv)
{
    int selftest = argc == 3 && !strcmp(argv[1], "--selftest");
    if (argc != 2 && !selftest) { fprintf(stderr, "usage: difftest [--selftest] test.s\n"); return 2; }
    const char *path = argv[argc - 1];
    sh2_isa_init();

    TestProg t;
    char err[512];
    /* name results after the folder the program lives in: rc-sh2/add, ... */
    char dir[96];
    {
        char tmp[512];
        snprintf(tmp, sizeof tmp, "%s", path);
        char *slash = strrchr(tmp, '/');
        if (slash) *slash = 0;
        char *prev = strrchr(tmp, '/');
        snprintf(dir, sizeof dir, "rc-%s", slash ? (prev ? prev + 1 : tmp) : ".");
    }
    if (testprog_load(&t, path, err, sizeof err)) { printf("FAIL %s/%s: %s\n", dir, t.name, err); return 1; }

    static char fullname[256];
    snprintf(fullname, sizeof fullname, "%s/%s", dir, t.name);
    g_name = fullname;
    signal(SIGALRM, on_alarm);
    alarm(20);

    TestRam *ri = malloc(sizeof *ri), *rr = malloc(sizeof *rr);
    SH2Bus bi, br;
    test_bus_init(&bi, ri);
    test_bus_init(&br, rr);
    SH2 ci, cr;
    testprog_setup(&t, &ci, &bi, ri);
    testprog_setup(&t, &cr, &br, rr);

    ci.yield_at = cr.yield_at = TEST_CYCLE_LIMIT;
    sh2_run(&ci);
    RcStats st;
    memset(&st, 0, sizeof st);
    rc_run(&cr, &st);

    /* Third run: recompiled again, but made to stop every few cycles and
     * resume, as the two-CPU scheduler does. Stopping must not change
     * anything, so it must also end equal to the interpreter. */
    TestRam *rs = malloc(sizeof *rs);
    SH2Bus bs;
    test_bus_init(&bs, rs);
    SH2 cs;
    testprog_setup(&t, &cs, &bs, rs);
    RcStats sst;
    memset(&sst, 0, sizeof sst);
    uint64_t stops = 0;
    while (!cs.sleeping && cs.cycles < TEST_CYCLE_LIMIT) {
        cs.yield_at = cs.cycles + 3;
        rc_run(&cs, &sst);
        stops++;
    }

    char msg[2048];
    if (selftest) {
        int ok = compare(&ci, ri, &cr, rr, msg, sizeof msg) == 0;
        cr.r[7] ^= 0x100;
        int reg = compare(&ci, ri, &cr, rr, msg, sizeof msg) > 0;
        cr.r[7] ^= 0x100;
        rr->mem[0xABCDE] ^= 0x01;
        int mem = compare(&ci, ri, &cr, rr, msg, sizeof msg) > 0;
        rr->mem[0xABCDE] ^= 0x01;
        cr.cycles++;
        int cyc = compare(&ci, ri, &cr, rr, msg, sizeof msg) > 0;
        int miss = !misses_ok(1, 0) && misses_ok(1, 1);
        int all = ok && reg && mem && cyc && miss;
        if (all) printf("PASS harness/selftest: a changed register, byte and cycle count, and an unexpected fallback are each noticed\n");
        else printf("FAIL harness/selftest: equal=%d register=%d memory=%d cycles=%d fallback=%d\n", ok, reg, mem, cyc, miss);
        return all ? 0 : 1;
    }

    int maxfb = t.max_fallback < 0 ? 0 : t.max_fallback;
    int rc = 0;
    if (!ci.sleeping) {
        printf("FAIL %s/%s: interpreter did not reach sleep\n", dir, t.name);
        rc = 1;
    } else if (compare(&ci, ri, &cr, rr, msg, sizeof msg)) {
        printf("FAIL %s/%s: state differs:%s\n", dir, t.name, msg);
        rc = 1;
    } else if (compare(&ci, ri, &cs, rs, msg, sizeof msg)) {
        printf("FAIL %s/%s: state differs when stopped and resumed every few cycles:%s\n", dir, t.name, msg);
        rc = 1;
    } else if (!misses_ok(st.nmisses, maxfb) || !misses_ok(sst.nmisses, maxfb)) {
        printf("FAIL %s/%s: %u address(es) had no recompiled code (allowed %d), first 0x%08x\n",
               dir, t.name, st.nmisses, maxfb, st.misses[0]);
        rc = 1;
    } else {
        printf("PASS %s/%s: identical after %llu cycles (%llu function calls, %llu handed over, %u fallback addresses; also with %llu stops)\n",
               dir, t.name, (unsigned long long)ci.cycles, (unsigned long long)st.calls,
               (unsigned long long)st.replays, st.nmisses, (unsigned long long)stops);
    }
    testprog_free(&t);
    free(ri); free(rr); free(rs);
    return rc;
}
