/* The Mac app's program: the front end (runtime/frontend) with the
 * disc's program recompiled to C. See plans/11-macos-app.md.
 *
 * Built by scripts/mkapp.sh together with the C that sh2recomp made from
 * the disc's first-read file. Both CPUs run the recompiled code, with the
 * run-time code checks of step 5: code the recompiler did not find, or
 * that is not the code it saw (another disc, code changed in RAM), runs in
 * the interpreter.
 *
 * Options besides the front end's:
 *   --log F    write the addresses that had to be interpreted, for
 *              "sh2recomp -E F" (the second pass)
 *   --stats    print what ran recompiled and what was interpreted
 * (and the front end's --report F gets what ran recompiled added)
 */
#include "../runtime/frontend/frontend.h"
#include "../runtime/recomp/rc_runtime.h"
#include <stdio.h>
#include <string.h>

#ifndef APP_NAME
#define APP_NAME "SaturnApp"
#endif

typedef struct {
    RcStats st[2];
    const char *log;
    int stats;
    uint64_t share_i, share_r;      /* int_share's last counts */
} App;

static void runner(SH2 *c, int which, void *ctx)
{
    App *a = ctx;
    uint64_t c0 = c->cycles;
    rc_run(c, &a->st[which]);
    a->st[which].run_cycles += c->cycles - c0;
}

/* the share of CPU cycles run interpreted since the last call, in % */
static int int_share(void *ctx)
{
    App *a = ctx;
    uint64_t i = a->st[0].interp_cycles + a->st[1].interp_cycles;
    uint64_t r = a->st[0].run_cycles + a->st[1].run_cycles;
    uint64_t di = i - a->share_i, dr = r - a->share_r;
    a->share_i = i;
    a->share_r = r;
    return dr ? (int)((di * 100 + dr / 2) / dr) : -1;
}

static void on_boot(Saturn *s, void *ctx)
{
    App *a = ctx;
    s->d.run = runner;
    s->d.run_ctx = a;
    rc_reset_checks();
    for (unsigned f = 0; f < rc_func_count; f++)
        for (uint32_t i = 0; i < rc_funcs[f].nranges; i++)
            saturn_watch_code(s, rc_funcs[f].ranges[i].start, rc_funcs[f].ranges[i].end);
    a->st[0].code_gen = a->st[1].code_gen = &s->code_gen;
    a->st[0].cache_gen = &s->d.chip[0].cache_gen;
    a->st[1].cache_gen = &s->d.chip[1].cache_gen;
    a->st[1].cpu = 1;
}

static int on_finish(Saturn *s, void *ctx)
{
    App *a = ctx;
    int bad = 0;
    if (a->log) {
        const RcStats *runs[2] = { &a->st[0], &a->st[1] };
        if (rc_write_log(a->log, runs, 2)) { fprintf(stderr, "%s: cannot write %s\n", APP_NAME, a->log); bad = 1; }
    }
    if (a->stats)
        for (int c = 0; c < 2; c++)
            printf("RECOMP %s calls=%llu interp=%llu missing=%u changed=%u stale=%llu functions=%u "
                   "rehashed=%llu idle_skipped=%llu interp_cycles=%llu run_cycles=%llu\n",
                   c ? "slave" : "master", (unsigned long long)a->st[c].calls,
                   (unsigned long long)a->st[c].interp_steps, a->st[c].nmisses, a->st[c].nchanged,
                   (unsigned long long)a->st[c].stale_steps, rc_func_count,
                   (unsigned long long)a->st[c].hash_checks, (unsigned long long)s->d.chip[c].cpu.idle_skipped,
                   (unsigned long long)a->st[c].interp_cycles, (unsigned long long)a->st[c].run_cycles);
    return bad;
}

/* the black-screen report's part about the code (plans/14) */
static void on_report(Saturn *s, void *ctx, char *out, size_t n)
{
    App *a = ctx;
    (void)s;
    size_t o = (size_t)snprintf(out, n, "Recompiled code (%u functions):\n", rc_func_count);
    for (int c = 0; c < 2 && o < n; c++) {
        const RcStats *t = &a->st[c];
        o += (size_t)snprintf(out + o, n - o, "  %s: %llu calls, %llu instructions interpreted, "
                              "%u places not recompiled, %u changed in RAM\n", c ? "slave" : "master",
                              (unsigned long long)t->calls, (unsigned long long)t->interp_steps, t->nmisses, t->nchanged);
        for (unsigned i = 0; i < t->nmisses && i < 8 && o < n; i++)
            o += (size_t)snprintf(out + o, n - o, "    not recompiled: %08X\n", t->misses[i]);
    }
}

static int on_option(int argc, char **argv, int i, void *ctx)
{
    App *a = ctx;
    if (!strcmp(argv[i], "--log") && i + 1 < argc) { a->log = argv[i + 1]; return 2; }
    if (!strcmp(argv[i], "--stats")) { a->stats = 1; return 1; }
    return 0;
}

int main(int argc, char **argv)
{
    static App app;
    FeHooks h = {
        .name = APP_NAME, .app = 1,
        .boot = on_boot, .finish = on_finish, .option = on_option, .report = on_report, .int_share = int_share,
        .usage = "[--log F] [--stats]", .ctx = &app,
    };
    return fe_main(argc, argv, &h);
}
