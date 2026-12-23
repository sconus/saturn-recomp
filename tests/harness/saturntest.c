#define _POSIX_C_SOURCE 200809L
/* Saturn machine test: run one program on the Saturn machine
 * (runtime/saturn/saturn.c), once with both CPUs in the interpreter and
 * once in the recompiled code linked into this binary, at Q = 1, 16 and
 * 200. See plans/04-memory-map-smpc.md.
 *
 *   saturntest test.s             two lines: EXPECT results (interpreter)
 *                                 and the interpreted/recompiled comparison
 *   saturntest --selftest test.s  checks that the comparison notices
 *                                 changes in Saturn memory and devices
 *
 * Picture tests (a "; VDP2" line, step 6, plans/06-vdp2-display.md): the
 * pictures of the interpreted and recompiled runs must be the same at
 * every Q, the interpreted picture must have the PIXEL colours and match
 * DIR/ref/NAME.png (DIR: the test's folder) pixel for pixel.
 *   saturntest [--out DIR] test.s    on a mismatch, write NAME.png and
 *                                    NAME-diff.png to DIR
 *   saturntest --write-ref test.s    write the reference picture
 *
 * Sound tests ("; M68K" / "; SOUND" lines, step 9, plans/09-scsp-68k.md):
 * the 68000 program is assembled and placed in work RAM for the SH-2 to
 * copy; the output samples of the interpreted and recompiled runs must be
 * the same at every Q, the interpreted output must start (from its first
 * sound) with the SOUND values and match DIR/ref/NAME.wav sample for
 * sample. --write-ref writes that file.
 */
#include "testprog.h"
#include "../../runtime/recomp/rc_runtime.h"
#include "../../runtime/saturn/saturn.h"
#include "satcompare.h"
#include "../../runtime/sh2/sh2_isa.h"
#include "../../runtime/util/png.h"
#include "../../runtime/util/wav.h"
#include "../../tools/m68kasm/m68kasm.h"
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SAT_CYCLE_LIMIT 20000000u
#define MASTER_STACK 0x06004000u
#define SLAVE_STACK  0x06002000u

typedef struct {
    Saturn  s;
    RcStats st[2];
    int     finished;
    char    err[256];
    int16_t *snd;                 /* output samples, left and right */
    uint32_t nsnd, cap;
} Run;

static M68KAsmOut g_m68k;         /* the sound test's 68000 program */
static int g_has_m68k;

static void on_audio(void *ctx, int16_t l, int16_t r)
{
    Run *x = ctx;
    if (x->nsnd == x->cap) {
        uint32_t cap = x->cap ? x->cap * 2 : 65536;
        int16_t *p = realloc(x->snd, sizeof *p * 2u * cap);
        if (!p) return;
        x->snd = p;
        x->cap = cap;
    }
    x->snd[2 * x->nsnd] = l;
    x->snd[2 * x->nsnd + 1] = r;
    x->nsnd++;
}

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

/* SATURN line options; returns 0 or writes an error */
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

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static int run_prog(const TestProg *t, Run *r, int recomp, uint64_t q)
{
    memset(r->st, 0, sizeof r->st);
    r->err[0] = 0;
    saturn_init(&r->s, q);
    if (apply_opts(t, &r->s, r->err, sizeof r->err)) return -1;
    if (saturn_load(&r->s, t->asmout.base, t->asmout.image, t->asmout.size)) {
        snprintf(r->err, sizeof r->err, "image at 0x%08x is not in plain memory", t->asmout.base);
        return -1;
    }
    if (g_has_m68k && saturn_load(&r->s, t->m68k_addr, g_m68k.image, g_m68k.size)) {
        snprintf(r->err, sizeof r->err, "68000 program at 0x%08x is not in plain memory", t->m68k_addr);
        return -1;
    }
    r->nsnd = 0;
    r->s.audio = on_audio;
    r->s.audio_ctx = r;
    /* the reset vector SSHON starts the slave from */
    if (t->has_slave) {
        put32(&r->s.st.bios[0], t->slave_start);
        put32(&r->s.st.bios[4], SLAVE_STACK);
    }
    SH2 *m = &r->s.d.chip[0].cpu;
    m->pc = t->start;
    m->r[15] = MASTER_STACK;
    if (recomp) { r->s.d.run = rc_runner; r->s.d.run_ctx = r; }
    r->finished = saturn_run(&r->s, SAT_CYCLE_LIMIT);
    return 0;
}

