/* The backup library of the free BIOS replacement (plans/14): BUP_Init
 * and the ten calls a program reaches through the table that
 * 0x06000354 points at. No Sega code.
 *
 * The calls work on the internal backup RAM (st.backup, 32 KB, the odd
 * bytes of 0x00180000-0x0018FFFF) in its real layout, so a file written
 * by one program is read by another and kept in the app's backup file:
 *
 *   blocks of 64 bytes; blocks 0 and 1 hold "BackUpRam Format" (x4)
 *   a file's first block: 4 bytes 0x80000000, the name (11 bytes), the
 *     language (1), the comment (10), the date (4), the data size (4),
 *     then the numbers of its other blocks (2 bytes each, ending with 0)
 *     and the data, which go on in those blocks
 *   every other block: 4 bytes 0x00000000, then 60 bytes
 *
 * Calls and structures as Sega's library documents them (the argument
 * order of Jo Engine's backup.c, which calls them; Yabause's bios.c for
 * the layout). Return values: 0 done, 1 no such device, 4 not enough
 * room, 5 no such file, 6 the file exists and overwriting was not
 * allowed, 7 the data differ (verify), 8 the file is broken.
 *
 * BupDir as an SH-2 C compiler lays it out: name[12] at 0, comment[11]
 * at 12, language at 23, date at 24, data size at 28, block count
 * (16 bits) at 32; 36 bytes. BupStat: six 32-bit numbers (total bytes,
 * total blocks, block size, free bytes, free blocks, how many files of
 * the given size still fit). BupDate: year (from 1980), month, day, hour,
 * minute, weekday (0 = Sunday). A packed date counts minutes from
 * 1980-01-01 00:00.
 */
#include "hle_bup.h"
#include "hle_bios.h"
#include "../sh2/sh2_onchip.h"
#include <string.h>

#define RD8(a)     c->bus->rd8(c->bus->ctx, (a))
#define RD32(a)    c->bus->rd32(c->bus->ctx, (a))
#define WR8(a, v)  c->bus->wr8(c->bus->ctx, (a), (uint8_t)(v))
#define WR16(a, v) c->bus->wr16(c->bus->ctx, (a), (uint16_t)(v))
#define WR32(a, v) c->bus->wr32(c->bus->ctx, (a), (uint32_t)(v))

#define BS        64u                    /* block size */
#define NBLK      (BUP_SIZE / BS)        /* 512 */
#define FIRST     2u                     /* blocks 0 and 1: the format mark */
#define HDR       34u                    /* first block: marker .. data size */

static const char MARK[] = "BackUpRam Format";

static uint32_t g32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void p32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

int bup_formatted(const uint8_t *ram)
{
    for (unsigned i = 0; i < 4; i++)
        if (memcmp(ram + 16 * i, MARK, 16)) return 0;
    return 1;
}

void bup_format(uint8_t *ram)
{
    memset(ram, 0, BUP_SIZE);
    for (unsigned i = 0; i < 4; i++) memcpy(ram + 16 * i, MARK, 16);
}

/* blocks a file of n data bytes takes: its first block holds HDR bytes,
 * every block number 2 more, every block 4 bytes of mark */
uint32_t bup_blocks(uint32_t n)
{
    uint32_t k = 1;
    while ((BS - 4u) * k < HDR - 4u + 2u * k + n) k++;
    return k;
}

static int is_start(const uint8_t *ram, uint32_t b) { return g32(ram + b * BS) == 0x80000000u; }

/* the blocks of the file starting at block b, in order (list[0] = b);
 * returns the count, or 0 if the block list is broken */
static uint32_t file_blocks(const uint8_t *ram, uint32_t b, uint16_t *list)
{
    uint32_t n = g32(ram + b * BS + 30), need = bup_blocks(n), k = 0;
    list[k++] = (uint16_t)b;
    /* the list goes on through the file's own blocks */
    uint32_t pos = HDR, cur = 0;
    while (k < need) {
        if (pos >= BS) { cur++; if (cur >= k) return 0; pos = 4; }
        if (pos + 1 >= BS) return 0;                     /* entries are word aligned */
        uint32_t nb = (uint32_t)ram[list[cur] * BS + pos] << 8 | ram[list[cur] * BS + pos + 1];
        pos += 2;
        if (nb < FIRST || nb >= NBLK) return 0;
        list[k++] = (uint16_t)nb;
    }
    return k;
}

