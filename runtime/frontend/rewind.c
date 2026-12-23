/* Rewind (rewind.h, plans/13-gui.md). */
#include "rewind.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { void *p; size_t n; } Delta;

struct Rewind {
    size_t size, words;           /* state size; in 64-bit words (rounded up) */
    uint64_t *head;               /* the newest state, whole (valid if count) */
    uint64_t *scratch;            /* packing room */
    Delta *ring;                  /* differences, oldest first from `first` */
    unsigned cap, first, ndelta;
    unsigned count;               /* states kept: ndelta + 1, or 0 */
    size_t bytes, max_bytes;
};

/* packed: repeated [u32 zero words][u32 literal words][literal words] */
size_t rewind_pack_bound(size_t size) { return size + (size / 8 + 1) * 8 + 16; }

size_t rewind_pack(const void *a, const void *b, size_t size, void *out)
{
    const uint64_t *x = a, *y = b;
    size_t n = size / 8, i = 0;
    uint8_t *o = out, *p = o;
    while (i < n) {
        uint32_t zeros = 0, lits = 0;
        while (i < n && x[i] == y[i]) { zeros++; i++; }
        size_t start = i;
        /* literals until two zero words in a row (a lone one is cheaper kept) */
        while (i < n && (x[i] != y[i] || (i + 1 < n && x[i + 1] != y[i + 1]))) { i++; lits++; }
        if (!lits && i >= n) {
            if (zeros == n) return 0;     /* no difference at all */
        }
        memcpy(p, &zeros, 4);
        memcpy(p + 4, &lits, 4);
        p += 8;
        for (size_t k = start; k < start + lits; k++) {
            uint64_t d = x[k] ^ y[k];
            memcpy(p, &d, 8);
            p += 8;
        }
    }
    return (size_t)(p - o);
}

void rewind_unpack(void *buf, size_t size, const void *packed, size_t n)
{
    uint64_t *w = buf;
    size_t words = size / 8, i = 0;
    const uint8_t *p = packed, *end = p + n;
    while (p + 8 <= end) {
        uint32_t zeros, lits;
        memcpy(&zeros, p, 4);
        memcpy(&lits, p + 4, 4);
        p += 8;
        i += zeros;
        for (uint32_t k = 0; k < lits && i < words && p + 8 <= end; k++, i++, p += 8) {
            uint64_t d;
            memcpy(&d, p, 8);
            w[i] ^= d;
        }
    }
}

Rewind *rewind_new(size_t size, unsigned max_states, size_t max_bytes)
{
    Rewind *r = calloc(1, sizeof *r);
    if (!r || max_states < 2) { free(r); return NULL; }
    r->size = size;
    r->words = (size + 7) / 8;
    r->cap = max_states - 1;
    r->max_bytes = max_bytes;
    r->head = calloc(r->words, 8);
    r->scratch = malloc(rewind_pack_bound(r->words * 8));
    r->ring = calloc(r->cap, sizeof *r->ring);
    if (!r->head || !r->scratch || !r->ring) { rewind_free(r); return NULL; }
    return r;
}

static void drop_oldest(Rewind *r)
{
    Delta *d = &r->ring[r->first];
    r->bytes -= d->n;
    free(d->p);
    d->p = NULL;
    d->n = 0;
    r->first = (r->first + 1) % r->cap;
    r->ndelta--;
    r->count--;
}

void rewind_clear(Rewind *r)
{
    while (r->ndelta) drop_oldest(r);
    r->first = 0;
    r->count = 0;
    r->bytes = 0;
}

void rewind_free(Rewind *r)
{
    if (!r) return;
    if (r->ring) rewind_clear(r);
    free(r->head);
    free(r->scratch);
    free(r->ring);
    free(r);
}

int rewind_push(Rewind *r, const void *state)
{
    if (!r->count) {
        memcpy(r->head, state, r->size);
        r->count = 1;
        return 0;
    }
    /* the tail of the last word beyond size stays zero in head; compare
     * whole words of the state with a copy where needed */
    size_t n;
    if (r->size % 8) {
        static uint64_t *tmp;
        static size_t tmp_words;
        if (tmp_words < r->words) { free(tmp); tmp = calloc(r->words, 8); tmp_words = tmp ? r->words : 0; }
        if (!tmp) { rewind_clear(r); memcpy(r->head, state, r->size); r->count = 1; return -1; }
        tmp[r->words - 1] = 0;
        memcpy(tmp, state, r->size);
        n = rewind_pack(r->head, tmp, r->words * 8, r->scratch);
    } else {
        n = rewind_pack(r->head, state, r->words * 8, r->scratch);
    }
    void *p = malloc(n ? n : 1);
    if (!p) { rewind_clear(r); memcpy(r->head, state, r->size); r->count = 1; return -1; }
    memcpy(p, r->scratch, n);
    if (r->ndelta == r->cap) drop_oldest(r);
    unsigned at = (r->first + r->ndelta) % r->cap;
    r->ring[at].p = p;
    r->ring[at].n = n;
    r->ndelta++;
    r->count++;
    r->bytes += n;
    while (r->bytes > r->max_bytes && r->ndelta > 1) drop_oldest(r);
    memcpy(r->head, state, r->size);
    return 0;
}

int rewind_back(Rewind *r, void *out)
{
    if (r->count < 2) return 0;
    unsigned at = (r->first + r->ndelta - 1) % r->cap;
    Delta *d = &r->ring[at];
    rewind_unpack(r->head, r->words * 8, d->p, d->n);
    r->bytes -= d->n;
    free(d->p);
    d->p = NULL;
    d->n = 0;
    r->ndelta--;
    r->count--;
    memcpy(out, r->head, r->size);
    return 1;
}

unsigned rewind_count(const Rewind *r) { return r->count; }
size_t rewind_bytes(const Rewind *r) { return r->bytes; }
