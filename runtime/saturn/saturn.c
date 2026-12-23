/* The Saturn machine. See saturn.h and plans/04-memory-map-smpc.md. */
#include "saturn.h"
#include "vdp1_hi.h"
#include "../util/prof.h"
#include <string.h>

static uint64_t min64(uint64_t a, uint64_t b) { return a < b ? a : b; }

static uint16_t be16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

/* the time of the CPU doing the current access */
static uint64_t now(const Saturn *s)
{
    return s->dev_time_on ? s->dev_time : s->d.chip[s->d.running].cpu.cycles;
}

static const SatPage *page_of(const Saturn *s, uint32_t a) { return &s->page[(a & SAT_ADDR_MASK) >> 16]; }

/* ---- interrupts and machine events ---- */

static void scu_update(Saturn *s)
{
    unsigned level, vector;
    scu_output(&s->st.scu, &level, &vector);
    sh2chip_set_irl(&s->d.chip[0], level, vector);
}

/* The slave's interrupt lines come straight from the blanking signals,
 * not through the SCU (plans/20; Mednafen's SCU_SetHBVB): level 6 all
 * through V-blank, 2 in H-blank. The vectors are the auto vectors 0x43
 * and 0x41. Nothing acknowledges them: a handler that returns before
 * the blank ends is called again. */
#define SLAVE_VBLANK 6u
#define SLAVE_HBLANK 2u
static void slave_lines(Saturn *s)
{
    const Vdp2Timing *v = &s->st.vdp2;
    if (!s->d.slave_on || s->st.blank.hperiod) return;
    sh2chip_set_irl(&s->d.chip[1], v->line >= v->shown ? SLAVE_VBLANK : v->hblank ? SLAVE_HBLANK : 0, 0);
}

void saturn_raise(Saturn *s, unsigned bit)
{
    scu_raise(&s->st.scu, bit);
    scu_update(s);
}

/* the next blanking event: the stand-in's, or the VDP2 timing's */
static uint64_t blank_next(const Saturn *s)
{
    return s->st.blank.hperiod ? s->st.blank.next : vdp2_next(&s->st.vdp2);
}

static uint32_t snd_hz(const Saturn *s);

/* the master time of the sample boundary that makes CD block time n
 * (cd.now counts boundaries as snd.samples does) */
static uint64_t cd_time(const Saturn *s, uint64_t n)
{
    const ScspState *a = &s->st.snd;
    if (n == UINT64_MAX) return SH2_NEVER;
    if (n <= a->samples + 1) return a->next_time;
    uint64_t m = n - 1 - a->samples;
    if (m > 1000000u) return SH2_NEVER;     /* far away: looked at again later */
    return a->next_time + (a->rem + m * snd_hz(s)) / SCSP_RATE;
}

uint64_t saturn_next_event(const Saturn *s, unsigned min_level)
{
    const ScuState *u = &s->st.scu;
    uint64_t t = smpc_next(&s->st.smpc);
    static const unsigned src[3] = { SCU_VBLANK_IN, SCU_VBLANK_OUT, SCU_HBLANK_IN };
    int relevant = min_level == 0 || scu_needs_blank(u, min_level);
    for (int i = 0; i < 3; i++)
        if (scu_unmasked(u, src[i]) && scu_source_level(src[i]) >= min_level) relevant = 1;
    if (relevant) t = min64(t, blank_next(s));
    /* the end of a drawing matters to a CPU only through its interrupt
     * (or a DMA it starts) */
    if (min_level == 0 || (scu_unmasked(u, SCU_SPRITE_END) && scu_source_level(SCU_SPRITE_END) >= min_level) ||
        scu_needs_sprite_end(u, min_level))
        t = min64(t, vdp1_next(&s->st.vdp1));
    /* timer 1, DMA ends, the DSP end */
    t = min64(t, scu_next_relevant(u, min_level));
    /* a sample boundary can turn the SCSP's main interrupt output on
     * (the 68000 runs behind the master, so its writes count too) */
    const ScspState *a = &s->st.snd;
    if ((a->cpu_on || a->mcieb) &&
        (min_level == 0 || (scu_unmasked(u, SCU_SOUND_REQ) && scu_source_level(SCU_SOUND_REQ) >= min_level) ||
         scu_needs_sound(u, min_level)))
        t = min64(t, sound_next(a));
    /* the CD block's interrupt (A-bus source 0), at the sample boundary
     * of its next event */
    const CdState *c = &s->st.cd;
    if (c->mask && (min_level == 0 || (scu_unmasked(u, SCU_CD) && scu_source_level(SCU_CD) >= min_level)))
        t = min64(t, cd_time(s, cd_next(c)));
    return t;
}

/* A device access may have scheduled an earlier machine event: make the
 * master stop there. */
static void events_changed(Saturn *s)
{
    SH2Chip *m = &s->d.chip[0];
    uint64_t e = saturn_next_event(s, 0);
    if (e < m->sched_limit) {
        m->sched_limit = e;
        sh2chip_update_yield(m);
    }
}

