/* The free BIOS replacement. See hle_bios.h and plans/05-loader-hle-bios.md. */
#include "hle_bios.h"
#include "../sh2/sh2_onchip.h"
#include "hle_bup.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* memory as the CPU sees it (through its chip: cache, on-chip registers) */
#define RD8(a)     c->bus->rd8(c->bus->ctx, (a))
#define RD32(a)    c->bus->rd32(c->bus->ctx, (a))
#define WR8(a, v)  c->bus->wr8(c->bus->ctx, (a), (uint8_t)(v))
#define WR16(a, v) c->bus->wr16(c->bus->ctx, (a), (uint16_t)(v))
#define WR32(a, v) c->bus->wr32(c->bus->ctx, (a), (uint32_t)(v))

/* BIOS work RAM is read through the cache-through area. The variables and
 * tables programs read themselves (the SCU mask at 0x06000348) are written
 * at their plain address: that also updates the caller's cache, which may
 * hold the old value (plans/21). */
#define CT(a) ((a) | 0x20000000u)

#define SCU_IMS 0x25FE00A0u
#define SCU_IST 0x25FE00A4u
#define SCU_AIACK 0x25FE00A8u
#define SMPC_COMREG 0x2010001Fu
#define SMPC_SF     0x20100063u
#define DMAOR       0xFFFFFFB0u
#define DMAOR_NMIF  2u

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

int hle_is_trap(uint32_t pc)
{
    uint32_t a = pc & 0x1FFFFFFFu;
    return a >= HLE_TRAP_BASE && a < HLE_TRAP(HT_COUNT) && !(a & 3);
}

int hle_at(uint32_t pc, int id) { return (pc & 0x1FFFFFFFu) == HLE_TRAP(id); }

static int is_scu_vector(unsigned n) { return n >= 0x40 && n <= 0x5F && n != 0x4E && n != 0x4F; }

uint32_t hle_default_vector(unsigned n, int slave)
{
    if (n == SH2_VEC_ILLEGAL || n == SH2_VEC_SLOT_ILLEGAL || n == SH2_VEC_ADDR_ERROR || n == 10)
        return HLE_TRAP(HT_HALT);            /* the real BIOS loops forever */
    if (!slave && is_scu_vector(n)) return HLE_TRAP(HT_SCU + (n - 0x40));
    if (!slave && n == 0x94) return HLE_TRAP(HT_SLAVE_IDLE);
    return HLE_TRAP(HT_RTE);
}

/* The default SCU priority table (System Program User's Manual): upper
 * word = SR at the start of the routine, lower word = mask ORed in. For
 * an internal source: its own level, masking every source of the same or
 * a lower level; for the A-bus: SR 7, masking 0xFE00. Entries 14 and 15
 * (vectors 0x4E/0x4F) are free. Only the first three, the A-bus entry and
 * the rule are from the manual; the rest follows the rule. */
static uint32_t default_ipr(unsigned k)
{
    if (k == 14 || k == 15) return 0;
    if (k >= 16) return 0x0070FE00u;
    unsigned level = scu_source_level(k);
    uint32_t keep = 0;
    for (unsigned b = 0; b < 14; b++)
        if (scu_source_level(b) > level) keep |= 1u << b;
    return ((uint32_t)(level << 4) << 16) | (0xFFFFu & ~keep);
}

static void scu_bit_of(unsigned k, uint32_t *bit)
{
    *bit = k < 14 ? 1u << k : k >= 16 ? 1u << k : 0;
}

/* leave like RTS / RTE */
static void rts(SH2 *c, int cyc)
{
    c->pc = c->pr;
    c->cycles += (uint64_t)cyc;
    c->ev = 1;
}

static void rte(SH2 *c, int cyc)
{
    c->pc = RD32(c->r[15] & ~3u); c->r[15] += 4;
    c->sr = RD32(c->r[15] & ~3u) & SR_MASK; c->r[15] += 4;
    c->cycles += (uint64_t)cyc;
    c->ev = 1;
}

static void stay(SH2 *c)
{
    c->cycles += HLE_CYC_LOOP;
    c->ev = 1;
}

