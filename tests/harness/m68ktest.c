/* 68000 instruction test runner (step 9).
 *
 *   m68ktest DIR...              run every DIR/NAME.s in the interpreter,
 *                                check its EXPECT lines, then check that
 *                                every instruction was run by a passing test
 *   m68ktest --asm-errors DIR    every DIR/NAME.s must fail to assemble
 *                                with the text in its "; ERROR text" line
 *   m68ktest --encodings FILE    each line "instruction | hex words" must
 *                                assemble to exactly those words (worked
 *                                out by hand from Motorola's manual)
 *
 * Test programs are written for tools/m68kasm. Header lines:
 *   ; TEST    short description
 *   ; EXPECT  key=value ...   d0-d7 a0-a7 sp usp ssp pc sr x n z v c
 *                             cycles exceptions stopped halted
 *                             mem8[a] mem16[a] mem32[a]
 *                             (values and addresses: numbers or labels)
 *   ; VECTOR  n label         exception vector n points at label
 *
 * The machine: 1 MB of RAM at 0x000000 (mirrored through 24 bits), and a
 * test device at 0xFF0000 for interrupts:
 *   0xFF0000 word write      IPL pins = value & 7, now
 *   0xFF0002 word write      level of a timed interrupt
 *   0xFF0004 long write      clock at which the timed level is put on the
 *                            IPL pins (written high word first; the low
 *                            word arms it)
 * The program starts at the label "start" (or its .base) with SSP
 * 0x0FFF00 unless vector 0 or 1 is given. Every vector the program does
 * not set points at 0x0FFFF0, which holds "stop #$2700": a test that
 * stops there took an exception it did not expect and fails. A test ends
 * when it reaches a branch to itself ("done: bra.s done", which is not
 * run, so the flags stay as they were), when the CPU stops with nothing
 * left to wake it, or when it halts.
 */
#include "../../runtime/m68k/m68k.h"
#include "../../tools/m68kasm/m68kasm.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RAM_SIZE   0x100000u
#define TRAP_ADDR  0x0FFFF0u
#define STEP_LIMIT 1000000

typedef struct {
    uint8_t  ram[RAM_SIZE];
    uint16_t timed_level;
    uint32_t timed_at;
    uint32_t timed_hi;
    int      timed_armed;
    M68K    *cpu;
} Machine;

static uint8_t bus_rd8(void *ctx, uint32_t a)
{
    Machine *m = ctx;
    if (a >= 0xFF0000) return 0;
    return m->ram[a & (RAM_SIZE - 1)];
}
static uint16_t bus_rd16(void *ctx, uint32_t a)
{
    Machine *m = ctx;
    if (a >= 0xFF0000) return 0;
    a &= RAM_SIZE - 1;
    return (uint16_t)(m->ram[a] << 8 | m->ram[a + 1]);
}
static void bus_wr16(void *ctx, uint32_t a, uint16_t v)
{
    Machine *m = ctx;
    if (a >= 0xFF0000) {
        switch (a & 0xFFFF) {
        case 0: m68k_set_ipl(m->cpu, v & 7); break;
        case 2: m->timed_level = v & 7; break;
        case 4: m->timed_hi = v; break;
        case 6: m->timed_at = m->timed_hi << 16 | v; m->timed_armed = 1; break;
        }
        return;
    }
    a &= RAM_SIZE - 1;
    m->ram[a] = (uint8_t)(v >> 8);
    m->ram[a + 1] = (uint8_t)v;
}
static void bus_wr8(void *ctx, uint32_t a, uint8_t v)
{
    Machine *m = ctx;
    if (a >= 0xFF0000) {
        /* a byte write puts the byte on both halves of the data bus */
        bus_wr16(ctx, a & ~1u, (uint16_t)(v << 8 | v));
        return;
    }
    m->ram[a & (RAM_SIZE - 1)] = v;
}

