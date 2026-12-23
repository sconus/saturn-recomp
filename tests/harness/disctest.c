#define _POSIX_C_SOURCE 200809L
/* Disc test: boot one test program from a disc image through the HLE
 * BIOS (runtime/hle/hle_bios.c) and run it on the Saturn machine, once
 * with both CPUs in the interpreter and once in the recompiled code linked
 * into this binary, at Q = 1, 16 and 200. See plans/05-loader-hle-bios.md.
 *
 *   disctest [--pass 1|2] [--log FILE] test.s disc.iso disc.cue
 *
 * Prints PASS/FAIL lines:
 *   disc/NAME      EXPECT results (interpreter), and the .cue boot giving
 *                  the same machine as the .iso boot
 *   rc-discN/NAME  interpreted and recompiled identical; pass 1 logs the
 *                  addresses that had to be interpreted (--log) for a
 *                  second recompile; pass 2 allows only RECOMP fallback=N
 *                  missing addresses. RECOMP changed=N: the recompiled run
 *                  must have caught at least N changed addresses; without
 *                  it, none may be reported.
 *   disctest --selftest test.s disc.iso disc.cue
 *                  checks that the comparison notices BIOS state changes
 */
#include "testprog.h"
#include "satcompare.h"
#include "../../runtime/recomp/rc_runtime.h"
#include "../../runtime/hle/hle_bios.h"
#include "../../runtime/sh2/sh2_isa.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DISC_CYCLE_LIMIT 60000000u

typedef struct {
    Saturn  s;
    RcStats st[2];
    int     finished;
    char    err[256];
    Disc    disc;                 /* in the drive while the machine runs */
    int     disc_open;
} Run;

static void rc_runner(SH2 *c, int which, void *ctx)
{
    Run *r = ctx;
    rc_run(c, &r->st[which]);
}

static int pad_opt(const char *v, int *on, uint16_t *bits)
{
    if (!strcmp(v, "none")) { *on = 0; *bits = 0; return 1; }
    char *end;
    unsigned long x = strtoul(v, &end, 0);
    if (*end || x > 0xFFFF) return 0;
    *on = 1; *bits = (uint16_t)x;
    return 1;
}

static int apply_opts(const TestProg *t, Saturn *s, char *err, int len)
{
    char buf[256];
    snprintf(buf, sizeof buf, "%s", t->saturn_opts);
    for (char *tok = strtok(buf, " \t\r"); tok; tok = strtok(NULL, " \t\r")) {
        int on; uint16_t bits;
        unsigned p, l, v;
        if (!strncmp(tok, "pad1=", 5) && pad_opt(tok + 5, &on, &bits)) smpc_set_pad(&s->st.smpc, 0, on, bits);
        else if (!strncmp(tok, "pad2=", 5) && pad_opt(tok + 5, &on, &bits)) smpc_set_pad(&s->st.smpc, 1, on, bits);
        else if (sscanf(tok, "blank=%u,%u,%u", &p, &l, &v) == 3) saturn_set_blank(s, p, l, v);
        else { snprintf(err, (size_t)len, "bad SATURN option '%s'", tok); return -1; }
    }
    return 0;
}

/* Boot the disc; with run = 0 stop right after the boot. */
static int run_prog(const TestProg *t, const char *disc, Run *r, int recomp, uint64_t q, int run)
{
    memset(r->st, 0, sizeof r->st);
    r->err[0] = 0;
    r->finished = 0;
    saturn_init(&r->s, q);
    if (r->disc_open) disc_close(&r->disc);
    r->disc_open = 0;
    if (disc_open(&r->disc, disc, r->err, sizeof r->err)) return -1;
    r->disc_open = 1;
    if (hle_boot(&r->s, &r->disc, NULL, NULL, r->err, sizeof r->err)) return -1;
    if (apply_opts(t, &r->s, r->err, sizeof r->err)) return -1;
    if (recomp) {
        r->s.d.run = rc_runner;
        r->s.d.run_ctx = r;
        rc_reset_checks();
        for (unsigned f = 0; f < rc_func_count; f++)
            for (uint32_t i = 0; i < rc_funcs[f].nranges; i++)
                saturn_watch_code(&r->s, rc_funcs[f].ranges[i].start, rc_funcs[f].ranges[i].end);
        r->st[0].code_gen = r->st[1].code_gen = &r->s.code_gen;
        r->st[0].cache_gen = &r->s.d.chip[0].cache_gen;
        r->st[1].cache_gen = &r->s.d.chip[1].cache_gen;
        r->st[1].cpu = 1;
    }
    if (run) r->finished = saturn_run(&r->s, DISC_CYCLE_LIMIT);
    return 0;
}

