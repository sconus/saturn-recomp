/* CD-ROM sectors as ECMA-130 lays them out: 12 bytes of sync, a 4-byte
 * header (minute, second, frame in BCD, mode), then
 *   mode 1:        2048 bytes of user data, EDC (4), 8 zero bytes,
 *                  P parity (172), Q parity (104)
 *   mode 2 form 1: subheader (4 bytes, twice), 2048 bytes of user data,
 *                  EDC (4), P and Q parity (header counted as zero)
 *   mode 2 form 2: subheader (twice), 2324 bytes of user data, EDC (4)
 * The EDC is a CRC-32 with the polynomial (x^16 + x^15 + x^2 + 1)
 * (x^16 + x^2 + x + 1), least significant bit first, stored low byte
 * first. P and Q are Reed-Solomon codes over GF(2^8) (x^8 + x^4 + x^3 +
 * x^2 + 1): 86 P vectors of 24 bytes and 52 Q vectors of 43 bytes, two
 * parity bytes each. See plans/10-cd-block.md.
 */
#ifndef CDSECTOR_H
#define CDSECTOR_H

#include <stdint.h>

#define CD_RAW      2352u
#define CD_FAD_LBA0 150u      /* FAD of logical sector 0 (00:02:00) */

/* submode bits (CD-ROM XA) */
#define CD_SM_EOR   0x01u
#define CD_SM_VIDEO 0x02u
#define CD_SM_AUDIO 0x04u
#define CD_SM_DATA  0x08u
#define CD_SM_TRIG  0x10u
#define CD_SM_FORM2 0x20u
#define CD_SM_RT    0x40u
#define CD_SM_EOF   0x80u

uint8_t  cd_bcd(unsigned v);
unsigned cd_unbcd(uint8_t b);

/* EDC of n bytes */
uint32_t cd_edc(const uint8_t *p, uint32_t n);

/* P and Q parity of a mode 1 / mode 2 form 1 sector (bytes 12-2075
 * already filled in); for mode 2 the header counts as zero. */
void cd_ecc(uint8_t raw[CD_RAW]);

/* Build a whole data sector at fad. mode 1: data is 2048 bytes, subh
 * ignored. mode 2: subh is the 4-byte subheader (file number, channel,
 * submode, coding information); form 2 when its submode has the form
 * bit, then data is 2324 bytes, else 2048. */
void cd_build_sector(uint8_t raw[CD_RAW], uint32_t fad, int mode, const uint8_t subh[4], const uint8_t *data);

#endif