static char *read_text_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(buf); return NULL; }
    buf[n] = 0;
    fclose(f);
    return buf;
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int list_dir(const char *dir, char ***out)
{
    DIR *d = opendir(dir);
    if (!d) return -1;
    int n = 0, cap = 64;
    char **v = malloc((size_t)cap * sizeof *v);
    struct dirent *e;
    while ((e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l < 3 || strcmp(e->d_name + l - 2, ".s")) continue;
        if (n == cap) { cap *= 2; v = realloc(v, (size_t)cap * sizeof *v); }
        size_t pl = strlen(dir) + l + 2;
        v[n] = malloc(pl);
        snprintf(v[n], pl, "%s/%s", dir, e->d_name);
        n++;
    }
    closedir(d);
    qsort(v, (size_t)n, sizeof *v, cmp_str);
    *out = v;
    return n;
}

/* ---- which instruction an opcode is (for the coverage check) ----
 * An independent decode from the opcode map in section 8 of the
 * Programmer's Reference Manual; the first match wins. */
static const struct { uint16_t mask, match; const char *name; } kinds[] = {
    { 0xFFFF, 0x003C, "ori to ccr" }, { 0xFFFF, 0x007C, "ori to sr" },
    { 0xFFFF, 0x023C, "andi to ccr" }, { 0xFFFF, 0x027C, "andi to sr" },
    { 0xFFFF, 0x0A3C, "eori to ccr" }, { 0xFFFF, 0x0A7C, "eori to sr" },
    { 0xF138, 0x0108, "movep" },
    { 0xF1C0, 0x0100, "btst dn" }, { 0xF1C0, 0x0140, "bchg dn" },
    { 0xF1C0, 0x0180, "bclr dn" }, { 0xF1C0, 0x01C0, "bset dn" },
    { 0xFFC0, 0x0800, "btst #" }, { 0xFFC0, 0x0840, "bchg #" },
    { 0xFFC0, 0x0880, "bclr #" }, { 0xFFC0, 0x08C0, "bset #" },
    { 0xFF00, 0x0000, "ori" }, { 0xFF00, 0x0200, "andi" }, { 0xFF00, 0x0400, "subi" },
    { 0xFF00, 0x0600, "addi" }, { 0xFF00, 0x0A00, "eori" }, { 0xFF00, 0x0C00, "cmpi" },
    { 0xF1C0, 0x2040, "movea.l" }, { 0xF1C0, 0x3040, "movea.w" },
    { 0xF000, 0x1000, "move.b" }, { 0xF000, 0x2000, "move.l" }, { 0xF000, 0x3000, "move.w" },
    { 0xFFC0, 0x40C0, "move from sr" }, { 0xFFC0, 0x44C0, "move to ccr" }, { 0xFFC0, 0x46C0, "move to sr" },
    { 0xFF00, 0x4000, "negx" }, { 0xFF00, 0x4200, "clr" }, { 0xFF00, 0x4400, "neg" }, { 0xFF00, 0x4600, "not" },
    { 0xFFF8, 0x4880, "ext.w" }, { 0xFFF8, 0x48C0, "ext.l" }, { 0xFFF8, 0x4840, "swap" },
    { 0xFFC0, 0x4800, "nbcd" }, { 0xFFC0, 0x4840, "pea" },
    { 0xFFFF, 0x4AFC, "illegal" }, { 0xFFC0, 0x4AC0, "tas" }, { 0xFF00, 0x4A00, "tst" },
    { 0xFFF0, 0x4E40, "trap" }, { 0xFFF8, 0x4E50, "link" }, { 0xFFF8, 0x4E58, "unlk" },
    { 0xFFF8, 0x4E60, "move to usp" }, { 0xFFF8, 0x4E68, "move from usp" },
    { 0xFFFF, 0x4E70, "reset" }, { 0xFFFF, 0x4E71, "nop" }, { 0xFFFF, 0x4E72, "stop" },
    { 0xFFFF, 0x4E73, "rte" }, { 0xFFFF, 0x4E75, "rts" }, { 0xFFFF, 0x4E76, "trapv" },
    { 0xFFFF, 0x4E77, "rtr" },
    { 0xFFC0, 0x4E80, "jsr" }, { 0xFFC0, 0x4EC0, "jmp" },
    { 0xFF80, 0x4880, "movem to memory" }, { 0xFF80, 0x4C80, "movem to registers" },
    { 0xF1C0, 0x41C0, "lea" }, { 0xF1C0, 0x4180, "chk" },
    { 0xF0F8, 0x50C8, "dbcc" }, { 0xF0C0, 0x50C0, "scc" },
    { 0xF100, 0x5000, "addq" }, { 0xF100, 0x5100, "subq" },
    { 0xFF00, 0x6000, "bra" }, { 0xFF00, 0x6100, "bsr" }, { 0xF000, 0x6000, "bcc" },
    { 0xF100, 0x7000, "moveq" },
    { 0xF1C0, 0x80C0, "divu" }, { 0xF1C0, 0x81C0, "divs" }, { 0xF1F0, 0x8100, "sbcd" },
    { 0xF000, 0x8000, "or" },
    { 0xF0C0, 0x90C0, "suba" }, { 0xF130, 0x9100, "subx" }, { 0xF000, 0x9000, "sub" },
    { 0xF0C0, 0xB0C0, "cmpa" }, { 0xF138, 0xB108, "cmpm" }, { 0xF100, 0xB100, "eor" },
    { 0xF100, 0xB000, "cmp" },
    { 0xF1C0, 0xC0C0, "mulu" }, { 0xF1C0, 0xC1C0, "muls" }, { 0xF1F0, 0xC100, "abcd" },
    { 0xF130, 0xC100, "exg" }, { 0xF000, 0xC000, "and" },
    { 0xF0C0, 0xD0C0, "adda" }, { 0xF130, 0xD100, "addx" }, { 0xF000, 0xD000, "add" },
    { 0xFFC0, 0xE0C0, "asr memory" }, { 0xFFC0, 0xE1C0, "asl memory" },
    { 0xFFC0, 0xE2C0, "lsr memory" }, { 0xFFC0, 0xE3C0, "lsl memory" },
    { 0xFFC0, 0xE4C0, "roxr memory" }, { 0xFFC0, 0xE5C0, "roxl memory" },
    { 0xFFC0, 0xE6C0, "ror memory" }, { 0xFFC0, 0xE7C0, "rol memory" },
    { 0xF118, 0xE000, "asr" }, { 0xF118, 0xE100, "asl" }, { 0xF118, 0xE008, "lsr" },
    { 0xF118, 0xE108, "lsl" }, { 0xF118, 0xE010, "roxr" }, { 0xF118, 0xE110, "roxl" },
    { 0xF118, 0xE018, "ror" }, { 0xF118, 0xE118, "rol" },
    { 0xF000, 0xA000, "line a" }, { 0xF000, 0xF000, "line f" },
};
#define NKINDS ((int)(sizeof kinds / sizeof kinds[0]))

