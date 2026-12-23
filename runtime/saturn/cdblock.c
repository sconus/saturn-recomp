/* The CD block. See cdblock.h and plans/10-cd-block.md. */
#include "cdblock.h"
#include "../disc/cdsector.h"
#include <string.h>

/* ---- small helpers ---- */

static uint32_t sectors_free(const CdState *c) { return c->free_n; }

static int track_of(const Disc *d, uint32_t fad) { return d ? disc_track_at(d, fad) : -1; }

static int is_audio(const Disc *d, uint32_t fad)
{
    int t = track_of(d, fad);
    return t >= 0 && d->track[t].type == TRACK_AUDIO;
}

/* the drive cycle length while reading at fad */
static uint32_t read_period(const CdState *c, const Disc *d, uint32_t fad)
{
    return (c->speed1x || is_audio(d, fad)) ? CD_TICK_1X : CD_TICK_2X;
}

static void update_irq(CdState *c)
{
    uint8_t line = (c->hirq & c->mask) != 0;
    if (line && !c->irq_line) c->irq_edge = 1;
    c->irq_line = line;
}

static void set_hirq(CdState *c, uint16_t bits)
{
    c->hirq |= bits;
    update_irq(c);
}

int cd_take_edge(CdState *c)
{
    int e = c->irq_edge;
    c->irq_edge = 0;
    return e;
}

/* ---- the CD report ---- */

static void report(const CdState *c, const Disc *d, uint8_t status, uint16_t out[4])
{
    int t = track_of(d, c->fad);
    int valid = c->report_valid && t >= 0 && c->status != CD_OPEN && c->status != CD_NODISC;
    if (!valid) {
        out[0] = (uint16_t)(status << 8 | 0xFF);
        out[1] = out[2] = out[3] = 0xFFFF;
        return;
    }
    const DiscTrack *tr = &d->track[t];
    int audio = tr->type == TRACK_AUDIO;
    uint8_t flg = (uint8_t)((c->is_data ? 0x80u : 0u) | (c->repeat & 0x0Fu));
    uint8_t ctladr = audio ? 0x01 : 0x41;
    uint8_t idx = c->fad < tr->fad ? 0 : 1;
    out[0] = (uint16_t)(status << 8 | flg);
    out[1] = (uint16_t)(ctladr << 8 | (unsigned)(t + 1));
    out[2] = (uint16_t)(idx << 8 | ((c->fad >> 16) & 0xFF));
    out[3] = (uint16_t)c->fad;
}

static uint8_t drive_status(const CdState *c) { return c->status; }

/* ---- the buffer ---- */

static int alloc_sector(CdState *c)
{
    for (unsigned i = 0; i < CD_SECTORS; i++)
        if (!c->sect[i].used) {
            c->sect[i].used = 1;
            c->free_n--;
            return (int)i;
        }
    return -1;
}

static void free_sector(CdState *c, unsigned s)
{
    if (c->sect[s].used) {
        memset(&c->sect[s], 0, sizeof c->sect[s]);
        c->free_n++;
    }
}

/* Send sector s into filter f: through false outputs until a true
 * output stores it in a partition; an unconnected output drops it.
 * Returns the partition, or CD_NONE (the sector is freed). */
static uint8_t route(CdState *c, unsigned s, uint8_t f)
{
    const CdSector *x = &c->sect[s];
    for (unsigned hops = 0; f < CD_SELECTORS && hops < CD_SELECTORS; hops++) {
        const CdFilter *fl = &c->filter[f];
        int ok = 1;
        if (fl->mode & 0x40) ok = x->fad >= fl->fad && x->fad - fl->fad < fl->range;
        int sub = 1;
        if ((fl->mode & 0x01) && x->fn != fl->fn) sub = 0;
        if ((fl->mode & 0x02) && x->cn != fl->cn) sub = 0;
        if ((fl->mode & 0x04) && (x->sm & fl->smmask) != fl->smval) sub = 0;
        if ((fl->mode & 0x08) && (x->ci & fl->cimask) != fl->cival) sub = 0;
        if (fl->mode & 0x10) sub = !sub;
        if (ok && sub) {
            uint8_t p = fl->true_conn;
            if (p >= CD_SELECTORS) break;
            c->part[p][c->part_n[p]++] = (uint8_t)s;
            return p;
        }
        f = fl->false_conn;
    }
    free_sector(c, s);
    return CD_NONE;
}

static void remove_from(CdState *c, unsigned p, unsigned pos, unsigned n, int free_them)
{
    for (unsigned k = 0; k < n; k++)
        if (free_them) free_sector(c, c->part[p][pos + k]);
    memmove(&c->part[p][pos], &c->part[p][pos + n], c->part_n[p] - pos - n);
    c->part_n[p] = (uint8_t)(c->part_n[p] - n);
}

static void clear_partition(CdState *c, unsigned p)
{
    remove_from(c, p, 0, c->part_n[p], 1);
}

/* spos/snum with the special values 0xFFFF; 0 if the range is not there */
static int range_of(const CdState *c, unsigned p, uint16_t spos, uint16_t snum, unsigned *pos, unsigned *n)
{
    unsigned cnt = c->part_n[p];
    unsigned a = spos == 0xFFFF ? (cnt ? cnt - 1 : 0) : spos;
    if (!cnt || a >= cnt) return 0;
    unsigned b = snum == 0xFFFF ? cnt - a : snum;
    if (!b || a + b > cnt) return 0;
    *pos = a; *n = b;
    return 1;
}

/* bytes and offset of a sector for a length code */
static void sector_span(const CdSector *x, unsigned code, unsigned *off, unsigned *len)
{
    switch (code) {
    case 1: *off = 16; *len = 2336; break;
    case 2: *off = 12; *len = 2340; break;
    case 3: *off = 0;  *len = 2352; break;
    default:
        if (x->data[15] == 2) { *off = 24; *len = x->form2 ? 2324 : 2048; }
        else { *off = 16; *len = 2048; }
    }
}

static uint32_t words_of(const CdState *c, unsigned p, unsigned pos, unsigned n)
{
    uint32_t w = 0;
    for (unsigned k = 0; k < n; k++) {
        unsigned off, len;
        sector_span(&c->sect[c->part[p][pos + k]], c->get_len, &off, &len);
        w += len / 2;
    }
    return w;
}

