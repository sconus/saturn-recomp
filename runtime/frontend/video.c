/* See video.h and plans/19-polish.md. */
#include "video.h"

const char *const vid_scaling_names[VID_SCALINGS] = { "SHARP", "FILL", "STRETCH" };
const char *const vid_shape_names[VID_SHAPES] = { "SQUARE PIXELS", "4:3" };
const char *const vid_filter_names[VID_FILTERS] = { "OFF", "SCANLINES", "CRT" };

static const int polygon_sizes[] = { 1, 2, 3, 4 };
#define POLYGON_SIZES (int)(sizeof polygon_sizes / sizeof polygon_sizes[0])

int vid_polygons_step(int n, int dir)
{
    int at = 0;
    for (int i = 0; i < POLYGON_SIZES; i++) if (polygon_sizes[i] <= n) at = i;
    return polygon_sizes[(at + dir + POLYGON_SIZES) % POLYGON_SIZES];
}

void vid_lines(int w, int h, int *lw, int *lh)
{
    *lw = w >= 640 ? w / 2 : w;
    *lh = h >= 400 ? h / 2 : h;
}

int vid_width(int lw, int shape, int pal)
{
    if (shape == VID_43) return pal ? 384 : 320;
    return lw;
}

VidRect vid_rect(int w, int h, int ow, int oh, int scaling, int shape, int pal)
{
    VidRect r = { 0, 0, ow, oh };
    int lw, lh;
    vid_lines(w, h, &lw, &lh);
    int vw = vid_width(lw, shape, pal);
    if (scaling == VID_SHARP) {
        int kx = ow / vw, ky = oh / lh, k = kx < ky ? kx : ky;
        if (k < 1) k = 1;
        r.w = vw * k;
        r.h = lh * k;
    } else if (scaling == VID_FILL) {
        if ((long)ow * lh > (long)oh * vw) r.w = (int)(((long)oh * vw + lh / 2) / lh);
        else r.h = (int)(((long)ow * lh + vw / 2) / vw);
    }
    r.x = (ow - r.w) / 2;
    r.y = (oh - r.h) / 2;
    return r;
}

int vid_presteps(int dots, int size)
{
    if (size % dots == 0) return 1;
    return (size + dots - 1) / dots;
}

/* how much of the window row y (of rows, showing lines lines) is in the
 * dark gap that is the last third of every line, 0..1 */
static double gap_part(int y, int rows, int lines)
{
    double a = (double)y * lines / rows, b = (double)(y + 1) * lines / rows, in = 0;
    for (int n = (int)a; n < b; n++) {
        double g0 = n + 2.0 / 3, g1 = n + 1;
        if (g0 < a) g0 = a;
        if (g1 > b) g1 = b;
        if (g1 > g0) in += g1 - g0;
    }
    return in / (b - a);
}

void vid_overlay(uint32_t *px, VidRect r, int h, int filter)
{
    /* a 480-line picture has its own finer lines where the window has the
     * rows for them; with fewer than two rows a line they would only be
     * stripes of noise, so it gets a 240-line TV's, or none */
    int lines = h;
    if (lines >= 400 && r.h < 2 * lines) lines /= 2;
    if (r.h < 2 * lines) lines = 0;
    const double dark = filter == VID_CRT ? 0.55 : 0.65;       /* how much a gap takes away */
    for (int y = 0; y < r.h; y++) {
        double v = lines ? 1 - dark * gap_part(y, r.h, lines) : 1;
        uint32_t full = (uint32_t)(255 * v + 0.5), less = (uint32_t)(255 * v * 0.75 + 0.5);
        uint32_t plain = 0xFF000000u | full << 16 | full << 8 | full;
        uint32_t mask[3] = { 0xFF000000u | full << 16 | less << 8 | less,
                             0xFF000000u | less << 16 | full << 8 | less,
                             0xFF000000u | less << 16 | less << 8 | full };
        for (int x = 0; x < r.w; x++) px[y * r.w + x] = filter == VID_CRT ? mask[x % 3] : plain;
    }
}
