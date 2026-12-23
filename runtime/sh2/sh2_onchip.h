/* One SH-2 chip: the CPU core plus its on-chip modules (interrupt
 * controller, FRT, WDT, DIVU, DMAC, bus state controller) and its cache.
 * See plans/03-two-cpus-onchip.md.
 *
 * The chip sits between the CPU and an external bus. It decodes the
 * SH7604 address areas (selected by address bits 31-29):
 *   0x0.......  cache area (through the cache when CCR.CE is set)
 *   0x2.......  cache-through area
 *   0x4.......  associative purge (a write invalidates the matching line)
 *   0x6.......  cache address array
 *   0xC.......  cache data array (4 KB, "cache as RAM" in two-way mode)
 *   0xFFFFFE00-0xFFFFFFFF  on-chip registers
 * Everything else goes to the external bus with address bits 31-29
 * cleared.
 *
 * Peripheral time is the CPU's cycle counter. Counters are brought up to
 * date analytically (sh2chip_sync), so the state at a given time does not
 * depend on how often it was brought up to date.
 */
#ifndef SH2_ONCHIP_H
#define SH2_ONCHIP_H

#include <stdint.h>
#include "sh2.h"

#define SH2_NEVER UINT64_MAX

/* All module state. Plain data, no pointers, so two chips can be
 * compared with memcmp (the harness does). */
typedef struct {
    /* interrupt controller */
    uint16_t ipra, iprb, vcra, vcrb, vcrc, vcrd, vcrwdt, icr;
    uint8_t  irl, irl_vector;        /* external IRL input (step 4/8) */

    /* free-running timer */
    uint8_t  tier, ftcsr, tcr, tocr, temp;
    uint16_t frc, ocra, ocrb, ficr;
    uint64_t frt_time;               /* FRT is up to date at this cycle */

    /* watchdog timer */
    uint8_t  wtcsr, wtcnt, rstcsr;
    uint64_t wdt_time;

    /* division unit */
    uint32_t dvsr, dvdnth, dvdntl, dvcr, vcrdiv;
    uint64_t div_end;                /* busy dividing until this cycle (plans/18) */

    /* the CPU's external bus (plans/18): busy until these cycles */
    uint64_t bus_free, bbus_free;

    /* division unit (plans/20): DVDNT, and the copies at offsets 0x18 and
     * 0x1C that the end of a division writes too */
    uint32_t dvdnt, dvdnth_copy, dvdntl_copy;
    /* flags set since the program last read their register: writing 0
     * clears a flag only once it has been read as 1 (SH7604 manual) */
    uint8_t  ftcsr_new, wtcsr_new, te_new;   /* te_new: bit i = DMA channel i */
    uint8_t  irl_max;                /* the highest IRL level still to come while this CPU sleeps (the slave's, plans/20) */

    /* DMA controller */
    struct {
        uint32_t sar, dar, tcr, chcr, vcr;
        uint32_t active;
        uint64_t start, end;
    } dma[2];
    uint32_t dmaor;

    /* bus state controller */
    uint32_t bcr1, bcr2, wcr, mcr, rtcsr, rtcnt, rtcor;

    /* cache */
    uint8_t  ccr;
    uint8_t  lru[64];
    uint32_t tag[64][4];             /* address bits 28-10 */
    uint8_t  valid[64][4];
    uint8_t  data[4096];             /* way * 1024 + entry * 16 + byte */

    /* registers with no behaviour (SCI, UBC, standby, ...) */
    uint8_t  plain[0x200];
} SH2OnChip;

typedef struct SH2Chip {
    SH2        cpu;            /* first member */
    SH2Bus     bus;            /* what the CPU sees; ctx = this chip */
    const SH2Bus *ext;         /* external bus */
    int        is_slave;       /* shown in BCR1 bit 15 */
    uint64_t   sched_limit;    /* the scheduler's part of cpu.yield_at */
    /* Bumped whenever what the CPU may see through its cache changes
     * without a memory write: a purge, a CCR write, an address array
     * write (recompiled code is checked again then, plans/14). */
    uint32_t   cache_gen;
    /* Called when the CPU accepts an interrupt from the IRL lines (the
     * SCU uses it to stop driving that interrupt). Set after reset. */
    void     (*irl_ack)(void *ctx, struct SH2Chip *ch);
    void      *irl_ack_ctx;
    SH2OnChip  st;
} SH2Chip;

void sh2chip_reset(SH2Chip *ch, const SH2Bus *ext, int is_slave);

/* Bring all modules up to cycle t (never backwards) and recompute the
 * pending interrupt. */
void sh2chip_sync(SH2Chip *ch, uint64_t t);

/* The next cycle at which a module needs attention: an interrupt source
 * with priority >= min_level that will raise its flag, or the end of a
 * DMA transfer (always counted: it writes memory). SH2_NEVER if none. */
uint64_t sh2chip_next_event(const SH2Chip *ch, unsigned min_level);

/* cpu.yield_at = min(sched_limit, next event) */
void sh2chip_update_yield(SH2Chip *ch);

/* A pulse on the FRT input-capture pin (the other CPU wrote MINIT/SINIT). */
void sh2chip_input_capture(SH2Chip *ch);

/* The NMI pin goes low (the SMPC's NMIREQ and clock change): taken at the
 * next event point, above any SR mask. */
void sh2chip_nmi(SH2Chip *ch);

/* External interrupt request lines (IRL level 0-15 and its vector). */
void sh2chip_set_irl(SH2Chip *ch, unsigned level, unsigned vector);

#endif