static void slave_on(Saturn *s, uint64_t t)
{
    SH2Chip *sl = &s->d.chip[1];
    uint64_t cyc = sl->cpu.cycles > t ? sl->cpu.cycles : t;
    sh2chip_reset(sl, &s->d.ext, 1);
    sl->cpu.cycles = cyc;
    sl->st.frt_time = cyc;
    sl->st.wdt_time = cyc;
    /* power-on reset: PC and SP from the vector table in the BIOS area */
    sl->cpu.pc = be32(&s->st.bios[0]);
    sl->cpu.r[15] = be32(&s->st.bios[4]);
    sl->cpu.ev = 1;     /* starting at the reset vector is a taken jump */
    s->d.slave_on = 1;
    sl->st.irl_max = s->st.blank.hperiod ? 0 : SLAVE_VBLANK;
    slave_lines(s);
}

/* ---- what the SCU does at each signal (plans/08-scu.md) ---- */

/* start the DMA levels waiting for factor f */
static void scu_factor(Saturn *s, unsigned f, uint64_t t)
{
    for (unsigned l = 0; l < 3; l++)
        if (scu_dma_waits(&s->st.scu, l, f)) scu_dma_start(s, l, t);
}

/* ---- sound (plans/09-scsp-68k.md) ---- */

static uint32_t snd_hz(const Saturn *s) { return sound_master_hz(s->st.vdp2.pal, s->st.smpc.dotsel); }

/* the SCSP's main interrupt output turned on at time t */
static void snd_request(Saturn *s, uint64_t t)
{
    scu_raise(&s->st.scu, SCU_SOUND_REQ);
    scu_factor(s, SCU_F_SOUND, t);
}

static void snd_boundary(Saturn *s)
{
    uint64_t t = sound_next(&s->st.snd);
    int16_t out[2];
    /* the CD block's time moves on first: its audio sample is the SCSP's
     * EXTS input for this sample */
    int pv = prof_to(PROF_CD);
    cd_sample(&s->st.cd, s->disc, s->st.snd.exts);
    prof_to(pv);
    if (cd_take_edge(&s->st.cd)) scu_raise(&s->st.scu, SCU_CD);
    if (sound_boundary(&s->st.snd, s->st.sound, snd_hz(s), out)) snd_request(s, t);
    if (s->audio) s->audio(s->audio_ctx, out[0], out[1]);
}

/* bring the sound block to time t (before an access to it) */
static void snd_sync(Saturn *s, uint64_t t)
{
    int any = 0;
    while (sound_next(&s->st.snd) <= t) { snd_boundary(s); any = 1; }
    sound_catch_up(&s->st.snd, s->st.sound, t);
    if (any) scu_update(s);
}

static void timer0(Saturn *s, uint64_t t)
{
    scu_raise(&s->st.scu, SCU_TIMER0);
    scu_factor(s, SCU_F_TIMER0, t);
}

static void on_vblank_in(Saturn *s, uint64_t t, uint32_t frame)
{
    scu_raise(&s->st.scu, SCU_VBLANK_IN);
    scu_factor(s, SCU_F_VBIN, t);
    smpc_vblank_in(&s->st.smpc, t, frame);
}

static void on_vblank_out(Saturn *s, uint64_t t)
{
    scu_raise(&s->st.scu, SCU_VBLANK_OUT);
    scu_factor(s, SCU_F_VBOUT, t);
    if (scu_timer_vblank_out(&s->st.scu)) timer0(s, t);
    smpc_vblank_out(&s->st.smpc, t);
}

static void on_hblank_in(Saturn *s, uint64_t t)
{
    scu_raise(&s->st.scu, SCU_HBLANK_IN);
    scu_factor(s, SCU_F_HBIN, t);
    if (scu_timer_hblank_in(&s->st.scu, t)) timer0(s, t);
}

static void blank_event(Saturn *s)
{
    SatBlank *b = &s->st.blank;
    uint64_t t = b->next;
    if (++b->line >= b->lines) { b->line = 0; on_vblank_out(s, t); }
    on_hblank_in(s, t);
    if (b->line == b->vbl_line) on_vblank_in(s, t, b->lines * b->hperiod);
    b->next += b->hperiod;
}

/* SMPC CKCHG352/320: the devices the clock change resets (their memory
 * is kept) */
static void clock_change(Saturn *s, uint64_t t)
{
    SaturnState *st = &s->st;
    scu_reset(&st->scu);
    vdp1_reset(&st->vdp1);
    memset(st->vdp2_regs, 0, sizeof st->vdp2_regs);
    vdp2_reset(&st->vdp2, st->vdp2_regs, st->vdp2.pal, t);
    scsp_reset(&st->snd);
    sound_start(&st->snd, t, snd_hz(s));   /* its time goes on from here, at the new clock */
}

