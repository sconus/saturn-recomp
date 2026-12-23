/* Why is the screen black? See report.h and plans/14-speed-black-screens.md. */
#include "report.h"
#include "../hle/hle_bios.h"
#include "../sh2/sh2_isa.h"
#include <string.h>

static uint32_t peek32(const Saturn *s, uint32_t a)
{
    return (uint32_t)saturn_peek8(s, a) << 24 | (uint32_t)saturn_peek8(s, a + 1) << 16 |
           (uint32_t)saturn_peek8(s, a + 2) << 8 | saturn_peek8(s, a + 3);
}

static uint16_t peek16(const Saturn *s, uint32_t a)
{
    return (uint16_t)(saturn_peek8(s, a) << 8 | saturn_peek8(s, a + 1));
}

static uint16_t vreg(const Saturn *s, uint32_t off)
{
    return (uint16_t)(s->st.vdp2_regs[off] << 8 | s->st.vdp2_regs[off + 1]);
}

void report_reset(Report *r) { memset(r, 0, sizeof *r); }

static int cpu_on(const Saturn *s, int c) { return c == 0 || s->d.slave_on; }

static void sample(Report *r, int c, uint32_t pc)
{
    uint32_t *p = r->spot_pc[c], *n = r->spot_n[c];
    int low = 0;
    r->samples[c]++;
    for (int i = 0; i < REPORT_SPOTS; i++) {
        if (n[i] && p[i] == pc) { n[i]++; return; }
        if (n[i] < n[low]) low = i;
    }
    /* not kept: it takes the place of the least seen (an estimate, but a
     * place the CPU keeps coming back to soon stays) */
    p[low] = pc;
    n[low]++;
}

void report_sample(Report *r, const Saturn *s)
{
    for (int c = 0; c < 2; c++)
        if (cpu_on(s, c)) sample(r, c, s->d.chip[c].cpu.pc);
}

static int display_on(const Saturn *s) { return (vreg(s, VDP2_TVMD) & 0x8000u) != 0; }

static int flat(const Vdp2Frame *f, uint32_t *col)
{
    size_t n = (size_t)f->w * f->h;
    if (!n) return 1;
    uint32_t c = f->px[0];
    for (size_t i = 1; i < n; i++)
        if (f->px[i] != c) return 0;
    *col = c;
    return 1;
}

int report_frame(Report *r, const Saturn *s, const Vdp2Frame *f)
{
    r->frames++;
    uint32_t col = 0;
    int off = !display_on(s);
    if (off || flat(f, &col)) {
        r->dark++;
        r->dark_total++;
        r->last_off = (uint8_t)off;
        r->flat = off ? 0 : col;
    } else {
        r->dark = 0;
    }
    if (!r->noted && r->dark >= REPORT_DARK_FRAMES(s->st.vdp2.pal)) {
        r->noted = 1;
        return 1;
    }
    return 0;
}

int report_dark_now(const Report *r, const Saturn *s)
{
    return r->dark >= REPORT_DARK_FRAMES(s->st.vdp2.pal);
}

/* the busiest address of CPU c (0 if never sampled) */
static uint32_t busiest(const Report *r, int c, uint32_t *hits)
{
    int b = 0;
    for (int i = 1; i < REPORT_SPOTS; i++)
        if (r->spot_n[c][i] > r->spot_n[c][b]) b = i;
    if (hits) *hits = r->spot_n[c][b];
    return r->spot_n[c][b] ? r->spot_pc[c][b] : 0;
}

/* The BIOS pointers we do not provide (hle_bios.c) and what they are for
 * (Yabause's bios.c names 0x26C; the rest by the area). */
static const struct { uint32_t at; const char *what; } unsup_ptr[] = {
    { 0x0600026Cu, "CD player" }, { 0x06000270u, "CD authentication" },
    { 0x06000288u, "CD" }, { 0x06000298u, "CD init" }, { 0x060002CCu, "MPEG" },
};