static void push(SH2 *c, uint32_t v) { c->r[15] -= 4; WR32(c->r[15] & ~3u, v); }
static uint32_t pop(SH2 *c) { uint32_t v = RD32(c->r[15] & ~3u); c->r[15] += 4; return v; }

static void set_mask(SH2 *c, uint32_t m)
{
    WR32(HLE_V_SCUMASK, m);
    WR32(SCU_IMS, m);
    WR32(SCU_IST, m);   /* as the manual says: the same value to the status register */
}

/* external vector mode for the IRL lines, and the on-chip vector numbers
 * the BIOS sets (System Program User's Manual) */
static void onchip_vectors(SH2 *c, int slave)
{
    /* ICR: the master takes its vector numbers from outside (the SCU),
     * the slave uses the auto vectors 0x41 (H-blank) and 0x43 (V-blank) */
    WR16(0xFFFFFEE0u, slave ? 0x0000 : 0x0001);
    WR16(0xFFFFFE62u, 0x6061);   /* VCRA: SCI receive error, receive full */
    WR16(0xFFFFFE64u, 0x6263);   /* VCRB: SCI transmit empty, end         */
    WR16(0xFFFFFE66u, 0x6465);   /* VCRC: FRT input capture, compare      */
    WR16(0xFFFFFE68u, 0x6600);   /* VCRD: FRT overflow                    */
    WR16(0xFFFFFEE4u, 0x6869);   /* VCRWDT: WDT interval, BSC compare     */
    WR32(0xFFFFFF0Cu, 0x6E);     /* VCRDIV                                */
    WR32(0xFFFFFFA0u, 0x6D);     /* DMA channel 0                         */
    WR32(0xFFFFFFA8u, 0x6C);     /* DMA channel 1                         */
}

