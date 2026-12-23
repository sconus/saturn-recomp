/* Settings and backup RAM files of the front end. See plans/11-macos-app.md.
 *
 * Plain C with no SDL, so it is tested on its own (settings_unit).
 */
#ifndef FE_SETTINGS_H
#define FE_SETTINGS_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    int scale;          /* 1..8, default 3 */
    int fullscreen;     /* 0/1 */
    int volume;         /* 0..100, default 100 */
    int mute;           /* 0/1 */
    int rewind;         /* 0/1, default 1 (plans/13-gui.md) */
    int slot;           /* save state slot 1..4, default 1 */
    int fps;            /* 0/1, the FPS box (plans/13b-extras.md), default 0 */
    /* plans/19-polish.md (video.h); the defaults are the picture as before */
    int scaling;        /* VID_SHARP, VID_FILL, VID_STRETCH */
    int shape;          /* VID_SQUARE, VID_43 */
    int filter;         /* VID_NO_FILTER, VID_SCANLINES, VID_CRT */
    int polygons;       /* 1 = the Saturn's own, 2..9 times the size (plans/24) */
} FeSettings;

#define FE_BACKUP_SIZE 0x8000u     /* the odd bytes of 0x00180000-0x0018FFFF */

void fe_settings_default(FeSettings *s);
/* Read path into s (defaults first; a missing file is not an error).
 * Returns 0, or -1 if the file exists but cannot be read. */
int  fe_settings_load(FeSettings *s, const char *path);
/* Parse one "key=value" line; returns 1 if used, 0 if not. */
int  fe_settings_line(FeSettings *s, const char *line);
/* Write s to path (temporary file, then rename). 0 or -1. */
int  fe_settings_save(const FeSettings *s, const char *path);

/* "<product>_<version>.bup" with everything but letters, digits, - and _
 * left out ("disc" when nothing is left of the product). */
void fe_backup_name(const char *product, const char *version, char *out, size_t len);

/* Fill buf (FE_BACKUP_SIZE bytes) as a newly formatted backup RAM. */
void fe_backup_format(uint8_t *buf);

/* Read a .bup file into buf: 0 read, 1 no file (buf formatted),
 * -1 the file is there but is not FE_BACKUP_SIZE bytes (buf formatted). */
int  fe_backup_load(uint8_t *buf, const char *path);
/* Write buf (temporary file, then rename). 0 or -1. */
int  fe_backup_save(const uint8_t *buf, const char *path);

/* Write len bytes to path through path.tmp and rename. 0 or -1. */
int  fe_write_file(const char *path, const void *data, size_t len);

#endif
