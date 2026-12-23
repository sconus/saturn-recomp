/* sh2recomp: generic SH-2 to C static recompiler.
 *
 *   sh2recomp -i image.bin [-b base] -e entry [-e entry ...] [-E file] -o out.c
 *
 * Reads a program image loaded at `base`, discovers code from the entry
 * points and writes one C file for runtime/recomp/rc_runtime.c. It knows
 * the SH-2 and nothing about any particular program.
 * -E reads more entry points from a file, one per line (# starts a
 * comment); a log written by a run (rc_write_log) can be fed back this
 * way for a second pass. Addresses outside the image are ignored.
 * Each generated function carries the address ranges it was made from
 * and a hash of their bytes, so the runtime can tell when the code in
 * memory has changed. See plans/02-sh2-recompiler.md and
 * plans/05-loader-hle-bios.md.
 */
#include "../runtime/sh2/sh2_isa.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* per-halfword flags */
#define F_INSN    0x01   /* decoded as an instruction (as a normal start) */
#define F_SLOT    0x02   /* decoded as a delay slot                       */
#define F_BSTART  0x04   /* a basic block starts here                     */
#define F_LIT     0x08   /* read as data by a PC-relative load or a table */
#define F_ENTRY   0x10   /* reached from the dispatcher (call, entry, ...) */
#define F_QUEUED  0x20
#define F_RESUME  0x40   /* event point inside a block: gets a label   */
#define F_IDLE    0x80   /* in a loop without stores (plans/14): reads note
                            how long their values stay the same          */

static uint8_t  *img;
static uint32_t  base, size;
static uint8_t  *fl;           /* size/2 entries */
static uint32_t *work;
static int       nwork, capwork;

static int stat_tables, stat_table_entries, stat_unresolved, stat_resolved;

static int in_img(uint32_t a, uint32_t len) { return a >= base && a - base + len <= size && a - base + len >= len; }
static uint16_t rd16(uint32_t a) { a -= base; return (uint16_t)((img[a] << 8) | img[a + 1]); }
static uint32_t rd32(uint32_t a) { return ((uint32_t)rd16(a) << 16) | rd16(a + 2); }
static uint8_t *flag(uint32_t a) { return &fl[(a - base) >> 1]; }

static void push(uint32_t a)
{
    if (!in_img(a, 2) || (a & 1)) return;
    if (*flag(a) & F_QUEUED) return;
    *flag(a) |= F_QUEUED;
    if (nwork == capwork) { capwork = capwork ? capwork * 2 : 256; work = realloc(work, (size_t)capwork * sizeof *work); }
    work[nwork++] = a;
}

static void add_target(uint32_t a)
{
    if (!in_img(a, 2) || (a & 1)) return;
    *flag(a) |= F_BSTART;
    push(a);
}

static void add_entry(uint32_t a)
{
    if (!in_img(a, 2) || (a & 1)) return;
    *flag(a) |= F_BSTART | F_ENTRY;
    push(a);
}

static void mark_lit(uint32_t a, uint32_t len)
{
    for (uint32_t i = 0; i < len; i += 2)
        if (in_img(a + i, 2)) *flag(a + i) |= F_LIT;
}

/* register of a field letter, -1 if the instruction has none */
static int reg_field(const SH2Insn *in, uint16_t op, char c)
{
    int w;
    uint32_t v = sh2_field(in, op, c, &w);
    return w ? (int)v : -1;
}

/* ---- constant tracking within one straight run of code ---- */

typedef struct {
    int      known[16];
    uint32_t val[16];
    int      have_mova;
    uint32_t mova;
} Track;

static uint32_t lit_addr(const SH2Insn *in, uint16_t op, uint32_t pc)
{
    uint32_t d = op & 0xFF;
    if (in->op == OP_MOVW_PC) return pc + 4 + d * 2;
    return ((pc + 4) & ~3u) + d * 4;       /* mov.l @(disp,PC) and mova */
}

static void track(Track *t, const SH2Insn *in, uint16_t op, uint32_t pc)
{
    int n = reg_field(in, op, 'n'), m = reg_field(in, op, 'm');
    switch (in->op) {
    case OP_MOV_I: t->known[n] = 1; t->val[n] = (uint32_t)(int32_t)(int8_t)(op & 0xFF); return;
    case OP_MOVL_PC: {
        uint32_t a = lit_addr(in, op, pc);
        mark_lit(a, 4);
        if (in_img(a, 4)) { t->known[n] = 1; t->val[n] = rd32(a); } else t->known[n] = 0;
        return;
    }
    case OP_MOVW_PC: {
        uint32_t a = lit_addr(in, op, pc);
        mark_lit(a, 2);
        if (in_img(a, 2)) { t->known[n] = 1; t->val[n] = (uint32_t)(int32_t)(int16_t)rd16(a); } else t->known[n] = 0;
        return;
    }
    case OP_MOVA:
        t->known[0] = 1; t->val[0] = lit_addr(in, op, pc);
        t->have_mova = 1; t->mova = t->val[0];
        return;
    case OP_MOV:   t->known[n] = t->known[m]; t->val[n] = t->val[m]; return;
    case OP_ADD_I: t->val[n] += (uint32_t)(int32_t)(int8_t)(op & 0xFF); return;
    default: break;
    }
    /* anything else: forget every register the instruction names */
    if (n >= 0) t->known[n] = 0;
    if (m >= 0) t->known[m] = 0;
    if (strstr(in->syntax, "R0")) t->known[0] = 0;
}

/* Try a jump table at the last mova. */
static void scan_table(uint32_t tab, int words, uint32_t braf_base)
{
    int found = 0;
    for (int k = 0; k < 256; k++) {
        uint32_t a = tab + (uint32_t)(k * (words ? 2 : 4));
        if (!in_img(a, words ? 2 : 4)) break;
        if (*flag(a) & (F_INSN | F_SLOT)) break;
        if (!words && (*flag(a + 2) & (F_INSN | F_SLOT))) break;
        uint32_t target = words ? braf_base + (uint32_t)(int32_t)(int16_t)rd16(a) : rd32(a);
        if ((target & 1) || !in_img(target, 2) || !sh2_decode(rd16(target))) break;
        if (target >= a && target < a + (words ? 2u : 4u)) break;
        mark_lit(a, words ? 2 : 4);
        add_entry(target);
        found++;
    }
    if (found) { stat_tables++; stat_table_entries += found; }
    else stat_unresolved++;
}

