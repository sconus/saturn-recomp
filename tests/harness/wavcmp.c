/* wavcmp: compare a sound with a reference and with hand-worked samples.
 *
 *   wavcmp NAME GOT.wav REF.wav [L,R ...]
 *
 * The L,R values must be the first samples from the first one that is
 * not silent. Prints one PASS or FAIL line for NAME. Used for the front
 * end's sound check (plans/09-scsp-68k.md).
 */
#include "../../runtime/util/wav.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: wavcmp NAME GOT.wav REF.wav [L,R ...]\n"); return 2; }
    const char *name = argv[1];
    char err[256];
    int16_t *got, *ref;
    uint32_t gn, rn, grate, rrate;
    if (wav_read(argv[2], &got, &gn, &grate, err, sizeof err)) { printf("FAIL %s: %s\n", name, err); return 1; }
    uint32_t first = 0;
    while (first < gn && !got[2 * first] && !got[2 * first + 1]) first++;
    if (argc > 4 && first == gn) { printf("FAIL %s: the sound is silent\n", name); return 1; }
    for (int a = 4; a < argc; a++) {
        int l, r;
        uint32_t k = first + (uint32_t)(a - 4);
        if (sscanf(argv[a], "%d,%d", &l, &r) != 2) { printf("FAIL %s: bad sample '%s'\n", name, argv[a]); return 1; }
        if (k >= gn || got[2 * k] != l || got[2 * k + 1] != r) {
            printf("FAIL %s: sample %u is %d,%d, want %d,%d\n", name, k, k < gn ? got[2 * k] : 0, k < gn ? got[2 * k + 1] : 0, l, r);
            return 1;
        }
    }
    if (wav_read(argv[3], &ref, &rn, &rrate, err, sizeof err)) { printf("FAIL %s: no reference: %s\n", name, err); return 1; }
    if (rn != gn || rrate != grate) { printf("FAIL %s: %u samples at %u Hz, reference %u at %u Hz\n", name, gn, grate, rn, rrate); return 1; }
    for (uint32_t i = 0; i < 2 * gn; i++)
        if (got[i] != ref[i]) { printf("FAIL %s: differs from the reference from sample %u\n", name, i / 2); return 1; }
    printf("PASS %s: %d hand-worked samples and the reference (%u samples) match\n", name, argc - 4, gn);
    free(got);
    free(ref);
    return 0;
}