/* which of them the call returning to pr went through: the program loads
 * the pointer's address PC-relative a few instructions before the call
 * (0 when that is not how it called) */
static uint32_t bios_slot(const Saturn *s, uint32_t pr, const char **what)
{
    for (uint32_t a = pr - 4; a + 48 >= pr && a >= 0x200; a -= 2) {
        uint16_t op = peek16(s, a);
        if ((op & 0xF000u) != 0xD000u) continue;
        uint32_t v = peek32(s, (a & ~3u) + 4 + (op & 0xFFu) * 4);
        for (size_t i = 0; i < sizeof unsup_ptr / sizeof unsup_ptr[0]; i++)
            if (unsup_ptr[i].at == v) { *what = unsup_ptr[i].what; return v; }
    }
    return 0;
}

/* ---- what a waiting loop waits for (plans/17-hardware-waits.md) ----
 *
 * The busiest place of a CPU is usually a loop that reads one address
 * until a flag changes. Find the loop (a branch back over the busiest
 * address), the address it reads (from the CPU's registers now, which
 * hold it while the loop runs) and the bits it tests, and name them. */

typedef struct { uint32_t at; const char *tag, *dev, *reg; const char *bits[24]; } HwReg;

static const HwReg hw_regs[] = {
    { 0x05890008u, "CD", "the CD block's", "HIRQ", { "CMOK", "DRDY", "CSCT", "BFUL", "PEND", "DCHG", "ESEL", "EHST",
                                               "ECPY", "EFLS", "SCDQ", "MPED", "MPCM", "MPST" } },
    { 0x0589000Au, "CD", "the CD block's", "HIRQ", { "CMOK", "DRDY", "CSCT", "BFUL", "PEND", "DCHG", "ESEL", "EHST",
                                               "ECPY", "EFLS", "SCDQ", "MPED", "MPCM", "MPST" } },
    { 0x05890018u, "CD", "the CD block's", "CR1 (status)", { 0 } },
    { 0x0589001Au, "CD", "the CD block's", "CR1 (status)", { 0 } },
    { 0x05890024u, "CD", "the CD block's", "CR4", { 0 } },
    { 0x05D00010u, "VDP1", "VDP1's", "EDSR (drawing ended)", { "BEF", "CEF" } },
    { 0x05F80004u, "VDP2", "VDP2's", "TVSTAT", { "PAL", "ODD", "HBLANK", "VBLANK" } },
    { 0x05F80008u, "VDP2", "VDP2's", "HCNT (dot)", { 0 } },
    { 0x05F8000Au, "VDP2", "VDP2's", "VCNT (line)", { 0 } },
    { 0x05FE007Cu, "SCU", "the SCU's", "DSTA (DMA running)", { [4] = "D0MV", [8] = "D1MV", [12] = "D2MV", [16] = "D0BK",
                                                       [17] = "D1BK" } },
    { 0x05FE0080u, "SCU DSP", "the SCU DSP's", "PPAF", { [16] = "EX", [18] = "E", [23] = "T0" } },
    { 0x05FE00A4u, "SCU", "the SCU's", "IST (interrupt status)", { "VBLANK-IN", "VBLANK-OUT", "HBLANK-IN", "TIMER0",
                                                          "TIMER1", "DSP-END", "SOUND", "SMPC", "PAD", "DMA2",
                                                          "DMA1", "DMA0", "DMA-ILLEGAL", "SPRITE-END" } },
    { 0x00100063u, "SMPC", "the SMPC's", "SF (command running)", { "SF" } },
    { 0x00100061u, "SMPC", "the SMPC's", "SR", { 0 } },
    { 0x05B0042Cu, "SCSP", "the SCSP's", "MCIPD (interrupts to the SH-2)", { 0 } },
    { 0x05B00420u, "SCSP", "the SCSP's", "SCIPD (interrupts to the 68000)", { 0 } },
    { 0xFFFFFE11u, "SH-2", "the SH-2's", "FTCSR (timer flags)", { "CCLRA", "OVF", "OCFB", "OCFA", [7] = "ICF" } },
    { 0xFFFFFE80u, "SH-2", "the SH-2's", "WTCSR (watchdog)", { [7] = "OVF" } },
    { 0xFFFFFF8Cu, "SH-2", "the SH-2's", "CHCR0 (DMA 0)", { [1] = "TE" } },
    { 0xFFFFFF9Cu, "SH-2", "the SH-2's", "CHCR1 (DMA 1)", { [1] = "TE" } },
    { 0xFFFFFF08u, "SH-2", "the SH-2's", "DVCR (divider)", { "OVF" } },
};

