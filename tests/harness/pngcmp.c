/* pngcmp: compare a picture with a reference and with hand-worked dots.
 *
 *   pngcmp NAME GOT.png REF.png [x,y=RRGGBB ...]
 *
 * Prints one PASS or FAIL line for NAME. Used for the front end's
 * screenshot check (plans/06-vdp2-display.md).
 */
#include "../../runtime/util/png.h"
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: pngcmp NAME GOT.png REF.png [x,y=RRGGBB ...]\n"); return 2; }
    const char *name = argv[1];
    char err[256];
    uint32_t *got, *ref;
    unsigned gw, gh, rw, rh;
    if (png_read(argv[2], &got, &gw, &gh, err, sizeof err)) { printf("FAIL %s: %s\n", name, err); return 1; }
    for (int a = 4; a < argc; a++) {
        unsigned x, y, c;
        if (sscanf(argv[a], "%u,%u=%x", &x, &y, &c) != 3 || x >= gw || y >= gh) {
            printf("FAIL %s: bad dot '%s'\n", name, argv[a]); return 1;
        }
        if (got[y * gw + x] != c) {
            printf("FAIL %s: dot %u,%u is %06X, want %06X\n", name, x, y, got[y * gw + x], c); return 1;
        }
    }
    if (png_read(argv[3], &ref, &rw, &rh, err, sizeof err)) { printf("FAIL %s: no reference: %s\n", name, err); return 1; }
    if (rw != gw || rh != gh) { printf("FAIL %s: picture is %ux%u, reference %ux%u\n", name, gw, gh, rw, rh); return 1; }
    unsigned diff = 0;
    for (unsigned i = 0; i < gw * gh; i++) diff += got[i] != ref[i];
    if (diff) { printf("FAIL %s: %u dots differ from the reference\n", name, diff); return 1; }
    printf("PASS %s: %d hand-worked dots and the %ux%u reference picture match\n", name, argc - 4, gw, gh);
    free(got);
    free(ref);
    return 0;
}