static uint8_t peek(const void *ctx, uint32_t a) { return saturn_peek8(ctx, a); }

static const char *g_name = "?";
static void on_alarm(int sig)
{
    (void)sig;
    char buf[256];
    int n = snprintf(buf, sizeof buf, "FAIL %s: did not finish within 60 seconds (hang)\n", g_name);
    if (n > 0) { ssize_t w = write(1, buf, (size_t)n); (void)w; }
    _exit(1);
}

/* ---- pictures ---- */

static Vdp2Frame g_pic[3];       /* 0: interpreted Q=1, 1: interpreted, 2: recompiled */
static Vdp2Frame g_ref;          /* the dot-by-dot reference renderer (plans/14) */
void vdp2_render_ref(const SaturnState *st, Vdp2Frame *f);

static int same_picture(const Vdp2Frame *a, const Vdp2Frame *b, char *msg, int len)
{
    if (a->w != b->w || a->h != b->h) {
        snprintf(msg, (size_t)len, " size %ux%u against %ux%u", a->w, a->h, b->w, b->h);
        return 0;
    }
    for (uint32_t i = 0; i < a->w * a->h; i++)
        if (a->px[i] != b->px[i]) {
            snprintf(msg, (size_t)len, " first at %u,%u: %06x against %06x", i % a->w, i / a->w, a->px[i], b->px[i]);
            return 0;
        }
    return 1;
}

static void ref_path(const char *test, const char *name, char *out, size_t n)
{
    const char *slash = strrchr(test, '/');
    int dl = slash ? (int)(slash - test) : 1;
    snprintf(out, n, "%.*s/ref/%s.png", dl, slash ? test : ".", name);
}

static void ref_path_wav(const char *test, const char *name, char *out, size_t n)
{
    const char *slash = strrchr(test, '/');
    int dl = slash ? (int)(slash - test) : 1;
    snprintf(out, n, "%.*s/ref/%s.wav", dl, slash ? test : ".", name);
}

/* first sample index where the two outputs differ, or -1 */
static long first_diff(const int16_t *a, uint32_t na, const int16_t *b, uint32_t nb)
{
    uint32_t n = na < nb ? na : nb;
    for (uint32_t i = 0; i < n; i++)
        if (a[2 * i] != b[2 * i] || a[2 * i + 1] != b[2 * i + 1]) return (long)i;
    return na == nb ? -1 : (long)n;
}

/* SOUND values from the first sound on, and the reference file; 0 = good */
static int check_sound(const TestProg *t, const int16_t *s, uint32_t n, const char *ref, char *msg, int len)
{
    int used = 0, bad = 0;
    msg[0] = 0;
    uint32_t first = 0;
    while (first < n && !s[2 * first] && !s[2 * first + 1]) first++;
    if (t->nsounds && first == n) { used += snprintf(msg, (size_t)len, " the output is silent"); bad++; }
    for (int i = 0; i < t->nsounds && !bad; i++) {
        uint32_t k = first + (uint32_t)i;
        if (k >= n || s[2 * k] != t->sounds[i][0] || s[2 * k + 1] != t->sounds[i][1]) {
            used += snprintf(msg + used, (size_t)(len - used), " SOUND value %d (sample %u) is %d,%d, want %d,%d", i, k,
                             k < n ? s[2 * k] : 0, k < n ? s[2 * k + 1] : 0, t->sounds[i][0], t->sounds[i][1]);
            bad++;
        }
    }
    int16_t *rs = NULL;
    uint32_t rn = 0, rate = 0;
    char err[256];
    if (wav_read(ref, &rs, &rn, &rate, err, sizeof err)) {
        if (used < len - 40) used += snprintf(msg + used, (size_t)(len - used), " no reference sound (%s)", err);
        bad++;
    } else {
        long d = first_diff(s, n, rs, rn);
        if (rate != SCSP_RATE || d >= 0) {
            if (used < len - 120)
                used += snprintf(msg + used, (size_t)(len - used), " differs from the reference (%u samples, reference %u at %u Hz) from sample %ld",
                                 n, rn, rate, d);
            bad++;
        }
    }
    free(rs);
    return bad;
}

