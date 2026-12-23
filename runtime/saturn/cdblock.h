/* The CD block, high level: the host registers, the commands, the drive,
 * the 24 selectors (filters and buffer partitions), the 200-sector
 * buffer, data transfers, the CD block file system and CD audio.
 * See plans/10-cd-block.md.
 *
 * Time is counted in SCSP samples (44.1 kHz): the machine calls
 * cd_sample once at every sample boundary, before the SCSP makes that
 * sample, and cd_sample gives the CD audio sample for the SCSP's EXTS
 * inputs. All state is plain data (compared by the test harness); the
 * disc image is a host device passed in (NULL: no disc).
 */
#ifndef CDBLOCK_H
#define CDBLOCK_H

#include <stdint.h>
#include "../disc/disc.h"

#define CD_SECTORS   200u          /* buffer sectors */
#define CD_SELECTORS 24u
#define CD_NONE      0xFFu         /* no filter / partition / sector */

/* HIRQ bits */
#define CD_CMOK 0x0001u
#define CD_DRDY 0x0002u
#define CD_CSCT 0x0004u
#define CD_BFUL 0x0008u
#define CD_PEND 0x0010u
#define CD_DCHG 0x0020u
#define CD_ESEL 0x0040u
#define CD_EHST 0x0080u
#define CD_ECPY 0x0100u
#define CD_EFLS 0x0200u
#define CD_SCDQ 0x0400u
#define CD_MPED 0x0800u
#define CD_MPCM 0x1000u
#define CD_HIRQ_RESET 0x0BE1u

/* drive status codes and status byte flags */
enum { CD_BUSY, CD_PAUSE, CD_STANDBY, CD_PLAY, CD_SEEK, CD_SCAN, CD_OPEN, CD_NODISC,
       CD_RETRY, CD_ERROR, CD_FATAL };
#define CD_ST_WAIT   0x80u
#define CD_ST_DTREQ  0x40u
#define CD_ST_PERI   0x20u
#define CD_ST_REJECT 0xFFu

/* timing in samples (plans/10-cd-block.md, rules) */
#define CD_RESP_SAMPLES   3u
#define CD_TICK_2X        294u
#define CD_TICK_1X        588u
#define CD_TICK_IDLE      735u
#define CD_SEEK_TICKS     16u
#define CD_SEEK_PER       2000u
#define CD_TOC_TICKS      50u
#define CD_SCAN_STEP      10u

/* register offsets in the 0x05890000 block (offset & 0x3F) */
#define CD_R_HIRQ  0x08u
#define CD_R_MASK  0x0Cu
#define CD_R_CR1   0x18u
#define CD_R_CR2   0x1Cu
#define CD_R_CR3   0x20u
#define CD_R_CR4   0x24u

typedef struct {
    uint8_t  data[2352];          /* the whole sector */
    uint32_t fad;
    uint8_t  fn, cn, sm, ci;      /* subheader (0 for mode 1) */
    uint8_t  used, form2, pad[2];
} CdSector;

typedef struct {
    uint32_t fad, range;          /* FAD range: fad .. fad + range - 1 */
    uint8_t  mode;                /* bit 0 FN, 1 CN, 2 SM, 3 CI, 4 reverse, 6 range */
    uint8_t  fn, cn, smmask, smval, cimask, cival;
    uint8_t  true_conn, false_conn;
    uint8_t  pad[3];
} CdFilter;

typedef struct {
    uint32_t fad, size;
    uint8_t  unit, gap, fn, attr;
} CdFileInfo;

/* what a drive cycle does */
enum { CD_DO_IDLE, CD_DO_TOC, CD_DO_SEEK, CD_DO_READ, CD_DO_SCAN };
/* what happens when a seek ends */
enum { CD_THEN_PAUSE, CD_THEN_PLAY, CD_THEN_DIR };
/* data transfers */
enum { CD_X_NONE, CD_X_TOC, CD_X_SUBQ, CD_X_GET, CD_X_GETDEL, CD_X_PUT, CD_X_FILEINFO };

