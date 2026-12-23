/* WAV files. See wav.h. */
#include "wav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void le16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void le32(uint8_t *p, uint32_t v) { le16(p, v); le16(p + 2, v >> 16); }
static uint32_t rd16(const uint8_t *p) { return (uint32_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return rd16(p) | rd16(p + 2) << 16; }

static void header(uint8_t h[44], uint32_t frames, uint32_t rate)
{
    uint32_t bytes = frames * 4u;
    memcpy(h, "RIFF", 4); le32(h + 4, 36 + bytes); memcpy(h + 8, "WAVE", 4);
    memcpy(h + 12, "fmt ", 4); le32(h + 16, 16); le16(h + 20, 1); le16(h + 22, 2);
    le32(h + 24, rate); le32(h + 28, rate * 4u); le16(h + 32, 4); le16(h + 34, 16);
    memcpy(h + 36, "data", 4); le32(h + 40, bytes);
}

int wav_open(WavOut *w, const char *path, uint32_t rate)
{
    uint8_t h[44];
    w->frames = 0;
    w->f = fopen(path, "wb");
    if (!w->f) return -1;
    header(h, 0, rate);
    return fwrite(h, 1, 44, w->f) == 44 ? 0 : -1;
}

void wav_add(WavOut *w, int16_t left, int16_t right)
{
    uint8_t b[4];
    le16(b, (uint16_t)left);
    le16(b + 2, (uint16_t)right);
    if (w->f && fwrite(b, 1, 4, w->f) == 4) w->frames++;
}

int wav_close(WavOut *w)
{
    if (!w->f) return -1;
    FILE *f = w->f;
    uint8_t b[4];
    int bad = 0;
    le32(b, 36 + w->frames * 4u);
    bad |= fseek(f, 4, SEEK_SET) || fwrite(b, 1, 4, f) != 4;
    le32(b, w->frames * 4u);
    bad |= fseek(f, 40, SEEK_SET) || fwrite(b, 1, 4, f) != 4;
    bad |= fclose(f) != 0;
    w->f = NULL;
    return bad ? -1 : 0;
}

int wav_write(const char *path, const int16_t *lr, uint32_t n, uint32_t rate)
{
    WavOut w;
    if (wav_open(&w, path, rate)) { if (w.f) fclose(w.f); return -1; }
    for (uint32_t i = 0; i < n; i++) wav_add(&w, lr[2 * i], lr[2 * i + 1]);
    return wav_close(&w);
}

int wav_read(const char *path, int16_t **lr, uint32_t *n, uint32_t *rate, char *err, int errlen)
{
    *lr = NULL;
    *n = 0;
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, (size_t)errlen, "cannot open %s", path); return -1; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = size > 0 ? malloc((size_t)size) : NULL;
    if (!buf || fread(buf, 1, (size_t)size, f) != (size_t)size) {
        fclose(f); free(buf);
        snprintf(err, (size_t)errlen, "cannot read %s", path);
        return -1;
    }
    fclose(f);
    int ok = size >= 12 && !memcmp(buf, "RIFF", 4) && !memcmp(buf + 8, "WAVE", 4);
    uint32_t pos = 12, fmt_ok = 0;
    while (ok && pos + 8 <= (uint32_t)size) {
        uint32_t len = rd32(buf + pos + 4);
        const uint8_t *c = buf + pos + 8;
        if (pos + 8 + len > (uint32_t)size) break;
        if (!memcmp(buf + pos, "fmt ", 4) && len >= 16) {
            fmt_ok = rd16(c) == 1 && rd16(c + 2) == 2 && rd16(c + 14) == 16;
            *rate = rd32(c + 4);
        } else if (!memcmp(buf + pos, "data", 4) && fmt_ok) {
            *n = len / 4u;
            *lr = malloc(sizeof **lr * 2u * (*n ? *n : 1u));
            if (!*lr) break;
            for (uint32_t i = 0; i < 2u * *n; i++) (*lr)[i] = (int16_t)rd16(c + 2 * i);
            free(buf);
            return 0;
        }
        pos += 8 + len + (len & 1u);
    }
    free(buf);
    snprintf(err, (size_t)errlen, "%s is not a 16-bit stereo PCM WAV file", path);
    return -1;
}