static void explore(uint32_t a)
{
    Track t;
    memset(&t, 0, sizeof t);
    while (in_img(a, 2)) {
        uint8_t *f = flag(a);
        if (*f & F_INSN) { *f |= F_BSTART; return; }   /* joined known code */
        if (*f & F_LIT) return;                        /* ran into data     */
        uint16_t op = rd16(a);
        const SH2Insn *in = sh2_decode(op);
        *f |= F_INSN;
        if (!in) return;

        if (in->flags & SH2F_DELAYED) {
            uint32_t s = a + 2;
            if (in_img(s, 2)) {
                *flag(s) |= F_SLOT;
                const SH2Insn *sin = sh2_decode(rd16(s));
                if (!sin || (sin->flags & SH2F_SLOTILL)) return;   /* handed to the interpreter */
            }
            int r = reg_field(in, op, 'm');
            /* registers are read before the slot runs */
            int known = r >= 0 && t.known[r];
            uint32_t rv = known ? t.val[r] : 0;
            if (in_img(s, 2)) {
                const SH2Insn *sin = sh2_decode(rd16(s));
                track(&t, sin, rd16(s), s);
            }
            switch (in->op) {
            case OP_BRA:  add_target(sh2_branch_target(in, op, a)); return;
            case OP_BSR:  add_entry(sh2_branch_target(in, op, a)); add_entry(a + 4); return;
            case OP_BTS:
            case OP_BFS:  add_target(sh2_branch_target(in, op, a)); add_target(a + 4); return;
            case OP_JMP:
            case OP_JSR:
                if (known) { add_entry(rv); stat_resolved++; }
                else if (t.have_mova) scan_table(t.mova, 0, 0);
                else stat_unresolved++;
                if (in->op == OP_JSR) add_entry(a + 4);
                return;
            case OP_BRAF:
            case OP_BSRF:
                if (known) { add_entry(a + 4 + rv); stat_resolved++; }
                else if (t.have_mova) scan_table(t.mova, 1, a + 4);
                else stat_unresolved++;
                if (in->op == OP_BSRF) add_entry(a + 4);
                return;
            default:      return;   /* rts, rte */
            }
        }
        if (in->op == OP_BT || in->op == OP_BF) {
            add_target(sh2_branch_target(in, op, a));
            add_target(a + 2);
            return;
        }
        if (in->op == OP_TRAPA || in->op == OP_SLEEP) { add_entry(a + 2); return; }
        track(&t, in, op, a);
        a += 2;
    }
}

/* ---- blocks and functions ---- */

typedef struct {
    uint32_t start, end;   /* [start, end) including a delay slot */
    int      func;
} Block;

static Block *blocks;
static int    nblocks;
static int   *parent;

static int find(int x) { while (parent[x] != x) x = parent[x] = parent[parent[x]]; return x; }
static void unite(int a, int b) { a = find(a); b = find(b); if (a != b) parent[b] = a; }

static int block_at(uint32_t a)
{
    int lo = 0, hi = nblocks;
    while (lo < hi) { int mid = (lo + hi) / 2; if (blocks[mid].start < a) lo = mid + 1; else hi = mid; }
    return (lo < nblocks && blocks[lo].start == a) ? lo : -1;
}

static int is_block_start(uint32_t a)
{
    return in_img(a, 2) && (*flag(a) & F_BSTART) && (*flag(a) & F_INSN);
}

/* Find where a block ends. */
static uint32_t block_end(uint32_t a)
{
    for (;;) {
        const SH2Insn *in = sh2_decode(rd16(a));
        if (!in) return a + 2;
        if (in->flags & SH2F_DELAYED) return a + 4;
        if (in->flags & SH2F_BRANCH) return a + 2;
        if (in->op == OP_TRAPA || in->op == OP_SLEEP) return a + 2;
        a += 2;
        if (!in_img(a, 2) || !(*flag(a) & F_INSN) || (*flag(a) & F_BSTART)) return a;
    }
}

/* Successors of a block reached by ordinary branches or fall-through
 * (not calls, returns or computed jumps). Up to 2. */
static int slot_ok(uint32_t s)
{
    const SH2Insn *sin = in_img(s, 2) ? sh2_decode(rd16(s)) : NULL;
    return sin && !(sin->flags & SH2F_SLOTILL);
}

static int successors(const Block *b, uint32_t out[2])
{
    uint32_t a = b->start;
    for (;;) {
        uint16_t op = rd16(a);
        const SH2Insn *in = sh2_decode(op);
        if (!in) return 0;
        switch (in->op) {
        case OP_BT: case OP_BF:
            out[0] = sh2_branch_target(in, op, a); out[1] = a + 2; return 2;
        case OP_BTS: case OP_BFS:
            if (!slot_ok(a + 2)) return 0;
            out[0] = sh2_branch_target(in, op, a); out[1] = a + 4; return 2;
        case OP_BRA:
            if (!slot_ok(a + 2)) return 0;
            out[0] = sh2_branch_target(in, op, a); return 1;
        default:
            break;
        }
        if ((in->flags & SH2F_BRANCH) || in->op == OP_TRAPA || in->op == OP_SLEEP) return 0;
        a += 2;
        if (a >= b->end) { out[0] = a; return 1; }
    }
}

/* ---- emission ---- */

static FILE *out;

static int idle_rd;   /* emitting an F_IDLE instruction: RD -> RDI */

static void o(const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    if (n < 0 || n >= (int)sizeof buf) {          /* long: as it is */
        va_start(ap, fmt);
        vfprintf(out, fmt, ap);
        va_end(ap);
        return;
    }
    for (const char *q = buf; *q; q++) {
        if (idle_rd && q[0] == 'R' && q[1] == 'D' && (q[2] == '8' || q[2] == '1' || q[2] == '3') &&
            (q == buf || !(q[-1] == '_' || (q[-1] >= 'A' && q[-1] <= 'Z') || (q[-1] >= 'a' && q[-1] <= 'z')))) {
            fputs("RDI", out);
            q += 1;
            continue;
        }
        fputc(*q, out);
    }
}

/* ---- waiting loops (plans/14-speed-black-screens.md) ----
 *
 * A loop is a backward bt/bf/bt.s/bf.s/bra whose body, from the target to
 * the branch and its delay slot, runs straight through: no other branch,
 * no store, no instruction whose reads go through a helper. If one pass
 * leaves the registers as the pass before did, reads only memory that
 * stays the same and fills no cache line, every following pass is the
 * same until the CPU must stop, so RC_IDLE skips whole passes at once. */
static int stores(SH2Op op)
{
    switch (op) {
    case OP_MOVB_S: case OP_MOVW_S: case OP_MOVL_S: case OP_MOVB_M: case OP_MOVW_M: case OP_MOVL_M:
    case OP_MOVB_S4: case OP_MOVW_S4: case OP_MOVL_S4: case OP_MOVB_S0: case OP_MOVW_S0: case OP_MOVL_S0:
    case OP_MOVB_SG: case OP_MOVW_SG: case OP_MOVL_SG: case OP_ANDB: case OP_ORB: case OP_XORB: case OP_TAS:
    case OP_STCL_SR: case OP_STCL_GBR: case OP_STCL_VBR: case OP_STSL_MACH: case OP_STSL_MACL: case OP_STSL_PR:
    case OP_MACL: case OP_MACW:
        return 1;
    default:
        return 0;
    }
}