static uint32_t phys(uint32_t a) { return a >= 0xFFFFFE00u ? a : a & 0x07FFFFFFu; }

/* the bit names of mask in r (or "" if it has none), comma-separated */
static void bit_names(const HwReg *r, uint32_t mask, char *out, size_t n)
{
    out[0] = 0;
    for (unsigned b = 0; b < 24; b++) {
        if (!((mask >> b) & 1u)) continue;
        if (!r->bits[b]) { out[0] = 0; return; }
        size_t l = strlen(out);
        snprintf(out + l, n - l, "%s%s", l ? "/" : "", r->bits[b]);
    }
}

static int long_reg(uint32_t at) { return at == 0x05FE007Cu || at == 0x05FE0080u || at == 0x05FE00A4u || at == 0xFFFFFF8Cu ||
                                          at == 0xFFFFFF9Cu || at == 0xFFFFFF08u; }

/* What the loop around pc reads and tests. Returns 0 if pc is not in a
 * loop that reads memory. */
static int find_wait(const Saturn *s, int c, uint32_t pc, uint32_t *addr, uint32_t *mask, int *have_mask)
{
    const SH2 *cpu = &s->d.chip[c].cpu;
    pc &= ~1u;
    uint32_t top = 0, end = 0;
    for (uint32_t a = pc; a < pc + 64; a += 2) {
        uint16_t op = peek16(s, a);
        uint32_t t;
        if ((op & 0xF900u) == 0x8900u) t = a + 4 + (uint32_t)(int32_t)(int8_t)(op & 0xFFu) * 2;      /* bt bf bt/s bf/s */
        else if ((op & 0xF000u) == 0xA000u) t = a + 4 + (uint32_t)((int32_t)((op & 0xFFFu) << 20) >> 19); /* bra */
        else continue;
        if (t <= pc && pc - t < 128) { top = t; end = a + 2; break; }
    }
    if (!end) return 0;
    int found = 0, dest = -1;
    uint32_t best = 0;
    for (uint32_t a = top; a <= end && !found; a += 2) {
        uint16_t op = peek16(s, a);
        unsigned n = (op >> 8) & 15u, m = (op >> 4) & 15u, d = op & 15u;
        uint32_t at = 0;
        int reg = -1;
        if ((op & 0xF00Cu) == 0x6000u && (op & 3u) != 3u) { at = cpu->r[m]; reg = (int)n; }                 /* mov.x @Rm,Rn */
        else if ((op & 0xFE00u) == 0x8400u) { at = cpu->r[m] + d * ((op & 0x100u) ? 2u : 1u); reg = 0; }      /* @(disp,Rm),R0 */
        else if ((op & 0xF000u) == 0x5000u) { at = cpu->r[m] + d * 4u; reg = (int)n; }                       /* mov.l @(disp,Rm) */
        else if ((op & 0xFC00u) == 0xC400u && (op & 0x300u) != 0x300u) {                                   /* @(disp,GBR) */
            at = cpu->gbr + (op & 0xFFu) * (1u << ((op >> 8) & 3u)); reg = 0;
        } else if ((op & 0xF00Cu) == 0x000Cu && (op & 3u) != 3u) { at = cpu->r[0] + cpu->r[m]; reg = (int)n; } /* @(R0,Rm) */
        if (reg < 0) continue;
        best = at; dest = reg; found = 1;
    }
    if (!found) return 0;
    *addr = best;
    *have_mask = 0;
    *mask = 0;
    for (uint32_t a = top; a <= end; a += 2) {
        uint16_t op = peek16(s, a);
        unsigned n = (op >> 8) & 15u, m = (op >> 4) & 15u;
        if ((op & 0xFE00u) == 0xC800u) { *mask = op & 0xFFu; *have_mask = 1; break; }            /* tst/and #imm,R0 */
        if ((op & 0xF00Eu) == 0x2008u) {                                                            /* tst/and Rm,Rn */
            *mask = (int)n == dest ? cpu->r[m] : cpu->r[n];
            *have_mask = 1;
            break;
        }
    }
    return 1;
}