void saturn_sync(Saturn *s, uint64_t t)
{
    for (;;) {
        uint64_t es = smpc_next(&s->st.smpc);
        uint64_t ev = vdp1_next(&s->st.vdp1);
        uint64_t eu = scu_next(&s->st.scu);
        uint64_t eb = blank_next(s);
        uint64_t e = min64(min64(es, ev), min64(eu, eb));
        uint64_t ea = sound_next(&s->st.snd);
        if (ea < e && ea <= t) {
            snd_boundary(s);
            scu_update(s);
            continue;
        }
        if (e == SH2_NEVER || e > t) break;
        if (ev == e) {
            /* the drawing time has passed: the sprite draw end */
            if (vdp1_event(&s->st.vdp1) & VDP1_ACT_END) {
                scu_raise(&s->st.scu, SCU_SPRITE_END);
                scu_factor(s, SCU_F_SPRITE, ev);
            }
        } else if (eu == e) {
            /* timer 1, a DMA end or the DSP end */
            unsigned act = scu_event(&s->st.scu);
            if (act & SCU_EV_TIMER1) scu_factor(s, SCU_F_TIMER1, eu);
            if (act & SCU_EV_DSP) scu_dsp_sync(s, eu);
            for (unsigned l = 0; l < 3; l++) if (act & SCU_EV_DMA(l)) scu_dma_start(s, l, eu);
        } else if (es <= eb) {
            unsigned act = smpc_complete(&s->st.smpc, es);
            if (act & SMPC_ACT_SLAVE_ON) slave_on(s, es);
            if (act & SMPC_ACT_SLAVE_OFF) s->d.slave_on = 0;
            if (act & SMPC_ACT_IRQ) scu_raise(&s->st.scu, SCU_SMPC);
            if (act & (SMPC_ACT_SOUND_ON | SMPC_ACT_SOUND_OFF)) {
                sound_catch_up(&s->st.snd, s->st.sound, es);
                if (act & SMPC_ACT_SOUND_ON) sound_cpu_on(&s->st.snd, s->st.sound);
                else sound_cpu_off(&s->st.snd);
            }
            if (act & SMPC_ACT_CLOCK) clock_change(s, es);
            if (act & SMPC_ACT_NMI) sh2chip_nmi(&s->d.chip[0]);
        } else if (s->st.blank.hperiod) {
            blank_event(s);
        } else {
            unsigned act = vdp2_event(&s->st.vdp2, s->st.vdp2_regs);
            if (act & VDP2_ACT_VBLANK_OUT) on_vblank_out(s, eb);
            if (act & VDP2_ACT_VDP1_VBLANK)
                vdp1_vblank(&s->st, (s->st.vdp2.lines - 1u - s->st.vdp2.shown) * s->st.vdp2.line_cycles);
            if (act & VDP2_ACT_VDP1_CHANGE) vdp1_field_change(&s->st, eb);
            if (act & VDP2_ACT_VBLANK_IN) {
                /* the picture of the frame that has just been shown,
                 * before anything the V-blank starts changes it */
                int pv = prof_to(PROF_VDP2);
                vdp2_render(&s->st, &s->frame);
                prof_to(pv);
                on_vblank_in(s, eb, s->st.vdp2.lines * s->st.vdp2.line_cycles);
            }
            if (act & VDP2_ACT_HBLANK_IN) on_hblank_in(s, eb);
            slave_lines(s);
        }
        scu_update(s);
    }
    /* the 68000 keeps up with the master */
    sound_catch_up(&s->st.snd, s->st.sound, t);
}

static void hook_sync(void *ctx, uint64_t t) { saturn_sync(ctx, t); }
static uint64_t hook_next(void *ctx, unsigned min_level) { return saturn_next_event(ctx, min_level); }
static void hook_ack(void *ctx, SH2Chip *ch)
{
    Saturn *s = ctx;
    (void)ch;
    scu_ack(&s->st.scu);
    scu_update(s);
}

/* ---- the bus ---- */

static void unmapped(Saturn *s, uint32_t a, int write)
{
    if (!s->st.unmapped_reads && !s->st.unmapped_writes) s->st.first_unmapped = a;
    if (write) s->st.unmapped_writes++; else s->st.unmapped_reads++;
}

static uint32_t scu_shift(uint32_t a, int size) { return 8u * (4u - (uint32_t)size - (a & 3u)); }

/* the VDP1 framebuffer the CPU reaches: the one being drawn */
static uint8_t *fb_mem(const Saturn *s, uint32_t a)
{
    return (uint8_t *)s->st.vdp1_fb[s->st.vdp1.draw & 1u] + (a & (VDP1_FB_SIZE - 1u));
}

/* an SCU register write: a DMA started by GO, the DSP started or stepped */
static void scu_reg_write(Saturn *s, uint32_t a, uint32_t v, uint32_t mask)
{
    uint64_t t = now(s);
    if ((a & 0xF0u) == SCU_R_PPAF) scu_dsp_sync(s, t);
    unsigned act = scu_write(&s->st.scu, a & 0xFF, v, mask);
    for (unsigned l = 0; l < 3; l++) if (act & SCU_ACT_DMA(l)) scu_dma_start(s, l, t);
    if (act & SCU_ACT_DSP_START) scu_dsp_start(s, t);
    if (act & SCU_ACT_DSP_STEP) scu_dsp_step(s, t);
    scu_update(s);
    events_changed(s);
}

