#define _POSIX_C_SOURCE 200809L
/* Two-CPU test: run one program on the two-CPU machine (runtime/sh2/
 * dualsh2.c), once with both CPUs in the interpreter and once with both
 * in the recompiled code linked into this binary, at several values of
 * the scheduling quantum Q. See plans/03-two-cpus-onchip.md.
 *
 *   dualtest test.s             two lines: EXPECT results (interpreter)
 *                               and the interpreted/recompiled comparison
 *   dualtest --selftest test.s  checks that the comparison notices changes
 *                               in the slave, the peripherals and the cache
 */
#include "testprog.h"
#include "../../runtime/recomp/rc_runtime.h"
#include "../../runtime/sh2/dualsh2.h"
#include "../../runtime/sh2/sh2_isa.h"
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DUAL_CYCLE_LIMIT 20000000u

typedef struct {
    uint8_t  ram[DUAL_RAM_SIZE];
    DualSH2  d;
    RcStats  st[2];
    int      finished;
} Run;

static void rc_runner(SH2 *c, int which, void *ctx)
{
    Run *r = ctx;
    rc_run(c, &r->st[which]);
}

static void run_prog(const TestProg *t, Run *r, int recomp, uint64_t q)
{
    memset(r->ram, 0, sizeof r->ram);
    uint32_t n = t->asmout.size < DUAL_RAM_SIZE ? t->asmout.size : DUAL_RAM_SIZE;
    memcpy(r->ram, t->asmout.image, n);
    memset(r->st, 0, sizeof r->st);
    dual_init(&r->d, r->ram, t->has_slave, q);
    SH2 *m = &r->d.chip[0].cpu, *s = &r->d.chip[1].cpu;
    m->pc = t->start;
    m->r[15] = 0x000F0000;
    s->pc = t->slave_start;
    s->r[15] = 0x000E0000;
    if (recomp) { r->d.run = rc_runner; r->d.run_ctx = r; }
    r->finished = dual_run(&r->d, DUAL_CYCLE_LIMIT);
}

/* names for the first differing byte of the peripheral state */
static const char *onchip_field(size_t off)
{
    static const struct { size_t off; const char *name; } f[] = {
        { offsetof(SH2OnChip, ipra), "intc" },
        { offsetof(SH2OnChip, tier), "frt" },
        { offsetof(SH2OnChip, wtcsr), "wdt" },
        { offsetof(SH2OnChip, dvsr), "divu" },
        { offsetof(SH2OnChip, dma), "dmac" },
        { offsetof(SH2OnChip, bcr1), "bsc" },
        { offsetof(SH2OnChip, ccr), "ccr" },
        { offsetof(SH2OnChip, lru), "cache lru" },
        { offsetof(SH2OnChip, tag), "cache tags" },
        { offsetof(SH2OnChip, valid), "cache valid bits" },
        { offsetof(SH2OnChip, data), "cache data" },
        { offsetof(SH2OnChip, plain), "plain registers" },
    };
    const char *name = "?";
    for (size_t i = 0; i < sizeof f / sizeof f[0]; i++) if (off >= f[i].off) name = f[i].name;
    return name;
}