static int trap(void *ctx, SH2 *c)
{
    if (!hle_is_trap(c->pc)) return 0;
    unsigned id = ((c->pc & 0x1FFFFFFFu) - HLE_TRAP_BASE) / 4;
    const SH2Chip *ch = c->owner;
    int slave = ch && ch->is_slave;

    if (id >= HT_SCU) {
        unsigned k = id - HT_SCU;
        uint32_t bit;
        scu_bit_of(k, &bit);
        if (!bit) { rte(c, HLE_CYC_RTE); return 1; }
        /* save what a C function may change, and the mask */
        uint32_t mask = RD32(CT(HLE_V_SCUMASK));
        for (int i = 0; i < 8; i++) push(c, c->r[i]);
        push(c, c->pr); push(c, c->gbr); push(c, c->mach); push(c, c->macl);
        push(c, mask); push(c, 0x40 + k);
        uint32_t ipr = RD32(CT(HLE_IPR_TABLE + 4 * k));
        c->sr = (ipr >> 16) & SR_MASK;
        WR32(SCU_IMS, mask | (ipr & 0xFFFFu));
        WR32(SCU_IST, ~bit);
        uint32_t fn = RD32(CT(HLE_UINT_TABLE + 4 * k));
        c->pr = HLE_TRAP(HT_SCU_RETURN);
        c->pc = fn && fn != HLE_UINT_DUMMY ? fn : HLE_TRAP(HT_DUMMY);
        c->cycles += HLE_CYC_SCU_IN;
        c->ev = 1;
        return 1;
    }

    if (id >= HT_BUP && id < HT_BUP + BUP_NCALLS) {
        bup_call(ctx, c, (int)(id - HT_BUP));
        rts(c, HLE_CYC_CALL);
        return 1;
    }

    switch (id) {
    case HT_SLAVE_RESET:
        c->vbr = HLE_VEC_SLAVE;
        c->r[15] = RD32(CT(HLE_V_STACK_S));
        c->sr = 0xF0;
        onchip_vectors(c, 1);
        c->pc = RD32(CT(HLE_SLAVE_ENTRY));
        c->cycles += HLE_CYC_CALL;
        c->ev = 1;
        return 1;
    case HT_SLAVE_IDLE:
    case HT_HALT:
        stay(c);
        return 1;
    case HT_RTE:
        rte(c, HLE_CYC_RTE);
        return 1;
    case HT_DUMMY:
        rts(c, HLE_CYC_RTE);
        return 1;
    case HT_SCU_RETURN: {
        (void)pop(c);                      /* vector */
        uint32_t mask = pop(c);
        c->macl = pop(c); c->mach = pop(c); c->gbr = pop(c); c->pr = pop(c);
        for (int i = 7; i >= 0; i--) c->r[i] = pop(c);
        WR32(SCU_IMS, mask);
        rte(c, HLE_CYC_SCU_OUT);
        return 1;
    }
    case HT_SETUINT: {
        unsigned n = c->r[4];
        if (n < 0x80 && is_scu_vector(n)) WR32(HLE_UINT_TABLE + 4 * (n - 0x40), c->r[5] ? c->r[5] : HLE_UINT_DUMMY);
        rts(c, HLE_CYC_CALL);
        return 1;
    }
    case HT_GETUINT: {
        unsigned n = c->r[4];
        c->r[0] = (n < 0x80 && is_scu_vector(n)) ? RD32(CT(HLE_UINT_TABLE + 4 * (n - 0x40))) : 0;
        rts(c, HLE_CYC_CALL);
        return 1;
    }
    case HT_SETSINT: {
        unsigned n = c->r[4] & 0xFF;      /* 0x94 too: the slave entry */
        int to_slave = (c->r[4] & 0x100) != 0;   /* 0x100 + n: the slave's table (plans/20) */
        uint32_t v = c->r[5] ? c->r[5] : hle_default_vector(n, slave || to_slave);
        WR32((to_slave ? CT(HLE_VEC_SLAVE) : c->vbr) + 4 * n, v);
        rts(c, HLE_CYC_CALL);
        return 1;
    }
    case HT_GETSINT:
        c->r[0] = RD32(((c->r[4] & 0x100) ? CT(HLE_VEC_SLAVE) : c->vbr) + 4 * (c->r[4] & 0xFF));
        rts(c, HLE_CYC_CALL);
        return 1;
    case HT_CHGSYSCK:
        /* The SMPC does the change: it stops the slave and the sound CPU,
         * resets VDP1, VDP2, the SCU and the SCSP, and ends with an NMI.
         * The BIOS waits for that NMI itself, so the program's own NMI
         * routine does not see it, then puts the SCU mask back. */
        if (slave) { rts(c, HLE_CYC_CALL); return 1; }
        if (RD8(SMPC_SF) & 1) { stay(c); return 1; }      /* the SMPC is busy: ask again */
        WR32(HLE_V_SYSCK, c->r[4] & 1);
        WR32(CT(HLE_V_CLK_SR), c->sr);
        WR32(CT(HLE_V_CLK_NMI), RD32(c->vbr + 4 * SH2_VEC_NMI));
        WR32(c->vbr + 4 * SH2_VEC_NMI, HLE_TRAP(HT_CLOCK_NMI));
        c->sr = (c->sr & ~0xF0u) | 0xF0u;
        WR8(SMPC_SF, 1);
        WR8(SMPC_COMREG, c->r[4] & 1 ? SMPC_CKCHG352 : SMPC_CKCHG320);
        c->pc = HLE_TRAP(HT_CLOCK_WAIT);
        stay(c);
        return 1;
    case HT_CLOCK_WAIT:
        stay(c);
        return 1;
    case HT_CLOCK_NMI: {
        /* the NMI stops the on-chip DMA until its flag is cleared */
        WR32(DMAOR, RD32(DMAOR) & ~DMAOR_NMIF);
        if (RD8(SMPC_SF) & 1) { rte(c, HLE_CYC_RTE); return 1; }   /* the reset button's: keep waiting */
        c->r[15] += 8;                     /* the wait's PC and SR */
        WR32(c->vbr + 4 * SH2_VEC_NMI, RD32(CT(HLE_V_CLK_NMI)));
        uint32_t mask = RD32(CT(HLE_V_SCUMASK));
        WR32(SCU_IMS, mask);
        if (!(mask & 0x8000u)) WR32(SCU_AIACK, 1);
        c->sr = RD32(CT(HLE_V_CLK_SR)) & SR_MASK;
        rts(c, HLE_CYC_CALL);
        return 1;
    }
    case HT_TASSEM: {
        uint32_t a = CT(HLE_SEMA + (c->r[4] & 0xFF));
        uint8_t b = RD8(a);
        if (b & 0x80) c->r[0] = 0;
        else { WR8(a, b | 0x80); c->r[0] = 1; }
        rts(c, HLE_CYC_CALL);
        return 1;
    }
    case HT_CLRSEM:
        WR8(CT(HLE_SEMA + (c->r[4] & 0xFF)), 0);
        rts(c, HLE_CYC_CALL);
        return 1;
    case HT_CHGUIPR:
        for (uint32_t i = 0; i < 32; i++) WR32(HLE_IPR_TABLE + 4 * i, RD32((c->r[4] & ~3u) + 4 * i));
        rts(c, HLE_CYC_CALL);
        return 1;
    case HT_SETSCUIM:
        set_mask(c, c->r[4]);
        rts(c, HLE_CYC_CALL);
        return 1;
    case HT_CHGSCUIM:
        set_mask(c, (RD32(CT(HLE_V_SCUMASK)) & c->r[4]) | c->r[5]);
        rts(c, HLE_CYC_CALL);
        return 1;
    case HT_RETURN:
        rts(c, HLE_CYC_CALL);
        return 1;
    case HT_UNSUPPORTED:
        WR32(CT(HLE_V_UNSUP), RD32(CT(HLE_V_UNSUP)) + 1);
        WR32(CT(HLE_V_UNSUP_PR), c->pr);
        c->r[0] = 0;
        rts(c, HLE_CYC_CALL);
        return 1;
    default:
        stay(c);    /* an unused trap slot: treat like the halt loop */
        return 1;
    }
}