/* checks the picture against PIXEL lines and the reference; 0 = good */
static int check_picture(const TestProg *t, const Vdp2Frame *f, const char *ref, const char *outdir,
                         char *msg, int len)
{
    int used = 0, bad = 0;
    msg[0] = 0;
    for (int i = 0; i < t->npixels; i++) {
        unsigned x = t->pixels[i].x, y = t->pixels[i].y;
        uint32_t got = (x < f->w && y < f->h) ? f->px[y * f->w + x] : 0xFFFFFFFFu;
        if (got != t->pixels[i].rgb) {
            if (!bad && used < len - 80)
                used += snprintf(msg + used, (size_t)(len - used), " PIXEL %u,%u is %06x, want %06x", x, y, got,
                                 t->pixels[i].rgb);
            bad++;
        }
    }
    if (bad > 1 && used < len - 40) used += snprintf(msg + used, (size_t)(len - used), " (%d PIXEL lines wrong)", bad);
    uint32_t *rp = NULL;
    unsigned rw, rh;
    char err[256];
    int ndiff = 0;
    if (png_read(ref, &rp, &rw, &rh, err, sizeof err)) {
        if (used < len - 40) used += snprintf(msg + used, (size_t)(len - used), " no reference picture (%s)", err);
        bad++;
    } else if (rw != f->w || rh != f->h) {
        if (used < len - 60) used += snprintf(msg + used, (size_t)(len - used), " picture is %ux%u, reference %ux%u", f->w, f->h, rw, rh);
        bad++;
    } else {
        uint32_t first = 0;
        for (uint32_t i = 0; i < rw * rh; i++)
            if (rp[i] != f->px[i]) { if (!ndiff) first = i; ndiff++; }
        if (ndiff) {
            if (used < len - 80)
                used += snprintf(msg + used, (size_t)(len - used), " %d pixels differ from the reference, first at %u,%u (%06x, want %06x)",
                                 ndiff, first % rw, first / rw, f->px[first], rp[first]);
            bad++;
        }
    }
    if (bad && outdir) {
        char p[1024];
        snprintf(p, sizeof p, "%s/%s.png", outdir, t->name);
        png_write(p, f->px, f->w, f->h);
        if (rp && rw == f->w && rh == f->h) {
            /* difference picture: changed pixels white, the rest dimmed */
            uint32_t *d = malloc(sizeof *d * rw * rh);
            if (d) {
                for (uint32_t i = 0; i < rw * rh; i++) d[i] = rp[i] != f->px[i] ? 0xFFFFFFu : (f->px[i] >> 2) & 0x3F3F3Fu;
                snprintf(p, sizeof p, "%s/%s-diff.png", outdir, t->name);
                png_write(p, d, rw, rh);
                free(d);
            }
        }
        if (used < len - 40) snprintf(msg + used, (size_t)(len - used), " (picture written to %s)", outdir);
    }
    free(rp);
    return bad;
}

