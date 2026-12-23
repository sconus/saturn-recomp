/* Checks on the instruction table, the disassembler and the assembler.
 * Prints one PASS or FAIL line per check. */
#include "../../runtime/sh2/sh2_isa.h"
#include "../../tools/sh2asm/sh2asm.h"
#include <stdio.h>
#include <string.h>

static int fails;

static void result(int ok, const char *name, const char *detail)
{
    printf("%s isa/%s: %s\n", ok ? "PASS" : "FAIL", name, detail);
    if (!ok) fails++;
}

static int count_char(const char *s, char c)
{
    int n = 0;
    for (; *s; s++) if (*s == c) n++;
    return n;
}

static void check_overlap(void)
{
    int bad = 0, valid = 0;
    char detail[256] = "";
    for (uint32_t op = 0; op < 65536; op++) {
        int hits = 0;
        for (int i = 0; i < sh2_isa_count; i++)
            if ((op & sh2_isa_table[i].mask) == sh2_isa_table[i].match) hits++;
        if (hits > 1) {
            if (!bad) snprintf(detail, sizeof detail, "opcode 0x%04x matches %d entries", op, hits);
            bad++;
        }
        if (hits) valid++;
    }
    if (!bad) snprintf(detail, sizeof detail, "no opcode matches two entries; %d entries cover %d valid opcodes", sh2_isa_count, valid);
    result(!bad, "no-overlap", detail);
}

static void check_shape(void)
{
    char detail[256] = "";
    int bad = 0;
    for (int i = 0; i < sh2_isa_count && !bad; i++) {
        const SH2Insn *in = &sh2_isa_table[i];
        const char *why = NULL;
        int nn = count_char(in->bits, 'n'), nm = count_char(in->bits, 'm');
        int nd = count_char(in->bits, 'd'), ni = count_char(in->bits, 'i');
        int has_rn = strstr(in->syntax, "Rn") != NULL, has_rm = strstr(in->syntax, "Rm") != NULL;
        int has_disp = strstr(in->syntax, "disp") != NULL, has_label = strstr(in->syntax, "label") != NULL;
        int has_imm = strstr(in->syntax, "imm") != NULL;
        if (strlen(in->bits) != 16) why = "pattern is not 16 bits";
        else if (strspn(in->bits, "01nmdi") != 16) why = "pattern has an unknown letter";
        else if (nn != 0 && nn != 4) why = "n field is not 4 bits";
        else if (nm != 0 && nm != 4) why = "m field is not 4 bits";
        else if ((nn == 4) != has_rn) why = "Rn in syntax does not match the n field";
        else if ((nm == 4) != has_rm) why = "Rm in syntax does not match the m field";
        else if ((nd > 0) != (has_disp || has_label)) why = "disp/label does not match the d field";
        else if ((ni > 0) != has_imm) why = "imm does not match the i field";
        else if (ni && ni != 8) why = "immediate is not 8 bits";
        else if (has_label && !(in->flags & SH2F_BRANCH)) why = "label operand on a non-branch";
        else if ((in->flags & SH2F_DELAYED) && !(in->flags & SH2F_BRANCH)) why = "delayed but not a branch";
        else if ((in->flags & SH2F_COND) && !in->taken) why = "conditional branch without taken cycles";
        else if (!in->cycles) why = "zero cycles";
        else if (in->size != 1 && in->size != 2 && in->size != 4) why = "bad operand size";
        if (why) { bad = 1; snprintf(detail, sizeof detail, "%s %s: %s", in->mnem, in->syntax, why); }
    }
    if (!bad) snprintf(detail, sizeof detail, "all %d entries have the shape their syntax implies", sh2_isa_count);
    result(!bad, "shape", detail);
}

/* Encodings worked out by hand from the instruction formats in the SH-2
 * programming manual. Independent of the table. */
