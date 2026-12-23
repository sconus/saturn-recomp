/* SMPC, the Saturn's system manager. See plans/04-memory-map-smpc.md.
 *
 * Registers (offset within the 128-byte window at 0x00100000, odd bytes):
 *   0x01-0x0D IREG0-6 (write)   0x1F COMREG (write)
 *   0x21-0x5F OREG0-31 (read)   0x61 SR    0x63 SF
 *   0x75 PDR1  0x77 PDR2  0x79 DDR1  0x7B DDR2  0x7D IOSEL  0x7F EXLE
 *
 * The SMPC is plain data driven by the machine: smpc_write starts a
 * command, smpc_next gives the time it finishes, smpc_complete finishes it
 * and returns what the machine has to do (slave on/off, interrupt).
 * Times are master CPU cycles.
 *
 * Command times, the INTBACK result layout and the SR bits follow our
 * reading of public SMPC documentation (to check against a free reference).
 */
#ifndef SMPC_H
#define SMPC_H

#include <stdint.h>

#define SMPC_NEVER UINT64_MAX

/* commands */
#define SMPC_MSHON    0x00
#define SMPC_SSHON    0x02
#define SMPC_SSHOFF   0x03
#define SMPC_SNDON    0x06
#define SMPC_SNDOFF   0x07
#define SMPC_CDON     0x08
#define SMPC_CDOFF    0x09
#define SMPC_SYSRES   0x0D
#define SMPC_CKCHG352 0x0E
#define SMPC_CKCHG320 0x0F
#define SMPC_INTBACK  0x10
#define SMPC_SETTIME  0x16
#define SMPC_SETSMEM  0x17
#define SMPC_NMIREQ   0x18
#define SMPC_RESENAB  0x19
#define SMPC_RESDISA  0x1A

/* How long commands take (plans/18-sources.md: Mednafen's numbers), in
 * SMPC clocks at 4 MHz, turned into CPU cycles at the CPU clock of the
 * current mode (320/640 dots: 26,874,126 Hz; 352/704: 28,636,364 Hz).
 * Not modelled yet: CKCHG waiting for V-blank edges. */
#define SMPC_CLK_CMD      92u          /* any command */
#define SMPC_CLK_STATUS   1044u        /* INTBACK: the status part */
#define SMPC_CLK_PADS     (380u + 2u * 804u)   /* INTBACK: two pad ports */
#define SMPC_CLK_STOP     87u          /* INTBACK stopped by V-blank (plans/20) */
#define SMPC_CLK_MARGIN   5000u        /* time optimization: the pads are read this
                                          long before V-blank IN (plans/23) */
#define SMPC_CLK_SETTIME  472u
#define SMPC_CLK_SETSMEM  326u
#define SMPC_HZ_320       26874126u
#define SMPC_HZ_352       28636364u
#define SMPC_CLOCKS_TO_CYCLES(n, hz) ((uint32_t)(((uint64_t)(n) * (hz) + 2000000u) / 4000000u))
/* in the 320 mode (unit tests) */
#define SMPC_CMD_CYCLES SMPC_CLOCKS_TO_CYCLES(SMPC_CLK_CMD, SMPC_HZ_320)
#define SMPC_STATUS_CYCLES SMPC_CLOCKS_TO_CYCLES(SMPC_CLK_STATUS, SMPC_HZ_320)
#define SMPC_PERIPH_CYCLES SMPC_CLOCKS_TO_CYCLES(SMPC_CLK_PADS, SMPC_HZ_320)

/* CPU clock used by the real-time clock */
#define SMPC_CPU_HZ 28636364u

/* standard pad buttons for smpc_set_pad (1 = pressed) */
#define PAD_RIGHT 0x8000u
#define PAD_LEFT  0x4000u
#define PAD_DOWN  0x2000u
#define PAD_UP    0x1000u
#define PAD_START 0x0800u
#define PAD_A     0x0400u
#define PAD_C     0x0200u
#define PAD_B     0x0100u
#define PAD_R     0x0080u
#define PAD_X     0x0040u
#define PAD_Y     0x0020u
#define PAD_Z     0x0010u
#define PAD_L     0x0008u
#define PAD_ALL   0xFFF8u

