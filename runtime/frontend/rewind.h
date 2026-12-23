/* Rewind: the last seconds of play kept as differences between states
 * (plans/13-gui.md). Plain C, no SDL, so it can be tested on its own.
 *
 * The newest state is kept whole (the head). Each older state is kept as
 * its XOR with the state after it, packed: runs of zero 64-bit words are
 * counted, the rest kept as they are. Most of the machine does not change
 * between two frames, so a step is small. Stepping back XORs the newest
 * difference into the head, which then is the state before.
 */
#ifndef REWIND_H
#define REWIND_H

#include <stddef.h>

typedef struct Rewind Rewind;

/* States of `size` bytes; at most max_states kept, and at most max_bytes
 * of differences (the oldest go first). NULL if out of memory. */
Rewind *rewind_new(size_t size, unsigned max_states, size_t max_bytes);
void    rewind_free(Rewind *r);

/* Forget everything (a new disc, a reset, a loaded state). */
void    rewind_clear(Rewind *r);

/* Keep this state as the newest. Returns 0, or -1 if out of memory (the
 * ring is then cleared and starts again from this state). */
int     rewind_push(Rewind *r, const void *state);

/* Go back one state: the newest is dropped and *out becomes the one
 * before it (the new newest). Returns 1, or 0 if fewer than two states
 * are kept (nothing to go back to; *out untouched). */
int     rewind_back(Rewind *r, void *out);

unsigned rewind_count(const Rewind *r);       /* states kept */
size_t   rewind_bytes(const Rewind *r);       /* bytes of differences */

/* The packing on its own (for the unit check): pack a XOR b into out
 * (room for rewind_pack_bound(size) bytes), returns the packed size;
 * unpack XORs a packed difference into buf. size a multiple of 8. */
size_t rewind_pack_bound(size_t size);
size_t rewind_pack(const void *a, const void *b, size_t size, void *out);
void   rewind_unpack(void *buf, size_t size, const void *packed, size_t n);

#endif