int main(int argc, char **argv)
{
    int selftest = 0, write_ref = 0;
    const char *outdir = NULL;
    int ai = 1;
    for (; ai < argc - 1; ai++) {
        if (!strcmp(argv[ai], "--selftest")) selftest = 1;
        else if (!strcmp(argv[ai], "--write-ref")) write_ref = 1;
        else if (!strcmp(argv[ai], "--out") && ai + 1 < argc - 1) outdir = argv[++ai];
        else break;
    }
    if (ai != argc - 1) {
        fprintf(stderr, "usage: saturntest [--selftest] [--write-ref] [--out DIR] test.s\n");
        return 2;
    }
    const char *path = argv[argc - 1];
    sh2_isa_init();

    TestProg t;
    char err[512];
    if (testprog_load(&t, path, err, sizeof err)) { printf("FAIL saturn/%s: %s\n", t.name, err); return 1; }
    static char fullname[256];
    snprintf(fullname, sizeof fullname, "saturn/%s", t.name);
    g_name = fullname;
    signal(SIGALRM, on_alarm);
    alarm(60);

    if (t.m68k_file[0]) {
        char *src = read_text_file(t.m68k_file);
        if (!src) { printf("FAIL saturn/%s: cannot read %s\n", t.name, t.m68k_file); return 1; }
        if (m68kasm_assemble(src, &g_m68k)) {
            printf("FAIL saturn/%s: %s: %s\n", t.name, t.m68k_file, g_m68k.error);
            return 1;
        }
        free(src);
        g_has_m68k = 1;
    }

    static const uint64_t qs[] = { 1, 16, 200 };
    const int nq = 3;
    Run *ri = calloc(1, sizeof *ri), *rr = calloc(1, sizeof *rr);
    int16_t *snd1 = NULL;          /* the interpreted output at Q=1 */
    uint32_t nsnd1 = 0;
    char msg[2048];

    if (selftest) {
        if (run_prog(&t, ri, 0, qs[0]) || run_prog(&t, rr, 1, qs[0])) {
            printf("FAIL harness/saturn-selftest: %s\n", ri->err[0] ? ri->err : rr->err);
            return 1;
        }
        int ok = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) == 0;
        rr->s.st.hwram[0x9ABCD] ^= 1;
        int hw = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) > 0;
        rr->s.st.hwram[0x9ABCD] ^= 1;
        rr->s.st.vdp2_cram[0x123] ^= 1;
        int cram = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) > 0;
        rr->s.st.vdp2_cram[0x123] ^= 1;
        rr->s.st.smpc.oreg[5] ^= 1;
        int smpc = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) > 0;
        rr->s.st.smpc.oreg[5] ^= 1;
        rr->s.st.scu.ist ^= 0x80;
        int scu = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) > 0;
        rr->s.st.scu.ist ^= 0x80;
        rr->s.d.chip[1].cpu.r[2] ^= 1;
        int slave = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) > 0;
        rr->s.d.chip[1].cpu.r[2] ^= 1;
        rr->s.st.snd.cpu.d[3] ^= 1;
        int m68k = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) > 0;
        rr->s.st.snd.cpu.d[3] ^= 1;
        rr->s.st.snd.slot[17].eg ^= 1;
        int scsp = sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg) > 0;
        rr->s.st.snd.slot[17].eg ^= 1;
        int all = ok && hw && cram && smpc && scu && slave && m68k && scsp;
        if (all) printf("PASS harness/saturn-selftest: changed work RAM, colour RAM, SMPC, SCU, slave, 68000 and SCSP state are each noticed\n");
        else printf("FAIL harness/saturn-selftest: equal=%d hwram=%d cram=%d smpc=%d scu=%d slave=%d m68k=%d scsp=%d\n",
                    ok, hw, cram, smpc, scu, slave, m68k, scsp);
        return all ? 0 : 1;
    }

    int rc = 0, expect_bad = 0, diff_bad = 0, line_bad = 0;
    char emsg[2048] = "", dmsg[2048] = "", lmsg[2048] = "";
    uint64_t total_cycles = 0, total_switches = 0;
    unsigned misses = 0;
    uint32_t first_miss = 0;
    int maxfb = t.max_fallback < 0 ? 0 : t.max_fallback;
    for (int k = 0; k < nq; k++) {
        if (run_prog(&t, ri, 0, qs[k]) || run_prog(&t, rr, 1, qs[k])) {
            printf("FAIL saturn/%s: %s\n", t.name, ri->err[0] ? ri->err : rr->err);
            return 1;
        }
        total_cycles += ri->s.d.chip[0].cpu.cycles;
        total_switches += ri->s.d.switches;
        if (!expect_bad) {
            if (!ri->finished) {
                snprintf(emsg, sizeof emsg, " Q=%llu: did not finish (master pc=0x%08x, slave pc=0x%08x)",
                         (unsigned long long)qs[k], ri->s.d.chip[0].cpu.pc, ri->s.d.chip[1].cpu.pc);
                expect_bad = 1;
            } else if (!t.expect[0] && !t.is_vdp2 && !t.is_sound) {
                snprintf(emsg, sizeof emsg, " no EXPECT lines");
                expect_bad = 1;
            } else if (t.expect[0] && testprog_check_fn(&t, &ri->s.d.chip[0].cpu, &ri->s.d.chip[1].cpu, peek, &ri->s,
                                         msg, sizeof msg)) {
                snprintf(emsg, sizeof emsg, " Q=%llu:%s", (unsigned long long)qs[k], msg);
                expect_bad = 1;
            }
        }
        if (!diff_bad && sat_compare(&ri->s, ri->finished, &rr->s, rr->finished, msg, sizeof msg)) {
            snprintf(dmsg, sizeof dmsg, " state differs at Q=%llu:%s", (unsigned long long)qs[k], msg);
            diff_bad = 1;
        }
        if (t.is_vdp2) {
            Vdp2Frame *fi = k == 0 ? &g_pic[0] : &g_pic[1];
            vdp2_render(&ri->s.st, fi);
            vdp2_render(&rr->s.st, &g_pic[2]);
            if (!diff_bad && !same_picture(fi, &g_pic[2], msg, sizeof msg)) {
                snprintf(dmsg, sizeof dmsg, " picture differs at Q=%llu:%s", (unsigned long long)qs[k], msg);
                diff_bad = 1;
            }
            /* the line renderer against the dot-by-dot one, drawn by
             * several threads and by one */
            if (!line_bad) {
                vdp2_render_ref(&ri->s.st, &g_ref);
                for (int th = 0; th < 2 && !line_bad; th++) {
                    int keep = vdp2_render_threads;
                    if (th) { vdp2_render_threads = 1; vdp2_render(&ri->s.st, &g_pic[2]); }
                    vdp2_render_threads = keep;
                    if (!same_picture(&g_ref, th ? &g_pic[2] : fi, msg, sizeof msg)) {
                        snprintf(lmsg, sizeof lmsg, " Q=%llu, %s: the line renderer's picture is not the dot renderer's:%s",
                                 (unsigned long long)qs[k], th ? "one thread" : "threads", msg);
                        line_bad = 1;
                    }
                }
            }
            if (k && !expect_bad && !same_picture(&g_pic[0], fi, msg, sizeof msg)) {
                snprintf(emsg, sizeof emsg, " the picture at Q=%llu is not the one at Q=1:%s", (unsigned long long)qs[k], msg);
                expect_bad = 1;
            }
        }
        if (t.is_sound) {
            long d = first_diff(ri->snd, ri->nsnd, rr->snd, rr->nsnd);
            if (!diff_bad && d >= 0) {
                snprintf(dmsg, sizeof dmsg, " sound differs at Q=%llu from sample %ld (%u and %u samples)",
                         (unsigned long long)qs[k], d, ri->nsnd, rr->nsnd);
                diff_bad = 1;
            }
            if (k == 0) {
                snd1 = malloc(sizeof *snd1 * 2u * (ri->nsnd ? ri->nsnd : 1u));
                if (snd1) { memcpy(snd1, ri->snd, sizeof *snd1 * 2u * ri->nsnd); nsnd1 = ri->nsnd; }
            } else if (!expect_bad && (d = first_diff(snd1, nsnd1, ri->snd, ri->nsnd)) >= 0) {
                snprintf(emsg, sizeof emsg, " the sound at Q=%llu is not the one at Q=1 from sample %ld",
                         (unsigned long long)qs[k], d);
                expect_bad = 1;
            }
        }
        for (int c = 0; c < 2; c++)
            if (rr->st[c].nmisses > misses) { misses = rr->st[c].nmisses; first_miss = rr->st[c].misses[0]; }
    }
    if (expect_bad) { printf("FAIL saturn/%s:%s\n", t.name, emsg); rc = 1; }
    else printf("PASS saturn/%s: %s (Q=1,16,200)\n", t.name, t.desc);
    if (diff_bad) { printf("FAIL rc-saturn/%s:%s\n", t.name, dmsg); rc = 1; }
    else if ((int)misses > maxfb) {
        printf("FAIL rc-saturn/%s: %u address(es) had no recompiled code (allowed %d), first 0x%08x\n",
               t.name, misses, maxfb, first_miss);
        rc = 1;
    } else {
        printf("PASS rc-saturn/%s: identical interpreted and recompiled at Q=1,16,200 (%llu master cycles, %llu switches)\n",
               t.name, (unsigned long long)total_cycles, (unsigned long long)total_switches);
    }
    if (t.is_vdp2) {
        if (line_bad) { printf("FAIL vdp2line/%s:%s\n", t.name, lmsg); rc = 1; }
        else printf("PASS vdp2line/%s: line renderer and dot renderer give the same pictures\n", t.name);
    }
    if (t.is_vdp2) {
        char ref[1024];
        ref_path(path, t.name, ref, sizeof ref);
        if (write_ref) {
            if (png_write(ref, g_pic[0].px, g_pic[0].w, g_pic[0].h)) { printf("FAIL vdp2/%s: cannot write %s\n", t.name, ref); rc = 1; }
            else printf("WROTE %s (%ux%u)\n", ref, g_pic[0].w, g_pic[0].h);
        } else if (check_picture(&t, &g_pic[0], ref, outdir, msg, sizeof msg)) {
            printf("FAIL vdp2/%s:%s\n", t.name, msg);
            rc = 1;
        } else if (t.npixels == 0) {
            printf("FAIL vdp2/%s: no PIXEL lines (hand-worked colours are required)\n", t.name);
            rc = 1;
        } else {
            printf("PASS vdp2/%s: %d hand-worked pixels and the %ux%u reference picture match\n", t.name, t.npixels,
                   g_pic[0].w, g_pic[0].h);
        }
    }
    if (t.is_sound) {
        char ref[1024];
        ref_path_wav(path, t.name, ref, sizeof ref);
        if (write_ref) {
            if (wav_write(ref, snd1, nsnd1, SCSP_RATE)) { printf("FAIL sound/%s: cannot write %s\n", t.name, ref); rc = 1; }
            else printf("WROTE %s (%u samples)\n", ref, nsnd1);
        } else if (check_sound(&t, snd1, nsnd1, ref, msg, sizeof msg)) {
            printf("FAIL sound/%s:%s\n", t.name, msg);
            rc = 1;
        } else if (t.nsounds == 0) {
            printf("FAIL sound/%s: no SOUND values (hand-worked samples are required)\n", t.name);
            rc = 1;
        } else {
            printf("PASS sound/%s: %d hand-worked samples and the reference (%u samples) match\n", t.name, t.nsounds, nsnd1);
        }
    }
    if (g_has_m68k) m68kasm_free(&g_m68k);
    testprog_free(&t);
    free(snd1);
    free(ri->snd); free(rr->snd);
    free(ri); free(rr);
    return rc;
}