/* the wait at the busiest place of CPU c, in words (0 if none) */
static int wait_words(const Report *r, const Saturn *s, int c, char *shrt, size_t ns, char *lng, size_t nl)
{
    uint32_t pc = busiest(r, c, NULL), a, mask;
    int have;
    if (!pc || !find_wait(s, c, pc, &a, &mask, &have)) return 0;
    uint32_t p = phys(a);
    for (size_t i = 0; i < sizeof hw_regs / sizeof hw_regs[0]; i++) {
        const HwReg *h = &hw_regs[i];
        if (h->at != p) continue;
        char bits[64];
        uint32_t m = mask;
        /* a long read of a word register: the register is the upper half */
        if (!long_reg(h->at) && m > 0xFFFFu) m >>= 16;
        bit_names(h, have ? m : 0, bits, sizeof bits);
        if (bits[0]) {
            snprintf(lng, nl, "%s %s flag %s (%s at 0x%08X)", h->dev, h->reg, bits, h->reg, a);
            snprintf(shrt, ns, "WAITS ON %s %s", h->tag, bits);
        } else {
            snprintf(lng, nl, "%s %s (0x%08X%s)", h->dev, h->reg, a, have ? ", testing some bits" : "");
            snprintf(shrt, ns, "WAITS ON %s %08X", h->tag, a);
        }
        return 1;
    }
    if ((p >= 0x06000000u && p < 0x08000000u) || (p >= 0x00200000u && p < 0x00300000u)) {
        snprintf(lng, nl, "the word at 0x%08X in work RAM to change (another CPU, an interrupt handler or a DMA "
                 "must write it%s)", a, s->d.slave_on ? "" : "; the slave CPU is off");
        snprintf(shrt, ns, "WAITS ON RAM %08X", a);
        return 1;
    }
    if (p >= 0x05A00000u && p < 0x05B00000u) {
        snprintf(lng, nl, "the 68000 to write sound RAM at 0x%08X%s", a,
                 s->st.smpc.sound_on ? "" : " (the sound CPU is off)");
        snprintf(shrt, ns, "WAITS ON SOUND RAM %08X", a);
        return 1;
    }
    snprintf(lng, nl, "the value at 0x%08X to change", a);
    snprintf(shrt, ns, "WAITS ON %08X", a);
    return 1;
}

static int halted(const Saturn *s, int c)
{
    return cpu_on(s, c) && (s->d.chip[c].cpu.pc & 0x1FFFFFFFu) == HLE_TRAP(HT_HALT);
}

