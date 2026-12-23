/* Recording the game to a movie (plans/16-record-screenshots.md), with
 * Apple's AVFoundation (record_mac.m). Adapted from the NES recomp's
 * recorder.
 *
 * One .mov file: the picture in H.264 at a fixed 1280x960 (4:3), each
 * Saturn frame scaled up with sharp pixels (nearest neighbour) to fit,
 * with black bars where the shape differs (record_place); a picture with
 * large polygons (plans/24) goes in at its large size; the sound in
 * the same file, the SCSP's 44100 Hz stereo 16-bit, uncompressed.
 *
 * The movie runs on game time, never the Mac's clock: each frame is as
 * long as the machine made it (record_frame's `seconds`, from the VDP2's
 * lines and the master clock), and the sound is placed by its sample
 * count. Picture and sound stay together however the Mac stutters, and
 * no frame or sample is ever dropped: what the writer is not ready for
 * waits in a queue.
 *
 * The file is written in one-second fragments, so a crash still leaves a
 * movie that plays up to its last fragment. record_stop finishes it
 * properly (the front end does on quit, window close, Ctrl+C, another
 * disc).
 */
#ifndef FE_RECORD_H
#define FE_RECORD_H

#include <stdint.h>
#include <math.h>

#define RECORD_W    1280
#define RECORD_H    960
#define RECORD_RATE 44100

/* Start recording to path (an existing file of that name is replaced:
 * the front end picks a free name). Returns 0, or -1 with the reason
 * printed. */
int  record_start(const char *path);

/* The frame just finished (w x h pixels, 0x00RRGGBB), lasting `seconds`
 * of game time. */
void record_frame(const uint32_t *px, unsigned w, unsigned h, double seconds);

/* The same for a picture drawn larger (w x h dots, plans/24) of a frame
 * that is fw x fh: it takes that frame's place in the movie, its dots
 * averaged where they do not fit a whole number of times. */
void record_frame_large(const uint32_t *px, unsigned w, unsigned h, unsigned fw, unsigned fh, double seconds);

/* The sound made with it: n stereo samples (left, right, ...). */
void record_audio(const int16_t *lr, int n);

/* Silence up to the end of the last frame (frames shown while rewinding
 * have no sound of their own). */
void record_fill_silence(void);

/* Finish the file (waits until it is written) and say where it went. */
void record_stop(void);

int       record_active(void);
long long record_frames(void);       /* frames of the current movie */
long long record_samples(void);      /* sound samples of it */

/* Where a w x h picture goes in the movie: the shape it is shown in
 * (hi-res 640/704 dots are half as wide, double-density 448+ lines half as
 * tall, as in the window), scaled to fit 1280x960, centred. */
static inline void record_place(unsigned w, unsigned h, int *ox, int *oy, int *ow, int *oh)
{
    unsigned lw = w >= 640 ? w / 2 : w, lh = h >= 400 ? h / 2 : h;
    if (!lw) lw = 1;
    if (!lh) lh = 1;
    double sx = (double)RECORD_W / lw, sy = (double)RECORD_H / lh, s = sx < sy ? sx : sy;
    *ow = (int)lround(lw * s);
    *oh = (int)lround(lh * s);
    if (*ow > RECORD_W) *ow = RECORD_W;
    if (*oh > RECORD_H) *oh = RECORD_H;
    *ox = (RECORD_W - *ow) / 2;
    *oy = (RECORD_H - *oh) / 2;
}

#endif