static int kind_of(uint16_t op)
{
    for (int i = 0; i < NKINDS; i++) if ((op & kinds[i].mask) == kinds[i].match) return i;
    return -1;
}

/* MOVE addressing modes, as a mode index 0-11 (Dn An (An) (An)+ -(An)
 * d16(An) d8(An,Xn) abs.w abs.l d16(PC) d8(PC,Xn) #) */
static int mode_index(unsigned mode, unsigned reg)
{
    if (mode < 7) return (int)mode;
    return reg <= 4 ? 7 + (int)reg : -1;
}

/* ---- one test program ---- */

typedef struct {
    char        name[128];
    char        desc[160];
    char       *src;
    M68KAsmOut  out;
    char        expect[4096];
    struct { int vec; char label[64]; } vecs[32];
    int         nvecs;
} Prog;

static int load_prog(Prog *p, const char *path, char *err, int errlen)
{
    memset(p, 0, sizeof *p);
    const char *b = strrchr(path, '/') ? strrchr(path, '/') + 1 : path;
    snprintf(p->name, sizeof p->name, "%.*s", (int)(strlen(b) > 2 ? strlen(b) - 2 : strlen(b)), b);
    p->src = read_text_file(path);
    if (!p->src) { snprintf(err, (size_t)errlen, "cannot read file"); return -1; }
    for (const char *s = p->src; s && *s; ) {
        const char *nl = strchr(s, '\n');
        int len = nl ? (int)(nl - s) : (int)strlen(s);
        if (len > 2 && s[0] == ';' && s[1] == ' ') {
            const char *t = s + 2;
            int tl = len - 2;
            if (tl > 5 && !strncmp(t, "TEST ", 5)) snprintf(p->desc, sizeof p->desc, "%.*s", tl - 5, t + 5);
            else if (tl > 7 && !strncmp(t, "EXPECT ", 7)) {
                size_t used = strlen(p->expect);
                snprintf(p->expect + used, sizeof p->expect - used, "%.*s ", tl - 7, t + 7);
            } else if (tl > 7 && !strncmp(t, "VECTOR ", 7) && p->nvecs < 32) {
                char buf[128];
                snprintf(buf, sizeof buf, "%.*s", tl - 7, t + 7);
                if (sscanf(buf, "%d %63s", &p->vecs[p->nvecs].vec, p->vecs[p->nvecs].label) != 2) {
                    snprintf(err, (size_t)errlen, "bad VECTOR line");
                    return -1;
                }
                p->nvecs++;
            }
        }
        s = nl ? nl + 1 : NULL;
    }
    if (m68kasm_assemble(p->src, &p->out)) { snprintf(err, (size_t)errlen, "assembler: %s", p->out.error); return -1; }
    return 0;
}