/* ---- selectors ---- */

static void filter_init_cond(CdFilter *f)
{
    f->fad = f->range = 0;
    f->mode = f->fn = f->cn = f->smmask = f->smval = f->cimask = f->cival = 0;
}

static void reset_selectors(CdState *c, uint8_t flags)
{
    for (unsigned i = 0; i < CD_SELECTORS; i++) {
        CdFilter *f = &c->filter[i];
        if (flags & 0x04) clear_partition(c, i);
        if (flags & 0x10) filter_init_cond(f);
        if (flags & 0x40) f->true_conn = (uint8_t)i;
        if (flags & 0x80) f->false_conn = CD_NONE;
    }
    if (flags & 0x20) {
        c->cd_conn = CD_NONE;
        for (unsigned i = 0; i < CD_SELECTORS; i++) c->filter[i].false_conn = CD_NONE;
    }
}

/* host information (soft reset and power on) */
static void soft_reset(CdState *c)
{
    memset(c->sect, 0, sizeof c->sect);
    memset(c->part_n, 0, sizeof c->part_n);
    c->free_n = CD_SECTORS;
    for (unsigned i = 0; i < CD_SELECTORS; i++) {
        filter_init_cond(&c->filter[i]);
        c->filter[i].true_conn = (uint8_t)i;
        c->filter[i].false_conn = CD_NONE;
    }
    c->cd_conn = CD_NONE;
    c->last_buf = CD_NONE;
    c->get_len = c->put_len = 0;
    c->copy_err = 0;
    c->search_part = 0; c->search_pos = 0; c->search_fad = 0;
    c->act_size = 0;
    c->xfer = CD_X_NONE;
    c->xfer_words = c->xfer_done = 0;
    c->max_repeat = c->repeat = 0;
    c->play_start = CD_FAD_LBA0;
    c->play_end = 0xFFFFFFu;
    c->speed1x = 0;
    c->is_data = 1;         /* the system program was just read */
    c->standby_s = 180;
    c->fs_valid = 0;
    c->fs_busy = 0;
    c->file_read = 0;
}

/* ---- the drive ---- */

static void enter_pause(CdState *c)
{
    c->status = CD_PAUSE;
    c->todo = CD_DO_IDLE;
    c->pause_since = c->now;
}

static void start_seek(CdState *c, uint32_t target, int then)
{
    uint32_t dist = target > c->fad ? target - c->fad : c->fad - target;
    c->seek_target = target;
    c->then = (uint8_t)then;
    c->status = CD_SEEK;
    c->is_data = 0;         /* until a data sector is played (plans/20) */
    c->todo = CD_DO_SEEK;
    c->wait_ticks = CD_SEEK_TICKS + dist / CD_SEEK_PER;
    c->buffer_wait = 0;
    c->audio_pos = 588;
    c->tick_at = c->now + CD_TICK_2X;
    /* c->fad moves to the target once the command has answered (exec) */
}

/* the disc's first and last data/audio FAD */
static uint32_t disc_end(const Disc *d) { return d ? d->leadout - 1 : CD_FAD_LBA0; }

/* a data sector at fad reaches the CD device output */
static void sector_in(CdState *c, const Disc *d)
{
    uint8_t raw[2352];
    char err[128];
    int t;
    if (disc_read_raw(d, c->fad, raw, &t, err, sizeof err)) memset(raw, 0, sizeof raw);
    uint8_t dest = CD_NONE;
    if (c->cd_conn < CD_SELECTORS) {
        int s = alloc_sector(c);
        if (s >= 0) {
            CdSector *x = &c->sect[s];
            memcpy(x->data, raw, sizeof raw);
            x->fad = c->fad;
            if (raw[15] == 2) {
                x->fn = raw[16]; x->cn = raw[17]; x->sm = raw[18]; x->ci = raw[19];
                x->form2 = (raw[18] & CD_SM_FORM2) != 0;
            }
            dest = route(c, (unsigned)s, c->cd_conn);
        }
    }
    c->last_buf = dest;
    set_hirq(c, CD_CSCT);
}

/* the end of the play range has been passed */
static void play_end(CdState *c)
{
    if (c->max_repeat == 0x0F || c->repeat < c->max_repeat) {
        if (c->repeat < 0x0E) c->repeat++;
        c->fad = c->play_start;
        return;
    }
    enter_pause(c);
    if (c->file_read) { c->file_read = 0; set_hirq(c, CD_EFLS); }
    set_hirq(c, CD_PEND);
}

/* a directory read by the file system has ended */
static void dir_done(CdState *c, const Disc *d)
{
    enter_pause(c);
    c->fs_busy = 0;
    if (cd_fs_load(c, d, c->fs_new_lsn, c->fs_new_size, c->fs_new_first)) c->fs_valid = 0;
    set_hirq(c, CD_EFLS);
}

