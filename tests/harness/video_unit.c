/* Checks where the picture goes in the window and the filters' overlay
 * (runtime/frontend/video.c). See plans/19-polish.md. */
#include "../../runtime/frontend/video.h"
#include <stdio.h>
#include <stdlib.h>

static int bad, fails;
static char first[256];
#define CHECK(c, ...) do { if (!(c) && !bad++) snprintf(first, sizeof first, __VA_ARGS__); } while (0)
static void group(const char *name, const char *what)
{
    if (bad) { printf("FAIL video/%s: %d wrong; first: %s\n", name, bad, first); fails = 1; }
    else printf("PASS video/%s: %s\n", name, what);
    bad = 0;
}

int main(void)
{
    /* hand-worked places: picture, window, scaling, shape, PAL -> x y w h */
    static const struct { int w, h, ow, oh, sc, sh, pal, x, y, rw, rh; } t[] = {
        { 320, 224,  960,  672, VID_SHARP, VID_SQUARE, 0,    0,   0,  960,  672 },
        { 352, 240,  960,  672, VID_SHARP, VID_SQUARE, 0,  128,  96,  704,  480 },
        { 704, 480, 1280,  896, VID_SHARP, VID_SQUARE, 0,  112,  88, 1056,  720 },   /* as 352x240 */
        { 640, 448,  960,  672, VID_SHARP, VID_SQUARE, 0,    0,   0,  960,  672 },
        { 320, 448,  960,  672, VID_SHARP, VID_SQUARE, 0,    0,   0,  960,  672 },
        { 320, 224,  200,  100, VID_SHARP, VID_SQUARE, 0,  -60, -62,  320,  224 },   /* never under 1 */
        { 320, 224, 2560, 1440, VID_SHARP, VID_SQUARE, 0,  320,  48, 1920, 1344 },
        { 352, 240,  960,  720, VID_SHARP, VID_43,     0,    0,   0,  960,  720 },   /* a 240-line picture is 4:3 */
        { 320, 224,  960,  720, VID_SHARP, VID_43,     0,    0,  24,  960,  672 },   /* 224 of the TV's 240 lines */
        { 320, 256, 1152,  864, VID_SHARP, VID_43,     1,    0,  48, 1152,  768 },   /* PAL: 256 of 288 */
        { 320, 224, 1100,  700, VID_FILL,  VID_SQUARE, 0,   50,   0, 1000,  700 },
        { 320, 224, 1000,  900, VID_FILL,  VID_SQUARE, 0,    0, 100, 1000,  700 },
        { 352, 240,  960,  672, VID_FILL,  VID_43,     0,   32,   0,  896,  672 },
        { 704, 480,  960,  672, VID_FILL,  VID_43,     0,   32,   0,  896,  672 },
        { 320, 224, 1100,  700, VID_STRETCH, VID_43,   0,    0,   0, 1100,  700 },
        { 704, 480,  333,  777, VID_STRETCH, VID_SQUARE, 0,  0,   0,  333,  777 },
    };
    for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
        VidRect r = vid_rect(t[i].w, t[i].h, t[i].ow, t[i].oh, t[i].sc, t[i].sh, t[i].pal);
        CHECK(r.x == t[i].x && r.y == t[i].y && r.w == t[i].rw && r.h == t[i].rh, "%dx%d in %dx%d (line %u): %d,%d %dx%d, want %d,%d %dx%d",
              t[i].w, t[i].h, t[i].ow, t[i].oh, i, r.x, r.y, r.w, r.h, t[i].x, t[i].y, t[i].rw, t[i].rh);
    }
    /* every mode in many windows: inside it, touching two sides in FILL, one
     * shape for normal, hi-res and interlaced */
    static const int ws[] = { 320, 352, 640, 704 }, hs[] = { 224, 240, 256, 448, 480, 512 };
    for (int a = 0; a < 4; a++) for (int b = 0; b < 6; b++) for (int sh = 0; sh < 2; sh++)
        for (int ow = 700; ow < 3000; ow += 331) for (int oh = 520; oh < 2000; oh += 277) {
            int lw, lh;
            vid_lines(ws[a], hs[b], &lw, &lh);
            VidRect r = vid_rect(ws[a], hs[b], ow, oh, VID_FILL, sh, 0), n = vid_rect(lw, lh, ow, oh, VID_FILL, sh, 0);
            CHECK(r.x >= 0 && r.y >= 0 && r.x + r.w <= ow && r.y + r.h <= oh && (r.w == ow || r.h == oh), "FILL %dx%d in %dx%d", ws[a], hs[b], ow, oh);
            CHECK(r.w == n.w && r.h == n.h, "FILL: %dx%d is not the shape of %dx%d", ws[a], hs[b], lw, lh);
            double want = (double)vid_width(lw, sh, 0) / lh, got = (double)r.w / r.h;
            CHECK(got > want * 0.995 && got < want * 1.005, "FILL %dx%d in %dx%d: shape %.3f, want %.3f", ws[a], hs[b], ow, oh, got, want);
            VidRect s = vid_rect(ws[a], hs[b], ow, oh, VID_SHARP, sh, 0);
            CHECK(s.h % lh == 0 && (sh == VID_43 || s.w == lw * (s.h / lh)), "SHARP %dx%d: not whole steps (%dx%d)", ws[a], hs[b], s.w, s.h);
        }
    CHECK(vid_presteps(320, 960) == 1 && vid_presteps(320, 1000) == 4 && vid_presteps(704, 500) == 1 && vid_presteps(224, 700) == 4, "whole steps before smoothing");
    group("place", "SHARP, FILL and STRETCH put every picture size where they should, hi-res and interlaced in their right shape");

    uint32_t *px = malloc(1200 * 1500 * 4);
    if (!px) return 1;
    VidRect r = { 0, 0, 960, 672 };
    vid_overlay(px, r, 224, VID_SCANLINES);
    for (int y = 0; y < 672; y++)
        for (int x = 0; x < 960; x++) CHECK(px[y * 960 + x] == (y % 3 == 2 ? 0xFF595959u : 0xFFFFFFFFu), "scanlines at 3x: %d,%d is %08X", x, y, px[y * 960 + x]);
    /* 2.2 rows a line: no row all dark or the gaps lost; each line loses the same light */
    r.h = 528;
    vid_overlay(px, r, 240, VID_SCANLINES);
    for (int k = 0; k < 48; k++) {                       /* 11 rows are 5 lines */
        int sum = 0;
        for (int y = 0; y < 11; y++) sum += (int)(px[(k * 11 + y) * 960] & 255);
        CHECK(sum > 11 * 255 * 0.77 && sum < 11 * 255 * 0.80, "2.2 rows a line: rows %d on have light %d", k * 11, sum);
    }
    /* 480 lines: their own gaps when there is room, a 240-line TV's if not */
    r.h = 1440;
    vid_overlay(px, r, 480, VID_SCANLINES);
    CHECK(px[2 * 960] == 0xFF595959u && px[3 * 960] == 0xFFFFFFFFu && px[5 * 960] == 0xFF595959u, "480 lines in 1440 rows");
    r.h = 720;
    vid_overlay(px, r, 480, VID_SCANLINES);
    CHECK(px[2 * 960] == 0xFF595959u && px[1 * 960] == 0xFFFFFFFFu && px[3 * 960] == 0xFFFFFFFFu, "480 lines in 720 rows: not 240 gaps");
    r.h = 240;
    vid_overlay(px, r, 240, VID_SCANLINES);
    CHECK(px[0] == 0xFFFFFFFFu && px[2 * 960] == 0xFFFFFFFFu, "gaps though there is one row a line");
    group("scanlines", "one dark row in three at 3x, even light between whole sizes, 480 lines follow the room there is");

    r.h = 672;
    vid_overlay(px, r, 224, VID_CRT);
    CHECK(px[0] == 0xFFFFBFBFu && px[1] == 0xFFBFFFBFu && px[2] == 0xFFBFBFFFu && px[3] == px[0], "the mask is %08X %08X %08X", px[0], px[1], px[2]);
    CHECK((px[2 * 960] >> 16 & 255) == 115 && (px[2 * 960] & 255) == 86, "the CRT's gap is %08X", px[2 * 960]);
    free(px);
    group("crt", "a red, green, blue mask and the gaps between lines");
    return fails;
}
