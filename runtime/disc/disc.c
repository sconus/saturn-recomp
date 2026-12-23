/* Disc images and ISO 9660. See disc.h. */
#include "disc.h"
#include "cdsector.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static int fail(char *err, int errlen, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, (size_t)errlen, fmt, ap);
    va_end(ap);
    return -1;
}

static const uint8_t sync_pattern[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };

static int ends_with(const char *s, const char *suffix)
{
    size_t n = strlen(s), m = strlen(suffix);
    if (n < m) return 0;
    for (size_t i = 0; i < m; i++)
        if (tolower((unsigned char)s[n - m + i]) != suffix[i]) return 0;
    return 1;
}

static long long file_size(FILE *f)
{
    if (fseek(f, 0, SEEK_END)) return -1;
    long long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    return n;
}

/* ---- .cue sheets ---- */

static char *next_word(char **p, char *out, size_t outlen)
{
    char *s = *p;
    while (*s == ' ' || *s == '\t') s++;
    if (!*s || *s == '\n' || *s == '\r') { *p = s; return NULL; }
    size_t n = 0;
    if (*s == '"') {
        s++;
        while (*s && *s != '"' && *s != '\n') { if (n + 1 < outlen) out[n++] = *s; s++; }
        if (*s == '"') s++;
    } else {
        while (*s && *s != ' ' && *s != '\t' && *s != '\n' && *s != '\r') { if (n + 1 < outlen) out[n++] = *s; s++; }
    }
    out[n] = 0;
    *p = s;
    return out;
}

/* one TRACK line and what follows it, as read from the sheet */
typedef struct {
    int      type, file;
    int      has_index0, has_index1;
    uint32_t index0, index1;     /* file sectors */
    uint32_t gap;                /* PREGAP frames (not in the file) */
} CueTrack;

static uint32_t type_size(int type) { return type == TRACK_MODE1_2048 ? DISC_SECTOR : DISC_RAW; }

