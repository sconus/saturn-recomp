/* The CD block's own ISO 9660 file system: the file information table.
 * See cdblock.h and plans/10-cd-block.md.
 *
 * File identifiers count the records of a directory in order: 0 is the
 * directory itself ("."), 1 its parent (".."), 2 the first file. The
 * table keeps self and parent in entries 0 and 1 and up to 254 records
 * from a chosen identifier on.
 */
#include "cdblock.h"
#include "../disc/cdsector.h"
#include <string.h>

static uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

int cd_user_data(const Disc *d, uint32_t lsn, uint8_t *out)
{
    uint8_t raw[CD_RAW];
    char err[128];
    int t;
    if (!d || disc_read_raw(d, lsn + CD_FAD_LBA0, raw, &t, err, sizeof err) || t != 0) return -1;
    if (d->track[0].type == TRACK_AUDIO) return -1;
    memcpy(out, raw + (raw[15] == 2 ? 24 : 16), 2048);
    return 0;
}

int cd_fs_root(const Disc *d, uint32_t *lsn, uint32_t *size)
{
    uint8_t s[2048];
    if (cd_user_data(d, 16, s)) return -1;
    if (s[0] != 1 || memcmp(s + 1, "CD001", 5)) return -1;
    const uint8_t *r = s + 156;
    if (r[0] < 34) return -1;
    *lsn = le32(r + 2);
    *size = le32(r + 10);
    return *size ? 0 : -1;
}

/* one directory record as file information */
static void info_of(const uint8_t *r, CdFileInfo *f)
{
    uint32_t len = r[0], nlen = r[32];
    memset(f, 0, sizeof *f);
    f->fad = le32(r + 2) + CD_FAD_LBA0;
    f->size = le32(r + 10);
    f->unit = r[26];
    f->gap = r[27];
    uint32_t su = 33 + nlen + ((nlen & 1) ? 0 : 1);
    if (len >= su + 14 && r[su + 6] == 'X' && r[su + 7] == 'A') {
        f->attr = r[su + 4];           /* high byte of the XA attributes */
        f->fn = r[su + 8];
    } else {
        f->attr = (r[25] & 2) ? 0x02 : 0x00;
    }
}

int cd_fs_load(CdState *c, const Disc *d, uint32_t lsn, uint32_t size, uint32_t first)
{
    uint32_t nsec = (size + 2047) / 2048, id = 0, held = 0;
    int end = 1;
    CdFileInfo tab[256];
    memset(tab, 0, sizeof tab);
    for (uint32_t k = 0; k < nsec; k++) {
        uint8_t s[2048];
        if (cd_user_data(d, lsn + k, s)) return -1;
        uint32_t off = 0;
        while (off < 2048) {
            uint32_t len = s[off];
            if (len == 0) break;
            if (len < 34 || off + len > 2048) return -1;
            CdFileInfo f;
            info_of(s + off, &f);
            if (id < 2) tab[id] = f;
            else if (id >= first) {
                if (held < 254) tab[2 + held++] = f;
                else end = 0;
            }
            id++;
            off += len;
        }
    }
    if (id < 2) return -1;
    memcpy(c->fs, tab, sizeof tab);
    c->fs_count = (uint16_t)held;
    c->fs_first = first;
    c->fs_end = (uint8_t)end;
    c->fs_valid = 1;
    c->fs_dir_lsn = lsn;
    c->fs_dir_size = size;
    return 0;
}
