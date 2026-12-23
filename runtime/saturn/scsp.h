/* The sound block: the SCSP (32 slots, envelopes, LFOs, the sound stack,
 * the effect DSP, the mixer, timers, interrupts, its DMA) and the
 * MC68EC000 sound CPU. See plans/09-scsp-68k.md.
 *
 * All state is plain data (no pointers) so machines can be compared with
 * memcmp. Sound RAM is not in here: every call that needs it is given it.
 *
 * Time: one stereo sample every 1/44100 s. The 68000 runs 256 clocks per
 * sample. Machine time is master SH-2 cycles; the length of a sample in
 * master cycles comes from the master clock rate, kept exact by carrying
 * the remainder (sound.c).
 */
#ifndef SCSP_H
#define SCSP_H

#include <stdint.h>
#include "../m68k/m68k.h"

#define SCSP_RATE       44100u
#define SCSP_CPU_CLOCKS 256u        /* 68000 clocks per sample */
#define SCSP_RAM_MASK   0x7FFFFu

/* interrupt bits of SCIPD / MCIPD (manual table 4.31) */
enum {
    SCSP_INT_EXT0 = 0, SCSP_INT_EXT1 = 1, SCSP_INT_EXT2 = 2, SCSP_INT_MIDI_IN = 3,
    SCSP_INT_DMA = 4, SCSP_INT_CPU = 5, SCSP_INT_TIMER_A = 6, SCSP_INT_TIMER_B = 7,
    SCSP_INT_TIMER_C = 8, SCSP_INT_MIDI_OUT = 9, SCSP_INT_SAMPLE = 10
};

enum { SCSP_EG_ATTACK, SCSP_EG_DECAY1, SCSP_EG_DECAY2, SCSP_EG_RELEASE, SCSP_EG_OFF };

typedef struct {
    int64_t  phase;       /* read position from SA, in 1/2^18 samples    */
    uint16_t eg;          /* envelope attenuation, 0 (loud) .. 0x3FF      */
    uint8_t  eg_state;    /* SCSP_EG_*                                    */
    uint8_t  backward;    /* playing towards LSA (reverse / alternate)    */
    uint8_t  looped;      /* the position has reached LSA                 */
    uint8_t  lfo_pos;     /* 0..255, one LFO period                       */
    uint16_t lfo_cnt;     /* samples spent on this LFO step               */
    int16_t  out;         /* last output (after EG, TL, ALFO)             */
    uint16_t pad;
} ScspSlot;

typedef struct {
    M68K     cpu;
    uint8_t  cpu_on;              /* released by SMPC SNDON              */
    uint8_t  dma_busy;            /* DEXE: ends at the next sample       */
    uint8_t  main_out;            /* (MCIPD & MCIEB) != 0, last seen      */
    uint8_t  pad0;
    uint16_t reg[0x418 / 2];      /* slot and common words as written:
                                     0x000-0x3FF slots, 0x400-0x417       */
    uint8_t  timer[3];            /* TIMA, TIMB, TIMC counts              */
    uint8_t  timer_ctl[3];        /* TxCTL                                */
    uint16_t timer_pre[3];        /* samples into the current count      */
    uint16_t scieb, scipd, mcieb, mcipd;
    uint8_t  scilv[3];
    uint8_t  pad1;
    uint16_t coef[64];            /* COEF words (bits 15-3)               */
    uint16_t madrs[32];
    uint16_t mpro[128 * 4];       /* DSP program                          */
    ScspSlot slot[32];
    int16_t  sous[64];            /* the sound stack ring                 */
    int16_t  pend_out[5];         /* last 5 slots of the last sample,     */
    uint8_t  pend_wr[5];          /*   not yet written to the stack       */
    uint8_t  pad2;
    /* DSP */
    int32_t  temp[128];           /* 24-bit                               */
    int32_t  mems[32];            /* 24-bit                               */
    int32_t  mixs[16];            /* 20-bit, summed by the slots          */
    int16_t  efreg[16];
    int16_t  exts[2];
    int32_t  acc;                 /* 26-bit                               */
    int32_t  yreg;                /* 24-bit                               */
    uint16_t frc;                 /* 13-bit                               */
    uint16_t adrs;                /* 12-bit                               */
    uint16_t mdec_ct;
    uint16_t mrd_val[2];          /* memory reads 1 and 2 steps ago       */
    uint8_t  mrd_valid[2];
    uint8_t  mrd_nofl[2];
    uint16_t mem_latch;           /* what an IWT stores                   */
    uint8_t  mem_latch_nofl;
    uint8_t  pad3;
    /* global counters */
    uint32_t eg_counter;          /* samples, for envelope step timing    */
    uint32_t lfsr;                /* noise                                */
    /* time (sound.c) */
    uint64_t samples;             /* samples made since power on          */
    uint64_t prev_time;           /* master time of the last boundary     */
    uint64_t next_time;           /* master time of the next boundary     */
    uint64_t rem;                 /* remainder of master clocks x 1       */
    int16_t  last_l, last_r;      /* the last output sample               */
    uint32_t pad4;
} ScspState;