static uint32_t scu_reg_read(Saturn *s, uint32_t a)
{
    if ((a & 0xF0u) == SCU_R_PPAF) {           /* the DSP runs up to now */
        scu_dsp_sync(s, now(s));
        scu_update(s);
        uint32_t v = scu_read(&s->st.scu, a & 0xFF, 1);
        events_changed(s);
        return v;
    }
    return scu_read(&s->st.scu, a & 0xFF, 1);
}

/* a main-CPU write to the SCSP: seen by the main interrupt output at once */
static void scsp_reg_write(Saturn *s, uint32_t a, uint16_t v, uint16_t mask)
{
    uint64_t t = now(s);
    snd_sync(s, t);
    if (scsp_write(&s->st.snd, s->st.sound, a & 0xFFFu, v, mask, 1)) snd_request(s, t);
    scu_update(s);
    events_changed(s);
}

static uint16_t scsp_reg_read(Saturn *s, uint32_t a)
{
    snd_sync(s, now(s));
    return scsp_read(&s->st.snd, a & 0xFFFu);
}

static uint8_t *snd_mem(Saturn *s, uint32_t a)
{
    snd_sync(s, now(s));
    return s->st.sound + (a & SCSP_RAM_MASK);
}

static void vdp1_reg_write(Saturn *s, uint32_t a, uint16_t v)
{
    if (vdp1_write(&s->st.vdp1, a & 0x1Eu, v)) vdp1_start(&s->st, now(s));
    events_changed(s);
}

/* ---- the CD block (plans/10-cd-block.md) ---- */

/* The CD block answers wherever address bits 12-14 are 0 and decodes
 * only bits 2-5: register 0 is the data port, the rest are HIRQ, the
 * mask and CR1-4. So the usual 0x25818000 (data) and 0x25890008.. (HIRQ,
 * ...) work, and so do their mirrors, such as the data port at
 * 0x25898000 that SGL's file routines read (Mednafen's decoding, tested
 * on hardware). Other CS2 addresses are the cartridge's (none here). */
#define CD_SEL(a)     (((a) & 0x7000u) == 0)
#define CD_IS_DATA(a) (CD_SEL(a) && ((a) & 0x3Cu) == 0)
#define CD_IS_REG(a)  (CD_SEL(a) && ((a) & 0x3Cu) != 0)

static uint16_t cd_bus_read(Saturn *s, uint32_t a)
{
    if (!CD_SEL(a)) return 0xFFFF;
    snd_sync(s, now(s));
    uint16_t v = CD_IS_REG(a) ? cd_read(&s->st.cd, s->disc, a & 0x3Fu) : cd_data_read(&s->st.cd);
    scu_update(s);
    return v;
}

static void cd_bus_write(Saturn *s, uint32_t a, uint16_t v)
{
    if (!CD_SEL(a)) return;
    snd_sync(s, now(s));
    if (CD_IS_REG(a)) cd_write(&s->st.cd, s->disc, a & 0x3Fu, v);
    else cd_data_write(&s->st.cd, v);
    scu_update(s);
    events_changed(s);
}

/* the cartridge slot outside the cartridge's RAM: nothing but its number */
static uint16_t cart_read(const Saturn *s, uint32_t a)
{
    if (!s->st.cart || (a & 0x07FFFFFEu) != 0x04FFFFFEu) return 0xFFFF;
    return s->st.cart == 1 ? 0xFF5A : 0xFF5C;
}

static uint8_t rd8(void *x, uint32_t a)
{
    Saturn *s = x;
    const SatPage *p = page_of(s, a);
    switch (p->kind) {
    case SAT_RAM: case SAT_ROM: case SAT_W16: case SAT_CRAM:
        return p->mem[a & p->mask];
    case SAT_ODD:  return (a & 1) ? p->mem[(a & p->mask) >> 1] : 0xFF;
    case SAT_SMPC: return smpc_read(&s->st.smpc, a);
    case SAT_SCU:  return (uint8_t)(scu_reg_read(s, a) >> scu_shift(a, 1));
    case SAT_VDP2: return (uint8_t)(vdp2_read(&s->st.vdp2, s->st.vdp2_regs, a & 0x1FEu, now(s)) >> ((a & 1) ? 0 : 8));
    case SAT_VDP1: return (uint8_t)(vdp1_read(&s->st.vdp1, a & 0x1Eu, now(s)) >> ((a & 1) ? 0 : 8));
    case SAT_FB:   return *fb_mem(s, a);
    case SAT_SND:  return *snd_mem(s, a);
    case SAT_SCSP: return (uint8_t)(scsp_reg_read(s, a) >> ((a & 1) ? 0 : 8));
    case SAT_CD:   return (uint8_t)(cd_bus_read(s, a & ~1u) >> ((a & 1) ? 0 : 8));
    case SAT_CART: return (uint8_t)(cart_read(s, a) >> ((a & 1) ? 0 : 8));
    case SAT_MINIT: case SAT_SINIT: return 0;
    default: unmapped(s, a, 0); return 0;
    }
}