static void drive_cycle(CdState *c, const Disc *d)
{
    uint32_t period = CD_TICK_IDLE;
    switch (c->todo) {
    case CD_DO_TOC:
        if (c->wait_ticks) c->wait_ticks--;
        if (!c->wait_ticks) {
            if (c->has_disc) {
                c->fad = CD_FAD_LBA0;
                c->report_valid = 1;
                enter_pause(c);
            } else {
                c->status = CD_NODISC;
                c->todo = CD_DO_IDLE;
            }
        } else period = CD_TICK_2X;
        break;
    case CD_DO_SEEK:
        if (c->wait_ticks) c->wait_ticks--;
        if (c->wait_ticks) { period = CD_TICK_2X; break; }
        c->fad = c->seek_target;             /* already so, except in older saved states */
        if (c->then == CD_THEN_PAUSE) { enter_pause(c); break; }
        c->status = CD_PLAY;
        c->todo = CD_DO_READ;
        period = read_period(c, d, c->fad);
        break;
    case CD_DO_READ: {
        if (c->then == CD_THEN_DIR) {
            /* the file system reads the directory sectors */
            if (c->fad > c->play_end) { dir_done(c, d); break; }
            c->fad++;
            c->is_data = 1;
            period = CD_TICK_2X;
            if (c->fad > c->play_end) { dir_done(c, d); period = CD_TICK_IDLE; }
            break;
        }
        if (c->fad > c->play_end || c->fad >= (d ? d->leadout : 0)) {
            play_end(c);
            if (c->todo != CD_DO_READ) break;
        }
        if (is_audio(d, c->fad)) {
            char err[128];
            int t;
            if (disc_read_raw(d, c->fad, c->audio, &t, err, sizeof err)) memset(c->audio, 0, sizeof c->audio);
            c->audio_pos = 0;
            c->is_data = 0;
            c->status = CD_PLAY;
            period = CD_TICK_1X;
            c->fad++;
            break;
        }
        c->audio_pos = 588;
        if (c->cd_conn < CD_SELECTORS && !sectors_free(c)) {
            /* buffer full: wait (paused) until a sector is freed */
            if (!c->buffer_wait) set_hirq(c, CD_BFUL);
            c->buffer_wait = 1;
            c->status = CD_PAUSE;
            period = read_period(c, d, c->fad);
            break;
        }
        c->buffer_wait = 0;
        c->status = CD_PLAY;
        c->is_data = 1;
        sector_in(c, d);
        c->fad++;
        period = read_period(c, d, c->fad);
        if (c->fad > c->play_end) {
            play_end(c);
            if (c->todo != CD_DO_READ) period = CD_TICK_IDLE;
        }
        break;
    }
    case CD_DO_SCAN:
        if (c->scan_dir) c->fad = c->fad > CD_FAD_LBA0 + CD_SCAN_STEP ? c->fad - CD_SCAN_STEP : CD_FAD_LBA0;
        else c->fad = c->fad + CD_SCAN_STEP <= disc_end(d) ? c->fad + CD_SCAN_STEP : disc_end(d);
        period = CD_TICK_2X;
        break;
    default:
        if (c->status == CD_PAUSE && c->standby_s &&
            c->now - c->pause_since >= (uint64_t)c->standby_s * 44100u)
            c->status = CD_STANDBY;
        break;
    }
    c->tick_at = c->now + period;
    /* the periodic response */
    if (!c->cmd_pending && !c->resp_unread) {
        uint8_t st = (uint8_t)(drive_status(c) | CD_ST_PERI | (c->xfer != CD_X_NONE ? CD_ST_DTREQ : 0));
        report(c, d, st, c->cr);
        set_hirq(c, CD_SCDQ);
    }
}

/* ---- commands ---- */

/* a play/seek position: bit 23 FAD, else track << 8 | index */
static int position(const Disc *d, uint32_t v, int end, uint32_t *fad)
{
    if (!d || !d->ntracks) return 0;
    if (v & 0x800000u) { *fad = v & 0x7FFFFFu; return 1; }
    unsigned tno = (v >> 8) & 0xFF, idx = v & 0xFF;
    int first = 1, last = d->ntracks;
    if (tno == 0) tno = end ? (unsigned)last : (unsigned)first;
    if ((int)tno < first) tno = (unsigned)first;
    if ((int)tno > last) tno = (unsigned)last;
    const DiscTrack *t = &d->track[tno - 1];
    (void)idx;  /* index 1 only: the track's start, or its last sector */
    *fad = end ? t->end - 1 : t->fad;
    return 1;
}

static void resp_status(CdState *c, const Disc *d, uint8_t flags, uint16_t out[4])
{
    report(c, d, (uint8_t)(drive_status(c) | flags | (c->xfer != CD_X_NONE ? CD_ST_DTREQ : 0)), out);
}

/* A command that answers with data: CR1 is the status with a low byte of
 * 0 (or a value the command puts there), not the report's flags and
 * repeat count. SGL's Get TOC reads CR1:CR2 as one 24-bit word count,
 * so a flags byte there makes it read megabytes (Mednafen and Yabause
 * agree: status << 8). */
static void resp_data(CdState *c, const Disc *d, uint16_t out[4])
{
    resp_status(c, d, 0, out);
    out[0] &= 0xFF00u;
}

static void reject(CdState *c, const Disc *d, uint16_t out[4])
{
    report(c, d, drive_status(c), out);
    out[0] = (uint16_t)(0xFF00u | (out[0] & 0xFF));
}

static void wait_resp(CdState *c, const Disc *d, uint16_t out[4])
{
    report(c, d, (uint8_t)(drive_status(c) | CD_ST_WAIT), out);
}

static void be32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

static void make_toc(const Disc *d, uint8_t *b)
{
    memset(b, 0xFF, 408);
    if (!d) return;
    for (int i = 0; i < d->ntracks; i++) {
        const DiscTrack *t = &d->track[i];
        be32(b + 4 * i, t->fad);
        b[4 * i] = t->type == TRACK_AUDIO ? 0x01 : 0x41;
    }
    uint8_t c1 = d->track[0].type == TRACK_AUDIO ? 0x01 : 0x41;
    uint8_t cl = d->track[d->ntracks - 1].type == TRACK_AUDIO ? 0x01 : 0x41;
    b[396] = c1; b[397] = 1; b[398] = 0; b[399] = 0;
    b[400] = cl; b[401] = (uint8_t)d->ntracks; b[402] = 0; b[403] = 0;
    be32(b + 404, d->leadout);
    b[404] = cl;
}

static void make_subq(const CdState *c, const Disc *d, uint8_t *b)
{
    memset(b, 0, 10);
    int t = track_of(d, c->fad);
    if (t < 0 || !c->report_valid) { memset(b, 0xFF, 10); return; }
    const DiscTrack *tr = &d->track[t];
    uint32_t rel = c->fad >= tr->fad ? c->fad - tr->fad : tr->fad - c->fad;
    b[0] = tr->type == TRACK_AUDIO ? 0x01 : 0x41;
    b[1] = (uint8_t)(t + 1);
    b[2] = c->fad < tr->fad ? 0 : 1;
    b[3] = (uint8_t)(rel >> 16); b[4] = (uint8_t)(rel >> 8); b[5] = (uint8_t)rel;
    b[6] = 0;
    b[7] = (uint8_t)(c->fad >> 16); b[8] = (uint8_t)(c->fad >> 8); b[9] = (uint8_t)c->fad;
}