static const struct { uint32_t pc; const char *text; uint16_t op; } known[] = {
    { 0x1000, "mov r1,r2",            0x6213 },
    { 0x1000, "mov #-1,r3",           0xE3FF },
    { 0x1000, "mov #127,r0",          0xE07F },
    { 0x1000, "mov.l r1,@r2",         0x2212 },
    { 0x1000, "mov.w @r3,r4",         0x6431 },
    { 0x1000, "mov.b r5,@-r6",        0x2654 },
    { 0x1000, "mov.l @r7+,r8",        0x6876 },
    { 0x1000, "mov.b r0,@(3,r9)",     0x8093 },
    { 0x1000, "mov.w r0,@(6,r9)",     0x8193 },
    { 0x1000, "mov.l r1,@(8,r2)",     0x1212 },
    { 0x1000, "mov.b @(1,r3),r0",     0x8431 },
    { 0x1000, "mov.w @(4,r3),r0",     0x8532 },
    { 0x1000, "mov.l @(12,r4),r5",    0x5543 },
    { 0x1000, "mov.l r1,@(r0,r2)",    0x0216 },
    { 0x1000, "mov.b @(r0,r3),r4",    0x043C },
    { 0x1000, "mov.l r0,@(8,gbr)",    0xC202 },
    { 0x1000, "mov.w @(4,gbr),r0",    0xC502 },
    { 0x1000, "mova @(8,pc),r0",      0xC702 },
    { 0x1000, "movt r10",             0x0A29 },
    { 0x1000, "swap.w r1,r2",         0x6219 },
    { 0x1000, "xtrct r3,r4",          0x243D },
    { 0x1000, "add #-2,r1",           0x71FE },
    { 0x1000, "addc r1,r2",           0x321E },
    { 0x1000, "cmp/eq #5,r0",         0x8805 },
    { 0x1000, "cmp/str r1,r2",        0x221C },
    { 0x1000, "div0s r1,r2",          0x2217 },
    { 0x1000, "div0u",                0x0019 },
    { 0x1000, "dmuls.l r1,r2",        0x321D },
    { 0x1000, "dt r5",                0x4510 },
    { 0x1000, "mac.l @r1+,@r2+",      0x021F },
    { 0x1000, "mac.w @r1+,@r2+",      0x421F },
    { 0x1000, "mul.l r1,r2",          0x0217 },
    { 0x1000, "negc r1,r2",           0x621A },
    { 0x1000, "and #0xf0,r0",         0xC9F0 },
    { 0x1000, "tas.b @r3",            0x431B },
    { 0x1000, "tst.b #1,@(r0,gbr)",   0xCC01 },
    { 0x1000, "shll16 r7",            0x4728 },
    { 0x1000, "rotcr r2",             0x4225 },
    { 0x1000, "jmp @r4",              0x442B },
    { 0x1000, "jsr @r4",              0x440B },
    { 0x1000, "braf r1",              0x0123 },
    { 0x1000, "bsrf r1",              0x0103 },
    { 0x1000, "rts",                  0x000B },
    { 0x1000, "rte",                  0x002B },
    { 0x1000, "ldc r2,sr",            0x420E },
    { 0x1000, "ldc.l @r15+,gbr",      0x4F17 },
    { 0x1000, "lds r3,pr",            0x432A },
    { 0x1000, "lds.l @r15+,pr",       0x4F26 },
    { 0x1000, "stc.l sr,@-r15",       0x4F03 },
    { 0x1000, "sts.l pr,@-r15",       0x4F22 },
    { 0x1000, "sts macl,r0",          0x001A },
    { 0x1000, "trapa #32",            0xC320 },
    { 0x1000, "sleep",                0x001B },
    { 0x1000, "clrmac",               0x0028 },
    { 0x1000, "sett",                 0x0018 },
    { 0x1000, "clrt",                 0x0008 },
    { 0x1000, "nop",                  0x0009 },
    { 0x1000, "bra 0x1000",           0xAFFE },
    { 0x1000, "bt 0x1008",            0x8902 },
    { 0x1000, "bf/s 0x1000",          0x8FFE },
    { 0x1000, "bsr 0x2002",           0xB7FF },
    { 0x1002, "mov.l @(4,pc),r1",     0xD101 },
    { 0x1002, "mov.l 0x100c,r1",      0xD102 },
    { 0x1002, "mov.w 0x100a,r2",      0x9202 },
    { 0x1002, "mova 0x1008,r0",       0xC701 },
    { 0x1000, "mov.b r1,@r2",         0x2210 },
    { 0x1000, "mov.w r3,@r4",         0x2431 },
    { 0x1000, "mov.b @r1,r2",         0x6210 },
    { 0x1000, "mov.l @r5,r6",         0x6652 },
    { 0x1000, "mov.w r1,@-r2",        0x2215 },
    { 0x1000, "mov.l r1,@-r15",       0x2F16 },
    { 0x1000, "mov.b @r1+,r2",        0x6214 },
    { 0x1000, "mov.w @r1+,r2",        0x6215 },
    { 0x1000, "mov.b r1,@(r0,r2)",    0x0214 },
    { 0x1000, "mov.w r1,@(r0,r2)",    0x0215 },
    { 0x1000, "mov.w @(r0,r3),r4",    0x043D },
    { 0x1000, "mov.l @(r0,r3),r4",    0x043E },
    { 0x1000, "mov.b r0,@(5,gbr)",    0xC005 },
    { 0x1000, "mov.w r0,@(2,gbr)",    0xC101 },
    { 0x1000, "mov.b @(7,gbr),r0",    0xC407 },
    { 0x1000, "mov.l @(12,gbr),r0",   0xC603 },
    { 0x1000, "swap.b r1,r2",         0x6218 },
    { 0x1000, "add r1,r2",            0x321C },
    { 0x1000, "addv r1,r2",           0x321F },
    { 0x1000, "cmp/eq r1,r2",         0x3210 },
    { 0x1000, "cmp/hs r1,r2",         0x3212 },
    { 0x1000, "cmp/ge r1,r2",         0x3213 },
    { 0x1000, "cmp/hi r1,r2",         0x3216 },
    { 0x1000, "cmp/gt r1,r2",         0x3217 },
    { 0x1000, "cmp/pz r3",            0x4311 },
    { 0x1000, "cmp/pl r3",            0x4315 },
    { 0x1000, "div1 r1,r2",           0x3214 },
    { 0x1000, "dmulu.l r1,r2",        0x3215 },
    { 0x1000, "exts.b r1,r2",         0x621E },
    { 0x1000, "exts.w r1,r2",         0x621F },
    { 0x1000, "extu.b r1,r2",         0x621C },
    { 0x1000, "extu.w r1,r2",         0x621D },
    { 0x1000, "muls.w r1,r2",         0x221F },
    { 0x1000, "mulu.w r1,r2",         0x221E },
    { 0x1000, "neg r1,r2",            0x621B },
    { 0x1000, "sub r1,r2",            0x3218 },
    { 0x1000, "subc r1,r2",           0x321A },
    { 0x1000, "subv r1,r2",           0x321B },
    { 0x1000, "and r1,r2",            0x2219 },
    { 0x1000, "and.b #3,@(r0,gbr)",   0xCD03 },
    { 0x1000, "not r1,r2",            0x6217 },
    { 0x1000, "or r1,r2",             0x221B },
    { 0x1000, "or #1,r0",             0xCB01 },
    { 0x1000, "or.b #2,@(r0,gbr)",    0xCF02 },
    { 0x1000, "tst r1,r2",            0x2218 },
    { 0x1000, "tst #4,r0",            0xC804 },
    { 0x1000, "xor r1,r2",            0x221A },
    { 0x1000, "xor #5,r0",            0xCA05 },
    { 0x1000, "xor.b #6,@(r0,gbr)",   0xCE06 },
    { 0x1000, "rotl r2",              0x4204 },
    { 0x1000, "rotr r2",              0x4205 },
    { 0x1000, "rotcl r2",             0x4224 },
    { 0x1000, "shal r2",              0x4220 },
    { 0x1000, "shar r2",              0x4221 },
    { 0x1000, "shll r2",              0x4200 },
    { 0x1000, "shlr r2",              0x4201 },
    { 0x1000, "shll2 r2",             0x4208 },
    { 0x1000, "shlr2 r2",             0x4209 },
    { 0x1000, "shll8 r2",             0x4218 },
    { 0x1000, "shlr8 r2",             0x4219 },
    { 0x1000, "shlr16 r7",            0x4729 },
    { 0x1000, "bf 0x1008",            0x8B02 },
    { 0x1000, "bt/s 0x1008",          0x8D02 },
    { 0x1000, "ldc r2,gbr",           0x421E },
    { 0x1000, "ldc r2,vbr",           0x422E },
    { 0x1000, "ldc.l @r15+,sr",       0x4F07 },
    { 0x1000, "ldc.l @r15+,vbr",      0x4F27 },
    { 0x1000, "lds r3,mach",          0x430A },
    { 0x1000, "lds r3,macl",          0x431A },
    { 0x1000, "lds.l @r15+,mach",     0x4F06 },
    { 0x1000, "lds.l @r15+,macl",     0x4F16 },
    { 0x1000, "stc sr,r1",            0x0102 },
    { 0x1000, "stc gbr,r1",           0x0112 },
    { 0x1000, "stc vbr,r1",           0x0122 },
    { 0x1000, "stc.l gbr,@-r15",      0x4F13 },
    { 0x1000, "stc.l vbr,@-r15",      0x4F23 },
    { 0x1000, "sts mach,r1",          0x010A },
    { 0x1000, "sts pr,r1",            0x012A },
    { 0x1000, "sts.l mach,@-r15",     0x4F02 },
    { 0x1000, "sts.l macl,@-r15",     0x4F12 },
};