static int open_cue(Disc *d, const char *path, char *err, int errlen)
{
    FILE *cf = fopen(path, "rb");
    if (!cf) return fail(err, errlen, "cannot open %s", path);
    char line[1024], w[512];
    char names[DISC_MAX_FILES][512], written[DISC_MAX_FILES][512];
    CueTrack ct[DISC_MAX_TRACKS];
    int ln = 0, ntr = 0, nfiles = 0;
    while (fgets(line, sizeof line, cf)) {
        ln++;
        char *p = line;
        if (!next_word(&p, w, sizeof w)) continue;
        for (char *q = w; *q; q++) *q = (char)toupper((unsigned char)*q);
        if (!strcmp(w, "FILE")) {
            char name[512], kind[64];
            if (!next_word(&p, name, sizeof name) || !next_word(&p, kind, sizeof kind)) {
                fclose(cf); return fail(err, errlen, "%s line %d: FILE needs a name and a type", path, ln);
            }
            for (char *q = kind; *q; q++) *q = (char)toupper((unsigned char)*q);
            if (strcmp(kind, "BINARY")) { fclose(cf); return fail(err, errlen, "%s line %d: file type %s not supported (only BINARY)", path, ln, kind); }
            if (nfiles >= DISC_MAX_FILES) { fclose(cf); return fail(err, errlen, "%s line %d: too many files", path, ln); }
            snprintf(written[nfiles], sizeof written[0], "%s", name);
            const char *slash = strrchr(path, '/');
            if (name[0] == '/' || !slash) snprintf(names[nfiles], sizeof names[0], "%s", name);
            else snprintf(names[nfiles], sizeof names[0], "%.*s/%s", (int)(slash - path), path, name);
            nfiles++;
        } else if (!strcmp(w, "TRACK")) {
            char num[16], mode[32];
            if (!next_word(&p, num, sizeof num) || !next_word(&p, mode, sizeof mode)) {
                fclose(cf); return fail(err, errlen, "%s line %d: TRACK needs a number and a type", path, ln);
            }
            int n = atoi(num);
            if (n != ntr + 1 || n > DISC_MAX_TRACKS) { fclose(cf); return fail(err, errlen, "%s line %d: track %s out of order", path, ln, num); }
            if (!nfiles) { fclose(cf); return fail(err, errlen, "%s line %d: TRACK before FILE", path, ln); }
            for (char *q = mode; *q; q++) *q = (char)toupper((unsigned char)*q);
            int type;
            if (!strcmp(mode, "MODE1/2048")) type = TRACK_MODE1_2048;
            else if (!strcmp(mode, "MODE1/2352")) type = TRACK_MODE1_2352;
            else if (!strcmp(mode, "MODE2/2352")) type = TRACK_MODE2_2352;
            else if (!strcmp(mode, "AUDIO")) type = TRACK_AUDIO;
            else { fclose(cf); return fail(err, errlen, "%s line %d: track type %s not supported", path, ln, mode); }
            memset(&ct[ntr], 0, sizeof ct[ntr]);
            ct[ntr].type = type;
            ct[ntr].file = nfiles - 1;
            ntr++;
        } else if (!strcmp(w, "INDEX") || !strcmp(w, "PREGAP")) {
            char num[16] = "1", msf[32];
            unsigned mm, ss, ff;
            int is_gap = w[0] == 'P';
            if (!ntr || (!is_gap && !next_word(&p, num, sizeof num)) || !next_word(&p, msf, sizeof msf) ||
                sscanf(msf, "%u:%u:%u", &mm, &ss, &ff) != 3 || ss >= 60 || ff >= 75) {
                fclose(cf); return fail(err, errlen, "%s line %d: bad %s", path, ln, is_gap ? "PREGAP" : "INDEX");
            }
            uint32_t sec = (mm * 60 + ss) * 75 + ff;
            CueTrack *t = &ct[ntr - 1];
            if (is_gap) t->gap = sec;
            else if (atoi(num) == 1) { t->index1 = sec; t->has_index1 = 1; }
            else if (atoi(num) == 0) { t->index0 = sec; t->has_index0 = 1; }
        }
        /* REM, TITLE, PERFORMER, POSTGAP, ... are ignored */
    }
    fclose(cf);
    if (!ntr) return fail(err, errlen, "%s: no tracks", path);
    if (ct[0].type == TRACK_AUDIO) return fail(err, errlen, "%s: track 1 is an audio track, not data", path);
    for (int i = 0; i < ntr; i++) {
        if (!ct[i].has_index1) return fail(err, errlen, "%s: track %d has no INDEX 01", path, i + 1);
        if (ct[i].has_index0 && ct[i].index0 > ct[i].index1) return fail(err, errlen, "%s: track %d: INDEX 00 after INDEX 01", path, i + 1);
        if (i && ct[i].file == ct[i - 1].file) {
            if (type_size(ct[i].type) != type_size(ct[i - 1].type))
                return fail(err, errlen, "%s: tracks %d and %d share a file but not a sector size", path, i, i + 1);
            uint32_t s = ct[i].has_index0 ? ct[i].index0 : ct[i].index1;
            if (s < ct[i - 1].index1) return fail(err, errlen, "%s: track %d starts before track %d", path, i + 1, i);
        }
    }
    /* open the files */
    uint64_t fsize[DISC_MAX_FILES];
    for (int k = 0; k < nfiles; k++) {
        d->files[k] = fopen(names[k], "rb");
        if (!d->files[k]) {
            /* a sheet made on another computer can name the file with that
             * computer's folders (C:\\SATURN\\GAME.BIN): look for the bare
             * name beside the sheet (plans/23) */
            const char *base = strrchr(written[k], '\\'), *sl = strrchr(written[k], '/'), *dir = strrchr(path, '/');
            if (!base || (sl && sl > base)) base = sl;
            if (base) {
                char beside[1024];
                snprintf(beside, sizeof beside, "%.*s%s", dir ? (int)(dir - path + 1) : 0, path, base + 1);
                d->files[k] = fopen(beside, "rb");
            }
        }
        d->nfiles = k + 1;
        if (!d->files[k]) return fail(err, errlen, "cannot open %s (named in %s)", names[k], path);
        long long n = file_size(d->files[k]);
        if (n < 0) return fail(err, errlen, "cannot read the size of %s", names[k]);
        fsize[k] = (uint64_t)n;
    }
    /* frame addresses: track 1's INDEX 01 is FAD 150; a file's sectors
     * follow the previous file's; PREGAP frames push what follows */
    int64_t delta = 150 - (int64_t)ct[0].index1;
    for (int i = 0; i < ntr; i++) {
        CueTrack *c = &ct[i];
        DiscTrack *t = &d->track[i];
        uint32_t size = type_size(c->type);
        if (i && c->file != ct[i - 1].file) delta = (int64_t)d->track[i - 1].end;
        delta += c->gap;
        uint64_t sectors_in_file = fsize[c->file] / size;
        if ((uint64_t)c->index1 > sectors_in_file) return fail(err, errlen, "%s: track %d starts past the end of its file", path, i + 1);
        t->type = c->type;
        t->start = c->index1;
        t->file = c->file;
        t->sector_size = size;
        t->offset = (uint64_t)c->index1 * size;
        t->fad = (uint32_t)(c->index1 + delta);
        t->pregap_file = c->has_index0 ? c->index1 - c->index0 : 0;
        t->pregap_fad = t->fad - t->pregap_file - c->gap;
        /* the end: the next track's pregap in the same file, or the end of the file */
        if (i + 1 < ntr && ct[i + 1].file == c->file)
            t->end = (uint32_t)((ct[i + 1].has_index0 ? ct[i + 1].index0 : ct[i + 1].index1) + delta);
        else
            t->end = (uint32_t)(sectors_in_file + delta);
    }
    d->ntracks = ntr;
    d->leadout = d->track[ntr - 1].end;
    d->f = d->files[d->track[0].file];
    d->sector_size = d->track[0].sector_size;
    d->data_start = d->track[0].offset;
    d->sectors = d->track[0].end - d->track[0].fad;
    if (d->sector_size == DISC_RAW && (fsize[d->track[0].file] - d->data_start) / DISC_RAW < d->sectors)
        return fail(err, errlen, "%s is shorter than track 1", names[d->track[0].file]);
    return 0;
}