/* the loop start of an idle loop whose branch is at a, or 0 */
static uint32_t idle_loop(uint32_t a)
{
    if (!in_img(a, 2) || !(*flag(a) & F_INSN)) return 0;
    uint16_t op = rd16(a);
    const SH2Insn *in = sh2_decode(op);
    if (!in || !(in->op == OP_BT || in->op == OP_BF || in->op == OP_BTS || in->op == OP_BFS || in->op == OP_BRA))
        return 0;
    uint32_t tgt = sh2_branch_target(in, op, a);
    if (tgt > a || tgt < base || a - tgt > 64) return 0;
    for (uint32_t x = tgt; x < a; x += 2) {
        if (!(*flag(x) & F_INSN)) return 0;
        const SH2Insn *b = sh2_decode(rd16(x));
        if (!b || (b->flags & (SH2F_BRANCH | SH2F_DELAYED)) || b->op == OP_TRAPA || b->op == OP_SLEEP || stores(b->op))
            return 0;
    }
    if (in->flags & SH2F_DELAYED) {
        const SH2Insn *sl = in_img(a + 2, 2) ? sh2_decode(rd16(a + 2)) : NULL;
        if (!sl || (sl->flags & SH2F_SLOTILL) || stores(sl->op)) return 0;
    }
    return tgt;
}

static int cur_func;

/* Go to `to`. A taken jump makes the next instruction an event point
 * (plans/03-two-cpus-onchip.md); falling through in sequence does not.
 * idle: the back jump of a waiting loop. */
static void emit_goto_idle(uint32_t to, const char *ind, int taken, int idle)
{
    int b = block_at(to);
    if (b < 0 || blocks[b].func != cur_func) {
        o("%s%s(0x%08xu);\n", ind, taken ? "JUMP_TO" : "EXIT_TO", to);
        return;
    }
    if (idle) o("%sRC_IDLE(0x%08xu);\n", ind, to);
    if (taken) o("%sEVENT_CHECK(0x%08xu);\n", ind, to);
    o("%sgoto L_%08x;\n", ind, to);
}

static void emit_goto(uint32_t to, const char *ind, int taken) { emit_goto_idle(to, ind, taken, 0); }

/* Does the instruction at a start at an event point because it uses the
 * data bus (itself, or in its delay slot)? Same rule as the interpreter. */
static int is_event_insn(uint32_t a)
{
    const SH2Insn *in = sh2_decode(rd16(a));
    if (!in) return 0;
    if (in->flags & SH2F_MEM) return 1;
    if (in->flags & SH2F_DELAYED) {
        const SH2Insn *sin = in_img(a + 2, 2) ? sh2_decode(rd16(a + 2)) : NULL;
        return sin && !(sin->flags & SH2F_SLOTILL) && (sin->flags & SH2F_MEM);
    }
    return 0;
}

static void comment(uint32_t a, const char *what)
{
    char text[96];
    uint16_t op = rd16(a);
    sh2_disasm(op, a, text, sizeof text);
    o("    /* %08x  %04x  %-28s%s */\n", a, op, text, what);
}

/* Alignment checks for an instruction; fault_pc is where the interpreter
 * must restart (the instruction itself, or the branch owning the slot). */
static void emit_checks(const SH2Insn *in, uint16_t op, uint32_t fault_pc)
{
    int n = (op >> 8) & 15, m = (op >> 4) & 15;
    uint32_t d4 = op & 15, d8 = op & 0xFF;
    const char *mask = in->size == 4 ? "3u" : "1u";
    if (in->size == 1) return;
    switch (in->op) {
    case OP_MOVW_S: case OP_MOVL_S:
        o("    FAULT_IF(c->r[%d] & %s, 0x%08xu);\n", n, mask, fault_pc); break;
    case OP_MOVW_L: case OP_MOVL_L: case OP_MOVW_P: case OP_MOVL_P:
        o("    FAULT_IF(c->r[%d] & %s, 0x%08xu);\n", m, mask, fault_pc); break;
    case OP_MOVW_M: case OP_MOVL_M:
        o("    FAULT_IF((c->r[%d] - %du) & %s, 0x%08xu);\n", n, in->size, mask, fault_pc); break;
    case OP_MOVW_S4: case OP_MOVW_L4:
        o("    FAULT_IF((c->r[%d] + %uu) & 1u, 0x%08xu);\n", m, d4 * 2, fault_pc); break;
    case OP_MOVL_S4:
        o("    FAULT_IF((c->r[%d] + %uu) & 3u, 0x%08xu);\n", n, d4 * 4, fault_pc); break;
    case OP_MOVL_L4:
        o("    FAULT_IF((c->r[%d] + %uu) & 3u, 0x%08xu);\n", m, d4 * 4, fault_pc); break;
    case OP_MOVW_S0: case OP_MOVL_S0:
        o("    FAULT_IF((c->r[0] + c->r[%d]) & %s, 0x%08xu);\n", n, mask, fault_pc); break;
    case OP_MOVW_L0: case OP_MOVL_L0:
        o("    FAULT_IF((c->r[0] + c->r[%d]) & %s, 0x%08xu);\n", m, mask, fault_pc); break;
    case OP_MOVW_SG: case OP_MOVL_SG: case OP_MOVW_LG: case OP_MOVL_LG:
        o("    FAULT_IF((c->gbr + %uu) & %s, 0x%08xu);\n", d8 * in->size, mask, fault_pc); break;
    case OP_MACL:
        o("    FAULT_IF((c->r[%d] | c->r[%d]) & 3u, 0x%08xu);\n", n, m, fault_pc); break;
    case OP_MACW:
        o("    FAULT_IF((c->r[%d] | c->r[%d]) & 1u, 0x%08xu);\n", n, m, fault_pc); break;
    case OP_LDCL_SR: case OP_LDCL_GBR: case OP_LDCL_VBR:
    case OP_LDSL_MACH: case OP_LDSL_MACL: case OP_LDSL_PR:
        o("    FAULT_IF(c->r[%d] & 3u, 0x%08xu);\n", n, fault_pc); break;
    case OP_STCL_SR: case OP_STCL_GBR: case OP_STCL_VBR:
    case OP_STSL_MACH: case OP_STSL_MACL: case OP_STSL_PR:
        o("    FAULT_IF((c->r[%d] - 4u) & 3u, 0x%08xu);\n", n, fault_pc); break;
    default: break;
    }
}