static uint16_t rd16(void *x, uint32_t a)
{
    Saturn *s = x;
    const SatPage *p = page_of(s, a);
    switch (p->kind) {
    case SAT_RAM: case SAT_ROM: case SAT_W16: case SAT_CRAM:
        return be16(p->mem + (a & p->mask));
    case SAT_ODD: case SAT_SMPC:
        return (uint16_t)((rd8(x, a) << 8) | rd8(x, a + 1));
    case SAT_SCU:  return (uint16_t)(scu_reg_read(s, a) >> scu_shift(a, 2));
    case SAT_VDP2: return vdp2_read(&s->st.vdp2, s->st.vdp2_regs, a & 0x1FEu, now(s));
    case SAT_VDP1: return vdp1_read(&s->st.vdp1, a & 0x1Eu, now(s));
    case SAT_FB:   return be16(fb_mem(s, a));
    case SAT_SND:  return be16(snd_mem(s, a & ~1u));
    case SAT_SCSP: return scsp_reg_read(s, a);
    case SAT_CD:   return cd_bus_read(s, a);
    case SAT_CART: return cart_read(s, a);
    case SAT_MINIT: case SAT_SINIT: return 0;
    default: unmapped(s, a, 0); return 0;
    }
}

static uint32_t rd32(void *x, uint32_t a)
{
    Saturn *s = x;
    const SatPage *p = page_of(s, a);
    switch (p->kind) {
    case SAT_RAM: case SAT_ROM:
        return be32(p->mem + (a & p->mask));
    case SAT_FB:   return be32(fb_mem(s, a));
    case SAT_CD:
        /* with address bit 19 set the CD block ignores the second half
         * of a 32-bit read: one read (one data word, say), seen twice
         * (Mednafen, tested on hardware) */
        if (a & 0x80000u) { uint32_t v = rd16(x, a); return (v << 16) | v; }
        return ((uint32_t)rd16(x, a) << 16) | rd16(x, a + 2);
    case SAT_W16: case SAT_ODD: case SAT_SMPC: case SAT_VDP2: case SAT_CRAM: case SAT_VDP1:
    case SAT_SND: case SAT_SCSP:
        /* a 16-bit (or 8-bit) device: high half first */
        return ((uint32_t)rd16(x, a) << 16) | rd16(x, a + 2);
    case SAT_SCU:  return scu_reg_read(s, a);
    case SAT_CART: return 0xFFFF0000u | cart_read(s, a + 2);
    case SAT_MINIT: case SAT_SINIT: return 0;
    default: unmapped(s, a, 0); return 0;
    }
}

static void signal_line(Saturn *s, const SatPage *p)
{
    /* MINIT pulses the slave's FRT input capture, SINIT the master's */
    sh2chip_input_capture(&s->d.chip[p->kind == SAT_MINIT ? 1 : 0]);
}

/* a write of n bytes at a: does it touch a word of recompiled code? */
static inline int code_hit(const SatPage *p, uint32_t a, uint32_t n)
{
    uint32_t w0 = (a & p->mask) >> 1, w1 = ((a + n - 1) & p->mask) >> 1;
    return (p->watch[w0 >> 3] >> (w0 & 7)) & 1 || (p->watch[w1 >> 3] >> (w1 & 7)) & 1;
}
#define CODE_WRITE(s, p, a, n) do { if ((p)->watch && code_hit((p), (a), (n))) (s)->code_gen++; } while (0)

static void wr8(void *x, uint32_t a, uint8_t v)
{
    Saturn *s = x;
    const SatPage *p = page_of(s, a);
    switch (p->kind) {
    case SAT_RAM:  CODE_WRITE(s, p, a, 1); p->mem[a & p->mask] = v; return;
    case SAT_ROM: case SAT_CART: return;
    case SAT_CRAM: {
        /* a byte goes into its half of the entry (the 240p Test Suite
         * writes all its colours this way, plans/20); mirrored as in wr16 */
        uint32_t o = a & 0xFFFu;
        p->mem[o] = v;
        if (o < 0x800u && !(s->st.vdp2_regs[0x00E] & 0x30u)) p->mem[o + 0x800u] = v;
        return;
    }
    case SAT_W16: case SAT_VDP2: case SAT_VDP1: case SAT_CD: s->st.bad_width_writes++; return;
    case SAT_FB:   *fb_mem(s, a) = v; vdp1_hi_wrote(&s->st, a, 1); return;
    case SAT_SND:  *snd_mem(s, a) = v; return;
    case SAT_SCSP: scsp_reg_write(s, a, (uint16_t)(v << 8 | v), (a & 1) ? 0x00FFu : 0xFF00u); return;
    case SAT_ODD:  if (a & 1) p->mem[(a & p->mask) >> 1] = v; return;
    case SAT_SMPC: smpc_write(&s->st.smpc, a, v, now(s)); events_changed(s); return;
    case SAT_SCU:
        scu_reg_write(s, a, (uint32_t)v << scu_shift(a, 1), 0xFFu << scu_shift(a, 1));
        return;
    case SAT_MINIT: case SAT_SINIT: signal_line(s, p); return;
    default: unmapped(s, a, 1); return;
    }
}