static void file_info_bytes(const CdFileInfo *f, uint8_t *b)
{
    be32(b, f->fad);
    be32(b + 4, f->size);
    b[8] = f->unit; b[9] = f->gap; b[10] = f->fn; b[11] = f->attr;
}

/* the table entry of file identifier fid, or -1 */
static int fs_entry(const CdState *c, uint32_t fid)
{
    if (!c->fs_valid) return -1;
    if (fid < 2) return (int)fid;
    if (fid >= c->fs_first && fid - c->fs_first < c->fs_count) return (int)(2 + fid - c->fs_first);
    return -1;
}

static void start_dir_read(CdState *c, const Disc *d, uint32_t lsn, uint32_t size, uint32_t first, uint8_t filt)
{
    (void)d;
    c->fs_new_lsn = lsn;
    c->fs_new_size = size;
    c->fs_new_first = first;
    c->fs_filter = filt;
    c->fs_busy = 1;
    c->play_end = lsn + CD_FAD_LBA0 + (size + 2047) / 2048 - 1;
    start_seek(c, lsn + CD_FAD_LBA0, CD_THEN_PLAY);
    c->then = CD_THEN_DIR;
}

static void end_transfer(CdState *c, uint16_t out[4], const Disc *d)
{
    uint32_t words;
    if (c->xfer == CD_X_NONE) words = 0xFFFFFF;
    else words = c->xfer_done < c->xfer_words ? c->xfer_done : c->xfer_words;
    if (c->xfer == CD_X_GETDEL) remove_from(c, c->xfer_part, c->xfer_spos, c->xfer_n, 1);
    if (c->xfer == CD_X_PUT) {
        for (unsigned k = 0; k < c->xfer_n; k++) route(c, c->xfer_sect[k], c->xfer_part);
    }
    uint8_t was = c->xfer;
    c->xfer = CD_X_NONE;
    c->xfer_words = c->xfer_done = 0;
    report(c, d, drive_status(c), out);
    out[0] = (uint16_t)((out[0] & 0xFF00u) | ((words >> 16) & 0xFF));
    out[1] = (uint16_t)words;
    out[2] = out[3] = 0;
    if (was == CD_X_GET || was == CD_X_GETDEL || was == CD_X_PUT) set_hirq(c, CD_EHST);
    c->hirq &= (uint16_t)~CD_DRDY;
    update_irq(c);
}

