/* The backup library of the free BIOS replacement (plans/14). See
 * hle_bup.c for the backup RAM layout and the calls. */
#ifndef HLE_BUP_H
#define HLE_BUP_H

#include <stdint.h>
#include "../saturn/saturn.h"

#define BUP_SIZE 0x8000u                 /* internal backup RAM, bytes */

enum { BUP_INIT, BUP_SELPART, BUP_FORMAT, BUP_STAT, BUP_WRITE, BUP_READ, BUP_DELETE,
       BUP_DIR, BUP_VERIFY, BUP_GETDATE, BUP_SETDATE, BUP_NCALLS };

enum { BUP_ERR_DEVICE = 1, BUP_ERR_FULL = 4, BUP_ERR_NOFILE = 5, BUP_ERR_EXISTS = 6,
       BUP_ERR_DIFFER = 7, BUP_ERR_BROKEN = 8 };

/* Do call fn for CPU c (arguments in r4-r7, result in r0). */
int bup_call(Saturn *s, SH2 *c, int fn);

/* helpers, also for checks */
int      bup_formatted(const uint8_t *ram);
void     bup_format(uint8_t *ram);
uint32_t bup_blocks(uint32_t datasize);
int      bup_write(uint8_t *ram, const uint8_t *name, const uint8_t *comment, uint8_t lang, uint32_t date,
                   const uint8_t *data, uint32_t n, int keep_old);
uint32_t bup_pack_date(const uint8_t *d);          /* year-1980, month, day, hour, minute */
void     bup_unpack_date(uint32_t t, uint8_t *d);  /* ... and weekday */

#endif
