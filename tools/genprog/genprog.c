/* genprog: write a random but valid SH-2 test program for tools/sh2asm.
 *
 *   genprog SEED > program.s
 *
 * The program does arithmetic on r1-r12, reads and writes a data buffer
 * (r13), runs loops (r14 is the loop counter), calls subroutines with bsr
 * and through literal pools with jsr, takes forward conditional branches
 * (with and without delay slots) and switches through jump tables. It
 * always ends at SLEEP. The same seed always gives the same program.
 * There are no EXPECT lines: these programs are only compared
 * interpreted against recompiled.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static uint64_t rs;
static uint32_t rnd(void)
{
    rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
    return (uint32_t)(rs >> 16);
}
static int pick(int n) { return (int)(rnd() % (uint32_t)n); }
static int reg(void) { return 1 + pick(12); }   /* r1..r12 */

static int label_no;
static int nsubs;

static const char *rr_ops[] = {
    "add", "addc", "addv", "sub", "subc", "subv", "and", "or", "xor", "not", "neg", "negc",
    "exts.b", "exts.w", "extu.b", "extu.w", "swap.b", "swap.w", "xtrct", "mov",
    "cmp/eq", "cmp/hs", "cmp/ge", "cmp/hi", "cmp/gt", "cmp/str", "tst",
    "div0s", "div1", "div1", "div1", "dmuls.l", "dmulu.l", "mul.l", "muls.w", "mulu.w",
};
static const char *r_ops[] = {
    "rotl", "rotr", "rotcl", "rotcr", "shal", "shar", "shll", "shlr", "shll2", "shlr2",
    "shll8", "shlr8", "shll16", "shlr16", "cmp/pz", "cmp/pl", "movt", "dt",
};

/* one instruction that is valid in a delay slot and touches only r0-r12, MAC, T */
static void alu(void)
{
    int k = pick(100);
    if (k < 55) {
        printf("        %-8s r%d,r%d\n", rr_ops[pick((int)(sizeof rr_ops / sizeof *rr_ops))], reg(), reg());
    } else if (k < 80) {
        printf("        %-8s r%d\n", r_ops[pick((int)(sizeof r_ops / sizeof *r_ops))], reg());
    } else if (k < 86) {
        printf("        add      #%d,r%d\n", pick(256) - 128, reg());
    } else if (k < 90) {
        printf("        mov      #%d,r%d\n", pick(256) - 128, reg());
    } else if (k < 93) {
        printf("        sts      %s,r%d\n", pick(2) ? "macl" : "mach", reg());
    } else if (k < 95) {
        printf("        %s\n", pick(2) ? "sett" : "clrt");
    } else if (k < 97) {
        printf("        div0u\n");
    } else {
        printf("        clrmac\n");
    }
}

static void alu_run(int n) { for (int i = 0; i < n; i++) alu(); }

static void literal(int r, uint32_t v)
{
    int l = label_no++;
    printf("        mov.l    lit%d,r%d\n", l, r);
    printf("        bra      over%d\n", l);
    alu();
    printf("        .align   4\nlit%d:  .long    0x%08x\nover%d:\n", l, v, l);
}

static void memory(void)
{
    int k = pick(9), r = reg(), d = pick(16);
    switch (k) {
    case 0: printf("        mov.l    r%d,@(%d,r13)\n", r, d * 4); break;
    case 1: printf("        mov.l    @(%d,r13),r%d\n", d * 4, r); break;
    case 2: printf("        mov      r%d,r0\n        mov.w    r0,@(%d,r13)\n", r, d * 2); break;
    case 3: printf("        mov.b    @(%d,r13),r0\n        add      r0,r%d\n", d, r); break;
    case 4: printf("        mov      r%d,r0\n        and      #0xFC,r0\n        mov.l    @(r0,r13),r%d\n", r, reg()); break;
    case 5: printf("        mov      r%d,r0\n        and      #0xFE,r0\n        mov.w    r%d,@(r0,r13)\n", r, reg()); break;
    case 6: printf("        mov      #%d,r0\n        or.b     #0x%02x,@(r0,gbr)\n        mov.l    @(%d,gbr),r0\n        add      r0,r%d\n",
                   pick(64), pick(256), pick(64) * 4, r); break;
    case 7: {
        int a = reg(), b = reg();
        while (b == a) b = reg();
        printf("        mov      r13,r%d\n        mov      r13,r%d\n        add      #%d,r%d\n", a, b, pick(32) * 4, b);
        char sz = pick(2) ? 'w' : 'l';   /* same size twice keeps the pointers aligned */
        printf("        mac.%c    @r%d+,@r%d+\n        mac.%c    @r%d+,@r%d+\n", sz, a, b, sz, a, b);
        break;
    }
    default: printf("        mov      r13,r%d\n        add      #%d,r%d\n        tas.b    @r%d\n", r, pick(64), r, r); break;
    }
}