/* what smpc_complete asks the machine to do */
#define SMPC_ACT_SLAVE_ON  1u   /* reset the slave and start it */
#define SMPC_ACT_SLAVE_OFF 2u
#define SMPC_ACT_IRQ       4u   /* raise the SCU system manager interrupt */
#define SMPC_ACT_SOUND_ON  8u   /* reset the sound CPU and start it */
#define SMPC_ACT_SOUND_OFF 16u  /* hold the sound CPU in reset */
#define SMPC_ACT_NMI       32u  /* an NMI to the master SH-2 */
#define SMPC_ACT_CLOCK     64u  /* clock change: VDP1, VDP2, SCU and SCSP reset */

/* area codes */
#define SMPC_AREA_JAPAN 0x1
#define SMPC_AREA_NA    0x4
#define SMPC_AREA_EU    0xC

typedef struct {
    uint8_t  ireg[7], comreg, oreg[32], sr, sf;
    uint8_t  pdr[2], ddr[2], iosel, exle;

    uint8_t  busy;            /* a command is running                  */
    uint8_t  cmd;             /* which one                             */
    uint8_t  phase;           /* INTBACK: 1 status next, 2 pads next, 3 stopping */
    uint8_t  waiting;         /* INTBACK: waiting for continue/break   */
    uint8_t  queued;          /* COMREG was written while busy: the next command */
    uint8_t  vblank_in;       /* V-blank began during INTBACK's status part */
    uint8_t  vblank;          /* in V-blank now: the pads wait for its end */
    uint8_t  opt;             /* time optimization: 1 the pads were read in this
                                 frame, 2 the next read waits until opt_at */
    uint64_t done_at;         /* SMPC_NEVER if not busy                */

    /* state reported by INTBACK */
    uint8_t  slave_on, sound_on, cd_on, dotsel, resd, ste;
    uint8_t  sysres_req, nmi_req;
    uint8_t  area, cart;
    uint8_t  smem[4];
    uint8_t  pad_on[2];
    uint16_t pad[2];          /* pressed buttons */

    /* real-time clock: rtc_secs seconds since 1900-01-01 at rtc_cycle */
    int64_t  rtc_secs;
    uint64_t rtc_cycle;

    uint32_t opt_at;          /* low 32 bits of a time, see opt */
} SmpcState;

void     smpc_reset(SmpcState *s);

/* the port's data lines in direct mode (PDR as read with IOSEL set) */
uint8_t  smpc_pad_bus(const SmpcState *s, int port);
/* Register access; t is the writer's time. */
uint8_t  smpc_read(const SmpcState *s, uint32_t off);
void     smpc_write(SmpcState *s, uint32_t off, uint8_t v, uint64_t t);

/* Next completion time, SMPC_NEVER if none. */
uint64_t smpc_next(const SmpcState *s);

/* Finish the running command step at time t; returns SMPC_ACT_* bits. */
unsigned smpc_complete(SmpcState *s, uint64_t t);

/* V-blank begins at time t: an INTBACK that waits for continue, or still
 * reads the pads, ends without the rest of its data. frame is the length
 * of a frame in cycles (0: not known). */
void     smpc_vblank_in(SmpcState *s, uint64_t t, uint32_t frame);
/* V-blank ends at time t: pads asked for during it are read now, or later
 * in the frame with the time optimization (IREG1 bit 1 clear). */
void     smpc_vblank_out(SmpcState *s, uint64_t t);

/* host side */
void     smpc_set_pad(SmpcState *s, int port, int connected, uint16_t pressed);
void     smpc_set_clock(SmpcState *s, int year, int month, int day, int hour, int min, int sec, uint64_t t);

/* the clock at time t, as numbers */
void     smpc_clock(const SmpcState *s, uint64_t t, int *year, int *month, int *day,
                    int *wday, int *hour, int *min, int *sec);

#endif