int disc_open(Disc *d, const char *path, char *err, int errlen)
{
    memset(d, 0, sizeof *d);
    int rc;
    if (ends_with(path, ".cue")) {
        rc = open_cue(d, path, err, errlen);
    } else {
        d->f = fopen(path, "rb");
        if (!d->f) return fail(err, errlen, "cannot open %s", path);
        d->files[0] = d->f;
        d->nfiles = 1;
        long long size = file_size(d->f);
        uint8_t head[16] = { 0 };
        size_t got = fread(head, 1, sizeof head, d->f);
        int raw = got == sizeof head && !memcmp(head, sync_pattern, 12);
        d->ntracks = 1;
        if (raw) {
            if (size % DISC_RAW) { rc = fail(err, errlen, "%s: raw image size is not a multiple of 2352", path); goto done; }
            d->sector_size = DISC_RAW;
            d->track[0].type = head[15] == 2 ? TRACK_MODE2_2352 : TRACK_MODE1_2352;
        } else {
            if (size <= 0 || size % DISC_SECTOR) { rc = fail(err, errlen, "%s: size is not a multiple of 2048 or 2352 bytes", path); goto done; }
            d->sector_size = DISC_SECTOR;
            d->track[0].type = TRACK_MODE1_2048;
        }
        d->sectors = (uint32_t)(size / d->sector_size);
        DiscTrack *t = &d->track[0];
        t->sector_size = d->sector_size;
        t->fad = t->pregap_fad = CD_FAD_LBA0;
        t->end = CD_FAD_LBA0 + d->sectors;
        d->leadout = t->end;
        rc = 0;
    }
done:
    if (rc == 0 && d->sectors < 17) rc = fail(err, errlen, "%s: too small for a Saturn disc (%u sectors)", path, d->sectors);
    if (rc) disc_close(d);
    return rc;
}

