/* IP.BIN, the boot header at the start of a Saturn disc: the 256-byte
 * system ID (see plans/05-loader-hle-bios.md). The security code and area
 * code that follow it are Sega's code; we neither need nor check them.
 */
#ifndef IP_H
#define IP_H

#include <stdint.h>

#define IP_LOAD_ADDR     0x06002000u
#define IP_DEFAULT_STACK_M 0x06002000u   /* stack area 0x06001000-0x06001FFF */
#define IP_DEFAULT_STACK_S 0x06001000u   /* stack area 0x06000E00-0x06000FFF */
#define IP_HWRAM_END     0x06100000u

typedef struct {
    char     hardware[17], maker[17], product[11], version[7], date[9];
    char     device[9], areas[11], peripherals[17], title[113];
    uint32_t ip_size;
    uint32_t stack_m, stack_s;        /* as written (0 = default) */
    uint32_t first_addr, first_size;
} IpInfo;

/* Parse and check the first 256 bytes of a disc. Returns 0, or -1 and a
 * message naming the bad field. */
int ip_parse(const uint8_t *sys_id, IpInfo *ip, char *err, int errlen);

/* The stacks the BIOS sets: the header's, or the defaults. */
uint32_t ip_stack_m(const IpInfo *ip);
uint32_t ip_stack_s(const IpInfo *ip);

#endif