static void execute(CdState *c, const Disc *d)
{
    uint16_t *in = c->cmd, out[4];
    uint8_t op = (uint8_t)(in[0] >> 8), lo = (uint8_t)in[0];
    uint16_t flags = 0;
    uint32_t p24a = ((uint32_t)lo << 16) | in[1];           /* CR1 low : CR2 */
    uint32_t p24b = ((uint32_t)(in[2] & 0xFF) << 16) | in[3]; /* CR3 low : CR4 */
    uint8_t hi3 = (uint8_t)(in[2] >> 8);
    int busy_drive = c->status == CD_OPEN || c->status == CD_NODISC || c->todo == CD_DO_TOC;

    switch (op) {
    case 0x00: resp_status(c, d, 0, out); break;
    case 0x01:
        resp_data(c, d, out);
        out[1] = 0x0002; out[2] = 0x0000; out[3] = 0x0600;      /* CR4: drive version (Mednafen) */
        break;
    case 0x02:
        if (busy_drive || c->xfer != CD_X_NONE) { wait_resp(c, d, out); break; }
        make_toc(d, c->xbuf);
        c->xfer = CD_X_TOC; c->xfer_words = 204; c->xfer_done = 0;
        resp_data(c, d, out);
        out[1] = 204; out[2] = out[3] = 0;
        flags |= CD_DRDY;
        break;
    case 0x03:
        if (busy_drive) { wait_resp(c, d, out); break; }
        resp_data(c, d, out);
        out[1] = 0;
        if (lo == 0) { out[2] = (uint16_t)(0x0100u | ((d->leadout >> 16) & 0xFF)); out[3] = (uint16_t)d->leadout; }
        /* session 1 starts at 0, not at FAD 150: SGL's GFS adds 150 to
         * it to find the volume descriptor (Mednafen and Yabause agree) */
        else if (lo == 1) { out[2] = 0x0100; out[3] = 0; }
        else { out[2] = 0xFFFF; out[3] = 0xFFFF; }
        break;
    case 0x04: {
        if (lo != 0xFF && (lo & 0x01)) {
            soft_reset(c);
            flags |= CD_ESEL;
        }
        if (lo != 0xFF && !(lo & 0x80)) c->speed1x = (lo & 0x10) != 0;
        if (in[1] != 0xFFFF) c->standby_s = in[1] ? in[1] : 180;
        if (c->tray_open) {
            c->tray_open = 0;
            c->status = CD_BUSY;
            c->todo = CD_DO_TOC;
            c->wait_ticks = CD_TOC_TICKS;
            c->report_valid = 0;
            c->tick_at = c->now + CD_TICK_2X;
        } else if (!(lo != 0xFF && (lo & 0x01)) && c->has_disc && c->todo != CD_DO_TOC) {
            /* a drive command: the drive pauses where it is */
            if (c->status != CD_STANDBY || c->report_valid) enter_pause(c);
            else { c->fad = CD_FAD_LBA0; c->report_valid = 1; enter_pause(c); }
            c->tick_at = c->now + CD_TICK_IDLE;
        }
        report(c, d, CD_BUSY, out);
        break;
    }
    case 0x05:
        c->tray_open = 1;
        c->status = CD_OPEN;
        c->todo = CD_DO_IDLE;
        c->report_valid = 0;
        c->fs_valid = 0;
        c->fs_busy = 0;
        c->file_read = 0;
        c->auth = 0;
        c->audio_pos = 588;
        c->tick_at = c->now + CD_TICK_IDLE;
        report(c, d, CD_BUSY, out);
        flags |= CD_DCHG | CD_EFLS;
        break;
    case 0x06:
        end_transfer(c, out, d);
        break;
    case 0x10: {
        if (!c->has_disc || c->tray_open) { wait_resp(c, d, out); break; }
        uint32_t s = p24a, e = p24b;
        uint8_t mode = hi3;
        if (s != 0xFFFFFF && e != 0xFFFFFF && s && e && ((s ^ e) & 0x800000u)) { reject(c, d, out); break; }
        int changed = 0;
        if (s != 0xFFFFFF) {
            uint32_t f;
            if (!position(d, s, 0, &f)) { reject(c, d, out); break; }
            if (f < CD_FAD_LBA0) f = CD_FAD_LBA0;
            c->play_start = f;
            changed = 1;
        }
        if (e != 0xFFFFFF) {
            uint32_t f;
            if (e & 0x800000u) {
                uint32_t n = e & 0x7FFFFFu;
                f = n ? c->play_start + n - 1 : disc_end(d);
            } else if (!position(d, e, 1, &f)) { reject(c, d, out); break; }
            if (f > disc_end(d)) f = disc_end(d);
            c->play_end = f;
            changed = 1;
        }
        if (mode != 0x7F && mode != 0xFF) {
            if ((mode & 0x0F) != (c->max_repeat & 0x0F) || changed) c->repeat = 0;
            c->max_repeat = mode & 0x0F;
        } else if (changed) c->repeat = 0;
        c->file_read = 0;
        int move = s != 0xFFFFFF && !(mode != 0x7F && mode != 0xFF && (mode & 0x80));
        if (move || c->status == CD_STANDBY) start_seek(c, c->play_start, CD_THEN_PLAY);
        else if (c->fad >= c->play_start && c->fad <= c->play_end) {
            c->then = CD_THEN_PLAY;
            if (c->todo != CD_DO_SEEK) {     /* a seek on its way goes on */
                c->status = CD_PLAY; c->todo = CD_DO_READ;
                c->tick_at = c->now + read_period(c, d, c->fad);
            }
        } else { enter_pause(c); flags |= CD_PEND; }
        report(c, d, CD_BUSY, out);
        break;
    }
    case 0x11: {
        if (!c->has_disc || c->tray_open) { wait_resp(c, d, out); break; }
        c->file_read = 0;
        if (p24a == 0xFFFFFF) { enter_pause(c); c->audio_pos = 588; }
        else if (p24a == 0) {
            c->status = CD_STANDBY; c->todo = CD_DO_IDLE; c->report_valid = 0; c->audio_pos = 588;
        } else {
            uint32_t f;
            if (!position(d, p24a, 0, &f)) { reject(c, d, out); break; }
            start_seek(c, f, CD_THEN_PAUSE);
        }
        c->tick_at = c->now + (c->todo == CD_DO_SEEK ? CD_TICK_2X : CD_TICK_IDLE);
        report(c, d, CD_BUSY, out);
        break;
    }
    case 0x12:
        if (!c->has_disc || c->tray_open || lo > 1) { reject(c, d, out); break; }
        c->file_read = 0;
        c->scan_dir = lo;
        c->is_data = 0;
        c->status = CD_SCAN; c->todo = CD_DO_SCAN; c->audio_pos = 588;
        c->tick_at = c->now + CD_TICK_2X;
        report(c, d, CD_BUSY, out);
        break;
    case 0x20:
        if (lo == 0) {
            if (c->xfer != CD_X_NONE) { wait_resp(c, d, out); break; }
            make_subq(c, d, c->xbuf);
            c->xfer = CD_X_SUBQ; c->xfer_words = 5; c->xfer_done = 0;
            resp_data(c, d, out);
            out[1] = 5; out[2] = 0; out[3] = 0;
            flags |= CD_DRDY;
        } else if (lo == 1) wait_resp(c, d, out);
        else reject(c, d, out);
        break;
    case 0x30:
        if (hi3 >= CD_SELECTORS && hi3 != CD_NONE) { reject(c, d, out); break; }
        c->cd_conn = hi3;
        resp_status(c, d, 0, out);
        flags |= CD_ESEL;
        break;
    case 0x31: resp_data(c, d, out); out[1] = 0; out[2] = (uint16_t)(c->cd_conn << 8); out[3] = 0; break;
    case 0x32: resp_data(c, d, out); out[1] = 0; out[2] = (uint16_t)(c->last_buf << 8); out[3] = 0; break;
    case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: case 0x45: case 0x46: case 0x47: {
        if (hi3 >= CD_SELECTORS) { reject(c, d, out); break; }
        CdFilter *f = &c->filter[hi3];
        resp_status(c, d, 0, out);
        switch (op) {
        case 0x40: f->fad = p24a; f->range = p24b; flags |= CD_ESEL; break;
        case 0x41:
            out[0] = (uint16_t)((out[0] & 0xFF00u) | ((f->fad >> 16) & 0xFF)); out[1] = (uint16_t)f->fad;
            out[2] = (uint16_t)(hi3 << 8 | ((f->range >> 16) & 0xFF)); out[3] = (uint16_t)f->range;
            break;
        case 0x42:
            f->cn = lo; f->smmask = (uint8_t)(in[1] >> 8); f->cimask = (uint8_t)in[1];
            f->fn = (uint8_t)in[2]; f->smval = (uint8_t)(in[3] >> 8); f->cival = (uint8_t)in[3];
            flags |= CD_ESEL;
            break;
        case 0x43:
            out[0] = (uint16_t)((out[0] & 0xFF00u) | f->cn);
            out[1] = (uint16_t)(f->smmask << 8 | f->cimask);
            out[2] = (uint16_t)(hi3 << 8 | f->fn);
            out[3] = (uint16_t)(f->smval << 8 | f->cival);
            break;
        case 0x44:
            if (lo & 0x80) filter_init_cond(f);
            else f->mode = lo & 0x7F;    /* kept as written (plans/20) */
            flags |= CD_ESEL;
            break;
        case 0x45: out[0] = (uint16_t)((out[0] & 0xFF00u) | f->mode); out[1] = out[3] = 0; out[2] = (uint16_t)(hi3 << 8); break;
        case 0x46: {
            uint8_t t = (uint8_t)(in[1] >> 8), fl = (uint8_t)in[1];
            if (((lo & 1) && t >= CD_SELECTORS && t != CD_NONE) || ((lo & 2) && fl >= CD_SELECTORS && fl != CD_NONE)) {
                reject(c, d, out); break;
            }
            if (lo & 1) f->true_conn = t;
            if (lo & 2) f->false_conn = fl;
            flags |= CD_ESEL;
            break;
        }
        case 0x47: out[0] &= 0xFF00u; out[1] = (uint16_t)(f->true_conn << 8 | f->false_conn); out[2] = (uint16_t)(hi3 << 8); out[3] = 0; break;
        }
        break;
    }
    case 0x48:
        if (lo == 0) {
            if (hi3 >= CD_SELECTORS) { reject(c, d, out); break; }
            clear_partition(c, hi3);
        } else reset_selectors(c, lo);
        resp_status(c, d, 0, out);
        flags |= CD_ESEL;
        break;
    case 0x50:
        resp_data(c, d, out);
        out[1] = c->free_n; out[2] = (uint16_t)(CD_SELECTORS << 8); out[3] = CD_SECTORS;
        break;
    case 0x51:
        if (hi3 >= CD_SELECTORS) { reject(c, d, out); break; }
        resp_data(c, d, out);
        out[1] = 0; out[2] = 0; out[3] = c->part_n[hi3];
        break;
    case 0x52: {
        unsigned pos, n;
        if (hi3 >= CD_SELECTORS) { reject(c, d, out); break; }
        if (!range_of(c, hi3, in[1], in[3], &pos, &n)) { wait_resp(c, d, out); break; }
        c->act_size = words_of(c, hi3, pos, n);
        resp_status(c, d, 0, out);
        flags |= CD_ESEL;
        break;
    }
    case 0x53:
        resp_status(c, d, 0, out);
        out[0] = (uint16_t)((out[0] & 0xFF00u) | ((c->act_size >> 16) & 0xFF));
        out[1] = (uint16_t)c->act_size; out[2] = out[3] = 0;
        break;
    case 0x54: {
        unsigned pos, n;
        if (hi3 >= CD_SELECTORS || !range_of(c, hi3, in[1] & 0xFF, 1, &pos, &n)) { reject(c, d, out); break; }
        const CdSector *x = &c->sect[c->part[hi3][pos]];
        resp_status(c, d, 0, out);
        out[0] = (uint16_t)((out[0] & 0xFF00u) | ((x->fad >> 16) & 0xFF));
        out[1] = (uint16_t)x->fad;
        out[2] = (uint16_t)(x->fn << 8 | x->cn);
        out[3] = (uint16_t)(x->sm << 8 | x->ci);
        break;
    }
    case 0x55: {
        unsigned pos, n;
        if (hi3 >= CD_SELECTORS) { reject(c, d, out); break; }
        c->search_part = hi3;
        c->search_pos = 0xFFFF;
        c->search_fad = 0;
        if (range_of(c, hi3, in[1], 0xFFFF, &pos, &n)) {
            for (unsigned k = pos; k < pos + n; k++) {
                uint32_t f = c->sect[c->part[hi3][k]].fad;
                if (f <= p24b && (c->search_pos == 0xFFFF || f > c->search_fad)) { c->search_pos = (uint16_t)k; c->search_fad = f; }
            }
        }
        resp_status(c, d, 0, out);
        flags |= CD_ESEL;
        break;
    }
    case 0x56:
        resp_data(c, d, out);
        out[1] = c->search_pos;
        out[2] = (uint16_t)(c->search_part << 8 | ((c->search_fad >> 16) & 0xFF));
        out[3] = (uint16_t)c->search_fad;
        break;
    case 0x60:
        if ((lo != 0xFF && lo > 3) || ((in[1] >> 8) != 0xFF && (in[1] >> 8) > 3)) { reject(c, d, out); break; }
        if (lo != 0xFF) c->get_len = lo;
        if ((in[1] >> 8) != 0xFF) c->put_len = (uint8_t)(in[1] >> 8);
        resp_status(c, d, 0, out);
        flags |= CD_ESEL;
        break;
    case 0x61: case 0x63: {
        unsigned pos, n;
        if (hi3 >= CD_SELECTORS) { reject(c, d, out); break; }
        if (c->xfer != CD_X_NONE || !range_of(c, hi3, in[1], in[3], &pos, &n)) { wait_resp(c, d, out); break; }
        c->xfer = op == 0x61 ? CD_X_GET : CD_X_GETDEL;
        c->xfer_part = hi3; c->xfer_spos = (uint16_t)pos; c->xfer_n = (uint8_t)n;
        c->xfer_words = words_of(c, hi3, pos, n);
        c->xfer_done = 0;
        resp_status(c, d, 0, out);
        flags |= CD_DRDY;
        break;
    }
    case 0x62: {
        unsigned pos, n;
        if (hi3 >= CD_SELECTORS) { reject(c, d, out); break; }
        if (!range_of(c, hi3, in[1], in[3], &pos, &n)) { wait_resp(c, d, out); break; }
        remove_from(c, hi3, pos, n, 1);
        resp_status(c, d, 0, out);
        flags |= CD_EHST;
        break;
    }
    case 0x64: {
        unsigned n = in[3];
        if (hi3 >= CD_SELECTORS) { reject(c, d, out); break; }
        if (c->xfer != CD_X_NONE || !n || n > c->free_n) { wait_resp(c, d, out); flags |= CD_EHST; break; }
        static const unsigned len[4] = { 2048, 2336, 2340, 2352 };
        for (unsigned k = 0; k < n; k++) c->xfer_sect[k] = (uint8_t)alloc_sector(c);
        c->xfer = CD_X_PUT;
        c->xfer_part = hi3; c->xfer_n = (uint8_t)n;
        c->xfer_words = n * len[c->put_len] / 2;
        c->xfer_done = 0;
        resp_status(c, d, 0, out);
        flags |= CD_DRDY;
        break;
    }
    case 0x65: case 0x66: {
        unsigned pos, n;
        if (hi3 >= CD_SELECTORS || lo >= CD_SELECTORS) { reject(c, d, out); break; }
        if (!range_of(c, hi3, in[1], in[3], &pos, &n)) { wait_resp(c, d, out); break; }
        if (op == 0x65 && n > c->free_n) {
            c->copy_err = 1;
        } else {
            uint8_t list[CD_SECTORS];
            memcpy(list, &c->part[hi3][pos], n);
            if (op == 0x66) remove_from(c, hi3, pos, n, 0);
            for (unsigned k = 0; k < n; k++) {
                unsigned s = list[k];
                if (op == 0x65) {
                    int t = alloc_sector(c);
                    memcpy(&c->sect[t], &c->sect[s], sizeof c->sect[t]);
                    s = (unsigned)t;
                }
                route(c, s, lo);
            }
            c->copy_err = 0;
        }
        resp_status(c, d, 0, out);
        flags |= CD_ECPY;
        break;
    }
    case 0x67:
        resp_status(c, d, 0, out);
        out[0] = (uint16_t)((out[0] & 0xFF00u) | c->copy_err);
        out[1] = out[2] = out[3] = 0;
        break;
    case 0x70: case 0x71: {
        uint32_t fid = p24b;
        if (busy_drive || hi3 >= CD_SELECTORS) { reject(c, d, out); break; }
        if (c->fs_busy) { wait_resp(c, d, out); break; }
        uint32_t lsn, size, first = 2;
        if (op == 0x70) {
            if (fid == 0xFFFFFF) {
                if (cd_fs_root(d, &lsn, &size)) { reject(c, d, out); break; }
            } else {
                int e = fs_entry(c, fid);
                if (e < 0 || !(c->fs[e].attr & 0x82)) { reject(c, d, out); break; }
                lsn = c->fs[e].fad - CD_FAD_LBA0;
                size = c->fs[e].size;
            }
        } else {
            if (!c->fs_valid) {
                if (cd_fs_root(d, &lsn, &size)) { reject(c, d, out); break; }
            } else { lsn = c->fs_dir_lsn; size = c->fs_dir_size; }
            first = fid < 2 ? 2 : fid;
        }
        c->file_read = 0;
        start_dir_read(c, d, lsn, size, first, hi3);
        report(c, d, CD_BUSY, out);
        break;
    }
    case 0x72:
        if (!c->fs_valid || c->fs_busy) { reject(c, d, out); break; }
        resp_data(c, d, out);
        out[1] = c->fs_count;
        out[2] = (uint16_t)(c->fs_end << 8 | ((c->fs_first >> 16) & 0xFF));
        out[3] = (uint16_t)c->fs_first;
        break;
    case 0x73: {
        uint32_t fid = p24b;
        if (!c->fs_valid || c->fs_busy) { reject(c, d, out); break; }
        if (c->xfer != CD_X_NONE) { wait_resp(c, d, out); break; }
        unsigned n;
        if (fid == 0xFFFFFF) {
            n = c->fs_count;
            for (unsigned k = 0; k < n; k++) file_info_bytes(&c->fs[2 + k], c->xbuf + 12 * k);
        } else {
            int e = fs_entry(c, fid);
            if (e < 0) { reject(c, d, out); break; }
            n = 1;
            file_info_bytes(&c->fs[e], c->xbuf);
        }
        c->xfer = CD_X_FILEINFO; c->xfer_words = 6 * n; c->xfer_done = 0;
        resp_data(c, d, out);
        out[1] = (uint16_t)(6 * n); out[2] = out[3] = 0;
        flags |= CD_DRDY;
        break;
    }
    case 0x74: {
        uint32_t fid = p24b, off = p24a;
        int e = fs_entry(c, fid);
        if (busy_drive || hi3 >= CD_SELECTORS || e < 0) { reject(c, d, out); break; }
        if (c->fs_busy) { wait_resp(c, d, out); break; }
        const CdFileInfo *fi = &c->fs[e];
        uint32_t nsec = (fi->size + 2047) / 2048;
        if (!nsec) nsec = 1;
        if (off >= nsec) { reject(c, d, out); break; }
        CdFilter *f = &c->filter[hi3];
        filter_init_cond(f);
        f->fad = fi->fad + off;
        f->range = nsec - off;
        f->mode = 0x40;
        if (fi->attr & 0x08) { f->fn = fi->fn; f->mode |= 0x01; }
        f->true_conn = hi3;
        f->false_conn = CD_NONE;
        clear_partition(c, hi3);
        c->cd_conn = hi3;
        c->play_start = fi->fad + off;
        c->play_end = fi->fad + nsec - 1;
        c->max_repeat = c->repeat = 0;
        start_seek(c, c->play_start, CD_THEN_PLAY);
        c->file_read = 1;
        report(c, d, CD_BUSY, out);
        break;
    }
    case 0x75:
        if (c->file_read || c->fs_busy) {
            if (c->fs_busy) c->fs_valid = 0;
            c->file_read = 0;
            c->fs_busy = 0;
            if (c->status != CD_OPEN && c->status != CD_NODISC && c->status != CD_STANDBY) enter_pause(c);
            c->audio_pos = 588;
        }
        resp_status(c, d, 0, out);
        flags |= CD_EFLS;
        break;
    case 0xE0:
        if (in[1] == 1) {
            /* the MPEG card: the check ends with MPED whether or not a card
             * is there (Mednafen cdb.c); there is none, so it never passes */
            resp_status(c, d, 0, out);
            flags |= CD_MPED;
            break;
        }
        if (in[1] != 0) { reject(c, d, out); break; }
        c->auth = c->has_disc && !c->tray_open;
        resp_status(c, d, 0, out);
        flags |= CD_EFLS;
        break;
    case 0xE1: {
        resp_data(c, d, out);
        if (in[1] != 0) { out[1] = 0; out[2] = out[3] = 0; break; }   /* MPEG card: not authenticated */
        uint8_t ip[2048];
        int sat = c->auth && d && cd_user_data(d, 0, ip) == 0 && !memcmp(ip, "SEGA SEGASATURN ", 16);
        out[1] = (uint16_t)(sat ? 4 : 0); out[2] = out[3] = 0;
        break;
    }
    default:
        if (op >= 0x90 && op <= 0xAF) {
            /* MPEG card commands with no card: every one is refused, with
             * MPCM; software asks them to find out whether a card is there
             * (Mednafen mpeg.c), so they are not counted as refused below */
            out[0] = 0xFF00u; out[1] = out[2] = out[3] = 0xFFFFu;
            flags |= CD_MPCM;
            break;
        }
        reject(c, d, out);
        break;
    }
    /* The answer to a command that moves the pickup has the old position;
     * from then on the drive reports where it is going, not where it was
     * (Mednafen's cdb.c, plans/23). Virtua Racing takes a position past the
     * end of its file for the end of the read. */
    if (c->todo == CD_DO_SEEK) { c->fad = c->seek_target; c->report_valid = 1; }
    /* step 14: refused commands are counted for the black-screen report */
    if ((out[0] & 0xFF00u) == 0xFF00u && !(op >= 0x90 && op <= 0xAF)) {
        if (!c->rejects) c->first_reject = op;
        c->rejects++;
        c->last_reject = op;
    }
    memcpy(c->cr, out, sizeof c->cr);
    c->resp_unread = 1;
    set_hirq(c, (uint16_t)(CD_CMOK | flags));
}