/* The body of a non-branch instruction at pc. */
static void emit_body(const SH2Insn *in, uint16_t op, uint32_t pc)
{
    int n = (op >> 8) & 15, m = (op >> 4) & 15;
    uint32_t d4 = op & 15, d8 = op & 0xFF, i8 = op & 0xFF;
    uint32_t si8 = (uint32_t)(int32_t)(int8_t)i8;
    switch (in->op) {
    case OP_MOV_I:   o("    c->r[%d] = 0x%08xu;\n", n, si8); break;
    case OP_MOVW_PC: o("    c->r[%d] = SX16(RD16(0x%08xu));\n", n, pc + 4 + d8 * 2); break;
    case OP_MOVL_PC: {
        uint32_t a = ((pc + 4) & ~3u) + d8 * 4;
        if (in_img(a, 4)) o("    c->r[%d] = RD32(0x%08xu);   /* 0x%08x in the image */\n", n, a, rd32(a));
        else o("    c->r[%d] = RD32(0x%08xu);\n", n, a);
        break;
    }
    case OP_MOV:     o("    c->r[%d] = c->r[%d];\n", n, m); break;
    case OP_MOVB_S:  o("    WR8(c->r[%d], c->r[%d]);\n", n, m); break;
    case OP_MOVW_S:  o("    WR16(c->r[%d], c->r[%d]);\n", n, m); break;
    case OP_MOVL_S:  o("    WR32(c->r[%d], c->r[%d]);\n", n, m); break;
    case OP_MOVB_L:  o("    c->r[%d] = SX8(RD8(c->r[%d]));\n", n, m); break;
    case OP_MOVW_L:  o("    c->r[%d] = SX16(RD16(c->r[%d]));\n", n, m); break;
    case OP_MOVL_L:  o("    c->r[%d] = RD32(c->r[%d]);\n", n, m); break;
    case OP_MOVB_M: case OP_MOVW_M: case OP_MOVL_M: {
        const char *w = in->size == 1 ? "WR8" : in->size == 2 ? "WR16" : "WR32";
        o("    { uint32_t a = c->r[%d] - %du; %s(a, c->r[%d]); c->r[%d] = a; }\n", n, in->size, w, m, n);
        break;
    }
    case OP_MOVB_P: case OP_MOVW_P: case OP_MOVL_P: {
        const char *r = in->size == 1 ? "SX8(RD8(a))" : in->size == 2 ? "SX16(RD16(a))" : "RD32(a)";
        if (n == m) o("    { uint32_t a = c->r[%d]; c->r[%d] = %s; }\n", m, n, r);
        else o("    { uint32_t a = c->r[%d]; c->r[%d] = a + %du; c->r[%d] = %s; }\n", m, m, in->size, n, r);
        break;
    }
    case OP_MOVB_S4: o("    WR8(c->r[%d] + %uu, c->r[0]);\n", m, d4); break;
    case OP_MOVW_S4: o("    WR16(c->r[%d] + %uu, c->r[0]);\n", m, d4 * 2); break;
    case OP_MOVL_S4: o("    WR32(c->r[%d] + %uu, c->r[%d]);\n", n, d4 * 4, m); break;
    case OP_MOVB_L4: o("    c->r[0] = SX8(RD8(c->r[%d] + %uu));\n", m, d4); break;
    case OP_MOVW_L4: o("    c->r[0] = SX16(RD16(c->r[%d] + %uu));\n", m, d4 * 2); break;
    case OP_MOVL_L4: o("    c->r[%d] = RD32(c->r[%d] + %uu);\n", n, m, d4 * 4); break;
    case OP_MOVB_S0: o("    WR8(c->r[0] + c->r[%d], c->r[%d]);\n", n, m); break;
    case OP_MOVW_S0: o("    WR16(c->r[0] + c->r[%d], c->r[%d]);\n", n, m); break;
    case OP_MOVL_S0: o("    WR32(c->r[0] + c->r[%d], c->r[%d]);\n", n, m); break;
    case OP_MOVB_L0: o("    c->r[%d] = SX8(RD8(c->r[0] + c->r[%d]));\n", n, m); break;
    case OP_MOVW_L0: o("    c->r[%d] = SX16(RD16(c->r[0] + c->r[%d]));\n", n, m); break;
    case OP_MOVL_L0: o("    c->r[%d] = RD32(c->r[0] + c->r[%d]);\n", n, m); break;
    case OP_MOVB_SG: o("    WR8(c->gbr + %uu, c->r[0]);\n", d8); break;
    case OP_MOVW_SG: o("    WR16(c->gbr + %uu, c->r[0]);\n", d8 * 2); break;
    case OP_MOVL_SG: o("    WR32(c->gbr + %uu, c->r[0]);\n", d8 * 4); break;
    case OP_MOVB_LG: o("    c->r[0] = SX8(RD8(c->gbr + %uu));\n", d8); break;
    case OP_MOVW_LG: o("    c->r[0] = SX16(RD16(c->gbr + %uu));\n", d8 * 2); break;
    case OP_MOVL_LG: o("    c->r[0] = RD32(c->gbr + %uu);\n", d8 * 4); break;
    case OP_MOVA:    o("    c->r[0] = 0x%08xu;\n", ((pc + 4) & ~3u) + d8 * 4); break;
    case OP_MOVT:    o("    c->r[%d] = T_;\n", n); break;
    case OP_SWAPB:   o("    { uint32_t v = c->r[%d]; c->r[%d] = (v & 0xFFFF0000u) | ((v << 8) & 0xFF00u) | ((v >> 8) & 0xFFu); }\n", m, n); break;
    case OP_SWAPW:   o("    { uint32_t v = c->r[%d]; c->r[%d] = (v << 16) | (v >> 16); }\n", m, n); break;
    case OP_XTRCT:   o("    c->r[%d] = (c->r[%d] << 16) | (c->r[%d] >> 16);\n", n, m, n); break;

    case OP_ADD:     o("    c->r[%d] += c->r[%d];\n", n, m); break;
    case OP_ADD_I:   o("    c->r[%d] += 0x%08xu;\n", n, si8); break;
    case OP_ADDC:    o("    { uint64_t r = (uint64_t)c->r[%d] + c->r[%d] + T_; c->r[%d] = (uint32_t)r; SET_T(r >> 32); }\n", n, m, n); break;
    case OP_ADDV:    o("    { int64_t r = (int64_t)(int32_t)c->r[%d] + (int32_t)c->r[%d]; c->r[%d] = (uint32_t)r; SET_T(r != (int32_t)r); }\n", n, m, n); break;
    case OP_CMPEQ_I: o("    SET_T(c->r[0] == 0x%08xu);\n", si8); break;
    case OP_CMPEQ:   o("    SET_T(c->r[%d] == c->r[%d]);\n", n, m); break;
    case OP_CMPHS:   o("    SET_T(c->r[%d] >= c->r[%d]);\n", n, m); break;
    case OP_CMPGE:   o("    SET_T((int32_t)c->r[%d] >= (int32_t)c->r[%d]);\n", n, m); break;
    case OP_CMPHI:   o("    SET_T(c->r[%d] > c->r[%d]);\n", n, m); break;
    case OP_CMPGT:   o("    SET_T((int32_t)c->r[%d] > (int32_t)c->r[%d]);\n", n, m); break;
    case OP_CMPPZ:   o("    SET_T((int32_t)c->r[%d] >= 0);\n", n); break;
    case OP_CMPPL:   o("    SET_T((int32_t)c->r[%d] > 0);\n", n); break;
    case OP_CMPSTR:  o("    { uint32_t x = c->r[%d] ^ c->r[%d]; SET_T(((x - 0x01010101u) & ~x & 0x80808080u) != 0); }\n", n, m); break;
    case OP_DIV1:    o("    rc_div1(c, %d, %d);\n", n, m); break;
    case OP_DIV0S:   o("    { uint32_t q = c->r[%d] >> 31, mm = c->r[%d] >> 31; c->sr = (c->sr & ~0x301u) | (q << 8) | (mm << 9) | (q ^ mm); }\n", n, m); break;
    case OP_DIV0U:   o("    c->sr &= ~0x301u;\n"); break;
    case OP_DMULS:   o("    { int64_t p = (int64_t)(int32_t)c->r[%d] * (int32_t)c->r[%d]; c->mach = (uint32_t)((uint64_t)p >> 32); c->macl = (uint32_t)p; }\n", n, m); break;
    case OP_DMULU:   o("    { uint64_t p = (uint64_t)c->r[%d] * c->r[%d]; c->mach = (uint32_t)(p >> 32); c->macl = (uint32_t)p; }\n", n, m); break;
    case OP_DT:      o("    SET_T(--c->r[%d] == 0);\n", n); break;
    case OP_EXTSB:   o("    c->r[%d] = SX8(c->r[%d]);\n", n, m); break;
    case OP_EXTSW:   o("    c->r[%d] = SX16(c->r[%d]);\n", n, m); break;
    case OP_EXTUB:   o("    c->r[%d] = c->r[%d] & 0xFFu;\n", n, m); break;
    case OP_EXTUW:   o("    c->r[%d] = c->r[%d] & 0xFFFFu;\n", n, m); break;
    case OP_MACL:    o("    rc_mac_l(c, %d, %d);\n", n, m); break;
    case OP_MACW:    o("    rc_mac_w(c, %d, %d);\n", n, m); break;
    case OP_MULL:    o("    c->macl = c->r[%d] * c->r[%d];\n", n, m); break;
    case OP_MULSW:   o("    c->macl = (uint32_t)((int32_t)(int16_t)c->r[%d] * (int16_t)c->r[%d]);\n", n, m); break;
    case OP_MULUW:   o("    c->macl = (uint32_t)(uint16_t)c->r[%d] * (uint16_t)c->r[%d];\n", n, m); break;
    case OP_NEG:     o("    c->r[%d] = 0u - c->r[%d];\n", n, m); break;
    case OP_NEGC:    o("    { uint64_t r = 0ull - c->r[%d] - T_; c->r[%d] = (uint32_t)r; SET_T(r >> 32); }\n", m, n); break;
    case OP_SUB:     o("    c->r[%d] -= c->r[%d];\n", n, m); break;
    case OP_SUBC:    o("    { uint64_t r = (uint64_t)c->r[%d] - c->r[%d] - T_; c->r[%d] = (uint32_t)r; SET_T(r >> 32); }\n", n, m, n); break;
    case OP_SUBV:    o("    { int64_t r = (int64_t)(int32_t)c->r[%d] - (int32_t)c->r[%d]; c->r[%d] = (uint32_t)r; SET_T(r != (int32_t)r); }\n", n, m, n); break;

    case OP_AND:     o("    c->r[%d] &= c->r[%d];\n", n, m); break;
    case OP_AND_I:   o("    c->r[0] &= 0x%02xu;\n", i8); break;
    case OP_ANDB:    o("    { uint32_t a = c->gbr + c->r[0]; WR8(a, RD8(a) & 0x%02xu); }\n", i8); break;
    case OP_NOT:     o("    c->r[%d] = ~c->r[%d];\n", n, m); break;
    case OP_OR:      o("    c->r[%d] |= c->r[%d];\n", n, m); break;
    case OP_OR_I:    o("    c->r[0] |= 0x%02xu;\n", i8); break;
    case OP_ORB:     o("    { uint32_t a = c->gbr + c->r[0]; WR8(a, RD8(a) | 0x%02xu); }\n", i8); break;
    case OP_TAS:     o("    { uint32_t a = c->r[%d]; uint8_t v = RD8(a); SET_T(v == 0); WR8(a, v | 0x80u); }\n", n); break;
    case OP_TST:     o("    SET_T((c->r[%d] & c->r[%d]) == 0);\n", n, m); break;
    case OP_TST_I:   o("    SET_T((c->r[0] & 0x%02xu) == 0);\n", i8); break;
    case OP_TSTB:    o("    SET_T((RD8(c->gbr + c->r[0]) & 0x%02xu) == 0);\n", i8); break;
    case OP_XOR:     o("    c->r[%d] ^= c->r[%d];\n", n, m); break;
    case OP_XOR_I:   o("    c->r[0] ^= 0x%02xu;\n", i8); break;
    case OP_XORB:    o("    { uint32_t a = c->gbr + c->r[0]; WR8(a, RD8(a) ^ 0x%02xu); }\n", i8); break;

    case OP_ROTL:    o("    { uint32_t v = c->r[%d]; SET_T(v >> 31); c->r[%d] = (v << 1) | (v >> 31); }\n", n, n); break;
    case OP_ROTR:    o("    { uint32_t v = c->r[%d]; SET_T(v & 1u); c->r[%d] = (v >> 1) | (v << 31); }\n", n, n); break;
    case OP_ROTCL:   o("    { uint32_t v = c->r[%d], t = T_; SET_T(v >> 31); c->r[%d] = (v << 1) | t; }\n", n, n); break;
    case OP_ROTCR:   o("    { uint32_t v = c->r[%d], t = T_; SET_T(v & 1u); c->r[%d] = (v >> 1) | (t << 31); }\n", n, n); break;
    case OP_SHAL: case OP_SHLL:
                     o("    SET_T(c->r[%d] >> 31); c->r[%d] <<= 1;\n", n, n); break;
    case OP_SHAR:    o("    SET_T(c->r[%d] & 1u); c->r[%d] = (uint32_t)((int32_t)c->r[%d] >> 1);\n", n, n, n); break;
    case OP_SHLR:    o("    SET_T(c->r[%d] & 1u); c->r[%d] >>= 1;\n", n, n); break;
    case OP_SHLL2:   o("    c->r[%d] <<= 2;\n", n); break;
    case OP_SHLR2:   o("    c->r[%d] >>= 2;\n", n); break;
    case OP_SHLL8:   o("    c->r[%d] <<= 8;\n", n); break;
    case OP_SHLR8:   o("    c->r[%d] >>= 8;\n", n); break;
    case OP_SHLL16:  o("    c->r[%d] <<= 16;\n", n); break;
    case OP_SHLR16:  o("    c->r[%d] >>= 16;\n", n); break;

    case OP_CLRMAC:  o("    c->mach = 0; c->macl = 0;\n"); break;
    case OP_CLRT:    o("    c->sr &= ~1u;\n"); break;
    case OP_SETT:    o("    c->sr |= 1u;\n"); break;
    case OP_NOP:     break;
    case OP_LDC_SR:  o("    c->sr = c->r[%d] & 0x3F3u;\n", n); break;
    case OP_LDC_GBR: o("    c->gbr = c->r[%d];\n", n); break;
    case OP_LDC_VBR: o("    c->vbr = c->r[%d];\n", n); break;
    case OP_LDCL_SR:  o("    c->sr = RD32(c->r[%d]) & 0x3F3u; c->r[%d] += 4;\n", n, n); break;
    case OP_LDCL_GBR: o("    c->gbr = RD32(c->r[%d]); c->r[%d] += 4;\n", n, n); break;
    case OP_LDCL_VBR: o("    c->vbr = RD32(c->r[%d]); c->r[%d] += 4;\n", n, n); break;
    case OP_LDS_MACH: o("    c->mach = c->r[%d];\n", n); break;
    case OP_LDS_MACL: o("    c->macl = c->r[%d];\n", n); break;
    case OP_LDS_PR:   o("    c->pr = c->r[%d];\n", n); break;
    case OP_LDSL_MACH: o("    c->mach = RD32(c->r[%d]); c->r[%d] += 4;\n", n, n); break;
    case OP_LDSL_MACL: o("    c->macl = RD32(c->r[%d]); c->r[%d] += 4;\n", n, n); break;
    case OP_LDSL_PR:   o("    c->pr = RD32(c->r[%d]); c->r[%d] += 4;\n", n, n); break;
    case OP_STC_SR:  o("    c->r[%d] = c->sr;\n", n); break;
    case OP_STC_GBR: o("    c->r[%d] = c->gbr;\n", n); break;
    case OP_STC_VBR: o("    c->r[%d] = c->vbr;\n", n); break;
    case OP_STS_MACH: o("    c->r[%d] = c->mach;\n", n); break;
    case OP_STS_MACL: o("    c->r[%d] = c->macl;\n", n); break;
    case OP_STS_PR:   o("    c->r[%d] = c->pr;\n", n); break;
    case OP_STCL_SR: case OP_STCL_GBR: case OP_STCL_VBR:
    case OP_STSL_MACH: case OP_STSL_MACL: case OP_STSL_PR: {
        const char *src = in->op == OP_STCL_SR ? "c->sr" : in->op == OP_STCL_GBR ? "c->gbr" :
                          in->op == OP_STCL_VBR ? "c->vbr" : in->op == OP_STSL_MACH ? "c->mach" :
                          in->op == OP_STSL_MACL ? "c->macl" : "c->pr";
        o("    { uint32_t a = c->r[%d] - 4u; WR32(a, %s); c->r[%d] = a; }\n", n, src, n);
        break;
    }
    case OP_SLEEP:   o("    c->sleeping = 1;\n"); break;   /* only reached in a delay slot */
    default:
        o("    #error unhandled instruction\n");
        break;
    }
}