static uint8_t peek(const void *ctx, uint32_t a) { return saturn_peek8(ctx, a); }

static const char *where(uint32_t pc)
{
    if (hle_at(pc, HT_HALT)) return " (in the BIOS halt loop: an exception)";
    if (hle_at(pc, HT_SLAVE_IDLE)) return " (in the BIOS slave wait loop)";
    if (hle_is_trap(pc)) return " (at a BIOS trap point)";
    return "";
}

static const char *g_name = "?";
static void on_alarm(int sig)
{
    (void)sig;
    char buf[256];
    int n = snprintf(buf, sizeof buf, "FAIL %s: did not finish within 120 seconds (hang)\n", g_name);
    if (n > 0) { ssize_t w = write(1, buf, (size_t)n); (void)w; }
    _exit(1);
}

int main(int argc, char **argv)
{
    int pass = 1, selftest = 0, a = 1;
    const char *logpath = NULL;
    while (a < argc && argv[a][0] == '-') {
        if (!strcmp(argv[a], "--pass") && a + 1 < argc) pass = atoi(argv[++a]);
        else if (!strcmp(argv[a], "--log") && a + 1 < argc) logpath = argv[++a];
        else if (!strcmp(argv[a], "--selftest")) selftest = 1;
        else break;
        a++;
    }
    if (argc - a != 3 || (pass != 1 && pass != 2)) {
        fprintf(stderr, "usage: disctest [--pass 1|2] [--log FILE] [--selftest] test.s disc.iso disc.cue\n");
        return 2;
    }
    const char *path = argv[a], *iso = argv[a + 1], *cue = argv[a + 2];
    sh2_isa_init();

    TestProg t;
    char err[512];
    if (testprog_load(&t, path, err, sizeof err)) { printf("FAIL disc/%s: %s\n", t.name, err); return 1; }
    static char fullname[256];
    snprintf(fullname, sizeof fullname, "rc-disc%d/%s", pass, t.name);
    g_name = fullname;
    signal(SIGALRM, on_alarm);
    alarm(120);

    Run *ri = calloc(1, sizeof *ri), *rr = calloc(1, sizeof *rr);
    char msg[2048];

    if (selftest) {
        if (run_prog(&t, iso, ri, 0, 1, 1) || run_prog(&t, iso, rr, 1, 1, 1)) {
            printf("FAIL harness/disc-selftest: %s\n", ri->err[0] ? ri->err : rr->err);
            return 1;
        }
        int ok = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) == 0;
        rr->s.st.hwram[0x348] ^= 1;       /* the SCU mask variable */
        int var = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) > 0;
        rr->s.st.hwram[0x348] ^= 1;
        rr->s.st.bios[0x201] ^= 1;        /* a trap point's bytes */
        int bios = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) > 0;
        rr->s.st.bios[0x201] ^= 1;
        rr->s.d.chip[0].cpu.vbr ^= 4;
        int vbr = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) > 0;
        rr->s.d.chip[0].cpu.vbr ^= 4;
        int all = ok && var && bios && vbr;
        if (all) printf("PASS harness/disc-selftest: changed BIOS variables, BIOS area and VBR are each noticed\n");
        else printf("FAIL harness/disc-selftest: equal=%d var=%d bios=%d vbr=%d\n", ok, var, bios, vbr);
        return all ? 0 : 1;
    }

    int rc = 0;
    /* the .cue (raw sectors) boot gives the same machine as the .iso boot */
    if (pass == 1 && strcmp(iso, cue)) {
        if (run_prog(&t, iso, ri, 0, 1, 0)) { printf("FAIL disc/%s: %s: %s\n", t.name, iso, ri->err); return 1; }
        if (run_prog(&t, cue, rr, 0, 1, 0)) { printf("FAIL disc/%s: %s: %s\n", t.name, cue, rr->err); return 1; }
        if (sat_compare(&ri->s, 1, &rr->s, 1, msg, sizeof msg)) {
            printf("FAIL disc/%s: booting the .cue and the .iso differ:%s\n", t.name, msg); rc = 1;
        }
    }

    static const uint64_t qs[] = { 1, 16, 200 };
    int expect_bad = 0, diff_bad = 0;
    char emsg[2048] = "", dmsg[2048] = "";
    uint64_t total_cycles = 0, traps = 0, checks = 0, stale = 0, icycles = 0;
    unsigned misses = 0, changed = 0;
    uint32_t first_miss = 0;
    const RcStats *logs[6];
    int nlogs = 0;
    Run *keep[3];
    for (int k = 0; k < 3; k++) {
        keep[k] = calloc(1, sizeof *rr);
        if (run_prog(&t, iso, ri, 0, qs[k], 1) || run_prog(&t, iso, keep[k], 1, qs[k], 1)) {
            printf("FAIL disc/%s: %s\n", t.name, ri->err[0] ? ri->err : keep[k]->err);
            return 1;
        }
        Run *r2 = keep[k];
        total_cycles += ri->s.d.chip[0].cpu.cycles;
        if (!expect_bad) {
            if (!ri->finished) {
                uint32_t mpc = ri->s.d.chip[0].cpu.pc, spc = ri->s.d.chip[1].cpu.pc;
                snprintf(emsg, sizeof emsg, " Q=%llu: did not finish (master pc=0x%08x%s, slave pc=0x%08x%s)",
                         (unsigned long long)qs[k], mpc, where(mpc), spc, where(spc));
                expect_bad = 1;
            } else if (!t.expect[0]) {
                snprintf(emsg, sizeof emsg, " no EXPECT lines");
                expect_bad = 1;
            } else if (testprog_check_fn(&t, &ri->s.d.chip[0].cpu, &ri->s.d.chip[1].cpu, peek, &ri->s, msg, sizeof msg)) {
                snprintf(emsg, sizeof emsg, " Q=%llu:%s", (unsigned long long)qs[k], msg);
                expect_bad = 1;
            }
        }
        if (!diff_bad && sat_compare(&ri->s, ri->finished, &r2->s, r2->finished, msg, sizeof msg)) {
            snprintf(dmsg, sizeof dmsg, " state differs at Q=%llu:%s", (unsigned long long)qs[k], msg);
            diff_bad = 1;
        }
        for (int c = 0; c < 2; c++) {
            const RcStats *st = &r2->st[c];
            if (st->nmisses > misses) { misses = st->nmisses; first_miss = st->misses[0]; }
            if (st->nchanged > changed) changed = st->nchanged;
            traps += st->traps; checks += st->hash_checks; stale += st->stale_steps;
            icycles += st->interp_cycles;
            logs[nlogs++] = st;
        }
    }
    if (expect_bad && pass == 1) { printf("FAIL disc/%s:%s\n", t.name, emsg); rc = 1; }
    else if (pass == 1) printf("PASS disc/%s: %s (Q=1,16,200, %s)\n", t.name, t.desc,
                               strcmp(iso, cue) ? ".iso and .cue" : ".cue");

    int maxfb = t.max_fallback < 0 ? 0 : t.max_fallback;
    if (diff_bad) { printf("FAIL %s:%s\n", fullname, dmsg); rc = 1; }
    else if (pass == 2 && (int)misses > maxfb) {
        printf("FAIL %s: %u address(es) still had no recompiled code after the second pass (allowed %d), first 0x%08x\n",
               fullname, misses, maxfb, first_miss);
        rc = 1;
    } else if (!t.min_changed && changed) {
        printf("FAIL %s: %u address(es) reported as changed code in a program that never changes its code\n",
               fullname, changed);
        rc = 1;
    } else if ((int)changed < t.min_changed) {
        printf("FAIL %s: %u changed address(es) caught, expected at least %d (run-time code check)\n",
               fullname, changed, t.min_changed);
        rc = 1;
    } else {
        printf("PASS %s: identical interpreted and recompiled at Q=1,16,200 (%llu master cycles, %llu BIOS calls, "
               "%u missing, %u changed, %llu re-hashes, %llu stale steps, %llu cycles interpreted)\n",
               fullname, (unsigned long long)total_cycles, (unsigned long long)traps, misses, changed,
               (unsigned long long)checks, (unsigned long long)stale, (unsigned long long)icycles);
    }
    if (logpath && rc_write_log(logpath, logs, nlogs)) { printf("FAIL %s: cannot write %s\n", fullname, logpath); rc = 1; }
    testprog_free(&t);
    return rc;
}