static void wr16(void *x, uint32_t a, uint16_t v)
{
    Saturn *s = x;
    const SatPage *p = page_of(s, a);
    switch (p->kind) {
    case SAT_RAM: CODE_WRITE(s, p, a, 2); put16(p->mem + (a & p->mask), v); return;
    case SAT_W16:
        put16(p->mem + (a & p->mask), v); return;
    case SAT_VDP2:
        vdp2_write(s->st.vdp2_regs, a & 0x1FEu, v); return;
    case SAT_VDP1: vdp1_reg_write(s, a, v); return;
    case SAT_FB:   put16(fb_mem(s, a), v); vdp1_hi_wrote(&s->st, a, 2); return;
    case SAT_SND:  put16(snd_mem(s, a & ~1u), v); return;
    case SAT_SCSP: scsp_reg_write(s, a, v, 0xFFFFu); return;
    case SAT_CD:   cd_bus_write(s, a, v); return;
    case SAT_CRAM: {
        /* colour RAM mode 0 (RAMCTL): a write to the first half is
         * written to the second half too */
        uint32_t o = a & 0xFFEu;
        put16(p->mem + o, v);
        if (o < 0x800u && !(s->st.vdp2_regs[0x00E] & 0x30u)) put16(p->mem + o + 0x800u, v);
        return;
    }
    case SAT_ROM: case SAT_CART: return;
    case SAT_ODD: case SAT_SMPC:
        wr8(x, a, (uint8_t)(v >> 8)); wr8(x, a + 1, (uint8_t)v); return;
    case SAT_SCU:
        scu_reg_write(s, a, (uint32_t)v << scu_shift(a, 2), 0xFFFFu << scu_shift(a, 2));
        return;
    case SAT_MINIT: case SAT_SINIT: signal_line(s, p); return;
    default: unmapped(s, a, 1); return;
    }
}

static void wr32(void *x, uint32_t a, uint32_t v)
{
    Saturn *s = x;
    const SatPage *p = page_of(s, a);
    switch (p->kind) {
    case SAT_RAM:  CODE_WRITE(s, p, a, 4); put32(p->mem + (a & p->mask), v); return;
    case SAT_FB:   put32(fb_mem(s, a), v); vdp1_hi_wrote(&s->st, a, 4); return;
    case SAT_ROM: case SAT_CART: return;
    case SAT_W16: case SAT_ODD: case SAT_SMPC: case SAT_VDP2: case SAT_CRAM: case SAT_VDP1:
    case SAT_SND: case SAT_SCSP: case SAT_CD:
        /* a 16-bit (or 8-bit) device: high half first */
        wr16(x, a, (uint16_t)(v >> 16)); wr16(x, a + 2, (uint16_t)v); return;
    case SAT_SCU:
        scu_reg_write(s, a, v, 0xFFFFFFFFu);
        return;
    case SAT_MINIT: case SAT_SINIT: signal_line(s, p); return;
    default: unmapped(s, a, 1); return;
    }
}

uint8_t saturn_peek8(const Saturn *s, uint32_t a)
{
    const SatPage *p = page_of(s, a);
    switch (p->kind) {
    case SAT_RAM: case SAT_ROM: case SAT_W16: case SAT_VDP2: case SAT_CRAM:
        return p->mem[a & p->mask];
    case SAT_ODD:  return (a & 1) ? p->mem[(a & p->mask) >> 1] : 0xFF;
    case SAT_SMPC: return smpc_read(&s->st.smpc, a);
    case SAT_SCU:  return (uint8_t)(scu_read((ScuState *)&s->st.scu, a & 0xFF, 0) >> scu_shift(a, 1));
    case SAT_VDP1: return (uint8_t)(vdp1_read(&s->st.vdp1, a & 0x1Eu, now(s)) >> ((a & 1) ? 0 : 8));
    case SAT_FB:   return *fb_mem(s, a);
    case SAT_SND:  return s->st.sound[a & SCSP_RAM_MASK];
    case SAT_SCSP: return (uint8_t)(scsp_read((ScspState *)&s->st.snd, a & 0xFFFu) >> ((a & 1) ? 0 : 8));
    case SAT_CART: return (uint8_t)(cart_read(s, a) >> ((a & 1) ? 0 : 8));
    default: return 0;
    }
}

/* plain memory keeps its value while nothing writes it (plans/14) */
static uint64_t stable(void *x, uint32_t a)
{
    const Saturn *s = x;
    uint32_t k = page_of(s, a)->kind;
    return k == SAT_RAM || k == SAT_ROM ? SH2_NEVER : 0;
}

