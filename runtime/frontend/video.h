/* Where the picture goes in the window, and the scanline and CRT filters
 * (plans/19-polish.md). Plain C, no SDL: the front end draws with what
 * this works out, so it is tested on its own.
 */
#ifndef VIDEO_H
#define VIDEO_H

#include <stdint.h>

enum { VID_SHARP, VID_FILL, VID_STRETCH, VID_SCALINGS };
enum { VID_SQUARE, VID_43, VID_SHAPES };
enum { VID_NO_FILTER, VID_SCANLINES, VID_CRT, VID_FILTERS };

extern const char *const vid_scaling_names[VID_SCALINGS];   /* "SHARP" ... */
extern const char *const vid_shape_names[VID_SHAPES];
extern const char *const vid_filter_names[VID_FILTERS];

typedef struct { int x, y, w, h; } VidRect;

/* A picture of w x h dots as a TV line count and width: hi-res dots are
 * half as wide, interlaced lines half as high. */
/* POLYGONS in the VIDEO page (plans/24-sharp-polygons.md): how many
 * times the Saturn's size, 1 = as the Saturn draws them. */
#define VID_POLYGONS_MAX 9
/* the next (dir 1) or the last (dir -1) size the menu offers */
int vid_polygons_step(int n, int dir);

void vid_lines(int w, int h, int *lw, int *lh);

/* The width, in lines, of the whole picture: its dots when they are shown
 * square; for 4:3, what a TV makes of it. A TV's 4:3 is the whole raster,
 * 240 lines (PAL 288), so every picture is 320 (PAL 384) lines wide, and
 * one with fewer lines has black above and below. */
int vid_width(int lw, int shape, int pal);

/* Where a w x h picture goes in an ow x oh window.
 * SHARP: whole steps down (at least 1) and, with square dots, across.
 * FILL: as large as fits, keeping the shape. STRETCH: the whole window. */
VidRect vid_rect(int w, int h, int ow, int oh, int scaling, int shape, int pal);

/* Smoothing at the dots' edges only: the picture is first drawn with
 * whole steps this many times larger, then scaled (smoothly) to its
 * place. Returns 1 when the place is whole steps already. */
int vid_presteps(int dots, int size);

/* The filter over a picture shown r.w x r.h, h lines: what each dot of
 * the window is multiplied by, 0xFFRRGGBB (255 = left as it is). px has
 * r.w * r.h dots. */
void vid_overlay(uint32_t *px, VidRect r, int h, int filter);

/* The CRT's extra light, in 1/255ths: added to the picture before the
 * overlay (so it is not dimmer for it), and spread softly after it. */
#define VID_CRT_BOOST 64
#define VID_CRT_GLOW  42

#endif