/* ---- scsp.c: registers and one sample ---- */

/* Power on: registers 0, every slot silent, 68000 held in reset. */
void     scsp_reset(ScspState *s);

/* Register access (a = offset 0x000-0xFFF; words; mask = bytes written).
 * from_main: a main-CPU write, whose effect on the main interrupt output
 * is seen at once; returns 1 if it turned the output on (the caller
 * raises the SCU sound request). Writes by the 68000 or the SCSP DMA are
 * seen at the next sample boundary. */
uint16_t scsp_read(ScspState *s, uint32_t a);
int      scsp_write(ScspState *s, uint8_t *ram, uint32_t a, uint16_t v, uint16_t mask, int from_main);

/* Make one sample (slots, DSP, mixer, timers, interrupts) into out[0..1].
 * Returns 1 if the main interrupt output turned on. */
int      scsp_sample(ScspState *s, uint8_t *ram, int16_t out[2]);

/* The 68000's interrupt level from SCIPD, SCIEB and SCILV0-2. */
unsigned scsp_cpu_level(const ScspState *s);

/* ---- scsp_slot.c ---- */
void     scsp_key(ScspState *s);                 /* KYONEX written as 1 */
void     scsp_slots(ScspState *s, const uint8_t *ram, int32_t *left, int32_t *right);
int32_t  scsp_level(int32_t v, unsigned att);    /* v x 2^(-att/128)    */
/* add v to left/right with a send level (DISDL, EFSDL) and pan (scsp.c) */
void     scsp_send(int32_t v, unsigned sdl, unsigned pan, int32_t *left, int32_t *right);

/* ---- scsp_dsp.c ---- */
void     scsp_dsp(ScspState *s, uint8_t *ram);
int32_t  scsp_float_to_int(uint16_t f);          /* 16-bit float -> 24 */
uint16_t scsp_int_to_float(int32_t v);           /* 24-bit -> 16-bit   */

/* ---- sound.c: time, the 68000, the sync with the machine ---- */

/* Master clock rates (Hz) by video standard and dot clock. */
uint32_t sound_master_hz(int pal, int dot352);

/* Start counting samples at master time t (power on). */
void     sound_start(ScspState *s, uint64_t t, uint32_t hz);

/* Time of the next sample boundary. */
static inline uint64_t sound_next(const ScspState *s) { return s->next_time; }

/* Run the 68000 to the next boundary and make that sample. hz is the
 * master clock rate now (for the length of the following sample).
 * Returns 1 if the main interrupt output turned on. */
int      sound_boundary(ScspState *s, uint8_t *ram, uint32_t hz, int16_t out[2]);

/* Run the 68000 up to master time t (t before the next boundary): its
 * clock moves in proportion to the master's inside the sample. */
void     sound_catch_up(ScspState *s, uint8_t *ram, uint64_t t);

/* SMPC SNDON / SNDOFF. */
void     sound_cpu_on(ScspState *s, uint8_t *ram);
void     sound_cpu_off(ScspState *s);

/* The 68000's view of memory: RAM below 0x100000 (mirrored), the
 * registers above (mirrored every 0x1000); address bits 23-21 ignored. */
typedef struct { ScspState *s; uint8_t *ram; } SoundBus;
void     sound_bus(M68KBus *bus, SoundBus *ctx, ScspState *s, uint8_t *ram);

#endif