static void w32(Saturn *s, uint32_t a, uint32_t v)
{
    uint8_t b[4];
    put32(b, v);
    saturn_load(s, a, b, 4);
}

static uint32_t r32(const Saturn *s, uint32_t a)
{
    const uint8_t *m = s->st.hwram + (a & 0xFFFFFu);
    return (uint32_t)m[0] << 24 | (uint32_t)m[1] << 16 | (uint32_t)m[2] << 8 | m[3];
}

static void bup_table(Saturn *s)
{
    w32(s, HLE_P_BUPVECT, HLE_BUP_TABLE);
    /* the backup library's calls, by their place in the table (Jo
     * Engine's backup.c); the first and the last do nothing */
    for (uint32_t i = 0; i < 12; i++) w32(s, HLE_BUP_TABLE + 4 * i, HLE_TRAP(i && i < 11 ? HT_BUP + (int)i : HT_DUMMY));
}

void hle_install(Saturn *s, const IpInfo *ip)
{
    /* BIOS area: the slave's reset vector, and the trap points themselves
     * (their bytes are never run; NOPs make a disassembly readable) */
    put32(&s->st.bios[0], HLE_TRAP(HT_SLAVE_RESET));
    put32(&s->st.bios[4], ip ? ip_stack_s(ip) : IP_DEFAULT_STACK_S);
    for (uint32_t a = HLE_TRAP_BASE; a < HLE_TRAP(HT_COUNT); a += 2) { s->st.bios[a] = 0x00; s->st.bios[a + 1] = 0x09; }

    for (unsigned n = 0; n < 0x80; n++) {
        w32(s, HLE_VEC_MASTER + 4 * n, hle_default_vector(n, 0));
        w32(s, HLE_VEC_SLAVE + 4 * n, hle_default_vector(n, 1));
    }
    w32(s, HLE_SLAVE_ENTRY, hle_default_vector(0x94, 0));
    static const struct { uint32_t at; int id; } ptr[] = {
        { HLE_P_SETUINT, HT_SETUINT }, { HLE_P_GETUINT, HT_GETUINT },
        { HLE_P_SETSINT, HT_SETSINT }, { HLE_P_GETSINT, HT_GETSINT },
        { HLE_P_CHGSYSCK, HT_CHGSYSCK }, { HLE_P_TASSEM, HT_TASSEM },
        { HLE_P_CLRSEM, HT_CLRSEM }, { HLE_P_CHGUIPR, HT_CHGUIPR },
        { HLE_P_SETSCUIM, HT_SETSCUIM }, { HLE_P_CHGSCUIM, HT_CHGSCUIM },
        /* plans/17: calls that have nothing to do here and come straight
         * back, as in Yabause's bios.c: the power-on memory clear, the two
         * CD init calls (the CD block is ready when the program starts) and
         * the MPEG card check (there is no card) */
        { 0x06000210u, HT_RETURN }, { 0x060002DCu, HT_RETURN },
        { 0x0600029Cu, HT_RETURN }, { 0x06000274u, HT_RETURN },
        /* not provided: the CD player, and CD calls of unknown use */
        { 0x0600026Cu, HT_UNSUPPORTED }, { 0x06000270u, HT_UNSUPPORTED },
        { 0x06000288u, HT_UNSUPPORTED }, { 0x06000298u, HT_UNSUPPORTED },
        { 0x060002CCu, HT_UNSUPPORTED }, { 0x06000358u, HT_BUP + BUP_INIT },
    };
    for (size_t i = 0; i < sizeof ptr / sizeof ptr[0]; i++) w32(s, ptr[i].at, HLE_TRAP(ptr[i].id));
    w32(s, HLE_V_SYSCK, 0);
    w32(s, HLE_V_CLOCK, 1);
    w32(s, HLE_V_SCUMASK, SCU_IMS_RESET);
    bup_table(s);
    for (uint32_t k = 0; k < 32; k++) w32(s, HLE_UINT_TABLE + 4 * k, HLE_UINT_DUMMY);
    w32(s, HLE_UINT_DUMMY, 0x000B0009u);
    w32(s, HLE_P_IPROOM, HLE_IPROOM);
    /* three routines in the ROM itself that the licence screen code of
     * IP.BIN calls (a disc that starts another program runs it): they
     * belong to the picture, so they have nothing to do here */
    put32(&s->st.bios[0x5E4], HLE_TRAP(HT_RETURN));
    put32(&s->st.bios[0x5E8], HLE_TRAP(HT_RETURN));
    put32(&s->st.bios[0x5EC], HLE_TRAP(HT_RETURN));
    w32(s, HLE_V_STACK_S, ip ? ip_stack_s(ip) : IP_DEFAULT_STACK_S);
    for (unsigned k = 0; k < 32; k++) w32(s, HLE_IPR_TABLE + 4 * k, default_ipr(k));

    s->d.ext.trap = trap;
    onchip_vectors(&s->d.chip[0].cpu, 0);
}