/* The load-use pause (plans/18), as the interpreter counts it: 1 cycle
 * if an instruction reads the register the one before it loaded from
 * memory. c->ldreg always holds the note at an instruction boundary, so
 * code entered by a jump (lu_now LU_UNKNOWN) reads it; in straight-line
 * code the note is known here. */
#define LU_UNKNOWN (-1)
static int lu_now;

static void emit_load_use(const SH2Insn *in, uint16_t op)
{
    uint32_t r = sh2_reads(in, op);
    if (!r) return;
    if (lu_now == LU_UNKNOWN) o("    c->cycles += (0x%xu >> c->ldreg) & 1u;   /* load-use */\n", r << 1);
    else if (lu_now && ((r >> (lu_now - 1)) & 1u)) o("    c->cycles += 1;   /* load-use */\n");
}

/* after an instruction: its own note */
static void emit_note(const SH2Insn *in, uint16_t op)
{
    int v = sh2_loads(in, op) + 1;
    if (v != lu_now) o("    c->ldreg = %d;\n", v);
    lu_now = v;
}

static void emit_plain(uint32_t a, const SH2Insn *in, uint16_t op, uint32_t fault_pc)
{
    emit_checks(in, op, fault_pc);
    emit_load_use(in, op);
    emit_body(in, op, a);
    o("    c->cycles += %d;\n", in->cycles);
    emit_note(in, op);
}