void disc_close(Disc *d)
{
    for (int k = 0; k < d->nfiles; k++)
        if (d->files[k]) fclose(d->files[k]);
    d->nfiles = 0;
    d->f = NULL;
}

int disc_read(const Disc *d, uint32_t lsn, uint8_t *buf, char *err, int errlen)
{
    if (!d->f) return fail(err, errlen, "disc not open");
    if (lsn >= d->sectors) return fail(err, errlen, "sector %u is beyond the end of track 1 (%u sectors)", lsn, d->sectors);
    uint64_t off = d->data_start + (uint64_t)lsn * d->sector_size;
    if (fseek(d->f, (long)off, SEEK_SET)) return fail(err, errlen, "cannot seek to sector %u", lsn);
    if (d->sector_size == DISC_RAW) {
        uint8_t raw[DISC_RAW];
        if (fread(raw, 1, DISC_RAW, d->f) != DISC_RAW) return fail(err, errlen, "short read at sector %u", lsn);
        if (memcmp(raw, sync_pattern, 12)) return fail(err, errlen, "sector %u: no sync pattern", lsn);
        int want = d->track[0].type == TRACK_MODE2_2352 ? 2 : 1;
        if (raw[15] != want) return fail(err, errlen, "sector %u: mode %u in a mode %d track", lsn, raw[15], want);
        if (want == 2 && (raw[18] & CD_SM_FORM2)) return fail(err, errlen, "sector %u: a mode 2 form 2 sector holds no file system data", lsn);
        memcpy(buf, raw + (want == 2 ? 24 : 16), DISC_SECTOR);
    } else {
        if (fread(buf, 1, DISC_SECTOR, d->f) != DISC_SECTOR) return fail(err, errlen, "short read at sector %u", lsn);
    }
    return 0;
}

int disc_track_at(const Disc *d, uint32_t fad)
{
    for (int i = 0; i < d->ntracks; i++)
        if (fad >= d->track[i].pregap_fad && fad < d->track[i].end) return i;
    return -1;
}

int disc_read_raw(const Disc *d, uint32_t fad, uint8_t raw[DISC_RAW], int *track, char *err, int errlen)
{
    int i = disc_track_at(d, fad);
    if (track) *track = i;
    if (i < 0) return fail(err, errlen, "FAD %u is not on the disc", fad);
    const DiscTrack *t = &d->track[i];
    int mode = t->type == TRACK_MODE2_2352 ? 2 : 1;
    static const uint8_t zero[DISC_RAW];
    static const uint8_t subh0[4];
    if (fad < t->fad - t->pregap_file) {
        /* a pregap that is not in the image */
        if (t->type == TRACK_AUDIO) memset(raw, 0, DISC_RAW);
        else cd_build_sector(raw, fad, mode, subh0, zero);
        return 0;
    }
    FILE *f = d->files[t->file];
    int64_t off = (int64_t)t->offset + ((int64_t)fad - (int64_t)t->fad) * t->sector_size;
    if (!f || off < 0 || fseek(f, (long)off, SEEK_SET)) return fail(err, errlen, "cannot seek to FAD %u", fad);
    if (t->sector_size == DISC_SECTOR) {
        uint8_t user[DISC_SECTOR];
        if (fread(user, 1, DISC_SECTOR, f) != DISC_SECTOR) return fail(err, errlen, "short read at FAD %u", fad);
        cd_build_sector(raw, fad, 1, subh0, user);
    } else if (fread(raw, 1, DISC_RAW, f) != DISC_RAW) {
        return fail(err, errlen, "short read at FAD %u", fad);
    }
    return 0;
}

/* ---- ISO 9660 ---- */

static uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

