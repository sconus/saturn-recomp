/* The Saturn machine: two SH-2 chips on the Saturn address map, the SMPC,
 * minimal SCU interrupt routing and a stand-in for the blanking signals.
 * See plans/04-memory-map-smpc.md for the map and the access rules.
 *
 * Addresses are taken modulo 0x08000000 (27 address lines). A table of
 * 64 KB pages points each page at a region and its mirror mask; plain
 * memories (work RAM, VRAM, sound RAM, ...) are accessed directly.
 */
#ifndef SATURN_H
#define SATURN_H

#include <stdint.h>
#include "../sh2/dualsh2.h"
#include "smpc.h"
#include "scu.h"
#include "vdp2.h"
#include "vdp1.h"
#include "scsp.h"
#include "cdblock.h"

#define SAT_ADDR_MASK 0x07FFFFFFu
#define SAT_PAGES     0x800u          /* 64 KB pages */

/* blanking stand-in of step 4, kept as a test option: when hperiod is
 * not 0 it replaces the VDP2 timing as the source of the blanking
 * interrupts */
typedef struct {
    uint32_t hperiod;             /* cycles per line, 0 = off */
    uint32_t lines, vbl_line, line;
    uint64_t next;
} SatBlank;

/* All machine state outside the CPUs. Plain data, no pointers, so two
 * machines can be compared with memcmp (the test harness does). */
typedef struct SaturnState {
    uint8_t  bios[0x80000];       /* 512 KB, filled by the host (HLE) */
    uint8_t  lwram[0x100000];     /* low work RAM                     */
    uint8_t  hwram[0x100000];     /* high work RAM                    */
    uint8_t  backup[0x8000];      /* backup RAM (odd bytes)           */
    uint8_t  sound[0x80000];      /* sound RAM                        */
    uint8_t  vdp1_vram[0x80000];
    uint8_t  vdp1_fb[2][0x40000]; /* see vdp1.h: one drawn, one shown */
    uint8_t  vdp2_vram[0x80000];
    uint8_t  vdp2_cram[0x1000];
    uint8_t  vdp2_regs[0x200];    /* see vdp2.h */
    ScspState snd;                /* SCSP and the 68000 (scsp.h)      */
    CdState  cd;                  /* the CD block (cdblock.h)         */
    SmpcState smpc;
    ScuState  scu;
    SatBlank  blank;
    Vdp2Timing vdp2;
    Vdp1State vdp1;
    uint32_t unmapped_reads, unmapped_writes, bad_width_writes;
    uint32_t first_unmapped;
    uint32_t cart;                /* RAM cartridge: 0 none, 1 or 4 MB (saturn_set_cart) */
    uint32_t cart_unused;
    uint8_t  cart_ram[0x400000];
} SaturnState;

enum {
    SAT_NONE, SAT_RAM, SAT_ROM, SAT_ODD, SAT_SMPC, SAT_MINIT, SAT_SINIT,
    SAT_CART, SAT_W16, SAT_SCU, SAT_VDP2, SAT_CRAM, SAT_VDP1, SAT_FB,
    SAT_SND, SAT_SCSP, SAT_CD
};

typedef struct {
    uint8_t *mem;
    uint32_t mask;
    uint32_t kind;
    uint8_t *watch;               /* 1 bit per 16-bit word of mem: holds recompiled code */
} SatPage;

typedef struct Saturn {
    DualSH2     d;                /* master and slave chips, scheduler */
    SaturnState st;
    SatPage     page[SAT_PAGES];
    SH2Bus      bus;
    /* Code write counter (plans/05-loader-hle-bios.md): bumped by every
     * bus write to a 16-bit word of work RAM marked as holding recompiled
     * code (step 14: by the word, no longer by the 4 KB page, so data
     * next to code does not make all code be checked again). Outside the
     * compared state: it only decides when recompiled code is re-checked,
     * never what a program computes. */
    uint32_t    code_gen;
    uint8_t     watch_lw[0x10000], watch_hw[0x10000];   /* bit maps, 1 MB each */
    /* The last finished picture, drawn at V-blank IN (st.vdp2.frames
     * counts them). Derived from the state, so outside it. */
    Vdp2Frame   frame;
    /* The time device accesses happen at while the machine itself (an
     * SCU DMA or the DSP started by an event) uses the bus; otherwise
     * the time of the CPU doing the access. */
    uint64_t    dev_time;
    int         dev_time_on;
    /* Sound output: called with every stereo sample as it is made (may
     * be NULL). Outside the compared state. */
    void      (*audio)(void *ctx, int16_t left, int16_t right);
    void       *audio_ctx;
    /* The disc in the drive (NULL: none). A host device outside the
     * compared state; it must stay open while the machine runs. */
    const Disc *disc;
} Saturn;