/* where byte i of the file's data is: after the header and the block
 * list (nblocks entries, the last one the 0 that ends it); the first
 * block holds BS - HDR bytes of it, every other BS - 4 */
static uint32_t data_at(const uint16_t *list, uint32_t nblocks, uint32_t i)
{
    uint32_t off = 2u * nblocks + i, b = 0, room = BS - HDR;
    while (off >= room) { off -= room; b++; room = BS - 4u; }
    return list[b] * BS + (b ? 4u : HDR) + off;
}

/* which blocks are used, by walking every file */
static void used_map(const uint8_t *ram, uint8_t *used)
{
    static uint16_t list[NBLK];
    memset(used, 0, NBLK);
    used[0] = used[1] = 1;
    for (uint32_t b = FIRST; b < NBLK; b++) {
        if (!is_start(ram, b)) continue;
        uint32_t k = file_blocks(ram, b, list);
        used[b] = 1;
        for (uint32_t i = 0; i < k; i++) used[list[i]] = 1;
    }
}

static uint32_t free_blocks(const uint8_t *ram)
{
    uint8_t used[NBLK];
    used_map(ram, used);
    uint32_t n = 0;
    for (uint32_t b = 0; b < NBLK; b++) n += !used[b];
    return n;
}

/* the first file whose name starts with pat (pat ends at a 0 or after 11) */
static int name_match(const uint8_t *ram, uint32_t b, const uint8_t *pat)
{
    for (unsigned i = 0; i < 11; i++) {
        if (!pat[i]) return 1;
        if (ram[b * BS + 4 + i] != pat[i]) return 0;
    }
    return 1;
}

static uint32_t find(const uint8_t *ram, const uint8_t *pat)
{
    for (uint32_t b = FIRST; b < NBLK; b++)
        if (is_start(ram, b) && name_match(ram, b, pat)) return b;
    return 0;
}

/* exact name: all 11 bytes, a 0 ending the name early */
static uint32_t find_exact(const uint8_t *ram, const uint8_t *name)
{
    for (uint32_t b = FIRST; b < NBLK; b++) {
        if (!is_start(ram, b)) continue;
        int same = 1;
        for (unsigned i = 0; i < 11 && same; i++) {
            if (ram[b * BS + 4 + i] != name[i]) same = 0;
            if (!name[i]) break;
        }
        if (same) return b;
    }
    return 0;
}

int bup_write(uint8_t *ram, const uint8_t *name, const uint8_t *comment, uint8_t lang, uint32_t date,
              const uint8_t *data, uint32_t n, int keep_old)
{
    static uint16_t list[NBLK];
    uint32_t old = find_exact(ram, name);
    if (old && keep_old) return BUP_ERR_EXISTS;
    uint32_t need = bup_blocks(n);
    uint8_t used[NBLK];
    used_map(ram, used);
    if (old) {                                   /* its blocks count as free */
        uint32_t k = file_blocks(ram, old, list);
        used[old] = 0;
        for (uint32_t i = 0; i < k; i++) used[list[i]] = 0;
    }
    uint32_t k = 0;
    for (uint32_t b = FIRST; b < NBLK && k < need; b++)
        if (!used[b]) list[k++] = (uint16_t)b;
    if (k < need) return BUP_ERR_FULL;
    if (old) ram[old * BS] = 0;                  /* the old file is gone */
    uint8_t *f = ram + list[0] * BS;
    for (uint32_t i = 0; i < k; i++) memset(ram + list[i] * BS, 0, BS);
    p32(f, 0x80000000u);
    for (unsigned i = 0; i < 11; i++) f[4 + i] = name[i];
    f[15] = lang;
    for (unsigned i = 0; i < 10; i++) f[16 + i] = comment[i];
    p32(f + 26, date);
    p32(f + 30, n);
    /* the block list: the other blocks, then 0, in the data area's place */
    uint32_t pos = HDR, cur = 0;
    for (uint32_t i = 1; i <= k; i++) {
        if (pos >= BS) { cur++; pos = 4; }
        uint16_t v = i < k ? list[i] : 0;
        ram[list[cur] * BS + pos] = (uint8_t)(v >> 8);
        ram[list[cur] * BS + pos + 1] = (uint8_t)v;
        pos += 2;
    }
    for (uint32_t i = 0; i < n; i++) ram[data_at(list, k, i)] = data[i];
    return 0;
}