static void emit_block(const Block *b)
{
    uint32_t a = b->start;
    idle_rd = 0;
    lu_now = LU_UNKNOWN;
    o("L_%08x:\n", a);
    while (a < b->end) {
        uint16_t op = rd16(a);
        const SH2Insn *in = sh2_decode(op);
        if (a != b->start && (*flag(a) & F_RESUME)) { o("L_%08x:\n", a); lu_now = LU_UNKNOWN; }
        if (is_event_insn(a)) o("    EVENT_CHECK(0x%08xu);\n", a);
        o("    RC_IFETCH(0x%08xu);\n", a);
        idle_rd = (*flag(a) & F_IDLE) != 0;
        uint32_t idle_to = idle_loop(a);
        if (!in) {
            comment(a, "  (illegal: interpreter raises it)");
            o("    HANDOVER(0x%08xu);\n", a);
            return;
        }
        if (in->flags & SH2F_DELAYED) {
            uint32_t s = a + 2;
            uint16_t sop = in_img(s, 2) ? rd16(s) : 0;
            const SH2Insn *sin = in_img(s, 2) ? sh2_decode(sop) : NULL;
            comment(a, "");
            if (!sin || (sin->flags & SH2F_SLOTILL)) {
                o("    HANDOVER(0x%08xu);   /* illegal delay slot */\n", a);
                return;
            }
            comment(s, "  (delay slot)");
            int r = (op >> 8) & 15;
            uint32_t tgt = (in->flags & SH2F_COND) || in->op == OP_BRA || in->op == OP_BSR ? sh2_branch_target(in, op, a) : 0;
            o("    {\n");
            switch (in->op) {
            case OP_BTS:  o("    uint32_t take = T_;\n"); break;
            case OP_BFS:  o("    uint32_t take = !T_;\n"); break;
            case OP_BRAF: case OP_BSRF: o("    uint32_t tg = 0x%08xu + c->r[%d];\n", a + 4, r); break;
            case OP_JMP: case OP_JSR:   o("    uint32_t tg = c->r[%d];\n", r); break;
            case OP_RTS:  o("    uint32_t tg = c->pr;\n"); break;
            case OP_RTE:  o("    uint32_t tg;\n    FAULT_IF(c->r[15] & 3u, 0x%08xu);\n", a); break;
            default: break;
            }
            emit_checks(sin, sop, a);
            emit_load_use(in, op);
            if (in->flags & SH2F_COND) o("    c->cycles += take ? %d : %d;\n", in->taken, in->cycles);
            else o("    c->cycles += %d;\n", in->cycles);
            if (in->flags & SH2F_CALL) o("    c->pr = 0x%08xu;\n", a + 4);
            if (in->op == OP_RTE)
                o("    tg = RD32(c->r[15]); c->r[15] += 4; c->sr = RD32(c->r[15]) & 0x3F3u; c->r[15] += 4;\n");
            o("    RC_IFETCH(0x%08xu);\n", s);
            emit_body(sin, sop, s);
            o("    c->cycles += %d;\n", sin->cycles);
            o("    c->ldreg = %d;\n", sh2_loads(sin, sop) + 1);
            switch (in->op) {
            case OP_BTS: case OP_BFS:
                o("    if (take) {\n");
                emit_goto_idle(tgt, "        ", 1, idle_to != 0);
                o("    }\n");
                if (idle_to) o("    c->idle_pc = 0;   /* left the waiting loop */\n");
                emit_goto(a + 4, "    ", 0);
                break;
            case OP_BRA: emit_goto_idle(tgt, "    ", 1, idle_to != 0); break;
            case OP_BSR: o("    JUMP_TO(0x%08xu);\n", tgt); break;
            default:     o("    JUMP_TO(tg);\n"); break;
            }
            o("    }\n");
            return;
        }
        comment(a, "");
        if (in->op == OP_BT || in->op == OP_BF) {
            uint32_t tgt = sh2_branch_target(in, op, a);
            emit_note(in, op);
            o("    if (%sT_) {\n", in->op == OP_BT ? "" : "!");
            o("        c->cycles += %d;\n", in->taken);
            emit_goto_idle(tgt, "        ", 1, idle_to != 0);
            o("    }\n");
            if (idle_to) o("    c->idle_pc = 0;   /* left the waiting loop */\n");
            o("    c->cycles += %d;\n", in->cycles);
            emit_goto(a + 2, "    ", 0);
            return;
        }
        if (in->op == OP_TRAPA) {
            emit_load_use(in, op);
            if (lu_now) o("    c->ldreg = 0;\n");
            o("    c->cycles += %d;\n", in->cycles);
            o("    c->r[15] -= 4; WR32(c->r[15] & ~3u, c->sr);\n");
            o("    c->r[15] -= 4; WR32(c->r[15] & ~3u, 0x%08xu);\n", a + 2);
            o("    JUMP_TO(RD32((c->vbr + %uu) & ~3u));\n", (op & 0xFF) * 4);
            return;
        }
        if (in->op == OP_SLEEP) {
            emit_note(in, op);
            o("    c->cycles += %d; c->sleeping = 1;\n", in->cycles);
            o("    EXIT_TO(0x%08xu);\n", a + 2);
            return;
        }
        emit_plain(a, in, op, a);
        a += 2;
    }
    /* fell off the end of the block */
    if (is_block_start(a)) emit_goto(a, "    ", 0);
    else o("    EXIT_TO(0x%08xu);\n", a);
}

