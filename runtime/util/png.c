/* See png.h. */
#include "png.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static void put32be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static uint32_t get32be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int chunk(FILE *f, const char *type, const uint8_t *data, uint32_t n)
{
    uint8_t hdr[8];
    put32be(hdr, n);
    memcpy(hdr + 4, type, 4);
    uLong crc = crc32(0, (const Bytef *)type, 4);
    if (n) crc = crc32(crc, data, n);
    uint8_t c[4];
    put32be(c, (uint32_t)crc);
    return fwrite(hdr, 1, 8, f) == 8 && (n == 0 || fwrite(data, 1, n, f) == n) && fwrite(c, 1, 4, f) == 4 ? 0 : -1;
}

static int write_png(const char *path, const uint32_t *px, unsigned w, unsigned h, int alpha)
{
    unsigned bpp = alpha ? 4 : 3;
    size_t row = 1 + (size_t)w * bpp, raw_n = row * h;
    uint8_t *raw = malloc(raw_n);
    if (!raw) return -1;
    for (unsigned y = 0; y < h; y++) {
        uint8_t *r = raw + row * y;
        r[0] = 0;                                    /* filter: none */
        for (unsigned x = 0; x < w; x++) {
            uint32_t c = px[(size_t)y * w + x];
            r[1 + bpp * x] = (uint8_t)(c >> 16);
            r[2 + bpp * x] = (uint8_t)(c >> 8);
            r[3 + bpp * x] = (uint8_t)c;
            if (alpha) r[4 + bpp * x] = (uint8_t)(c >> 24);
        }
    }
    uLongf zn = compressBound((uLong)raw_n);
    uint8_t *z = malloc(zn);
    if (!z || compress2(z, &zn, raw, (uLong)raw_n, 9) != Z_OK) { free(raw); free(z); return -1; }
    free(raw);
    FILE *f = fopen(path, "wb");
    if (!f) { free(z); return -1; }
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    uint8_t ihdr[13];
    put32be(ihdr, w);
    put32be(ihdr + 4, h);
    ihdr[8] = 8; ihdr[9] = alpha ? 6 : 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    int bad = fwrite(sig, 1, 8, f) != 8 || chunk(f, "IHDR", ihdr, 13) || chunk(f, "IDAT", z, (uint32_t)zn) ||
              chunk(f, "IEND", NULL, 0);
    free(z);
    if (fclose(f)) bad = 1;
    return bad ? -1 : 0;
}

int png_write(const char *path, const uint32_t *px, unsigned w, unsigned h)
{
    return write_png(path, px, w, h, 0);
}

int png_write_rgba(const char *path, const uint32_t *px, unsigned w, unsigned h)
{
    return write_png(path, px, w, h, 1);
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

static int read_png(const char *path, uint32_t **out, unsigned *ow, unsigned *oh, char *err, int errlen, int alpha)
{
#define BAD(...) do { snprintf(err, (size_t)errlen, __VA_ARGS__); goto fail; } while (0)
    uint8_t *file = NULL, *idat = NULL, *raw = NULL;
    uint32_t *px = NULL;
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, (size_t)errlen, "cannot open %s", path); return -1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    file = malloc(n > 0 ? (size_t)n : 1);
    if (!file || n < 8 || fread(file, 1, (size_t)n, f) != (size_t)n) { fclose(f); BAD("cannot read %s", path); }
    fclose(f);
    if (memcmp(file, "\x89PNG\r\n\x1a\n", 8)) BAD("%s is not a PNG", path);
    unsigned w = 0, h = 0, bpp = 0;
    size_t idat_n = 0;
    for (long p = 8; p + 12 <= n;) {
        uint32_t len = get32be(file + p);
        if ((long)len > n - p - 12) BAD("%s: chunk runs past the end", path);
        const uint8_t *type = file + p + 4, *d = file + p + 8;
        if (!memcmp(type, "IHDR", 4)) {
            if (len != 13) BAD("%s: bad IHDR", path);
            w = get32be(d); h = get32be(d + 4);
            if (d[8] != 8 || (d[9] != 2 && d[9] != 6) || d[12] != 0) BAD("%s: only 8-bit RGB/RGBA, not interlaced", path);
            bpp = d[9] == 6 ? 4 : 3;
            if (!w || !h || w > 8192 || h > 8192) BAD("%s: bad size", path);
        } else if (!memcmp(type, "IDAT", 4)) {
            uint8_t *ni = realloc(idat, idat_n + len + 1);
            if (!ni) BAD("out of memory");
            idat = ni;
            memcpy(idat + idat_n, d, len);
            idat_n += len;
        } else if (!memcmp(type, "IEND", 4)) {
            break;
        }
        p += 12 + (long)len;
    }
    if (!w || !idat) BAD("%s: no picture data", path);
    size_t row = 1 + (size_t)w * bpp;
    uLongf raw_n = (uLongf)(row * h);
    raw = malloc(raw_n);
    if (!raw || uncompress(raw, &raw_n, idat, (uLong)idat_n) != Z_OK || raw_n != row * h) BAD("%s: bad compressed data", path);
    px = malloc(sizeof *px * w * h);
    if (!px) BAD("out of memory");
    for (unsigned y = 0; y < h; y++) {
        uint8_t *r = raw + row * y + 1, *prev = y ? raw + row * (y - 1) + 1 : NULL;
        unsigned ft = r[-1];
        for (size_t i = 0; i < (size_t)w * bpp; i++) {
            int a = i >= bpp ? r[i - bpp] : 0, b = prev ? prev[i] : 0, c = (prev && i >= bpp) ? prev[i - bpp] : 0;
            switch (ft) {
            case 0: break;
            case 1: r[i] = (uint8_t)(r[i] + a); break;
            case 2: r[i] = (uint8_t)(r[i] + b); break;
            case 3: r[i] = (uint8_t)(r[i] + ((a + b) >> 1)); break;
            case 4: r[i] = (uint8_t)(r[i] + paeth(a, b, c)); break;
            default: BAD("%s: bad filter type", path);
            }
        }
        for (unsigned x = 0; x < w; x++)
            px[(size_t)y * w + x] = ((uint32_t)r[bpp * x] << 16) | ((uint32_t)r[bpp * x + 1] << 8) | r[bpp * x + 2] |
                                    (alpha ? (uint32_t)(bpp == 4 ? r[bpp * x + 3] : 255) << 24 : 0);
    }
    free(file); free(idat); free(raw);
    *out = px; *ow = w; *oh = h;
    return 0;
fail:
    free(file); free(idat); free(raw); free(px);
    return -1;
#undef BAD
}

int png_read(const char *path, uint32_t **out, unsigned *ow, unsigned *oh, char *err, int errlen)
{
    return read_png(path, out, ow, oh, err, errlen, 0);
}

int png_read_rgba(const char *path, uint32_t **out, unsigned *ow, unsigned *oh, char *err, int errlen)
{
    return read_png(path, out, ow, oh, err, errlen, 1);
}