static void branch_forward(void)
{
    static const char *br[] = { "bt", "bf", "bt/s", "bf/s" };
    int l = label_no++, b = pick(4);
    printf("        %-8s r%d,r%d\n", pick(2) ? "cmp/gt" : "cmp/hs", reg(), reg());
    printf("        %-8s skip%d\n", br[b], l);
    if (b >= 2) alu();               /* delay slot */
    alu_run(1 + pick(3));
    printf("skip%d:\n", l);
}

static void loop(void)
{
    int l = label_no++;
    printf("        mov      #%d,r14\nloop%d:\n", 1 + pick(20), l);
    alu_run(2 + pick(5));
    if (pick(3) == 0) memory();
    printf("        dt       r14\n        bf       loop%d\n", l);
}

static void call(void)
{
    int l = label_no++;
    if (pick(2)) {
        /* bsr to a local subroutine (bsr has a short range) */
        printf("        bsr      lsub%d\n", l);
        alu();
        printf("        bra      after%d\n", l);
        alu();
        printf("lsub%d:\n", l);
        alu_run(1 + pick(3));
        printf("        rts\n");
        alu();
        printf("after%d:\n", l);
    } else {
        /* jsr through a literal pool to a shared subroutine */
        printf("        mov.l    psub%d,r14\n        jsr      @r14\n", l);
        alu();
        printf("        bra      after%d\n", l);
        alu();
        printf("        .align   4\npsub%d: .long    sub%d\nafter%d:\n", l, pick(nsubs), l);
    }
}

static void jump_table(void)
{
    int l = label_no++, n = 2 + pick(3);
    printf("        mov      r%d,r0\n        and      #3,r0\n", reg());
    printf("        mov      #%d,r14\n        cmp/hs   r14,r0\n        bf       in%d\n        mov      #0,r0\nin%d:\n", n, l, l);
    printf("        shll2    r0\n        mov      r0,r14\n        mova     tab%d,r0\n        mov.l    @(r0,r14),r14\n", l);
    printf("        jmp      @r14\n        nop\n        .align   4\ntab%d:\n", l);
    for (int i = 0; i < n; i++) printf("        .long    case%d_%d\n", l, i);
    for (int i = 0; i < n; i++) {
        printf("case%d_%d:\n", l, i);
        alu_run(1 + pick(3));
        printf("        bra      join%d\n", l);
        alu();
    }
    printf("join%d:\n", l);
}

int main(int argc, char **argv)
{
    uint32_t seed = argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 0) : 1;
    rs = 0x9E3779B97F4A7C15ull ^ ((uint64_t)seed * 0x100000001B3ull);
    for (int i = 0; i < 8; i++) rnd();
    nsubs = 3 + pick(4);

    printf("; TEST generated program, seed %u\n", seed);
    printf("start:\n        mov.l    pdata,r13\n        bra      begin\n        nop\n");
    printf("        .align   4\npdata:  .long    data\nbegin:  ldc      r13,gbr\n");
    for (int r = 1; r <= 12; r++) literal(r, rnd() ^ (rnd() << 16));

    int chunks = 40 + pick(30);
    for (int i = 0; i < chunks; i++) {
        int k = pick(100);
        if (k < 35) alu_run(2 + pick(6));
        else if (k < 55) memory();
        else if (k < 70) branch_forward();
        else if (k < 80) loop();
        else if (k < 92) call();
        else jump_table();
    }
    printf("        sleep\n");

    for (int s = 0; s < nsubs; s++) {
        printf("sub%d:\n", s);
        alu_run(1 + pick(5));
        if (pick(2)) memory();
        printf("        rts\n");
        alu();
    }
    printf("        .align   4\ndata:\n");
    for (int i = 0; i < 64; i++) printf("        .long    0x%08x\n", rnd() ^ (rnd() << 16));
    printf("        .space   256\n");
    return 0;
}
