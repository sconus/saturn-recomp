/* Sound time, the 68000's bus and the sync with the machine.
 * See scsp.h and plans/09-scsp-68k.md. */
#include "scsp.h"
#include "../util/prof.h"

uint32_t sound_master_hz(int pal, int dot352)
{
    if (pal) return dot352 ? 28437500u : 26687500u;
    return dot352 ? 28636360u : 26874100u;
}

/* master cycles of the sample that starts now, the remainder carried */
static uint64_t sample_len(ScspState *s, uint32_t hz)
{
    s->rem += hz;
    uint64_t n = s->rem / SCSP_RATE;
    s->rem %= SCSP_RATE;
    return n;
}

void sound_start(ScspState *s, uint64_t t, uint32_t hz)
{
    s->samples = 0;
    s->rem = 0;
    s->prev_time = t;
    s->next_time = t + sample_len(s, hz);
    s->cpu.cycles = 0;
}

/* ---- the 68000's bus ---- */

static uint8_t rd8(void *ctx, uint32_t a)
{
    SoundBus *b = ctx;
    a &= 0x1FFFFFu;
    if (a < 0x100000u) return b->ram[a & SCSP_RAM_MASK];
    uint16_t w = scsp_read(b->s, a & 0xFFFu);
    return (uint8_t)(a & 1u ? w : w >> 8);
}

static uint16_t rd16(void *ctx, uint32_t a)
{
    SoundBus *b = ctx;
    a &= 0x1FFFFEu;
    if (a < 0x100000u) {
        a &= SCSP_RAM_MASK;
        return (uint16_t)(b->ram[a] << 8 | b->ram[a + 1]);
    }
    return scsp_read(b->s, a & 0xFFFu);
}

static void wr8(void *ctx, uint32_t a, uint8_t v)
{
    SoundBus *b = ctx;
    a &= 0x1FFFFFu;
    if (a < 0x100000u) { b->ram[a & SCSP_RAM_MASK] = v; return; }
    scsp_write(b->s, b->ram, a & 0xFFFu, (uint16_t)(v << 8 | v), a & 1u ? 0x00FF : 0xFF00, 0);
}

static void wr16(void *ctx, uint32_t a, uint16_t v)
{
    SoundBus *b = ctx;
    a &= 0x1FFFFEu;
    if (a < 0x100000u) {
        a &= SCSP_RAM_MASK;
        b->ram[a] = (uint8_t)(v >> 8);
        b->ram[a + 1] = (uint8_t)v;
        return;
    }
    scsp_write(b->s, b->ram, a & 0xFFFu, v, 0xFFFF, 0);
}

void sound_bus(M68KBus *bus, SoundBus *ctx, ScspState *s, uint8_t *ram)
{
    ctx->s = s;
    ctx->ram = ram;
    bus->ctx = ctx;
    bus->rd8 = rd8;
    bus->rd16 = rd16;
    bus->wr8 = wr8;
    bus->wr16 = wr16;
    bus->reset_loop = 1;        /* plans/23: OutRun's driver restarts itself with RESET */
}

static void run_cpu(ScspState *s, uint8_t *ram, uint64_t until)
{
    M68KBus bus;
    SoundBus ctx;
    sound_bus(&bus, &ctx, s, ram);
    int pv = prof_to(PROF_M68K);
    m68k_run(&s->cpu, &bus, until);     /* held in reset: only the clock moves */
    prof_to(pv);
}

/* ---- time ---- */

void sound_catch_up(ScspState *s, uint8_t *ram, uint64_t t)
{
    if (t <= s->prev_time) return;
    uint64_t span = s->next_time - s->prev_time;
    uint64_t in = t >= s->next_time ? span : t - s->prev_time;
    uint64_t target = s->samples * SCSP_CPU_CLOCKS + SCSP_CPU_CLOCKS * in / span;
    if (s->cpu.cycles < target) run_cpu(s, ram, target);
}

int sound_boundary(ScspState *s, uint8_t *ram, uint32_t hz, int16_t out[2])
{
    run_cpu(s, ram, (s->samples + 1) * SCSP_CPU_CLOCKS);
    int edge = scsp_sample(s, ram, out);
    s->samples++;
    s->prev_time = s->next_time;
    s->next_time = s->prev_time + sample_len(s, hz);
    return edge;
}

void sound_cpu_on(ScspState *s, uint8_t *ram)
{
    M68KBus bus;
    SoundBus ctx;
    sound_bus(&bus, &ctx, s, ram);
    s->cpu_on = 1;
    m68k_reset(&s->cpu, &bus);
}

void sound_cpu_off(ScspState *s)
{
    s->cpu_on = 0;
    m68k_hold(&s->cpu);
}