/* Returns the number of differences, describing the first few. */
static int compare(const Run *a, const Run *b, char *msg, int len)
{
    int bad = 0, used = 0;
    msg[0] = 0;
#define NOTE(...) do { bad++; if (used < len - 120) used += snprintf(msg + used, (size_t)(len - used), __VA_ARGS__); } while (0)
#define DIFF(name, x, y) do { if ((x) != (y)) NOTE(" %s%s interp=0x%llx recomp=0x%llx", who, name, \
        (unsigned long long)(x), (unsigned long long)(y)); } while (0)
    for (int k = 0; k < 2; k++) {
        const char *who = k ? "s." : "";
        const SH2 *x = &a->d.chip[k].cpu, *y = &b->d.chip[k].cpu;
        char nm[8];
        for (int i = 0; i < 16; i++) { snprintf(nm, sizeof nm, "r%d", i); DIFF(nm, x->r[i], y->r[i]); }
        DIFF("sr", x->sr, y->sr);
        DIFF("gbr", x->gbr, y->gbr);
        DIFF("vbr", x->vbr, y->vbr);
        DIFF("mach", x->mach, y->mach);
        DIFF("macl", x->macl, y->macl);
        DIFF("pr", x->pr, y->pr);
        DIFF("pc", x->pc, y->pc);
        DIFF("cycles", x->cycles, y->cycles);
        DIFF("sleeping", x->sleeping, y->sleeping);
        DIFF("ev", x->ev, y->ev);
        DIFF("irq_level", x->irq_level, y->irq_level);
        const uint8_t *p = (const uint8_t *)&a->d.chip[k].st, *q = (const uint8_t *)&b->d.chip[k].st;
        for (size_t i = 0; i < sizeof(SH2OnChip); i++)
            if (p[i] != q[i]) { NOTE(" %speripherals differ (%s, byte %zu)", who, onchip_field(i), i); break; }
    }
    {
        const char *who = "";
        DIFF("switches", a->d.switches, b->d.switches);
        DIFF("finished", a->finished, b->finished);
    }
    int membad = 0;
    for (uint32_t i = 0; i < DUAL_RAM_SIZE; i++)
        if (a->ram[i] != b->ram[i]) {
            if (!membad && used < len - 80)
                used += snprintf(msg + used, (size_t)(len - used), " mem8[0x%05x] interp=0x%02x recomp=0x%02x",
                                 i, a->ram[i], b->ram[i]);
            membad++;
        }
    if (membad) {
        bad += membad;
        if (used < len - 40) used += snprintf(msg + used, (size_t)(len - used), " (%d bytes differ)", membad);
    }
    return bad;
#undef DIFF
#undef NOTE
}

static const char *g_name = "?";
static void on_alarm(int sig)
{
    (void)sig;
    char buf[256];
    int n = snprintf(buf, sizeof buf, "FAIL %s: did not finish within 60 seconds (hang)\n", g_name);
    if (n > 0) { ssize_t w = write(1, buf, (size_t)n); (void)w; }
    _exit(1);
}

