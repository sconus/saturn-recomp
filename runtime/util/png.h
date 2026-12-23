/* Small PNG reader and writer for 8-bit RGB pictures (reference pictures
 * and screenshots), using the system zlib. Pixels are 0x00RRGGBB. */
#ifndef PNG_SMALL_H
#define PNG_SMALL_H

#include <stdint.h>

/* Returns 0 on success. */
int png_write(const char *path, const uint32_t *px, unsigned w, unsigned h);

/* The same with an alpha channel: pixels are 0xAARRGGBB (app icons). */
int png_write_rgba(const char *path, const uint32_t *px, unsigned w, unsigned h);

/* Reads an 8-bit RGB or RGBA, non-interlaced PNG (alpha is dropped).
 * On success returns 0 and a malloc'ed pixel array in *px; on failure
 * returns -1 and writes a message to err. */
int png_read(const char *path, uint32_t **px, unsigned *w, unsigned *h, char *err, int errlen);

/* The same keeping alpha: pixels are 0xAARRGGBB (255 for RGB files);
 * the launcher's art (plans/13-gui.md). */
int png_read_rgba(const char *path, uint32_t **px, unsigned *w, unsigned *h, char *err, int errlen);

#endif