static void free_prog(Prog *p)
{
    m68kasm_free(&p->out);
    free(p->src);
}

static int parse_value(const Prog *p, const char *s, uint32_t *v)
{
    char *end;
    if (*s == '$') { *v = (uint32_t)strtoul(s + 1, &end, 16); return *end == 0 && end != s + 1; }
    if (*s >= '0' && *s <= '9') { *v = (uint32_t)strtoul(s, &end, 0); return *end == 0; }
    if (*s == '-') { *v = (uint32_t)strtol(s, &end, 0); return *end == 0; }
    return m68kasm_symbol(&p->out, s, v);
}

static void wr32(Machine *m, uint32_t a, uint32_t v)
{
    m->ram[a] = (uint8_t)(v >> 24); m->ram[a + 1] = (uint8_t)(v >> 16);
    m->ram[a + 2] = (uint8_t)(v >> 8); m->ram[a + 3] = (uint8_t)v;
}

static uint32_t rd(const Machine *m, uint32_t a, int sz)
{
    uint32_t v = 0;
    for (int i = 0; i < sz; i++) v = v << 8 | m->ram[(a + (uint32_t)i) & (RAM_SIZE - 1)];
    return v;
}

/* Returns 0 if every EXPECT holds; writes the differences to msg. */
static int check(const Prog *p, const M68K *c, const Machine *m, char *msg, int msglen)
{
    char buf[4096];
    snprintf(buf, sizeof buf, "%s", p->expect);
    int bad = 0, used = 0;
    msg[0] = 0;
    for (char *tok = strtok(buf, " \t\r"); tok; tok = strtok(NULL, " \t\r")) {
        char *eq = strchr(tok, '=');
        uint32_t want, got = 0;
        int known = 1;
        if (!eq) { known = 0; }
        else {
            *eq = 0;
            const char *key = tok;
            if (!parse_value(p, eq + 1, &want)) known = 0;
            else if (key[0] == 'd' && key[1] >= '0' && key[1] <= '7' && !key[2]) got = c->d[key[1] - '0'];
            else if (key[0] == 'a' && key[1] >= '0' && key[1] <= '7' && !key[2]) got = c->a[key[1] - '0'];
            else if (!strcmp(key, "sp")) got = c->a[7];
            else if (!strcmp(key, "usp")) got = (c->sr & M68K_SR_S) ? c->other_sp : c->a[7];
            else if (!strcmp(key, "ssp")) got = (c->sr & M68K_SR_S) ? c->a[7] : c->other_sp;
            else if (!strcmp(key, "pc")) got = c->pc;
            else if (!strcmp(key, "sr")) got = c->sr;
            else if (!strcmp(key, "x")) got = (c->sr >> 4) & 1;
            else if (!strcmp(key, "n")) got = (c->sr >> 3) & 1;
            else if (!strcmp(key, "z")) got = (c->sr >> 2) & 1;
            else if (!strcmp(key, "v")) got = (c->sr >> 1) & 1;
            else if (!strcmp(key, "c")) got = c->sr & 1;
            else if (!strcmp(key, "cycles")) got = (uint32_t)c->cycles;
            else if (!strcmp(key, "exceptions")) got = c->exceptions;
            else if (!strcmp(key, "stopped")) got = c->stopped;
            else if (!strcmp(key, "halted")) got = c->halted;
            else if (!strcmp(key, "fault_addr")) got = c->fault_addr;
            else if (!strncmp(key, "mem8[", 5) || !strncmp(key, "mem16[", 6) || !strncmp(key, "mem32[", 6)) {
                int sz = key[3] == '8' ? 1 : key[3] == '1' ? 2 : 4;
                char addr[64];
                const char *ob = strchr(key, '['), *cb = strchr(key, ']');
                uint32_t a;
                if (!cb || cb - ob - 1 >= 63) known = 0;
                else {
                    snprintf(addr, sizeof addr, "%.*s", (int)(cb - ob - 1), ob + 1);
                    if (!parse_value(p, addr, &a)) known = 0;
                    else got = rd(m, a, sz);
                }
            } else known = 0;
            *eq = '=';
        }
        if (!known) {
            bad++;
            used += snprintf(msg + used, (size_t)(msglen - used > 0 ? msglen - used : 0), " [bad EXPECT '%s']", tok);
            continue;
        }
        if (got != want) {
            *eq = 0;
            bad++;
            used += snprintf(msg + used, (size_t)(msglen - used > 0 ? msglen - used : 0),
                             " %s=0x%08x (expected 0x%08x)", tok, got, want);
        }
    }
    return bad;
}