int main(int argc, char **argv)
{
    int selftest = argc == 3 && !strcmp(argv[1], "--selftest");
    if (argc != 2 && !selftest) { fprintf(stderr, "usage: dualtest [--selftest] test.s\n"); return 2; }
    const char *path = argv[argc - 1];
    sh2_isa_init();

    char dir[96];
    {
        char tmp[512];
        snprintf(tmp, sizeof tmp, "%s", path);
        char *slash = strrchr(tmp, '/');
        if (slash) *slash = 0;
        char *prev = strrchr(tmp, '/');
        snprintf(dir, sizeof dir, "chip-%s", slash ? (prev ? prev + 1 : tmp) : ".");
    }
    TestProg t;
    char err[512];
    if (testprog_load(&t, path, err, sizeof err)) { printf("FAIL %s/%s: %s\n", dir, t.name, err); return 1; }
    static char fullname[256];
    snprintf(fullname, sizeof fullname, "%s/%s", dir, t.name);
    g_name = fullname;
    signal(SIGALRM, on_alarm);
    alarm(60);

    /* one CPU: Q does not matter, run once */
    static const uint64_t qs_dual[] = { 1, 16, 200 }, qs_one[] = { 200 };
    const uint64_t *qs = t.has_slave ? qs_dual : qs_one;
    int nq = t.has_slave ? 3 : 1;
    char qlist[64] = "";
    for (int i = 0; i < nq; i++)
        snprintf(qlist + strlen(qlist), sizeof qlist - strlen(qlist), "%s%llu", i ? "," : "", (unsigned long long)qs[i]);

    Run *ri = malloc(sizeof *ri), *rr = malloc(sizeof *rr);
    char msg[2048];

    if (selftest) {
        run_prog(&t, ri, 0, qs[0]);
        run_prog(&t, rr, 1, qs[0]);
        int ok = compare(ri, rr, msg, sizeof msg) == 0;
        rr->d.chip[1].cpu.r[3] ^= 1;
        int slave = compare(ri, rr, msg, sizeof msg) > 0;
        rr->d.chip[1].cpu.r[3] ^= 1;
        rr->d.chip[1].st.ftcsr ^= 0x08;
        int periph = compare(ri, rr, msg, sizeof msg) > 0;
        rr->d.chip[1].st.ftcsr ^= 0x08;
        rr->d.chip[0].st.data[4000] ^= 1;
        int cache = compare(ri, rr, msg, sizeof msg) > 0;
        rr->d.chip[0].st.data[4000] ^= 1;
        rr->ram[0x9ABCD] ^= 1;
        int mem = compare(ri, rr, msg, sizeof msg) > 0;
        rr->ram[0x9ABCD] ^= 1;
        int all = ok && slave && periph && cache && mem;
        if (all) printf("PASS harness/dual-selftest: a changed slave register, peripheral, cache byte and RAM byte are each noticed\n");
        else printf("FAIL harness/dual-selftest: equal=%d slave=%d peripheral=%d cache=%d memory=%d\n", ok, slave, periph, cache, mem);
        return all ? 0 : 1;
    }

    int rc = 0, expect_bad = 0, diff_bad = 0;
    char emsg[2048] = "", dmsg[2048] = "";
    uint64_t total_cycles = 0, total_switches = 0;
    unsigned misses = 0;
    uint32_t first_miss = 0;
    int maxfb = t.max_fallback < 0 ? 0 : t.max_fallback;
    for (int k = 0; k < nq; k++) {
        run_prog(&t, ri, 0, qs[k]);
        run_prog(&t, rr, 1, qs[k]);
        total_cycles += ri->d.chip[0].cpu.cycles;
        total_switches += ri->d.switches;
        if (!expect_bad) {
            if (!ri->finished) {
                snprintf(emsg, sizeof emsg, " Q=%llu: did not finish (master pc=0x%08x, slave pc=0x%08x)",
                         (unsigned long long)qs[k], ri->d.chip[0].cpu.pc, ri->d.chip[1].cpu.pc);
                expect_bad = 1;
            } else if (!t.expect[0]) {
                snprintf(emsg, sizeof emsg, " no EXPECT lines");
                expect_bad = 1;
            } else if (testprog_check(&t, &ri->d.chip[0].cpu, t.has_slave ? &ri->d.chip[1].cpu : NULL,
                                      ri->ram, msg, sizeof msg)) {
                snprintf(emsg, sizeof emsg, " Q=%llu:%s", (unsigned long long)qs[k], msg);
                expect_bad = 1;
            }
        }
        if (!diff_bad && compare(ri, rr, msg, sizeof msg)) {
            snprintf(dmsg, sizeof dmsg, " state differs at Q=%llu:%s", (unsigned long long)qs[k], msg);
            diff_bad = 1;
        }
        for (int c = 0; c < 2; c++)
            if (rr->st[c].nmisses > misses) { misses = rr->st[c].nmisses; first_miss = rr->st[c].misses[0]; }
    }
    /* generated programs have no EXPECT lines: comparison only */
    int compare_only = !t.expect[0] && !strcmp(dir, "chip-gen") && ri->finished;
    if (compare_only) { }
    else if (expect_bad) { printf("FAIL %s/%s:%s\n", dir, t.name, emsg); rc = 1; }
    else printf("PASS %s/%s: %s (Q=%s)\n", dir, t.name, t.desc, qlist);
    if (diff_bad) { printf("FAIL rc-%s/%s:%s\n", dir, t.name, dmsg); rc = 1; }
    else if ((int)misses > maxfb) {
        printf("FAIL rc-%s/%s: %u address(es) had no recompiled code (allowed %d), first 0x%08x\n",
               dir, t.name, misses, maxfb, first_miss);
        rc = 1;
    } else {
        printf("PASS rc-%s/%s: identical interpreted and recompiled at Q=%s (%llu master cycles, %llu switches)\n",
               dir, t.name, qlist, (unsigned long long)total_cycles, (unsigned long long)total_switches);
    }
    testprog_free(&t);
    free(ri); free(rr);
    return rc;
}