int report_reason(const Report *r, const Saturn *s, char *shrt, size_t ns, char *lng, size_t nl)
{
    char sb[64], lb[256];
    int why = RR_NONE;
    uint32_t unsup = peek32(s, HLE_V_UNSUP);
    for (int c = 0; c < 2 && !why; c++)
        if (halted(s, c)) {
            uint32_t at = peek32(s, s->d.chip[c].cpu.r[15]);
            snprintf(sb, sizeof sb, "%s CPU ERROR NEAR %08X", c ? "SLAVE" : "MASTER", at);
            snprintf(lb, sizeof lb, "the %s CPU stopped on an illegal instruction or an address error "
                     "(the address it saved is 0x%08X); the BIOS stops there", c ? "slave" : "master", at);
            why = RR_CPU_ERROR;
        }
    if (!why && unsup) {
        const char *what = NULL;
        uint32_t pr = peek32(s, HLE_V_UNSUP_PR), slot = bios_slot(s, pr, &what);
        snprintf(sb, sizeof sb, "BIOS CALL NOT PROVIDED");
        if (slot)
            snprintf(lb, sizeof lb, "the program called a BIOS function we do not provide (%u times, the last "
                     "from 0x%08X, through 0x%08X: %s)", unsup, pr, slot, what);
        else
            snprintf(lb, sizeof lb, "the program called a BIOS function we do not provide (%u times, the last "
                     "from 0x%08X)", unsup, pr);
        why = RR_BIOS;
    }
    if (!why && s->st.cd.rejects) {
        snprintf(sb, sizeof sb, "CD COMMAND %02X REFUSED", s->st.cd.last_reject);
        snprintf(lb, sizeof lb, "the CD block refused %u command(s): the first was 0x%02X, the last 0x%02X",
                 s->st.cd.rejects, s->st.cd.first_reject, s->st.cd.last_reject);
        why = RR_CD;
    }
    uint32_t pc = busiest(r, 0, NULL);
    char ws[48], wl[160];
    int wait = !why && wait_words(r, s, 0, ws, sizeof ws, wl, sizeof wl);
    if (!why && r->last_off) {
        snprintf(sb, sizeof sb, "DISPLAY OFF, CPU BUSY AT %08X", pc);
        snprintf(lb, sizeof lb, "the program never turned the display on (VDP2 TVMD bit 15); the master "
                 "CPU spends most of its time at 0x%08X", pc);
        why = RR_DISPLAY_OFF;
    }
    if (!why) {
        snprintf(sb, sizeof sb, "ONE COLOUR, CPU BUSY AT %08X", pc);
        snprintf(lb, sizeof lb, "the display is on but shows one colour (#%06X); the master CPU spends "
                 "most of its time at 0x%08X", r->flat & 0xFFFFFFu, pc);
        why = RR_FLAT;
    }
    if (wait) {
        /* plans/17: a waiting loop says what it waits for */
        snprintf(sb, sizeof sb, "%s", ws);
        size_t l = strlen(lb);
        snprintf(lb + l, sizeof lb - l, ", waiting for %s", wl);
    }
    if (shrt) snprintf(shrt, ns, "%s", sb);
    if (lng) snprintf(lng, nl, "%s", lb);
    return why;
}

/* the code around pc, with the values of PC-relative loads */
static void code_at(const Saturn *s, FILE *f, uint32_t pc)
{
    for (uint32_t a = (pc & ~1u) - 8; a != (pc & ~1u) + 12; a += 2) {
        uint16_t op = peek16(s, a);
        char d[96];
        sh2_disasm(op, a, d, sizeof d);
        fprintf(f, "      %s %08X  %04X  %s", a == (pc & ~1u) ? ">" : " ", a, op, d);
        if ((op & 0xF000u) == 0xD000u) {                      /* mov.l @(disp,PC),Rn */
            uint32_t la = (a & ~3u) + 4 + (op & 0xFFu) * 4;
            fprintf(f, "    ; = 0x%08X", peek32(s, la));
        } else if ((op & 0xF000u) == 0x9000u) {               /* mov.w @(disp,PC),Rn */
            uint32_t la = a + 4 + (op & 0xFFu) * 2;
            fprintf(f, "    ; = 0x%04X", peek16(s, la));
        }
        fputc('\n', f);
    }
}

