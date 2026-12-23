/* Disc image builder. See mkdisc_lib.h. */
#include "mkdisc_lib.h"
#include "../../runtime/disc/cdsector.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SEC 2048u
#define FIRST_FILE_LSN 21u

static int fail(char *err, int errlen, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, (size_t)errlen, fmt, ap);
    va_end(ap);
    return -1;
}

static void put32be(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void put32le(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void put16le(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put16be(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void both32(uint8_t *p, uint32_t v) { put32le(p, v); put32be(p + 4, v); }
static void both16(uint8_t *p, uint16_t v) { put16le(p, v); put16be(p + 2, v); }

static void field(uint8_t *p, const char *s, int n)
{
    memset(p, ' ', (size_t)n);
    size_t m = strlen(s);
    memcpy(p, s, m < (size_t)n ? m : (size_t)n);
}

void mkdisc_ip(const MkIp *ip, uint8_t *s)
{
    memset(s, 0, 256);
    field(s + 0x00, "SEGA SEGASATURN ", 16);
    field(s + 0x10, "SATURN-RECOMP", 16);       /* our own maker text */
    field(s + 0x20, "T-00000", 10);
    field(s + 0x2A, "V1.000", 6);
    field(s + 0x30, "20261203", 8);
    field(s + 0x38, "CD-1/1", 8);
    field(s + 0x40, "JTUE", 10);
    field(s + 0x4A, "", 6);
    field(s + 0x50, "J", 16);
    field(s + 0x60, ip->title ? ip->title : "SATURN-RECOMP TEST DISC", 112);
    field(s + 0xD0, "", 16);
    put32be(s + 0xE0, ip->ip_size ? ip->ip_size : 0x1000);
    put32be(s + 0xE8, ip->stack_m);
    put32be(s + 0xEC, ip->stack_s);
    put32be(s + 0xF0, ip->first_addr);
    put32be(s + 0xF4, 0);
    /* 0xD0-0xDF, 0xE4 and 0xF8-0xFF: reserved */
    memset(s + 0xD0, 0, 16);
}

static int cmp_name(const void *a, const void *b) { return strcmp(((const MkFile *)a)->name, ((const MkFile *)b)->name); }

/* one directory record; returns its length. xa: append the CD-ROM XA
 * system use field (attributes, "XA", file number). */
static uint32_t dir_record(uint8_t *r, uint32_t lsn, uint32_t size, int dir, const char *name, uint32_t nlen,
                           int xa, uint16_t attr, uint8_t fn)
{
    uint32_t len = 33 + nlen;
    if (len & 1) len++;
    uint32_t su = len;
    if (xa) len += 14;
    memset(r, 0, len);
    r[0] = (uint8_t)len;
    both32(r + 2, lsn);
    both32(r + 10, size);
    r[18] = 126; r[19] = 12; r[20] = 3;            /* 2026-12-03 00:00:00 */
    r[25] = dir ? 2 : 0;
    both16(r + 28, 1);
    r[32] = (uint8_t)nlen;
    memcpy(r + 33, name, nlen);
    if (xa) {
        put16be(r + su + 4, attr);
        r[su + 6] = 'X'; r[su + 7] = 'A';
        r[su + 8] = fn;
    }
    return len;
}

#define XA_DIR    0x8D55u
#define XA_FILE   0x0D55u
#define XA_STREAM 0x3D55u

static int valid_name(const char *n, size_t len)
{
    if (!len || len > 12) return 0;
    for (size_t k = 0; k < len; k++)
        if (!(isupper((unsigned char)n[k]) || isdigit((unsigned char)n[k]) || n[k] == '_' || n[k] == '.')) return 0;
    return 1;
}

typedef struct {
    char     name[16];
    uint32_t lsn;
    uint8_t  sec[SEC];
    uint32_t used;
} MkDir;

int mkdisc_build_disc(const MkIp *ip, MkFile *files, int nfiles, int mode2, MkDisc *out, char *err, int errlen)
{
    memset(out, 0, sizeof *out);
    if (nfiles < 1) return fail(err, errlen, "no files (a disc needs a first-read file)");
    if (nfiles > 256) return fail(err, errlen, "too many files");
    uint32_t ipsize = ip->ip_size ? ip->ip_size : 0x1000;
    if (ipsize > 16 * SEC) return fail(err, errlen, "IP size 0x%x is over 16 sectors", ipsize);
    qsort(files, (size_t)nfiles, sizeof *files, cmp_name);
    /* directories: the root and one level below it */
    MkDir *dirs = calloc(17, sizeof *dirs);
    int ndirs = 1;
    int dir_of[256];
    for (int i = 0; i < nfiles; i++) {
        const char *n = files[i].name, *slash = strchr(n, '/');
        if (files[i].stream_channels && !mode2) { free(dirs); return fail(err, errlen, "stream file '%s' needs a mode 2 disc", n); }
        dir_of[i] = 0;
        if (slash) {
            if (!valid_name(n, (size_t)(slash - n)) || strchr(slash + 1, '/') || !valid_name(slash + 1, strlen(slash + 1))) {
                free(dirs); return fail(err, errlen, "file name '%s' is not DIR/NAME with 1-12 characters A-Z 0-9 _ .", n);
            }
            int d = 1;
            while (d < ndirs && (strlen(dirs[d].name) != (size_t)(slash - n) || strncmp(dirs[d].name, n, (size_t)(slash - n)))) d++;
            if (d == ndirs) {
                if (ndirs == 17) { free(dirs); return fail(err, errlen, "too many directories"); }
                snprintf(dirs[d].name, sizeof dirs[d].name, "%.*s", (int)(slash - n), n);
                ndirs++;
            }
            dir_of[i] = d;
        } else if (!valid_name(n, strlen(n))) {
            free(dirs); return fail(err, errlen, "file name '%s' is not 1-12 characters A-Z 0-9 _ .", n);
        }
        for (int j = 0; j < i; j++)
            if (!strcmp(files[j].name, n)) { free(dirs); return fail(err, errlen, "file name '%s' used twice", n); }
    }
    /* subdirectories in name order (the order they were met is sorted already) */
    uint32_t total = 20;
    for (int d = 0; d < ndirs; d++) dirs[d].lsn = total++;
    uint32_t lsn[256], nsec[256];
    for (int i = 0; i < nfiles; i++) {
        lsn[i] = total;
        nsec[i] = (files[i].size + SEC - 1) / SEC;
        if (!nsec[i]) nsec[i] = 1;
        total += nsec[i];
    }
    /* directory records: ".", "..", then files and subdirectories by name */
    for (int d = 0; d < ndirs; d++) {
        MkDir *D = &dirs[d];
        D->used += dir_record(D->sec + D->used, D->lsn, SEC, 1, "\0", 1, mode2, XA_DIR, 0);
        D->used += dir_record(D->sec + D->used, dirs[0].lsn, SEC, 1, "\1", 1, mode2, XA_DIR, 0);
        /* entries of this directory: its files, and (root) the subdirectories, by name */
        char last[40] = "";
        for (;;) {
            const char *best = NULL;
            int bf = -1, bd = -1;
            for (int i = 0; i < nfiles; i++) {
                if (dir_of[i] != d) continue;
                const char *nm = d ? strchr(files[i].name, '/') + 1 : files[i].name;
                if (strcmp(nm, last) > 0 && (!best || strcmp(nm, best) < 0)) { best = nm; bf = i; bd = -1; }
            }
            if (d == 0)
                for (int k = 1; k < ndirs; k++)
                    if (strcmp(dirs[k].name, last) > 0 && (!best || strcmp(dirs[k].name, best) < 0)) { best = dirs[k].name; bd = k; bf = -1; }
            if (!best) break;
            char nm[40];
            uint32_t r;
            if (bd >= 0) {
                snprintf(nm, sizeof nm, "%s", dirs[bd].name);
                if (D->used + 48 + strlen(nm) > SEC) { free(dirs); return fail(err, errlen, "too many entries for one directory sector"); }
                r = dir_record(D->sec + D->used, dirs[bd].lsn, SEC, 1, nm, (uint32_t)strlen(nm), mode2, XA_DIR, 0);
            } else {
                snprintf(nm, sizeof nm, "%s;1", best);
                if (D->used + 48 + strlen(nm) > SEC) { free(dirs); return fail(err, errlen, "too many entries for one directory sector"); }
                const MkFile *f = &files[bf];
                uint32_t size = f->stream_channels ? nsec[bf] * SEC : f->size;
                r = dir_record(D->sec + D->used, lsn[bf], size, 0, nm, (uint32_t)strlen(nm), mode2,
                               f->stream_channels ? XA_STREAM : XA_FILE, f->fn);
            }
            D->used += r;
            snprintf(last, sizeof last, "%s", best);
        }
    }
    if (total < 32) total = 32;

    uint8_t *img = calloc(total, SEC);
    uint8_t *subh = mode2 ? calloc(total, 4) : NULL;
    if (!img || (mode2 && !subh)) { free(dirs); free(img); free(subh); return fail(err, errlen, "out of memory"); }
    /* system area: IP.BIN */
    mkdisc_ip(ip, img);
    /* path tables (L and M): the root, then the subdirectories */
    uint8_t *pl = img + 18 * SEC, *pm = img + 19 * SEC;
    uint32_t pt = 0;
    for (int d = 0; d < ndirs; d++) {
        const char *nm = d ? dirs[d].name : "\0";
        uint32_t nl = d ? (uint32_t)strlen(nm) : 1;
        pl[pt] = pm[pt] = (uint8_t)nl;
        put32le(pl + pt + 2, dirs[d].lsn); put32be(pm + pt + 2, dirs[d].lsn);
        put16le(pl + pt + 6, 1); put16be(pm + pt + 6, 1);
        memcpy(pl + pt + 8, nm, nl); memcpy(pm + pt + 8, nm, nl);
        pt += 8 + nl + (nl & 1);
    }
    /* primary volume descriptor */
    uint8_t *pvd = img + 16 * SEC;
    pvd[0] = 1; memcpy(pvd + 1, "CD001", 5); pvd[6] = 1;
    field(pvd + 8, "SEGA SEGASATURN", 32);
    field(pvd + 40, "SATURN_RECOMP_TEST", 32);
    both32(pvd + 80, total);
    both16(pvd + 120, 1);
    both16(pvd + 124, 1);
    both16(pvd + 128, SEC);
    both32(pvd + 132, pt);
    put32le(pvd + 140, 18);
    put32be(pvd + 148, 19);
    dir_record(pvd + 156, 20, SEC, 1, "\0", 1, 0, 0, 0);
    field(pvd + 190, "", 128 * 4 + 37 * 3);
    for (int k = 0; k < 4; k++) { memset(pvd + 813 + 17 * k, '0', 16); pvd[813 + 17 * k + 16] = 0; }
    pvd[881] = 1;
    if (mode2) memcpy(pvd + 1024, "CD-XA001", 8);
    /* terminator */
    uint8_t *term = img + 17 * SEC;
    term[0] = 255; memcpy(term + 1, "CD001", 5); term[6] = 1;
    for (int d = 0; d < ndirs; d++) memcpy(img + dirs[d].lsn * SEC, dirs[d].sec, SEC);
    for (int i = 0; i < nfiles; i++) memcpy(img + lsn[i] * SEC, files[i].data, files[i].size);
    if (mode2) {
        for (uint32_t k = 0; k < total; k++) subh[4 * k + 2] = CD_SM_DATA;
        for (int d = 0; d < ndirs; d++) subh[4 * dirs[d].lsn + 2] |= CD_SM_EOR | CD_SM_EOF;
        subh[4 * 17 + 2] |= CD_SM_EOR | CD_SM_EOF;
        for (int i = 0; i < nfiles; i++) {
            const MkFile *f = &files[i];
            for (uint32_t k = 0; k < nsec[i]; k++) {
                uint8_t *h = subh + 4 * (lsn[i] + k);
                h[0] = f->fn;
                if (f->stream_channels) {
                    h[1] = (uint8_t)(k % f->stream_channels);
                    h[2] = (h[1] & 1) ? (CD_SM_AUDIO | CD_SM_FORM2) : CD_SM_DATA;
                } else {
                    h[2] = CD_SM_DATA;
                }
                if (k + 1 == nsec[i]) h[2] |= CD_SM_EOR | CD_SM_EOF;
            }
        }
    }
    free(dirs);
    out->image = img;
    out->nsectors = total;
    out->subh = subh;
    return 0;
}

void mkdisc_free(MkDisc *d)
{
    free(d->image);
    free(d->subh);
    d->image = d->subh = NULL;
}

int mkdisc_build(const MkIp *ip, MkFile *files, int nfiles, uint8_t **image, uint32_t *nsectors,
                 char *err, int errlen)
{
    MkDisc d;
    if (mkdisc_build_disc(ip, files, nfiles, 0, &d, err, errlen)) return -1;
    *image = d.image;
    *nsectors = d.nsectors;
    return 0;
}

int mkdisc_write_iso(const char *path, const uint8_t *image, uint32_t nsectors)
{
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    int ok = fwrite(image, SEC, nsectors, f) == nsectors;
    return (fclose(f) == 0 && ok) ? 0 : -1;
}

static int write_track1(const char *bin_path, const MkDisc *d)
{
    FILE *f = fopen(bin_path, "wb");
    if (!f) return -1;
    int ok = 1;
    for (uint32_t i = 0; i < d->nsectors && ok; i++) {
        uint8_t raw[CD_RAW], data[2324];
        memset(data, 0, sizeof data);
        memcpy(data, d->image + (size_t)i * SEC, SEC);
        cd_build_sector(raw, i + CD_FAD_LBA0, d->subh ? 2 : 1, d->subh ? d->subh + 4 * i : NULL, data);
        ok = fwrite(raw, 1, sizeof raw, f) == sizeof raw;
    }
    return (fclose(f) || !ok) ? -1 : 0;
}

int mkdisc_write_cue(const char *cue_path, const char *bin_path, const uint8_t *image, uint32_t nsectors)
{
    MkDisc d;
    memset(&d, 0, sizeof d);
    d.image = (uint8_t *)image;
    d.nsectors = nsectors;
    return mkdisc_write_cue_disc(cue_path, bin_path, &d);
}

void mkdisc_audio_sample(int track, uint32_t n, int16_t *left, int16_t *right)
{
    *left = (int16_t)(uint16_t)(n * 7u + (uint32_t)track * 1000u);
    *right = (int16_t)(uint16_t)((uint32_t)track * 2000u - n * 5u);
}

static void track_path(char *out, size_t len, const char *bin_path, int t)
{
    const char *dot = strrchr(bin_path, '.'), *slash = strrchr(bin_path, '/');
    if (!dot || (slash && dot < slash)) dot = bin_path + strlen(bin_path);
    snprintf(out, len, "%.*s-%02d%s", (int)(dot - bin_path), bin_path, t, dot);
}

int mkdisc_write_cue_disc(const char *cue_path, const char *bin_path, const MkDisc *d)
{
    if (write_track1(bin_path, d)) return -1;
    FILE *f = fopen(cue_path, "w");
    if (!f) return -1;
    const char *bn = strrchr(bin_path, '/');
    fprintf(f, "FILE \"%s\" BINARY\n  TRACK 01 %s\n    INDEX 01 00:00:00\n", bn ? bn + 1 : bin_path,
            d->subh ? "MODE2/2352" : "MODE1/2352");
    for (int a = 0; a < d->naudio; a++) {
        int t = a + 2;
        char path[1024];
        track_path(path, sizeof path, bin_path, t);
        FILE *af = fopen(path, "wb");
        if (!af) { fclose(f); return -1; }
        uint8_t raw[CD_RAW];
        int ok = 1;
        memset(raw, 0, sizeof raw);
        for (uint32_t k = 0; k < MKDISC_AUDIO_PREGAP && ok; k++) ok = fwrite(raw, 1, sizeof raw, af) == sizeof raw;
        for (uint32_t k = 0; k < d->audio_frames[a] && ok; k++) {
            for (uint32_t s = 0; s < 588; s++) {
                int16_t l, r;
                mkdisc_audio_sample(t, k * 588 + s, &l, &r);
                put16le(raw + 4 * s, (uint16_t)l);
                put16le(raw + 4 * s + 2, (uint16_t)r);
            }
            ok = fwrite(raw, 1, sizeof raw, af) == sizeof raw;
        }
        if (fclose(af) || !ok) { fclose(f); return -1; }
        const char *an = strrchr(path, '/');
        fprintf(f, "FILE \"%s\" BINARY\n  TRACK %02d AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:02:00\n",
                an ? an + 1 : path, t);
    }
    return fclose(f) ? -1 : 0;
}
