/* Disc images: .iso (2048-byte sectors), raw .bin (2352-byte sectors) and
 * .cue sheets with any number of files and tracks (data and audio), and
 * the ISO 9660 file system on track 1.
 * See plans/05-loader-hle-bios.md and plans/10-cd-block.md.
 *
 * Positions on the disc are frame addresses (FAD): logical sector 0 of
 * track 1 is FAD 150 (00:02:00), as on a real disc. A cue sheet's
 * sectors follow one another from FAD 150 on, file after file; a PREGAP
 * line adds sectors that are not in any file.
 *
 * Every function returns 0 on success, or -1 and writes a message to err
 * (never crashes on a malformed image).
 */
#ifndef DISC_H
#define DISC_H

#include <stdint.h>
#include <stdio.h>

#define DISC_SECTOR    2048u
#define DISC_RAW       2352u
#define DISC_MAX_TRACKS 99
#define DISC_MAX_FILES  99

enum { TRACK_MODE1_2048 = 1, TRACK_MODE1_2352, TRACK_AUDIO, TRACK_MODE2_2352 };

typedef struct {
    int      type;          /* TRACK_* */
    uint32_t start;         /* first sector of the track (INDEX 01), in
                               its file's sectors                       */
    int      file;          /* index into Disc.files                    */
    uint32_t sector_size;   /* in its file: 2048 or 2352               */
    uint64_t offset;        /* byte offset of INDEX 01 in its file      */
    uint32_t fad;           /* FAD of INDEX 01                          */
    uint32_t pregap_fad;    /* FAD where the track's pregap starts
                               (= fad when it has none)                 */
    uint32_t pregap_file;   /* sectors of the pregap that are in the
                               file (INDEX 00); the rest is silence     */
    uint32_t end;           /* FAD after the track's last sector        */
} DiscTrack;

typedef struct {
    FILE    *f;             /* the file holding track 1 */
    uint32_t sector_size;   /* track 1: 2048 or 2352 */
    uint64_t data_start;    /* byte offset of track 1, LSN 0 */
    uint32_t sectors;       /* sectors in track 1 */
    int      ntracks;
    DiscTrack track[DISC_MAX_TRACKS];
    int      nfiles;
    FILE    *files[DISC_MAX_FILES];
    uint32_t leadout;       /* FAD of the lead-out (after the last track) */
} Disc;

typedef struct {
    char     name[32];      /* "1ST_READ.BIN" (version ";1" removed) */
    uint32_t lsn, size;
    int      is_dir;
} DiscFile;

int  disc_open(Disc *d, const char *path, char *err, int errlen);
void disc_close(Disc *d);

/* The 2048 user bytes of sector lsn of track 1 (mode 1, or mode 2 form 1). */
int  disc_read(const Disc *d, uint32_t lsn, uint8_t *buf, char *err, int errlen);

/* The track holding fad (its pregap counts as part of it), or -1. */
int  disc_track_at(const Disc *d, uint32_t fad);

/* The whole 2352-byte sector at fad. A sector of a 2048-byte track is
 * built (sync, header, EDC, parity); an audio sector holds 588 stereo
 * samples (16-bit, little-endian, left first); a pregap that is not in
 * the image reads as zeros (silence). *track gets disc_track_at. */
int  disc_read_raw(const Disc *d, uint32_t fad, uint8_t raw[DISC_RAW], int *track, char *err, int errlen);

/* The records of the root directory, without "." and "..", in disc order.
 * *n is how many were found (at most max). */
int  disc_root(const Disc *d, DiscFile *files, int max, int *n, char *err, int errlen);

/* The first-read file: file identifier 2, the first record of the root
 * directory after "." and "..". */
int  disc_first_read(const Disc *d, DiscFile *f, char *err, int errlen);

/* Read a whole file into buf (at most max bytes; more is an error). */
int  disc_read_file(const Disc *d, const DiscFile *f, uint8_t *buf, uint32_t max, char *err, int errlen);

#endif