typedef struct {
    /* registers */
    uint16_t hirq, mask;
    uint16_t cr[4];               /* what the host reads */
    uint16_t cmd[4];              /* what the host wrote */
    uint8_t  irq_line;            /* (hirq & mask) != 0 */
    uint8_t  irq_edge;            /* a rising edge not yet given to the SCU */
    uint8_t  cmd_pending;         /* a command waits for its response */
    uint8_t  resp_unread;         /* a response not yet read (CR4) */
    uint64_t now;                 /* sample boundaries seen */
    uint64_t resp_at;             /* when the pending command answers */
    uint64_t tick_at;             /* the next drive cycle */

    /* drive */
    uint8_t  has_disc, tray_open, status, todo;
    uint8_t  then, speed1x, buffer_wait, report_valid;
    uint8_t  max_repeat, repeat, scan_dir, fs_busy;
    uint32_t fad;                 /* pickup position */
    uint32_t play_start, play_end;/* inclusive */
    uint32_t seek_target;
    uint32_t wait_ticks;          /* cycles left of a seek or TOC read */
    uint32_t standby_s;           /* seconds of PAUSE before STANDBY */
    uint64_t pause_since;         /* sample count when PAUSE began */
    uint8_t  file_read;           /* a Read File is playing (EFLS at its end) */
    uint8_t  auth;
    uint8_t  is_data;             /* the last sector played was data (the report's 0x80) */
    uint8_t  pad0;

    /* CD audio: the sector being played */
    uint8_t  audio[2352];
    uint16_t audio_pos;           /* samples of it played (588 = none left) */
    int16_t  audio_out[2];

    /* selectors */
    CdFilter filter[CD_SELECTORS];
    uint8_t  part[CD_SELECTORS][CD_SECTORS];   /* sector numbers in order */
    uint8_t  part_n[CD_SELECTORS];
    uint8_t  cd_conn;             /* filter the CD device feeds, or CD_NONE */
    uint8_t  last_buf;            /* partition of the last sector read */
    uint8_t  get_len, put_len;    /* sector length codes 0-3 */
    uint8_t  copy_err;
    uint8_t  free_n;
    uint8_t  search_part, pad1;
    uint16_t search_pos;
    uint32_t search_fad;
    uint32_t act_size;            /* words, "calculate actual size" */
    uint32_t rejects;             /* commands refused (step 14: the report) */
    uint8_t  first_reject, last_reject, pad3[2];   /* their command codes */
    CdSector sect[CD_SECTORS];

    /* data transfer */
    uint8_t  xfer, xfer_part, xfer_n, pad2;
    uint16_t xfer_spos;
    uint32_t xfer_words, xfer_done;
    uint8_t  xfer_sect[CD_SECTORS];/* put: the sectors being written */
    uint8_t  xbuf[3072];           /* TOC, subcode Q, file information */

    /* file system */
    uint8_t  fs_valid, fs_end, fs_filter, fs_then;
    uint16_t fs_count;            /* files held after self and parent */
    uint32_t fs_first;            /* file identifier of the first held file */
    uint32_t fs_dir_lsn, fs_dir_size;    /* current directory */
    uint32_t fs_new_lsn, fs_new_size, fs_new_first; /* being read */
    CdFileInfo fs[256];           /* 0 self, 1 parent, then the held files */
} CdState;

/* Power on (with a disc in or not): signature "CDBLOCK" in CR1-CR4, the
 * drive reading the TOC. */
void cd_reset(CdState *c, int has_disc);
/* As the BIOS leaves it after booting a disc: initialized, drive paused
 * at FAD 150, the periodic response in CR1-CR4. */
void cd_hle_ready(CdState *c, const Disc *d);

/* Register access (off = address & 0x3F of the 0x05890000 block) and the
 * data transfer register. */
uint16_t cd_read(CdState *c, const Disc *d, uint32_t off);
void     cd_write(CdState *c, const Disc *d, uint32_t off, uint16_t v);
uint16_t cd_data_read(CdState *c);
void     cd_data_write(CdState *c, uint16_t v);

/* One sample boundary: the block's time moves on by one sample. The
 * CD audio sample for the SCSP goes to exts[0..1]. */
void     cd_sample(CdState *c, const Disc *d, int16_t exts[2]);

/* The sample count at which the next event (a response, a drive cycle)
 * happens, or UINT64_MAX. */
uint64_t cd_next(const CdState *c);

/* A rising edge of the interrupt output since the last call? */
int      cd_take_edge(CdState *c);

/* the file system (cdblock_fs.c) */
int  cd_fs_root(const Disc *d, uint32_t *lsn, uint32_t *size);
/* Fill c->fs from the directory at lsn (size bytes): self, parent, then
 * up to 254 files from file identifier first. Returns 0, or -1. */
int  cd_fs_load(CdState *c, const Disc *d, uint32_t lsn, uint32_t size, uint32_t first);
/* user data (2048 bytes) of the sector at lsn of track 1 */
int  cd_user_data(const Disc *d, uint32_t lsn, uint8_t *out);

#endif