/* ---- registers ---- */

uint16_t cd_read(CdState *c, const Disc *d, uint32_t off)
{
    (void)d;
    switch (off & 0x3Cu) {
    case CD_R_HIRQ: return c->hirq;
    case CD_R_MASK: return c->mask;
    case CD_R_CR1: return c->cr[0];
    case CD_R_CR2: return c->cr[1];
    case CD_R_CR3: return c->cr[2];
    case CD_R_CR4: c->resp_unread = 0; return c->cr[3];
    default: return 0;
    }
}

void cd_write(CdState *c, const Disc *d, uint32_t off, uint16_t v)
{
    (void)d;
    switch (off & 0x3Cu) {
    case CD_R_HIRQ: c->hirq &= v; update_irq(c); break;
    case CD_R_MASK: c->mask = v; update_irq(c); break;
    case CD_R_CR1: c->cmd[0] = v; break;
    case CD_R_CR2: c->cmd[1] = v; break;
    case CD_R_CR3: c->cmd[2] = v; break;
    case CD_R_CR4:
        c->cmd[3] = v;
        c->cmd_pending = 1;
        c->resp_at = c->now + CD_RESP_SAMPLES;
        c->hirq &= (uint16_t)~CD_CMOK;
        update_irq(c);
        break;
    default: break;
    }
}

