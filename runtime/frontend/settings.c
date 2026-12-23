/* See settings.h and plans/11-macos-app.md. */
#include "settings.h"
#include "video.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

void fe_settings_default(FeSettings *s)
{
    s->scale = 3;
    s->fullscreen = 0;
    s->volume = 100;
    s->mute = 0;
    s->rewind = 1;
    s->slot = 1;
    s->fps = 0;
    s->scaling = VID_SHARP;
    s->shape = VID_SQUARE;
    s->filter = VID_NO_FILTER;
    s->polygons = 1;
}

static int parse_int(const char *v, int lo, int hi, int *out)
{
    char *end;
    long x = strtol(v, &end, 10);
    while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') end++;
    if (end == v || *end || x < lo || x > hi) return 0;
    *out = (int)x;
    return 1;
}

int fe_settings_line(FeSettings *s, const char *line)
{
    const char *eq = strchr(line, '=');
    if (!eq) return 0;
    size_t k = (size_t)(eq - line);
    const char *v = eq + 1;
    if (k == 5 && !strncmp(line, "scale", 5))      return parse_int(v, 1, 8, &s->scale);
    if (k == 10 && !strncmp(line, "fullscreen", 10)) return parse_int(v, 0, 1, &s->fullscreen);
    if (k == 6 && !strncmp(line, "volume", 6))     return parse_int(v, 0, 100, &s->volume);
    if (k == 4 && !strncmp(line, "mute", 4))       return parse_int(v, 0, 1, &s->mute);
    if (k == 6 && !strncmp(line, "rewind", 6))     return parse_int(v, 0, 1, &s->rewind);
    if (k == 4 && !strncmp(line, "slot", 4))       return parse_int(v, 1, 4, &s->slot);
    if (k == 3 && !strncmp(line, "fps", 3))        return parse_int(v, 0, 1, &s->fps);
    if (k == 7 && !strncmp(line, "scaling", 7))    return parse_int(v, 0, VID_SCALINGS - 1, &s->scaling);
    if (k == 5 && !strncmp(line, "shape", 5))      return parse_int(v, 0, VID_SHAPES - 1, &s->shape);
    if (k == 6 && !strncmp(line, "filter", 6))     return parse_int(v, 0, VID_FILTERS - 1, &s->filter);
    if (k == 8 && !strncmp(line, "polygons", 8))   return parse_int(v, 1, VID_POLYGONS_MAX, &s->polygons);
    return 0;
}

int fe_settings_load(FeSettings *s, const char *path)
{
    fe_settings_default(s);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[256];
    while (fgets(line, sizeof line, f)) fe_settings_line(s, line);
    int bad = ferror(f);
    fclose(f);
    return bad ? -1 : 0;
}

int fe_settings_save(const FeSettings *s, const char *path)
{
    char buf[256];
    int n = snprintf(buf, sizeof buf, "scale=%d\nfullscreen=%d\nvolume=%d\nmute=%d\nrewind=%d\nslot=%d\nfps=%d\n"
                     "scaling=%d\nshape=%d\nfilter=%d\npolygons=%d\n",
                     s->scale, s->fullscreen, s->volume, s->mute, s->rewind, s->slot, s->fps,
                     s->scaling, s->shape, s->filter, s->polygons);
    return fe_write_file(path, buf, (size_t)n);
}

static void clean(const char *in, char *out, size_t len)
{
    size_t o = 0;
    for (; in && *in && o + 1 < len; in++)
        if (isalnum((unsigned char)*in) || *in == '-' || *in == '_') out[o++] = *in;
    out[o] = 0;
}

void fe_backup_name(const char *product, const char *version, char *out, size_t len)
{
    char p[64], v[64];
    clean(product, p, sizeof p);
    clean(version, v, sizeof v);
    if (!p[0]) snprintf(p, sizeof p, "disc");
    if (v[0]) snprintf(out, len, "%s_%s.bup", p, v);
    else      snprintf(out, len, "%s.bup", p);
}

void fe_backup_format(uint8_t *buf)
{
    static const char magic[16] = { 'B','a','c','k','U','p','R','a','m',' ','F','o','r','m','a','t' };
    memset(buf, 0, FE_BACKUP_SIZE);
    for (int i = 0; i < 4; i++) memcpy(buf + 16 * i, magic, 16);
}

int fe_backup_load(uint8_t *buf, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) { fe_backup_format(buf); return 1; }
    static uint8_t tmp[FE_BACKUP_SIZE + 1];
    size_t n = fread(tmp, 1, sizeof tmp, f);
    fclose(f);
    if (n != FE_BACKUP_SIZE) { fe_backup_format(buf); return -1; }
    memcpy(buf, tmp, FE_BACKUP_SIZE);
    return 0;
}

int fe_backup_save(const uint8_t *buf, const char *path)
{
    return fe_write_file(path, buf, FE_BACKUP_SIZE);
}

int fe_write_file(const char *path, const void *data, size_t len)
{
    char tmp[1100];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return -1;
    FILE *f = fopen(tmp, "wb");
    if (!f) return -1;
    int bad = fwrite(data, 1, len, f) != len;
    if (fclose(f)) bad = 1;
    if (bad || rename(tmp, path)) { remove(tmp); return -1; }
    return 0;
}