static int root_extent(const Disc *d, uint32_t *lsn, uint32_t *size, char *err, int errlen)
{
    uint8_t s[DISC_SECTOR];
    if (disc_read(d, 16, s, err, errlen)) return -1;
    if (s[0] != 1 || memcmp(s + 1, "CD001", 5)) return fail(err, errlen, "no ISO 9660 primary volume descriptor at sector 16");
    const uint8_t *r = s + 156;
    if (r[0] < 34) return fail(err, errlen, "bad root directory record");
    *lsn = le32(r + 2);
    *size = le32(r + 10);
    if (!*size || *size > 64 * DISC_SECTOR) return fail(err, errlen, "root directory size %u not supported", *size);
    return 0;
}

int disc_root(const Disc *d, DiscFile *files, int max, int *n, char *err, int errlen)
{
    uint32_t lsn, size;
    *n = 0;
    if (root_extent(d, &lsn, &size, err, errlen)) return -1;
    uint32_t nsec = (size + DISC_SECTOR - 1) / DISC_SECTOR;
    int seen = 0;
    for (uint32_t k = 0; k < nsec; k++) {
        uint8_t s[DISC_SECTOR];
        if (disc_read(d, lsn + k, s, err, errlen)) return -1;
        uint32_t off = 0;
        while (off < DISC_SECTOR) {
            uint32_t len = s[off];
            if (len == 0) break;   /* rest of the sector is unused */
            if (len < 34 || off + len > DISC_SECTOR) return fail(err, errlen, "directory record at sector %u offset %u runs past its sector", lsn + k, off);
            const uint8_t *r = s + off;
            uint32_t nlen = r[32];
            if (33 + nlen > len) return fail(err, errlen, "directory record at sector %u offset %u: name too long", lsn + k, off);
            seen++;
            if (seen > 2) {
                if (*n < max) {
                    DiscFile *f = &files[*n];
                    memset(f, 0, sizeof *f);
                    uint32_t m = nlen < sizeof f->name - 1 ? nlen : (uint32_t)sizeof f->name - 1;
                    memcpy(f->name, r + 33, m);
                    char *semi = strchr(f->name, ';');
                    if (semi) *semi = 0;
                    f->lsn = le32(r + 2);
                    f->size = le32(r + 10);
                    f->is_dir = (r[25] & 2) != 0;
                    (*n)++;
                }
            } else if (nlen != 1 || r[33] != (seen == 1 ? 0 : 1)) {
                return fail(err, errlen, "root directory does not start with \".\" and \"..\"");
            }
            off += len;
        }
    }
    return 0;
}

int disc_first_read(const Disc *d, DiscFile *f, char *err, int errlen)
{
    DiscFile files[1];
    int n;
    if (disc_root(d, files, 1, &n, err, errlen)) return -1;
    if (n < 1) return fail(err, errlen, "the root directory has no files (no first-read file)");
    if (files[0].is_dir) return fail(err, errlen, "the first root directory entry (%s) is a directory, not the first-read file", files[0].name);
    *f = files[0];
    return 0;
}

int disc_read_file(const Disc *d, const DiscFile *f, uint8_t *buf, uint32_t max, char *err, int errlen)
{
    if (f->size > max) return fail(err, errlen, "%s is %u bytes, more than the %u that fit", f->name, f->size, max);
    uint32_t nsec = (f->size + DISC_SECTOR - 1) / DISC_SECTOR;
    if ((uint64_t)f->lsn + nsec > d->sectors) return fail(err, errlen, "%s runs past the end of the disc", f->name);
    uint8_t s[DISC_SECTOR];
    for (uint32_t k = 0; k < nsec; k++) {
        if (disc_read(d, f->lsn + k, s, err, errlen)) return -1;
        uint32_t m = f->size - k * DISC_SECTOR;
        if (m > DISC_SECTOR) m = DISC_SECTOR;
        memcpy(buf + k * DISC_SECTOR, s, m);
    }
    return 0;
}