/* the sector and byte offset of transfer word w (get transfers) */
static const uint8_t *get_word_ptr(const CdState *c, uint32_t w)
{
    for (unsigned k = 0; k < c->xfer_n; k++) {
        const CdSector *x = &c->sect[c->part[c->xfer_part][c->xfer_spos + k]];
        unsigned off, len;
        sector_span(x, c->get_len, &off, &len);
        if (w < len / 2) return x->data + off + 2 * w;
        w -= len / 2;
    }
    return NULL;
}

uint16_t cd_data_read(CdState *c)
{
    uint16_t v = 0;
    if (c->xfer_done < c->xfer_words) {
        const uint8_t *p = NULL;
        switch (c->xfer) {
        case CD_X_TOC: case CD_X_SUBQ: case CD_X_FILEINFO: p = c->xbuf + 2 * c->xfer_done; break;
        case CD_X_GET: case CD_X_GETDEL: p = get_word_ptr(c, c->xfer_done);
            break;
        default: break;
        }
        if (p) v = (uint16_t)(p[0] << 8 | p[1]);
    }
    if (c->xfer != CD_X_NONE && c->xfer != CD_X_PUT) c->xfer_done++;
    return v;
}

void cd_data_write(CdState *c, uint16_t v)
{
    if (c->xfer != CD_X_PUT) return;
    static const unsigned len[4] = { 2048, 2336, 2340, 2352 };
    static const unsigned off[4] = { 16, 16, 12, 0 };
    unsigned per = len[c->put_len] / 2;
    uint32_t w = c->xfer_done++;
    if (w >= c->xfer_words) return;
    CdSector *x = &c->sect[c->xfer_sect[w / per]];
    uint8_t *p = x->data + off[c->put_len] + 2 * (w % per);
    p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v;
}

