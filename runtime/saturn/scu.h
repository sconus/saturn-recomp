/* SCU: interrupt controller, DMA registers, timers 0/1, A-bus interface
 * registers and the DSP state. See plans/08-scu.md (and step 4's
 * plans/04-memory-map-smpc.md for the interrupt routing).
 *
 * Interrupt sources (IST/IMS bit, level, vector):
 *   0 V-blank IN 15 0x40     5 DSP end      10 0x45    10 level-1 DMA end 6 0x4A
 *   1 V-blank OUT 14 0x41    6 sound request 9 0x46    11 level-0 DMA end 5 0x4B
 *   2 H-blank IN 13 0x42     7 SMPC          8 0x47    12 DMA illegal     3 0x4C
 *   3 timer 0    12 0x43     8 pad           8 0x48    13 sprite end      2 0x4D
 *   4 timer 1    11 0x44     9 level-2 DMA   6 0x49
 *   16-31 A-bus: levels 7,7,7,7,4,4,4,4 then 1 (x8), vectors 0x50-0x5F;
 *         all sixteen masked by IMS bit 15, and by AIACK = 0.
 * The highest-level pending unmasked source drives the master CPU's IRL
 * lines (the lower bit wins a tie). When the master accepts it, that
 * source stops driving the line (scu_ack) until it is raised again; its
 * IST bit stays set until the program writes a 0 to it. Accepting an
 * A-bus interrupt clears AIACK.
 *
 * This file is plain state and rules; the parts that touch memory (DMA
 * transfers, the DSP's DMA) are in scu_dma.c and scu_dsp.c, which work
 * through the Saturn bus.
 */
#ifndef SCU_H
#define SCU_H

#include <stdint.h>

#define SCU_VBLANK_IN   0
#define SCU_VBLANK_OUT  1
#define SCU_HBLANK_IN   2
#define SCU_TIMER0      3
#define SCU_TIMER1      4
#define SCU_DSP_END     5
#define SCU_SOUND_REQ   6
#define SCU_SMPC        7
#define SCU_PAD         8
#define SCU_DMA2_END    9
#define SCU_DMA1_END    10
#define SCU_DMA0_END    11
#define SCU_DMA_ILLEGAL 12
#define SCU_SPRITE_END  13
#define SCU_CD          16      /* A-bus source 0: the CD block */

#define SCU_IMS_RESET   0xBFFFu
#define SCU_VERSION     4u
#define SCU_NEVER       UINT64_MAX

/* DMA start factors (DxMD bits 2-0) */
enum { SCU_F_VBIN, SCU_F_VBOUT, SCU_F_HBIN, SCU_F_TIMER0, SCU_F_TIMER1,
       SCU_F_SOUND, SCU_F_SPRITE, SCU_F_GO };

/* register offsets */
#define SCU_R_DSTA  0x7C
#define SCU_R_PPAF  0x80
#define SCU_R_PPD   0x84
#define SCU_R_PDA   0x88
#define SCU_R_PDD   0x8C
#define SCU_R_T0C   0x90
#define SCU_R_T1S   0x94
#define SCU_R_T1MD  0x98
#define SCU_R_IMS   0xA0
#define SCU_R_IST   0xA4
#define SCU_R_AIACK 0xA8
#define SCU_R_ASR0  0xB0
#define SCU_R_ASR1  0xB4
#define SCU_R_AREF  0xB8
#define SCU_R_RSEL  0xC4
#define SCU_R_VER   0xC8

typedef struct {
    uint32_t r, w, c, ad, en, md;  /* DxR DxW DxC DxAD DxEN DxMD (masked) */
    uint64_t end;                  /* end of the running transfer, or SCU_NEVER */
} ScuDmaLevel;

typedef struct {
    uint32_t prog[256];
    uint32_t data[4][64];
    uint32_t rx, ry, ra0, wa0;
    uint64_t p, a;                 /* PH:PL and ACH:ACL, 48 bits */
    uint16_t lop;                  /* 12 bits */
    uint8_t  ct[4];                /* 6 bits each */
    uint8_t  top, pc, pda;
    uint8_t  s, z, c, v, e;        /* flags */
    uint8_t  ex;                   /* program running (EX) */
    uint8_t  looped;               /* the fetched instruction repeats (LPS) */
    uint8_t  paused;               /* EP: held until PR */
    uint8_t  unused;
    uint64_t steps;                /* instructions run since power on */
    uint64_t t0_until;             /* T0 is 1 while steps < t0_until */
    uint64_t end;                  /* when to look at the running program next (its END, if near), or SCU_NEVER */
    /* since plans/20 */
    uint64_t run_t;                /* the program has run up to this time */
    uint32_t next;                 /* the instruction fetched ahead */
    uint32_t pdma_n;               /* words of a DMA to program RAM not stored yet */
    uint32_t pdma[256];
} ScuDsp;