/* ---- dates ---- */

static const uint16_t mdays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
static int leap(unsigned y) { return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0); }

uint32_t bup_pack_date(const uint8_t *d)
{
    unsigned year = 1980u + d[0], mon = d[1], day = d[2];
    uint32_t days = 0;
    for (unsigned y = 1980; y < year; y++) days += leap(y) ? 366 : 365;
    for (unsigned m = 1; m < mon && m <= 12; m++) days += mdays[m - 1] + (m == 2 && leap(year));
    days += day ? day - 1u : 0u;
    return (days * 24u + d[3]) * 60u + d[4];
}

void bup_unpack_date(uint32_t t, uint8_t *d)
{
    uint32_t min = t % 60u, hour = (t / 60u) % 24u, days = t / 1440u;
    d[5] = (uint8_t)((days + 2u) % 7u);          /* 1980-01-01 was a Tuesday */
    unsigned y = 1980;
    while (days >= (leap(y) ? 366u : 365u)) { days -= leap(y) ? 366u : 365u; y++; }
    unsigned m = 1;
    for (;;) {
        unsigned ml = mdays[m - 1] + (m == 2 && leap(y));
        if (days < ml || m == 12) break;
        days -= ml;
        m++;
    }
    d[0] = (uint8_t)(y - 1980u);
    d[1] = (uint8_t)m;
    d[2] = (uint8_t)(days + 1u);
    d[3] = (uint8_t)hour;
    d[4] = (uint8_t)min;
}

/* ---- the calls ---- */

static void rd_bytes(SH2 *c, uint32_t a, uint8_t *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) p[i] = RD8(a + i); }
static void wr_bytes(SH2 *c, uint32_t a, const uint8_t *p, uint32_t n) { for (uint32_t i = 0; i < n; i++) WR8(a + i, p[i]); }

/* the work RAM a program's buffer can be in (larger copies are refused) */
#define MAXDATA BUP_SIZE