/* Memory speed (plans/18, numbers and sources in plans/18-sources.md):
 * what one CPU access costs past the cache. Reads: the CPU waits. Writes
 * to work RAM, the BIOS, backup RAM, the CD block and the SCU: the CPU
 * waits; to high work RAM it goes on and the bus is busy 2 more. The
 * B-bus (sound, VDP1, VDP2) buffers writes: the CPU pays 2 and the next
 * B-bus access waits until the buffer is empty. The cartridge slot waits
 * as the program set it in ASR0/ASR1 (Mednafen). Not modelled: instruction fetches (they cost nothing yet), the
 * slave paying a little more than the master. */
#define BB SH2_WAIT_BBUS
static uint32_t wait(void *x, uint32_t a, uint32_t sz, int write)
{
    uint32_t l = sz == 4;                       /* a long is two accesses on 16-bit buses */
    a &= 0x07FFFFFFu;
    if (a < 0x00100000u) return 8u << l;        /* BIOS ROM */
    if (a < 0x00180000u) return 0;              /* SMPC */
    if (a < 0x00200000u) return 8u << l;        /* backup RAM */
    if (a < 0x00400000u) return 7u << l;        /* low work RAM */
    if (a < 0x02000000u) return 0;              /* MINIT/SINIT */
    if (a < 0x05000000u) {                      /* the cartridge slot: CS0, CS1 */
        uint32_t r = ((const Saturn *)x)->st.scu.asr0 >> (a < 0x04000000u ? 16 : 0);
        return (5u + ((r >> 4) & 15u) + ((r >> (write ? 14 : 13)) & 1u)) << l;
    }
    if (a < 0x05800000u) return 0;
    if (a < 0x05900000u) return write ? 8u << l : 16u;               /* CD block */
    if (a < 0x05A00000u) return 0;
    if (a < 0x05C00000u) return write ? SH2_WAIT(2, l ? 30 : 17) | BB : 48u | BB;   /* sound */
    if (a < 0x05D80000u) return write ? SH2_WAIT(2, 9 + l) | BB : 28u | BB;       /* VDP1 */
    if (a < 0x05E00000u) return 0;
    if (a < 0x05FC0000u) return write ? SH2_WAIT(2, 3 + l) | BB : 40u | BB;       /* VDP2 */
    if (a < 0x05FE0000u) return 0;
    if (a < 0x05FF0000u) return write ? 4u : 8u;                     /* SCU registers */
    if (a < 0x06000000u) return 0;
    return write ? SH2_WAIT(0, 2) : 7u;                               /* high work RAM */
}
#undef BB

/* instruction fetch: no side effects, nothing counted */
static uint16_t fetch16(void *x, uint32_t a)
{
    const Saturn *s = x;
    return (uint16_t)((saturn_peek8(s, a) << 8) | saturn_peek8(s, a + 1));
}

void saturn_watch_code(Saturn *s, uint32_t addr, uint32_t end)
{
    for (uint32_t a = addr & ~1u; a < end; a += 2u) {
        SatPage *p = &s->page[(a & SAT_ADDR_MASK) >> 16];
        uint8_t *w = p->mem == s->st.lwram ? s->watch_lw : p->mem == s->st.hwram ? s->watch_hw : NULL;
        if (!w) continue;
        uint32_t wd = (a & p->mask) >> 1;
        w[wd >> 3] |= (uint8_t)(1u << (wd & 7));
        if (p->watch == w) continue;
        /* every mirror of this memory sees the marks */
        for (uint32_t i = 0; i < SAT_PAGES; i++)
            if (s->page[i].mem == p->mem) s->page[i].watch = w;
    }
}

int saturn_load(Saturn *s, uint32_t addr, const uint8_t *data, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        const SatPage *p = page_of(s, addr + i);
        if (p->kind != SAT_RAM && p->kind != SAT_ROM && p->kind != SAT_SND) return -1;
        p->mem[(addr + i) & p->mask] = data[i];
    }
    return 0;
}

/* ---- setup ---- */

static void map(Saturn *s, uint32_t start, uint32_t end, uint32_t kind, uint8_t *mem, uint32_t mask)
{
    for (uint32_t a = start; a <= end; a += 0x10000u) {
        SatPage *p = &s->page[a >> 16];
        p->kind = kind;
        p->mem = mem;
        p->mask = mask;
    }
}

void saturn_set_blank(Saturn *s, uint32_t hperiod, uint32_t lines, uint32_t vbl_line)
{
    s->st.blank.hperiod = hperiod;
    s->st.blank.lines = lines ? lines : 1;
    s->st.blank.vbl_line = vbl_line;
    s->st.blank.line = 0;
    s->st.blank.next = hperiod ? s->d.chip[0].cpu.cycles + hperiod : SH2_NEVER;
    if (!hperiod) vdp2_reset(&s->st.vdp2, s->st.vdp2_regs, s->st.vdp2.pal, s->d.chip[0].cpu.cycles);
}