static int run_asm_errors(const char *dir)
{
    char **files;
    int n = list_dir(dir, &files), fails = 0;
    if (n <= 0) { printf("FAIL asm-errors: no test files in %s\n", dir); return 1; }
    for (int i = 0; i < n; i++) {
        char *src = read_text_file(files[i]);
        const char *name = strrchr(files[i], '/') + 1;
        char want[200] = "";
        const char *e = src ? strstr(src, "; ERROR ") : NULL;
        if (e) {
            e += 8;
            int l = 0;
            while (e[l] && e[l] != '\n' && l < 199) l++;
            snprintf(want, sizeof want, "%.*s", l, e);
        }
        M68KAsmOut out;
        if (!src || !want[0]) { printf("FAIL asm-errors-68k/%s: missing file or ERROR line\n", name); fails++; }
        else if (m68kasm_assemble(src, &out) == 0) {
            printf("FAIL asm-errors-68k/%s: assembled without error (expected \"%s\")\n", name, want);
            m68kasm_free(&out);
            fails++;
        } else if (!strstr(out.error, want)) {
            printf("FAIL asm-errors-68k/%s: error \"%s\" does not mention \"%s\"\n", name, out.error, want);
            fails++;
        } else {
            printf("PASS asm-errors-68k/%s: rejected (%s)\n", name, out.error);
        }
        free(src);
        free(files[i]);
    }
    free(files);
    return fails;
}

