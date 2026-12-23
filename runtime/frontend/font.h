/* A 5x7 pixel font for the pause menu, messages and the launcher
 * (plans/13-gui.md). Characters ' ' to '~' (lower case drawn as upper
 * case) and 127, a solid block. */
#ifndef FONT_H_INCLUDED
#define FONT_H_INCLUDED

#include <stdint.h>

#define FONT_W   5
#define FONT_H   7
#define FONT_ADV 6          /* from one character to the next */

const uint8_t *font_glyph(int ch);      /* 7 rows, bit 4 = left column */
int  font_has(int ch);
int  font_width(const char *s);         /* in pixels */

/* Draw s into a 32-bit pixel buffer (pitch in pixels), clipped. */
void font_draw(uint32_t *px, int w, int h, int pitch, int x, int y, const char *s, uint32_t color);

#endif