static void check_known(void)
{
    int n = (int)(sizeof known / sizeof known[0]), bad = 0;
    char detail[256] = "";
    int covered[256] = {0};
    for (int i = 0; i < n; i++) {
        uint16_t op = 0;
        char err[200];
        if (sh2asm_one(known[i].text, known[i].pc, &op, err, sizeof err)) {
            if (!bad) snprintf(detail, sizeof detail, "\"%s\" rejected: %s", known[i].text, err);
            bad++;
        } else if (op != known[i].op) {
            if (!bad) snprintf(detail, sizeof detail, "\"%s\" gave 0x%04x, manual says 0x%04x", known[i].text, op, known[i].op);
            bad++;
        }
        /* which form does the manual's encoding decode to? */
        const SH2Insn *in = sh2_decode(known[i].op);
        if (!in) {
            if (!bad) snprintf(detail, sizeof detail, "manual encoding 0x%04x of \"%s\" does not decode", known[i].op, known[i].text);
            bad++;
        } else if (strcmp(in->mnem, known[i].text) && strncmp(known[i].text, in->mnem, strlen(in->mnem))) {
            if (!bad) snprintf(detail, sizeof detail, "0x%04x decodes as %s, expected \"%s\"", known[i].op, in->mnem, known[i].text);
            bad++;
        } else {
            covered[in - sh2_isa_table] = 1;
        }
    }
    for (int k = 0; k < sh2_isa_count; k++)
        if (!covered[k]) {
            if (!bad) snprintf(detail, sizeof detail, "no hand-checked encoding for %s %s", sh2_isa_table[k].mnem, sh2_isa_table[k].syntax);
            bad++;
        }
    if (bad) {
        char d2[300];
        snprintf(d2, sizeof d2, "%d of %d wrong; first: %s", bad, n, detail);
        result(0, "known-encodings", d2);
    } else {
        snprintf(detail, sizeof detail, "%d hand-checked encodings match, covering all %d forms", n, sh2_isa_count);
        result(1, "known-encodings", detail);
    }
}

static void check_round_trip(void)
{
    const uint32_t pc = 0x10000;
    int bad = 0, tried = 0;
    char detail[300] = "";
    for (uint32_t op = 0; op < 65536; op++) {
        if (!sh2_decode((uint16_t)op)) continue;
        tried++;
        char text[96], err[200];
        uint16_t back = 0;
        sh2_disasm((uint16_t)op, pc, text, sizeof text);
        if (sh2asm_one(text, pc, &back, err, sizeof err) || back != op) {
            if (!bad) snprintf(detail, sizeof detail, "0x%04x -> \"%s\" -> %s", op, text, back != op ? "different bits" : err);
            bad++;
        }
    }
    if (bad) {
        char d2[400];
        snprintf(d2, sizeof d2, "%d mismatches; first: %s", bad, detail);
        result(0, "round-trip", d2);
    } else {
        snprintf(detail, sizeof detail, "all %d valid opcodes survive decode, disassemble, assemble", tried);
        result(1, "round-trip", detail);
    }
}

int main(void)
{
    sh2_isa_init();
    check_overlap();
    check_shape();
    check_known();
    check_round_trip();
    return fails ? 1 : 0;
}
