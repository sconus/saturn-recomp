/* The free BIOS replacement (HLE BIOS), written in C. No Sega code.
 * See plans/05-loader-hle-bios.md.
 *
 * BIOS routines are "trap points": addresses in the BIOS area. A CPU
 * reaches one only by a taken jump (JSR to a service pointer, an
 * interrupt or exception vector, an RTS into the SCU interrupt routine),
 * so it is always an event point; the C routine then does the work and
 * leaves like an RTS or RTE would. All BIOS state lives in work RAM, as on
 * the real machine, so the harness compares it with everything else.
 *
 * Work RAM used by the BIOS (high work RAM):
 *   0x06000000  master vector table (VBR), 128 vectors
 *   0x06000250  master vector 0x94: where SSHON starts the slave
 *   0x06000300  service call pointers and variables (table in the plan)
 *   0x06000400  slave vector table
 *   0x0600088C  RTS, NOP: the function of an interrupt nobody set
 *   0x06000A00  SCU interrupt functions (SYS_SETUINT), vectors 0x40-0x5F:
 *               0x06000900 + 4 * vector, as in the real one (plans/23)
 *   0x06000A80  SCU interrupt priority table (SYS_CHGUIPR), 32 entries
 *   0x06000B00  256 semaphore bytes (SYS_TASSEM / SYS_CLRSEM)
 *   0x06000C00  copy of the disc's header (a disc that starts another
 *               program reads and writes it here)
 *   0x06000E00  HLE variables (below)
 *   0x06000E40  backup library table until BUP_Init (hle_bup.c, plans/14)
 *   0x06000E80  room IP.BIN's start-up code copies a routine to
 *   0x06001000- stacks; 0x06002000 IP.BIN; the program after that
 */
#ifndef HLE_BIOS_H
#define HLE_BIOS_H

#include <stdint.h>
#include "../saturn/saturn.h"
#include "../disc/disc.h"
#include "../disc/ip.h"

#define HLE_TRAP_BASE   0x00000200u
#define HLE_TRAP(id)    (HLE_TRAP_BASE + 4u * (uint32_t)(id))

enum {
    HT_SLAVE_RESET, HT_SLAVE_IDLE, HT_RTE, HT_HALT,
    HT_SETUINT, HT_GETUINT, HT_SETSINT, HT_GETSINT, HT_CHGSYSCK,
    HT_TASSEM, HT_CLRSEM, HT_CHGUIPR, HT_SETSCUIM, HT_CHGSCUIM,
    HT_UNSUPPORTED, HT_SCU_RETURN, HT_DUMMY,
    HT_BUP,               /* + BUP_* (hle_bup.h), 11 of them (plans/14) */
    HT_RETURN = HT_BUP + 11,  /* returns at once (plans/17): calls with nothing to do here */
    HT_CLOCK_WAIT, HT_CLOCK_NMI,  /* inside SYS_CHGSYSCK, until the clock has changed */
    HT_SCU = 32,          /* + (vector - 0x40), 32 of them */
    HT_COUNT = 64
};

#define HLE_VEC_MASTER   0x06000000u
#define HLE_VEC_SLAVE    0x06000400u
#define HLE_SLAVE_ENTRY  0x06000250u   /* master vector 0x94 */
#define HLE_P_SETUINT    0x06000300u
#define HLE_P_GETUINT    0x06000304u
#define HLE_P_SETSINT    0x06000310u
#define HLE_P_GETSINT    0x06000314u
#define HLE_P_CHGSYSCK   0x06000320u
#define HLE_V_SYSCK      0x06000324u
#define HLE_P_TASSEM     0x06000330u
#define HLE_P_CLRSEM     0x06000334u
#define HLE_P_CHGUIPR    0x06000280u   /* Yabause bios.c; SGL calls it here */
#define HLE_P_SETSCUIM   0x06000340u
#define HLE_P_CHGSCUIM   0x06000344u
#define HLE_V_SCUMASK    0x06000348u
#define HLE_P_BUPVECT    0x06000354u
#define HLE_UINT_TABLE   0x06000A00u
#define HLE_UINT_DUMMY   0x0600088Cu
#define HLE_P_IPROOM     0x06000260u   /* points at HLE_IPROOM */
#define HLE_V_UNSUP      0x06000E00u   /* count of unsupported calls      */
#define HLE_V_UNSUP_PR   0x06000E04u   /* PR of the last one (the caller) */
#define HLE_V_STACK_S    0x06000E08u   /* the slave's stack at SSHON      */
#define HLE_V_CLOCK      0x06000E0Cu   /* 1: SYS_CHGSYSCK changes the clock (0 in older save states) */
#define HLE_V_CLK_SR     0x06000E10u   /* during SYS_CHGSYSCK: the caller's SR ... */
#define HLE_V_CLK_NMI    0x06000E14u   /* ... and its NMI vector */
#define HLE_BUP_TABLE    0x06000E40u
#define HLE_IP_COPY      0x06000C00u
#define HLE_IPROOM       0x06000E80u
#define HLE_IPR_TABLE    0x06000A80u
#define HLE_SEMA         0x06000B00u

/* cycles each routine costs */
#define HLE_CYC_CALL     20
#define HLE_CYC_SCU_IN   40
#define HLE_CYC_SCU_OUT  30
#define HLE_CYC_RTE      4
#define HLE_CYC_LOOP     16

/* Make the BIOS area and work RAM look like the BIOS has just handed over
 * (vector tables, pointers, variables, on-chip vector numbers) and
 * install the trap points. Stacks from ip (NULL: defaults). The master's
 * registers are not touched. */
void hle_install(Saturn *s, const IpInfo *ip);
/* after loading a save state from an older build: bring its BIOS pointers
 * up to date (plans/17) */
void hle_upgrade_state(Saturn *s);

/* Boot from memory: hle_install, IP.BIN (ip_bytes, ip->ip_size of them)
 * to 0x06002000, the first-read file to its address, then the master's
 * registers: VBR, R15, SR = 0xF0, PC = first-read address. */
int  hle_boot_image(Saturn *s, const IpInfo *ip, const uint8_t *ip_bytes, const uint8_t *first, uint32_t first_size,
                    char *err, int errlen);

/* Boot from a disc: read and check IP.BIN, find the first-read file,
 * then hle_boot_image. ip and first (may be NULL) receive what was found.
 * The disc is put in the drive and the CD block left as the BIOS leaves
 * it (cd_hle_ready): d must stay open while the machine runs. */
int  hle_boot(Saturn *s, const Disc *d, IpInfo *ip, DiscFile *first, char *err, int errlen);

/* Is pc (any cache area) a given trap point / any trap point? */
int  hle_at(uint32_t pc, int id);
int  hle_is_trap(uint32_t pc);

/* The vector a fresh table has for vector n (master or slave). */
uint32_t hle_default_vector(unsigned n, int slave);

#endif