/* A save state from before step 17 holds the old pointers to these four
 * calls (0x274 and 0x29C stopped as unsupported, 0x210 and 0x2DC were
 * never set and hold 0); point them at HT_RETURN as a fresh start does.
 * A pointer the program changed itself is left alone. */
/* A state from before plans/23 has our tables in their old places: the
 * interrupt functions at 0x06000900, our variables at 0x06000A00 and the
 * backup library's table at 0x06000A40, which shows it. */
static void move_tables(Saturn *s)
{
    if (r32(s, HLE_P_BUPVECT) != 0x06000A40u) return;
    for (uint32_t i = 0; i < 3; i++) w32(s, HLE_V_UNSUP + 4 * i, r32(s, 0x06000A00u + 4 * i));
    for (uint32_t k = 0; k < 32; k++) {
        uint32_t fn = r32(s, 0x06000900u + 4 * k);
        w32(s, HLE_UINT_TABLE + 4 * k, fn ? fn : HLE_UINT_DUMMY);
    }
    w32(s, HLE_UINT_DUMMY, 0x000B0009u);
    w32(s, HLE_P_IPROOM, HLE_IPROOM);
    bup_table(s);
    for (int i = 0; i < 2; i++) memset(s->d.chip[i].st.valid, 0, sizeof s->d.chip[i].st.valid);   /* no old copies */
}

void hle_upgrade_state(Saturn *s)
{
    move_tables(s);
    static const uint32_t at[] = { 0x06000210u, 0x060002DCu, 0x0600029Cu, 0x06000274u };
    for (size_t i = 0; i < sizeof at / sizeof at[0]; i++) {
        const uint8_t *m = s->st.hwram + (at[i] & 0xFFFFFu);
        uint32_t v = (uint32_t)m[0] << 24 | (uint32_t)m[1] << 16 | (uint32_t)m[2] << 8 | m[3];
        if (v == 0 || v == HLE_TRAP(HT_UNSUPPORTED)) w32(s, at[i], HLE_TRAP(HT_RETURN));
    }
    /* before 2026-12-23 SYS_CHGSYSCK only noted the clock: a state of a
     * program that asked for the faster one goes on at that clock */
    if (r32(s, HLE_V_CLOCK) != 1) {
        if (r32(s, HLE_V_SYSCK) & 1) s->st.smpc.dotsel = 1;
        w32(s, HLE_V_CLOCK, 1);
    }
}