int bup_call(Saturn *s, SH2 *c, int fn)
{
    uint8_t *ram = s->st.backup;
    uint32_t dev = c->r[4];
    int ok_dev = dev == 0;           /* only the internal backup RAM: no cartridge */
    switch (fn) {
    case BUP_INIT: {
        /* r4 = the program's room for the library, r5 = work room, r6 =
         * three (device id, partitions) pairs: internal RAM only. The
         * table of calls moves into the work room, as with the real
         * library (Yabause's bios.c). */
        uint32_t w = c->r[5] & ~3u, at = w & 0x07FFFFFFu;
        if ((at >= 0x06001000u && at < 0x060FFFC0u) || (at >= 0x00200000u && at < 0x002FFFC0u)) {
            for (uint32_t i = 0; i < 12; i++)
                WR32(w + 4 * i, i && i < 11 ? HLE_TRAP(HT_BUP + (int)i) : HLE_TRAP(HT_DUMMY));
            WR32(HLE_P_BUPVECT, w);
        }
        if (!bup_formatted(ram)) bup_format(ram);   /* as the BIOS does at power-on */
        uint32_t t = c->r[6];
        WR16(t + 0, 1); WR16(t + 2, 1);
        WR16(t + 4, 0); WR16(t + 6, 0);
        WR16(t + 8, 0); WR16(t + 10, 0);
        return 0;
    }
    case BUP_SELPART:
        c->r[0] = ok_dev ? 0 : BUP_ERR_DEVICE;
        return 0;
    case BUP_FORMAT:
        if (ok_dev) bup_format(ram);
        c->r[0] = ok_dev ? 0 : BUP_ERR_DEVICE;
        return 0;
    case BUP_STAT: {
        if (!ok_dev) { c->r[0] = BUP_ERR_DEVICE; return 0; }
        uint32_t fb = free_blocks(ram), need = bup_blocks(c->r[5]), o = c->r[6];
        WR32(o + 0, BUP_SIZE);
        WR32(o + 4, NBLK);
        WR32(o + 8, BS);
        WR32(o + 12, fb * BS);
        WR32(o + 16, fb);
        WR32(o + 20, fb / need);
        c->r[0] = 0;
        return 0;
    }
    case BUP_WRITE: {
        if (!ok_dev) { c->r[0] = BUP_ERR_DEVICE; return 0; }
        uint8_t dir[36];
        rd_bytes(c, c->r[5], dir, sizeof dir);
        uint32_t n = g32(dir + 28);
        if (n > MAXDATA) { c->r[0] = BUP_ERR_FULL; return 0; }
        static uint8_t data[MAXDATA];
        rd_bytes(c, c->r[6], data, n);
        c->r[0] = (uint32_t)bup_write(ram, dir, dir + 12, dir[23], g32(dir + 24), data, n, (c->r[7] & 0xFF) != 0);
        return 0;
    }
    case BUP_READ: case BUP_VERIFY: {
        if (!ok_dev) { c->r[0] = BUP_ERR_DEVICE; return 0; }
        uint8_t pat[12];
        rd_bytes(c, c->r[5], pat, 11);
        pat[11] = 0;
        uint32_t b = find(ram, pat);
        if (!b) { c->r[0] = BUP_ERR_NOFILE; return 0; }
        static uint16_t list[NBLK];
        uint32_t k = file_blocks(ram, b, list), n = g32(ram + b * BS + 30);
        if (!k) { c->r[0] = BUP_ERR_BROKEN; return 0; }
        c->r[0] = 0;
        for (uint32_t i = 0; i < n; i++) {
            uint8_t v = ram[data_at(list, k, i)];
            if (fn == BUP_READ) WR8(c->r[6] + i, v);
            else if (RD8(c->r[6] + i) != v) { c->r[0] = BUP_ERR_DIFFER; break; }
        }
        return 0;
    }
    case BUP_DELETE: {
        if (!ok_dev) { c->r[0] = BUP_ERR_DEVICE; return 0; }
        uint8_t pat[12];
        rd_bytes(c, c->r[5], pat, 11);
        pat[11] = 0;
        uint32_t b = find_exact(ram, pat);
        if (!b) { c->r[0] = BUP_ERR_NOFILE; return 0; }
        ram[b * BS] = 0;
        c->r[0] = 0;
        return 0;
    }
    case BUP_DIR: {
        /* the answer is a number of files: none on a device that is not there
         * (plans/23: OutRun and Virtual On took an error 1 for one file) */
        if (!ok_dev) { c->r[0] = 0; return 0; }
        uint8_t pat[12];
        rd_bytes(c, c->r[5], pat, 11);
        pat[11] = 0;
        uint32_t max = c->r[6] & 0xFFFFu, out = c->r[7], cnt = 0;
        for (uint32_t b = FIRST; b < NBLK; b++)
            if (is_start(ram, b) && name_match(ram, b, pat)) cnt++;
        if (cnt > max) { c->r[0] = (uint32_t)-(int32_t)cnt; return 0; }
        for (uint32_t b = FIRST; b < NBLK; b++) {
            if (!is_start(ram, b) || !name_match(ram, b, pat)) continue;
            const uint8_t *f = ram + b * BS;
            uint8_t e[36];
            memset(e, 0, sizeof e);
            memcpy(e, f + 4, 11);
            memcpy(e + 12, f + 16, 10);
            e[23] = f[15];
            memcpy(e + 24, f + 26, 4);
            memcpy(e + 28, f + 30, 4);
            uint32_t nb = bup_blocks(g32(f + 30));
            e[32] = (uint8_t)(nb >> 8); e[33] = (uint8_t)nb;
            wr_bytes(c, out, e, sizeof e);
            out += sizeof e;
        }
        c->r[0] = cnt;
        return 0;
    }
    case BUP_GETDATE: {
        uint8_t d[6];
        bup_unpack_date(c->r[4], d);
        wr_bytes(c, c->r[5], d, 6);
        return 0;
    }
    case BUP_SETDATE: {
        uint8_t d[6];
        rd_bytes(c, c->r[4], d, 5);
        c->r[0] = bup_pack_date(d);
        return 0;
    }
    default:
        return 0;
    }
}