void report_write(const Report *r, const Saturn *s, FILE *f, const char *extra)
{
    char lb[256], sb[64];
    fprintf(f, "Saturn recompiler: why the screen is black (plans/14-speed-black-screens.md)\n\n");
    fprintf(f, "Frames run: %u, with no picture: %u (the last %u in a row)\n", r->frames, r->dark_total, r->dark);
    (void)report_reason(r, s, sb, sizeof sb, lb, sizeof lb);
    fprintf(f, "Short note: %s\n", sb);
    if (r->noted)
        fprintf(f, "Most likely: %s.\n", lb);
    else
        fprintf(f, "No black screen: never 10 seconds in a row without a picture.\n"
                   "If there had been, the likely reason: %s.\n", lb);
    if (r->noted && !r->dark) fprintf(f, "(The picture came back later; the rest is what is seen now.)\n");

    for (int c = 0; c < 2; c++) {
        const SH2 *cpu = &s->d.chip[c].cpu;
        fprintf(f, "\n%s CPU: %s\n", c ? "Slave" : "Master",
                !cpu_on(s, c) ? "off" : halted(s, c) ? "stopped by the BIOS after an error" :
                cpu->sleeping ? "asleep (SLEEP)" : "running");
        if (!cpu_on(s, c)) continue;
        fprintf(f, "  pc=%08X pr=%08X sr=%08X r15=%08X\n", cpu->pc, cpu->pr, cpu->sr, cpu->r[15]);
        /* the busiest places, most first */
        int order[REPORT_SPOTS], k = 0;
        for (int i = 0; i < REPORT_SPOTS; i++) if (r->spot_n[c][i]) order[k++] = i;
        for (int i = 1; i < k; i++)
            for (int j = i; j > 0 && r->spot_n[c][order[j]] > r->spot_n[c][order[j - 1]]; j--) {
                int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t;
            }
        fprintf(f, "  where it spends its time (%u samples):\n", r->samples[c]);
        for (int i = 0; i < k && i < 6; i++)
            fprintf(f, "    %08X  %3u%%\n", r->spot_pc[c][order[i]],
                    r->samples[c] ? (unsigned)(100ull * r->spot_n[c][order[i]] / r->samples[c]) : 0);
        if (k) {
            char ws[48], wl[160];
            if (wait_words(r, s, c, ws, sizeof ws, wl, sizeof wl)) fprintf(f, "  it waits for %s\n", wl);
            fprintf(f, "  the code at the busiest place (a waiting loop shows what it reads):\n");
            code_at(s, f, r->spot_pc[c][order[0]]);
        }
    }

    uint32_t unsup = peek32(s, HLE_V_UNSUP);
    fprintf(f, "\nBIOS calls we do not provide: %u", unsup);
    if (unsup) {
        const char *what = NULL;
        uint32_t pr = peek32(s, HLE_V_UNSUP_PR), slot = bios_slot(s, pr, &what);
        fprintf(f, " (the last called from 0x%08X", pr);
        if (slot) fprintf(f, ", through 0x%08X: %s", slot, what);
        fputc(')', f);
    }
    fprintf(f, "\nCD block commands refused: %u", s->st.cd.rejects);
    if (s->st.cd.rejects) fprintf(f, " (first 0x%02X, last 0x%02X)", s->st.cd.first_reject, s->st.cd.last_reject);
    fprintf(f, "\nReads from nothing: %u, writes to nothing: %u", s->st.unmapped_reads, s->st.unmapped_writes);
    if (s->st.unmapped_reads || s->st.unmapped_writes) fprintf(f, " (the first at 0x%08X)", s->st.first_unmapped);
    fprintf(f, "\nWrites of the wrong width: %u\n", s->st.bad_width_writes);

    fprintf(f, "\nDisplay: %s, %ux%u, %s\n", display_on(s) ? "on" : "off",
            vdp2_width(s->st.vdp2_regs), vdp2_height(s->st.vdp2_regs, s->st.vdp2.pal), s->st.vdp2.pal ? "PAL" : "NTSC");
    fprintf(f, "VDP2 registers (from 0x25F80000):\n");
    for (uint32_t o = 0; o < 0x120; o += 16) {
        fprintf(f, "  %03X:", o);
        for (uint32_t i = 0; i < 16; i += 2) fprintf(f, " %04X", vreg(s, o + i));
        fputc('\n', f);
    }
    if (extra && *extra) fprintf(f, "\n%s", extra);
}