int hle_boot_image(Saturn *s, const IpInfo *ip, const uint8_t *ip_bytes, const uint8_t *first, uint32_t first_size,
                   char *err, int errlen)
{
    hle_install(s, ip);
    if (saturn_load(s, IP_LOAD_ADDR, ip_bytes, ip->ip_size)) {
        snprintf(err, (size_t)errlen, "cannot load IP.BIN"); return -1;
    }
    saturn_load(s, HLE_IP_COPY, ip_bytes, 0x100);
    uint32_t at = ip->first_addr & 0x07FFFFFFu;
    if (first_size > IP_HWRAM_END - at) {
        snprintf(err, (size_t)errlen, "first-read file (%u bytes) does not fit at 0x%08x", first_size, ip->first_addr);
        return -1;
    }
    if (saturn_load(s, at, first, first_size)) {
        snprintf(err, (size_t)errlen, "cannot load the first-read file at 0x%08x", ip->first_addr); return -1;
    }
    SH2 *m = &s->d.chip[0].cpu;
    m->vbr = HLE_VEC_MASTER;
    m->r[15] = ip_stack_m(ip);
    m->sr = 0;                      /* interrupts allowed, as in Yabause; games rely on it (plans/21) */
    s->d.chip[0].st.ccr = 1;        /* the cache on: no source says so, but games that never
                                     * touch CCR run at their real speed only with it (plans/21) */
    /* the licence screen leaves NBG0 and NBG1 at their own size: World
     * Heroes Perfect never sets these steps (plans/23) */
    static const uint8_t step[4] = { 0x78, 0x7C, 0x88, 0x8C };
    for (int i = 0; i < 4; i++) s->st.vdp2_regs[step[i] + 1] = 1;
    /* The BIOS runs IP.BIN's own code after the licence screen: the area
     * codes at 0xE00, each a branch to the next, then the program's
     * start-up code. It can set a stack (OutRun), jump elsewhere than the
     * header says (Virtua Cop), or be a part of the program (Victory
     * Goal); most of it clears the machine and calls the first-read file
     * (plans/23). A disc without it, like our test discs, starts there. */
    m->pc = ip->first_addr;
    m->pr = ip->first_addr;
    const uint8_t *code = s->st.hwram + ((IP_LOAD_ADDR + 0xE00u) & 0xFFFFFu);
    if (code[0] == 0xA0 && code[1] == 0x0E && code[2] == 0x00 && code[3] == 0x09) m->pc = IP_LOAD_ADDR + 0xE00u;
    return 0;
}

int hle_boot(Saturn *s, const Disc *d, IpInfo *ip_out, DiscFile *first_out, char *err, int errlen)
{
    uint8_t ipb[16 * DISC_SECTOR];
    IpInfo ip;
    DiscFile first;
    if (disc_read(d, 0, ipb, err, errlen) || ip_parse(ipb, &ip, err, errlen)) return -1;
    for (uint32_t k = 1; k * DISC_SECTOR < ip.ip_size; k++)
        if (disc_read(d, k, ipb + k * DISC_SECTOR, err, errlen)) return -1;
    if (disc_first_read(d, &first, err, errlen)) return -1;
    uint32_t room = IP_HWRAM_END - (ip.first_addr & 0x07FFFFFFu);
    uint8_t *buf = malloc(room ? room : 1);
    if (!buf) { snprintf(err, (size_t)errlen, "out of memory"); return -1; }
    int rc = disc_read_file(d, &first, buf, room, err, errlen);
    if (!rc) rc = hle_boot_image(s, &ip, ipb, buf, first.size, err, errlen);
    free(buf);
    if (!rc) {
        /* the disc stays in the drive; the CD block as the BIOS leaves it */
        saturn_insert_disc(s, d);
        cd_hle_ready(&s->st.cd, d);
    }
    if (ip_out) *ip_out = ip;
    if (first_out) *first_out = first;
    return rc;
}