static void usage(void)
{
    fprintf(stderr, "usage: sh2recomp -i image.bin [-b base] -e entry [-e entry ...] [-E file] -o out.c\n");
    exit(2);
}

int main(int argc, char **argv)
{
    const char *inpath = NULL, *outpath = NULL;
    static uint32_t entries[65536];
    int nentries = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-i") && i + 1 < argc) inpath = argv[++i];
        else if (!strcmp(argv[i], "-o") && i + 1 < argc) outpath = argv[++i];
        else if (!strcmp(argv[i], "-b") && i + 1 < argc) base = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-e") && i + 1 < argc && nentries < 65536) entries[nentries++] = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "-E") && i + 1 < argc) {
            const char *path = argv[++i];
            FILE *ef = fopen(path, "r");
            if (!ef) { fprintf(stderr, "sh2recomp: cannot read %s\n", path); return 1; }
            char line[256];
            int ln = 0;
            while (fgets(line, sizeof line, ef)) {
                ln++;
                char *h = strchr(line, '#');
                if (h) *h = 0;
                char *p = line;
                while (*p == ' ' || *p == '\t') p++;
                if (!*p || *p == '\n' || *p == '\r') continue;
                char *end;
                unsigned long v = strtoul(p, &end, 0);
                while (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\r') end++;
                if (end == p || *end || v > 0xFFFFFFFFul) {
                    fprintf(stderr, "sh2recomp: %s line %d: not an address\n", path, ln);
                    return 1;
                }
                if (nentries < 65536) entries[nentries++] = (uint32_t)v;
            }
            fclose(ef);
        }
        else usage();
    }
    if (!inpath || !outpath || !nentries) usage();

    FILE *f = fopen(inpath, "rb");
    if (!f) { fprintf(stderr, "sh2recomp: cannot read %s\n", inpath); return 1; }
    fseek(f, 0, SEEK_END);
    size = (uint32_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    size &= ~1u;
    img = malloc(size + 4);
    if (fread(img, 1, size, f) != size) { fprintf(stderr, "sh2recomp: short read\n"); return 1; }
    fclose(f);
    fl = calloc(size / 2 + 1, 1);

    sh2_isa_init();
    for (int i = 0; i < nentries; i++) add_entry(entries[i]);
    for (int w = 0; w < nwork; w++) explore(work[w]);

    /* waiting loops (plans/14) */
    int nidle = 0;
    for (uint32_t a = base; a + 2 <= base + size; a += 2) {
        uint32_t t = idle_loop(a);
        if (!t) continue;
        nidle++;
        for (uint32_t x = t; x <= a; x += 2) *flag(x) |= F_IDLE;
        if (sh2_decode(rd16(a))->flags & SH2F_DELAYED) *flag(a + 2) |= F_IDLE;
    }

    /* blocks */
    for (uint32_t a = base; a + 2 <= base + size; a += 2)
        if (is_block_start(a)) nblocks++;
    blocks = calloc((size_t)nblocks + 1, sizeof *blocks);
    parent = malloc(((size_t)nblocks + 1) * sizeof *parent);
    int k = 0, ninsn = 0;
    for (uint32_t a = base; a + 2 <= base + size; a += 2) {
        if (*flag(a) & F_INSN) ninsn++;
        if (is_block_start(a)) { blocks[k].start = a; blocks[k].end = block_end(a); parent[k] = k; k++; }
    }
    /* functions: blocks joined by ordinary (non-call) branches */
    for (int i = 0; i < nblocks; i++) {
        uint32_t s[2];
        int ns = successors(&blocks[i], s);
        for (int j = 0; j < ns; j++) {
            int b = block_at(s[j]);
            if (b >= 0) unite(i, b);
        }
    }
    int nfuncs = 0;
    int *fid = malloc(((size_t)nblocks + 1) * sizeof *fid);
    for (int i = 0; i < nblocks; i++) fid[i] = -1;
    for (int i = 0; i < nblocks; i++) {
        int r = find(i);
        if (fid[r] < 0) fid[r] = nfuncs++;
        blocks[i].func = fid[r];
    }

    /* dispatcher entries: block starts, and event points inside blocks
     * (where a CPU may stop and later resume) */
    typedef struct { uint32_t addr; int func; } Ent;
    Ent *ents = malloc(((size_t)ninsn + 1) * sizeof *ents);
    int nents = 0, nresume = 0;
    for (uint32_t a = base; a + 2 <= base + size; a += 2) {
        if (is_block_start(a)) {
            ents[nents].addr = a; ents[nents].func = blocks[block_at(a)].func; nents++;
        } else if ((*flag(a) & F_INSN) && is_event_insn(a)) {
            int lo = 0, hi = nblocks;   /* last block starting at or before a */
            while (lo < hi) { int mid = (lo + hi) / 2; if (blocks[mid].start <= a) lo = mid + 1; else hi = mid; }
            if (lo > 0 && a < blocks[lo - 1].end) {
                *flag(a) |= F_RESUME;
                ents[nents].addr = a; ents[nents].func = blocks[lo - 1].func; nents++; nresume++;
            }
        }
    }

    out = fopen(outpath, "w");
    if (!out) { fprintf(stderr, "sh2recomp: cannot write %s\n", outpath); return 1; }
    { const char *bn = strrchr(inpath, '/'); o("/* Generated by sh2recomp from %s (base 0x%08x, %u bytes). Do not edit.\n", bn ? bn + 1 : inpath, base, size); }
    o(" * %d instructions, %d blocks, %d functions, %d resume points, %d waiting loops.\n", ninsn, nblocks, nfuncs,
      nresume, nidle);
    o(" * Indirect jumps: %d resolved by constant tracking, %d jump tables (%d entries), %d left to the dispatcher.\n",
      stat_resolved, stat_tables, stat_table_entries, stat_unresolved);
    o(" */\n#include \"rc_runtime.h\"\n\n");
    for (int fn = 0; fn < nfuncs; fn++) {
        int first = -1;
        for (int i = 0; i < nblocks && first < 0; i++) if (blocks[i].func == fn) first = i;
        o("static void f_%08x(SH2 *c);\n", blocks[first].start);
    }
    o("\n");
    for (int fn = 0; fn < nfuncs; fn++) {
        int first = -1;
        for (int i = 0; i < nblocks && first < 0; i++) if (blocks[i].func == fn) first = i;
        cur_func = fn;
        o("static void f_%08x(SH2 *c)\n{\n    switch (c->pc) {\n", blocks[first].start);
        for (int i = 0; i < nents; i++)
            if (ents[i].func == fn) o("    case 0x%08xu: goto L_%08x;\n", ents[i].addr, ents[i].addr);
        o("    default: HANDOVER(c->pc);\n    }\n");
        for (int i = 0; i < nblocks; i++)
            if (blocks[i].func == fn) emit_block(&blocks[i]);
        o("}\n\n");
    }
    o("const RcEntry rc_blocks[] = {\n");
    for (int i = 0; i < nents; i++) {
        int first = -1;
        for (int j = 0; j < nblocks && first < 0; j++) if (blocks[j].func == ents[i].func) first = j;
        o("    { 0x%08xu, f_%08x, %d },\n", ents[i].addr, blocks[first].start, ents[i].func);
    }
    if (!nents) o("    { 0xFFFFFFFFu, 0, 0 },\n");
    o("};\nconst unsigned rc_block_count = %d;\n\n", nents);

    /* the bytes each function was made from: its blocks (inside the
     * image), joined where they touch, and their FNV-1a hash */
    for (int i = 0; i < nblocks; i++)
        if (blocks[i].end > base + size) blocks[i].end = base + size;
    for (int fn = 0; fn < nfuncs; fn++) {
        o("static const RcRange rr_%d[] = {", fn);
        uint32_t rs = 0, re = 0;
        int have = 0;
        for (int i = 0; i < nblocks; i++) {
            if (blocks[i].func != fn) continue;
            if (have && blocks[i].start <= re) { if (blocks[i].end > re) re = blocks[i].end; continue; }
            if (have) o(" { 0x%08xu, 0x%08xu },", rs, re);
            rs = blocks[i].start; re = blocks[i].end; have = 1;
        }
        if (have) o(" { 0x%08xu, 0x%08xu },", rs, re);
        o(" };\n");
    }
    o("const RcFunc rc_funcs[] = {\n");
    for (int fn = 0; fn < nfuncs; fn++) {
        uint32_t h = 2166136261u, nr = 0, re = 0;
        int have = 0;
        for (int i = 0; i < nblocks; i++) {
            if (blocks[i].func != fn) continue;
            uint32_t from = blocks[i].start;
            if (have && from <= re) { if (blocks[i].end <= re) continue; from = re; }
            else nr++;
            for (uint32_t a = from; a < blocks[i].end; a++) h = (h ^ img[a - base]) * 16777619u;
            re = blocks[i].end; have = 1;
        }
        o("    { 0x%08xu, %u, rr_%d },\n", h, nr, fn);
    }
    if (!nfuncs) o("    { 0, 0, 0 },\n");
    o("};\nconst unsigned rc_func_count = %d;\nRcFuncState rc_func_state[%d];\n", nfuncs, nfuncs ? nfuncs : 1);
    fclose(out);
    fprintf(stderr, "sh2recomp: %d instructions, %d blocks, %d functions, %d jump tables, %d unresolved indirect jumps\n",
            ninsn, nblocks, nfuncs, stat_tables, stat_unresolved);
    return 0;
}
