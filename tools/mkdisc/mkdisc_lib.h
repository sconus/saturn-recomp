/* Builds our own test disc images (plans/05-loader-hle-bios.md and
 * plans/10-cd-block.md): an IP.BIN made from our own header text (the
 * security and area code areas stay zero), an ISO 9660 volume, and the
 * files sorted by name, as ISO 9660 requires. The file whose name sorts
 * first is the first-read file. A name "DIR/NAME" puts the file in a
 * subdirectory of the root (one level).
 *
 * Mode 2 discs (plans/10-cd-block.md): track 1 is CD-ROM XA mode 2, every
 * sector has a subheader and every directory record the XA system use
 * field (attributes and file number). A file with stream_channels > 0 is
 * an interleaved stream: its sector k carries channel k % channels; even
 * channels are form 1 data sectors, odd channels form 2 audio sectors
 * (2048 bytes of the file, then 276 zero bytes). The last sector of each
 * file has the end-of-record and end-of-file submode bits.
 *
 * Audio tracks (tracks 2...) hold a generated test waveform
 * (mkdisc_audio_sample), each in its own file with a 2-second pregap
 * (INDEX 00) of silence in that file.
 */
#ifndef MKDISC_LIB_H
#define MKDISC_LIB_H

#include <stdint.h>

typedef struct {
    char           name[32];     /* "0.BIN" (upper case, 8.3), or "DIR/NAME" */
    const uint8_t *data;
    uint32_t       size;
    uint8_t        fn;           /* mode 2: file number */
    uint32_t       stream_channels;
} MkFile;

typedef struct {
    uint32_t ip_size;            /* 0: 0x1000 */
    uint32_t stack_m, stack_s;   /* 0: BIOS defaults */
    uint32_t first_addr;
    const char *title;           /* NULL: a default */
} MkIp;

typedef struct {
    uint8_t *image;              /* nsectors x 2048 user bytes */
    uint32_t nsectors;
    uint8_t *subh;               /* mode 2: nsectors x 4 subheader bytes, else NULL */
    int      naudio;
    uint32_t audio_frames[8];    /* sectors of each audio track after INDEX 01 */
} MkDisc;

#define MKDISC_AUDIO_PREGAP 150u

/* Write the 256-byte system ID. */
void mkdisc_ip(const MkIp *ip, uint8_t *sys_id);

/* Build the image as 2048-byte sectors (malloc'd). The files are sorted
 * by name in place. Returns 0, or -1 and a message. */
int  mkdisc_build(const MkIp *ip, MkFile *files, int nfiles, uint8_t **image, uint32_t *nsectors,
                  char *err, int errlen);

/* The same, mode 1 or mode 2 (subheaders in out->subh). */
int  mkdisc_build_disc(const MkIp *ip, MkFile *files, int nfiles, int mode2, MkDisc *out, char *err, int errlen);
void mkdisc_free(MkDisc *d);

/* Write it as .iso, or as .bin (2352-byte raw mode 1 sectors) with a .cue
 * sheet naming the .bin by its file name. */
int  mkdisc_write_iso(const char *path, const uint8_t *image, uint32_t nsectors);
int  mkdisc_write_cue(const char *cue_path, const char *bin_path, const uint8_t *image, uint32_t nsectors);

/* Write a whole disc: track 1 (mode 1 or 2, raw sectors with EDC and
 * parity) to bin_path and every audio track t to bin_path with "-0t"
 * before its extension, and the .cue sheet. */
int  mkdisc_write_cue_disc(const char *cue_path, const char *bin_path, const MkDisc *d);

/* Sample n (from INDEX 01, 0-based) of audio track t. */
void mkdisc_audio_sample(int track, uint32_t n, int16_t *left, int16_t *right);

#endif
