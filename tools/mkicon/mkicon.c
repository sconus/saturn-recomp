/* mkicon: draws the app icon (a ringed planet on a dark rounded square)
 * into an .iconset folder for iconutil. See plans/11-macos-app.md.
 *
 *   mkicon OUT.iconset
 */
#include "../../runtime/util/png.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

static uint32_t mix(uint32_t a, uint32_t b, double t)   /* a over b by t, both with alpha */
{
    uint32_t o = 0;
    for (int sh = 0; sh < 32; sh += 8) {
        double x = ((a >> sh) & 255) * t + ((b >> sh) & 255) * (1 - t);
        o |= (uint32_t)(x + 0.5) << sh;
    }
    return o;
}

/* coverage of a shape at (x, y), 4x4 samples */
typedef double (*Shape)(double x, double y);

static double in_tile(double x, double y)
{
    double r = 0.18, h = 0.41;                 /* rounded square, 82% of the icon */
    double dx = fabs(x) - (h - r), dy = fabs(y) - (h - r);
    if (dx < 0) dx = 0;
    if (dy < 0) dy = 0;
    return dx * dx + dy * dy <= r * r ? 1 : 0;
}
static double in_planet(double x, double y) { return x * x + y * y <= 0.17 * 0.17 ? 1 : 0; }
static double ring_d(double x, double y)
{
    double c = cos(-0.45), s = sin(-0.45);
    double u = x * c - y * s, v = (x * s + y * c) / 0.30;
    return sqrt(u * u + v * v);
}
static double in_ring(double x, double y) { double d = ring_d(x, y); return d >= 0.24 && d <= 0.33 ? 1 : 0; }
static double ring_front(double x, double y) { (void)x; return y > 0.0 ? 1 : 0; }

static double cover(Shape s, double x, double y, double px)
{
    double n = 0;
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++) n += s(x + (i + 0.5) * px / 4, y + (j + 0.5) * px / 4);
    return n / 16;
}

static int draw(const char *path, unsigned size)
{
    uint32_t *px = calloc((size_t)size * size, 4);
    if (!px) return -1;
    double p = 1.0 / size;
    for (unsigned yy = 0; yy < size; yy++)
        for (unsigned xx = 0; xx < size; xx++) {
            double x = xx * p - 0.5, y = yy * p - 0.5;
            uint32_t c = 0;
            double t = cover(in_tile, x, y, p);
            uint32_t bg = mix(0xFF2A1F5Cu, 0xFF0B0B24u, 0.5 - y);           /* night blue */
            c = mix(bg, c, t);
            double r = cover(in_ring, x, y, p);
            uint32_t ring = 0xFFE8C27Au;
            /* ring behind the planet, planet, ring in front */
            if (!ring_front(x, y)) c = mix(ring, c, r * t);
            double pl = cover(in_planet, x, y, p);
            double shade = 0.55 + 0.45 * (0.5 - (x + y) * 2.2);
            if (shade > 1) shade = 1;
            if (shade < 0.25) shade = 0.25;
            uint32_t planet = mix(0xFFF2B35Du, 0xFF5A3A1Au, shade);
            c = mix(planet, c, pl * t);
            if (ring_front(x, y)) c = mix(ring, c, r * t);
            px[(size_t)yy * size + xx] = c;
        }
    int rc = png_write_rgba(path, px, size, size);
    free(px);
    return rc;
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: mkicon OUT.iconset\n"); return 2; }
    mkdir(argv[1], 0755);
    static const unsigned sizes[] = { 16, 32, 128, 256, 512 };
    char path[1024];
    for (int i = 0; i < 5; i++) {
        snprintf(path, sizeof path, "%s/icon_%ux%u.png", argv[1], sizes[i], sizes[i]);
        if (draw(path, sizes[i])) { fprintf(stderr, "mkicon: cannot write %s\n", path); return 1; }
        snprintf(path, sizeof path, "%s/icon_%ux%u@2x.png", argv[1], sizes[i], sizes[i]);
        if (draw(path, sizes[i] * 2)) { fprintf(stderr, "mkicon: cannot write %s\n", path); return 1; }
    }
    return 0;
}