static void map_cart(Saturn *s)
{
    uint8_t *m = s->st.cart_ram;
    map(s, 0x02000000u, 0x04FFFFFFu, SAT_CART, NULL, 0);
    if (s->st.cart == 4) map(s, 0x02400000u, 0x027FFFFFu, SAT_RAM, m, 0x3FFFFFu);
    if (s->st.cart == 1) {
        map(s, 0x02400000u, 0x025FFFFFu, SAT_RAM, m, 0x7FFFFu);
        map(s, 0x02600000u, 0x027FFFFFu, SAT_RAM, m + 0x80000u, 0x7FFFFu);
    }
}

void saturn_set_cart(Saturn *s, unsigned mb)
{
    s->st.cart = mb;
    map_cart(s);
}

void saturn_set_pal(Saturn *s, int pal)
{
    vdp2_reset(&s->st.vdp2, s->st.vdp2_regs, pal, s->d.chip[0].cpu.cycles);
}

void saturn_init(Saturn *s, uint64_t quantum)
{
    memset(s, 0, sizeof *s);
    vdp1_hi_clear(&s->st);
    SaturnState *st = &s->st;
    map(s, 0x00000000u, 0x07FFFFFFu, SAT_NONE, NULL, 0);
    map(s, 0x00000000u, 0x000FFFFFu, SAT_ROM,   st->bios, 0x7FFFFu);
    map(s, 0x00100000u, 0x0017FFFFu, SAT_SMPC,  NULL, 0x7Fu);
    map(s, 0x00180000u, 0x001FFFFFu, SAT_ODD,   st->backup, 0xFFFFu);
    map(s, 0x00200000u, 0x003FFFFFu, SAT_RAM,   st->lwram, 0xFFFFFu);
    map(s, 0x01000000u, 0x017FFFFFu, SAT_MINIT, NULL, 0);
    map(s, 0x01800000u, 0x01FFFFFFu, SAT_SINIT, NULL, 0);
    map(s, 0x02000000u, 0x04FFFFFFu, SAT_CART,  NULL, 0);
    map(s, 0x05800000u, 0x058FFFFFu, SAT_CD,    NULL, 0xFFFFFu);
    map(s, 0x05A00000u, 0x05AFFFFFu, SAT_SND,   st->sound, 0x7FFFFu);
    map(s, 0x05B00000u, 0x05BFFFFFu, SAT_SCSP,  NULL, 0xFFFu);
    map(s, 0x05C00000u, 0x05C7FFFFu, SAT_RAM,   st->vdp1_vram, 0x7FFFFu);
    map(s, 0x05C80000u, 0x05CFFFFFu, SAT_FB,    NULL, 0x3FFFFu);
    map(s, 0x05D00000u, 0x05D7FFFFu, SAT_VDP1,  NULL, 0x1Fu);
    map(s, 0x05E00000u, 0x05EFFFFFu, SAT_RAM,   st->vdp2_vram, 0x7FFFFu);
    map(s, 0x05F00000u, 0x05F7FFFFu, SAT_CRAM,  st->vdp2_cram, 0xFFFu);
    map(s, 0x05F80000u, 0x05FBFFFFu, SAT_VDP2,  st->vdp2_regs, 0x1FFu);
    map(s, 0x05FE0000u, 0x05FEFFFFu, SAT_SCU,   NULL, 0xFFu);
    map(s, 0x06000000u, 0x07FFFFFFu, SAT_RAM,   st->hwram, 0xFFFFFu);

    s->bus.ctx = s;
    s->bus.rd8 = rd8; s->bus.rd16 = rd16; s->bus.rd32 = rd32;
    s->bus.wr8 = wr8; s->bus.wr16 = wr16; s->bus.wr32 = wr32;
    s->bus.fetch16 = fetch16;
    s->bus.stable = stable;
    s->bus.wait = wait;

    smpc_reset(&st->smpc);
    scu_reset(&st->scu);
    vdp1_reset(&st->vdp1);
    st->blank.lines = 1;
    st->blank.next = SH2_NEVER;
    vdp2_reset(&st->vdp2, st->vdp2_regs, 0, 0);
    scsp_reset(&st->snd);
    sound_start(&st->snd, 0, sound_master_hz(0, 0));
    cd_reset(&st->cd, 0);

    dual_init_ext(&s->d, &s->bus, 0, quantum);   /* the slave starts off */
    s->d.mctx = s;
    s->d.msync = hook_sync;
    s->d.mnext = hook_next;
    s->d.chip[0].irl_ack = hook_ack;
    s->d.chip[0].irl_ack_ctx = s;
}

void saturn_insert_disc(Saturn *s, const Disc *d)
{
    s->disc = d;
    s->st.cd.has_disc = d != NULL;
}

int saturn_run(Saturn *s, uint64_t cycle_limit)
{
    int pv = prof_to(PROF_SCHED);
    int r = dual_run(&s->d, cycle_limit);
    prof_to(pv);
    return r;
}