typedef struct {
    uint32_t ims;            /* 1 = masked                            */
    uint32_t ist;            /* pending status                        */
    uint32_t acked;          /* accepted, not driving the line        */
    uint32_t aiack;          /* bit 0: A-bus interrupts accepted      */
    ScuDmaLevel dma[3];
    uint32_t t0c, t1s, t1md;
    uint32_t t0count;        /* timer 0: lines since V-blank OUT      */
    uint64_t t1_at;          /* timer 1 reaches 0, or SCU_NEVER       */
    uint32_t asr0, asr1, aref, rsel;
    ScuDsp   dsp;
    uint32_t regs[64];       /* registers the manual calls unused     */
} ScuState;

void scu_reset(ScuState *s);

/* level and source level/vector tables */
unsigned scu_source_level(unsigned bit);
unsigned scu_source_vector(unsigned bit);

void scu_raise(ScuState *s, unsigned bit);

/* The source driving the IRL lines: its bit, or -1 (level 0) if none. */
int  scu_output(const ScuState *s, unsigned *level, unsigned *vector);

/* The master accepted the interrupt on the IRL lines. */
void scu_ack(ScuState *s);

/* Register access by register offset (0x00-0xFC, 32-bit). A write only
 * changes the bits in mask (byte and word writes). scu_read with side = 0
 * changes nothing (test checks, instruction fetch); with side = 1 it is
 * a CPU read (reading PPAF clears V and E, PDD moves its address on). */
uint32_t scu_read(ScuState *s, uint32_t off, int side);

/* scu_write returns what the caller has to do next */
/* in ScuDmaLevel.en, not seen by programs: a start came while the level
 * was running; it starts again when that transfer ends (plans/23) */
#define SCU_EN_QUEUED      0x80000000u
#define SCU_EV_DMA(l)      (16u << (l))  /* scu_event: level l starts again */
#define SCU_ACT_DMA(l)     (1u << (l))   /* GO written for level l */
#define SCU_ACT_DSP_START  8u
#define SCU_ACT_DSP_STEP   16u
unsigned scu_write(ScuState *s, uint32_t off, uint32_t v, uint32_t mask);

/* Is a source with this bit unmasked? */
int  scu_unmasked(const ScuState *s, unsigned bit);

/* ---- timers (plans/08-scu.md) ---- */
#define SCU_T1_CYCLES 4u        /* CPU cycles per timer 1 count (7 MHz) */
/* V-blank OUT and H-blank IN at time t; each returns 1 if timer 0 matched
 * (the caller raises it and starts DMA levels waiting for it). */
int  scu_timer_vblank_out(ScuState *s);
int  scu_timer_hblank_in(ScuState *s, uint64_t t);

/* ---- machine events: timer 1, DMA ends, DSP end ---- */
uint64_t scu_next(const ScuState *s);
/* Handle the event at scu_next (raising its interrupt). Returns
 * SCU_EV_TIMER1 if it was timer 1 reaching 0. */
#define SCU_EV_TIMER1 1u
#define SCU_EV_DSP    2u          /* look at the DSP (scu_dsp_sync) */
unsigned scu_event(ScuState *s);

/* Could anything the SCU does raise an interrupt of level >= min_level
 * (scu_next_relevant), or does the SCU need the blanking or VDP1 events
 * to get there (timers, DMA started by them)? */
uint64_t scu_next_relevant(const ScuState *s, unsigned min_level);
int      scu_needs_blank(const ScuState *s, unsigned min_level);
int      scu_needs_sprite_end(const ScuState *s, unsigned min_level);
/* a DMA level waits for the sound request and its end matters */
int      scu_needs_sound(const ScuState *s, unsigned min_level);

/* DMA level l is waiting for factor f (enabled, idle, that factor)? */
int  scu_dma_waits(const ScuState *s, unsigned l, unsigned f);

#endif
