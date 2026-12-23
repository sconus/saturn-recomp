/* WAV files: 16-bit stereo PCM, little-endian, as the sound tests and
 * satview --wav use them. */
#ifndef WAV_H
#define WAV_H

#include <stdint.h>

/* Write n stereo frames (lr: left, right, left, ...). Returns 0 or -1. */
int wav_write(const char *path, const int16_t *lr, uint32_t n, uint32_t rate);

/* Read a file written by wav_write (or any 16-bit stereo PCM WAV).
 * Returns 0 with *lr (malloc'd) and *n frames, or -1 with a message. */
int wav_read(const char *path, int16_t **lr, uint32_t *n, uint32_t *rate, char *err, int errlen);

/* Streaming: open, append frames, close (fills in the sizes). */
typedef struct { void *f; uint32_t frames; } WavOut;
int  wav_open(WavOut *w, const char *path, uint32_t rate);
void wav_add(WavOut *w, int16_t left, int16_t right);
int  wav_close(WavOut *w);

#endif