/* "move.w d0,d1 | 3200" ; the instruction is assembled at 0x1000 */
static int run_encodings(const char *path)
{
    char *src = read_text_file(path);
    if (!src) { printf("FAIL encodings: cannot read %s\n", path); return 1; }
    int fails = 0, count = 0, line = 0;
    for (char *s = strtok(src, "\n"); s; s = strtok(NULL, "\n")) {
        line++;
        if (s[0] == '#' || !strchr(s, '|')) continue;
        char *bar = strchr(s, '|');
        *bar = 0;
        uint16_t want[11], got[11];
        int nw = 0;
        for (char *t = bar + 1; nw < 11; ) {
            while (*t == ' ' || *t == '\t') t++;
            if (!*t || *t == '#') break;
            char *end;
            want[nw++] = (uint16_t)strtoul(t, &end, 16);
            if (end == t) { nw = -1; break; }
            t = end;
        }
        char err[256];
        int ng = m68kasm_one(s, 0x1000, got, err, sizeof err);
        count++;
        if (nw <= 0) { printf("FAIL encodings: line %d: bad expected words\n", line); fails++; continue; }
        if (ng < 0) { printf("FAIL encodings: '%s' did not assemble: %s\n", s, err); fails++; continue; }
        if (ng != nw || memcmp(got, want, (size_t)nw * 2)) {
            char g[80] = "", w[80] = "";
            for (int i = 0; i < ng; i++) snprintf(g + strlen(g), sizeof g - strlen(g), " %04x", got[i]);
            for (int i = 0; i < nw; i++) snprintf(w + strlen(w), sizeof w - strlen(w), " %04x", want[i]);
            printf("FAIL encodings: '%s' gave%s, expected%s\n", s, g, w);
            fails++;
        }
    }
    if (!fails) printf("PASS encodings: %d instructions assemble to the words worked out by hand\n", count);
    free(src);
    return fails;
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1], "--asm-errors")) return run_asm_errors(argv[2]) ? 1 : 0;
    if (argc == 3 && !strcmp(argv[1], "--encodings")) return run_encodings(argv[2]) ? 1 : 0;

    Machine *m = malloc(sizeof *m);
    M68KBus bus = { m, bus_rd8, bus_rd16, bus_wr8, bus_wr16, 0 };
    int total[NKINDS] = {0}, one[NKINDS];
    int src_modes[12] = {0}, dst_modes[12] = {0}, one_src[12], one_dst[12];
    int fails = 0, ntests = 0;

    for (int ai = 1; ai < argc; ai++) {
        char **files;
        int n = list_dir(argv[ai], &files);
        const char *dir = strrchr(argv[ai], '/') ? strrchr(argv[ai], '/') + 1 : argv[ai];
        if (n <= 0) { printf("FAIL %s: no test files\n", argv[ai]); fails++; continue; }
        for (int i = 0; i < n; i++) {
            Prog p;
            char err[512];
            ntests++;
            if (load_prog(&p, files[i], err, sizeof err)) {
                printf("FAIL %s/%s: %s\n", dir, p.name, err);
                fails++;
                free_prog(&p);
                free(files[i]);
                continue;
            }
            memset(m, 0, sizeof *m);
            M68K c;
            memset(&c, 0, sizeof c);
            m->cpu = &c;
            if (p.out.base + p.out.size > RAM_SIZE) {
                printf("FAIL %s/%s: program does not fit in RAM\n", dir, p.name);
                fails++; free_prog(&p); free(files[i]); continue;
            }
            memcpy(m->ram + p.out.base, p.out.image, p.out.size);
            /* vectors: the program's own, then the defaults */
            int set[256] = {0}, vec_bad = 0;
            for (int v = 0; v < 256 && v * 4u + 4 <= p.out.base + p.out.size; v++)
                if (v * 4u >= p.out.base && rd(m, v * 4u, 4)) set[v] = 1;
            for (int k = 0; k < p.nvecs; k++) {
                uint32_t a;
                if (p.vecs[k].vec < 0 || p.vecs[k].vec > 255 || !m68kasm_symbol(&p.out, p.vecs[k].label, &a)) vec_bad = 1;
                else { wr32(m, (uint32_t)p.vecs[k].vec * 4u, a); set[p.vecs[k].vec] = 1; }
            }
            uint32_t start;
            if (!m68kasm_symbol(&p.out, "start", &start)) start = p.out.base;
            if (!set[0]) wr32(m, 0, 0x0FFF00);
            if (!set[1]) wr32(m, 4, start);
            for (int v = 2; v < 256; v++) if (!set[v]) wr32(m, (uint32_t)v * 4u, TRAP_ADDR);
            m->ram[TRAP_ADDR] = 0x4E; m->ram[TRAP_ADDR + 1] = 0x72;
            m->ram[TRAP_ADDR + 2] = 0x27; m->ram[TRAP_ADDR + 3] = 0x00;
            if (vec_bad) {
                printf("FAIL %s/%s: bad VECTOR line\n", dir, p.name);
                fails++; free_prog(&p); free(files[i]); continue;
            }

            m68k_reset(&c, &bus);
            memset(one, 0, sizeof one);
            memset(one_src, 0, sizeof one_src);
            memset(one_dst, 0, sizeof one_dst);
            int steps = 0, looped = 0;
            for (; steps < STEP_LIMIT && !c.halted; steps++) {
                if (m->timed_armed && c.cycles >= m->timed_at) {
                    m68k_set_ipl(&c, m->timed_level);
                    m->timed_armed = 0;
                }
                unsigned mask = (c.sr >> 8) & 7;
                int wake = c.nmi || c.ipl > mask;
                if (c.stopped && !wake) {
                    if (!m->timed_armed) break;
                    c.cycles = m->timed_at;    /* idle until the timed level */
                    continue;
                }
                if (!c.stopped && !wake && !(c.pc & 1)) {
                    uint16_t op = bus_rd16(m, c.pc & 0xFFFFFF);
                    if (op == 0x60FE) { looped = 1; break; }
                    int k = kind_of(op);
                    if (k >= 0) one[k] = 1;
                    if ((op >> 12) >= 1 && (op >> 12) <= 3) {
                        int s = mode_index((op >> 3) & 7, op & 7), d = mode_index((op >> 6) & 7, (op >> 9) & 7);
                        if (s >= 0) one_src[s] = 1;
                        if (d >= 0) one_dst[d] = 1;
                    }
                }
                m68k_step(&c, &bus);
            }

            char msg[2048];
            if (!c.halted && !c.stopped && !looped) {
                printf("FAIL %s/%s: did not stop within %d steps (pc=0x%06x)\n", dir, p.name, STEP_LIMIT, c.pc);
                fails++;
            } else if (c.stopped && c.pc == TRAP_ADDR + 4) {
                printf("FAIL %s/%s: took an unexpected exception (stack: sr=0x%04x pc=0x%06x)\n", dir, p.name,
                       rd(m, c.a[7], 2), rd(m, c.a[7] + 2, 4));
                fails++;
            } else if (!p.expect[0]) {
                printf("FAIL %s/%s: no EXPECT lines\n", dir, p.name);
                fails++;
            } else if (check(&p, &c, m, msg, sizeof msg)) {
                printf("FAIL %s/%s:%s\n", dir, p.name, msg);
                fails++;
            } else {
                printf("PASS %s/%s: %s\n", dir, p.name, p.desc);
                for (int k = 0; k < NKINDS; k++) total[k] += one[k];
                for (int k = 0; k < 12; k++) { src_modes[k] += one_src[k]; dst_modes[k] += one_dst[k]; }
            }
            free_prog(&p);
            free(files[i]);
        }
        free(files);
    }

    int missing = 0;
    for (int k = 0; k < NKINDS; k++)
        if (!total[k]) { printf("FAIL coverage-68k: %s is not run by any passing test\n", kinds[k].name); missing++; }
    static const char *const mn[12] = { "Dn", "An", "(An)", "(An)+", "-(An)", "d16(An)", "d8(An,Xn)",
                                        "abs.w", "abs.l", "d16(PC)", "d8(PC,Xn)", "#imm" };
    for (int k = 0; k < 12; k++) {
        if (!src_modes[k]) { printf("FAIL coverage-68k: no passing MOVE reads from %s\n", mn[k]); missing++; }
        if (k != 1 && k < 9 && !dst_modes[k]) { printf("FAIL coverage-68k: no passing MOVE writes to %s\n", mn[k]); missing++; }
    }
    if (!missing) printf("PASS coverage-68k: all %d instruction kinds and every MOVE addressing mode run in %d tests\n", NKINDS, ntests);
    fails += missing;
    free(m);
    return fails ? 1 : 0;
}