/* ---- time ---- */

void cd_sample(CdState *c, const Disc *d, int16_t exts[2])
{
    c->now++;
    if (c->cmd_pending && c->now >= c->resp_at) {
        c->cmd_pending = 0;
        execute(c, d);
    }
    if (c->now >= c->tick_at) drive_cycle(c, d);
    /* CD audio */
    if (c->audio_pos < 588) {
        const uint8_t *p = c->audio + 4 * c->audio_pos++;
        c->audio_out[0] = (int16_t)(uint16_t)(p[0] | p[1] << 8);
        c->audio_out[1] = (int16_t)(uint16_t)(p[2] | p[3] << 8);
    } else {
        c->audio_out[0] = c->audio_out[1] = 0;
    }
    exts[0] = c->audio_out[0];
    exts[1] = c->audio_out[1];
}

uint64_t cd_next(const CdState *c)
{
    uint64_t t = c->tick_at;
    if (c->cmd_pending && c->resp_at < t) t = c->resp_at;
    return t;
}

void cd_reset(CdState *c, int has_disc)
{
    memset(c, 0, sizeof *c);
    soft_reset(c);
    c->hirq = CD_HIRQ_RESET;
    c->cr[0] = 0x0043; c->cr[1] = 0x4442; c->cr[2] = 0x4C4F; c->cr[3] = 0x434B;  /* "\0CDBLOCK" */
    c->resp_unread = 1;
    c->has_disc = (uint8_t)(has_disc != 0);
    c->status = CD_BUSY;
    c->todo = CD_DO_TOC;
    c->wait_ticks = CD_TOC_TICKS;
    c->audio_pos = 588;
    c->tick_at = CD_TICK_2X;
}

void cd_hle_ready(CdState *c, const Disc *d)
{
    uint64_t now = c->now;
    cd_reset(c, d != NULL);
    c->now = now;
    if (d) {
        c->fad = CD_FAD_LBA0;
        c->report_valid = 1;
        enter_pause(c);
        c->auth = 1;
        /* The BIOS has seen the disc, so "disc changed" is no longer
         * pending. SGL's GFS_Init reads that flag as a tray opening and
         * gives up with GFS_ERR -13 (Sweeper Squad). */
        c->hirq &= (uint16_t)~CD_DCHG;
    } else {
        c->status = CD_NODISC;
        c->todo = CD_DO_IDLE;
    }
    c->resp_unread = 0;
    report(c, d, (uint8_t)(c->status | CD_ST_PERI), c->cr);
    c->tick_at = now + CD_TICK_IDLE;
}
