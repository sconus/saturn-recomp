/* record_unit OUT.mov: a movie of three pictures drawn larger than the
 * Saturn frame they belong to (plans/24-sharp-polygons.md, "Movies"), for
 * check.sh to read back with movcheck:
 *   frame 0  320x224 at 3x, columns white and black in turn
 *   frame 1  the same with rows
 *   frame 2  640x224 at 3x (1280x672), all white
 * 3x becomes 4x in the movie, so four new dots cover three: 1, 1/3, 1/3
 * and 1 of a white one, then the opposite. */
#include <stdio.h>
#include <stdlib.h>
#include "../../runtime/frontend/record.h"

int main(int argc, char **argv)
{
    if (argc != 2 || record_start(argv[1])) return 1;
    uint32_t *px = malloc(1280u * 672u * 4u);
    if (!px) return 1;
    for (int f = 0; f < 3; f++) {
        unsigned w = f == 2 ? 1280 : 960, h = 672;
        for (unsigned y = 0; y < h; y++)
            for (unsigned x = 0; x < w; x++) px[y * w + x] = f == 2 || !((f ? y : x) & 1u) ? 0xFFFFFFu : 0;
        record_frame_large(px, w, h, f == 2 ? 640 : 320, 224, 1.0 / 60);
        record_fill_silence();
    }
    record_stop();
    free(px);
    return 0;
}