/* Power on: everything cleared, slave off, SCU interrupts masked. */
void saturn_init(Saturn *s, uint64_t quantum);

/* Copy bytes into memory, bypassing access rules (program loading).
 * Returns 0, or -1 if an address is not plain memory. */
int  saturn_load(Saturn *s, uint32_t addr, const uint8_t *data, uint32_t n);

/* Mark [addr, end) as holding recompiled code: writes there bump
 * code_gen. Only work RAM can be marked; other addresses are ignored. */
void saturn_watch_code(Saturn *s, uint32_t addr, uint32_t end);

/* Read a byte without side effects or counting (test checks). */
uint8_t saturn_peek8(const Saturn *s, uint32_t addr);

/* Blanking stand-in (test option): an H-blank IN every hperiod cycles,
 * V-blank IN on entering line vbl_line, V-blank OUT on entering line 0.
 * While it is on, the VDP2 timing raises no interrupts. 0 = off (back to
 * the VDP2 timing, restarted at the master's time). */
void saturn_set_blank(Saturn *s, uint32_t hperiod, uint32_t lines, uint32_t vbl_line);

/* Bring the machine up to master time t (used by the scheduler and unit
 * tests) and the time of the next machine event (see dualsh2.h). */
void     saturn_sync(Saturn *s, uint64_t t);
uint64_t saturn_next_event(const Saturn *s, unsigned min_level);

/* Run until both CPUs are finished or the master reaches cycle_limit. */
int  saturn_run(Saturn *s, uint64_t cycle_limit);

/* Plug in a RAM cartridge of 1 or 4 MB, or none (0), before the start
 * (plans/23). 1 MB: two halves at 0x02400000 and 0x02600000; 4 MB: all
 * from 0x02400000; its number (0x5A, 0x5C) at 0x04FFFFFF. */
void saturn_set_cart(Saturn *s, unsigned mb);

/* PAL timing (313 lines) instead of NTSC; restarts the VDP2 timing. */
void saturn_set_pal(Saturn *s, int pal);

/* Put a disc in the drive (NULL: take it out) at power on: the CD block
 * finds it when it reads the TOC. hle_boot does this itself. */
void saturn_insert_disc(Saturn *s, const Disc *d);

/* Raise an SCU interrupt source (for devices of later steps). */
void saturn_raise(Saturn *s, unsigned scu_bit);

/* ---- SCU DMA and DSP (scu_dma.c, scu_dsp.c; plans/08-scu.md) ---- */
enum { SCU_BUS_NONE, SCU_BUS_A, SCU_BUS_B, SCU_BUS_C };
int  scu_bus_of(uint32_t addr);       /* which bus an address is on */
int  scu_is_vdp2(uint32_t addr);

#define SCU_DMA_START_CYCLES 8u       /* see "Rules decided here" */
#define SCU_DMA_LONG_CYCLES  4u
#define SCU_DMA_SOUND_WORD_CYCLES 13u   /* plans/18: each 16-bit word written to sound RAM or the SCSP (Mednafen) */
#define SCU_DMA_TABLE_CYCLES 12u
#define SCU_DSP_STEP_CYCLES  2u
#define SCU_DSP_SLICE        64u      /* instructions run in one go (plans/20) */

/* Start DMA level l at time t (registers as they are now). */
void scu_dma_start(Saturn *s, unsigned l, uint64_t t);
/* Start (or go on with) the DSP program at time t; one ES step. */
void scu_dsp_start(Saturn *s, uint64_t t);
void scu_dsp_step(Saturn *s, uint64_t t);
/* Run the DSP up to time t: every instruction that ends by then. */
void scu_dsp_sync(Saturn *s, uint64_t t);

#endif
