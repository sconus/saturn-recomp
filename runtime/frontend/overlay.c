/* Drawing on top of the game picture (overlay.h, plans/13-gui.md). */
#include "overlay.h"
#include "font.h"
#include <string.h>
#include <stdio.h>

void ov_init(Ov *o, uint32_t *px, int w, int h, int pitch)
{
    o->px = px;
    o->w = w;
    o->h = h;
    o->pitch = pitch;
    o->sx = w >= 640 ? 2 : 1;
    o->sy = h >= 400 ? 2 : 1;
    o->uw = w / o->sx;
    o->uh = h / o->sy;
}

void ov_dim(Ov *o, int keep)
{
    for (int y = 0; y < o->h; y++) {
        uint32_t *row = o->px + y * o->pitch;
        for (int x = 0; x < o->w; x++) {
            uint32_t c = row[x];
            uint32_t r = ((c >> 16) & 255) * (uint32_t)keep >> 8, g = ((c >> 8) & 255) * (uint32_t)keep >> 8,
                     b = (c & 255) * (uint32_t)keep >> 8;
            row[x] = r << 16 | g << 8 | (b + 8 > 255 ? 255 : b + 8);   /* a touch of blue: night */
        }
    }
}

#define OV_MARK 0xFF000000u

static void dot(Ov *o, int x, int y, uint32_t c)
{
    for (int j = 0; j < o->sy; j++)
        for (int i = 0; i < o->sx; i++) {
            int px = x * o->sx + i, py = y * o->sy + j;
            if (px >= 0 && py >= 0 && px < o->w && py < o->h) o->px[py * o->pitch + px] = OV_MARK | c;
        }
}

void ov_rect(Ov *o, int x, int y, int w, int h, uint32_t c)
{
    for (int yy = y; yy < y + h; yy++)
        for (int xx = x; xx < x + w; xx++) dot(o, xx, yy, c);
}

void ov_box(Ov *o, int x, int y, int w, int h)
{
    ov_rect(o, x + 2, y + 2, w, h, 0x07040Cu);                 /* shadow */
    ov_rect(o, x, y, w, h, 0x140C1Cu);                         /* outline */
    ov_rect(o, x + 1, y + 1, w - 2, h - 2, 0x5A4A8Cu);         /* bevel */
    ov_rect(o, x + 2, y + 2, w - 4, h - 4, 0x26204Au);         /* panel */
    ov_rect(o, x + 2, y + 2, w - 4, 1, 0x3A3270u);
}

static void glyphs(Ov *o, int x, int y, const char *s, uint32_t c)
{
    for (; *s; s++, x += FONT_ADV) {
        const uint8_t *g = font_glyph((unsigned char)*s);
        for (int r = 0; r < FONT_H; r++)
            for (int k = 0; k < FONT_W; k++)
                if (g[r] & (0x10 >> k)) dot(o, x + k, y + r, c);
    }
}

void ov_text(Ov *o, int x, int y, const char *s, uint32_t c)
{
    glyphs(o, x + 1, y + 1, s, 0x07040Cu);
    glyphs(o, x, y, s, c);
}

void ov_text_center(Ov *o, int y, const char *s, uint32_t c)
{
    ov_text(o, (o->uw - font_width(s)) / 2, y, s, c);
}

uint32_t ov_fps_text(int fps, int target, int fast, int rewinding, int int_pct, char *buf, int len)
{
    if (rewinding) { snprintf(buf, (size_t)len, "<< REWIND"); return OV_YELLOW; }
    int o = snprintf(buf, (size_t)len, fast ? "%d FPS >>" : "%d FPS", fps);
    /* how much ran interpreted (plans/15): only when it is known */
    if (int_pct >= 0 && o > 0 && o < len) snprintf(buf + o, (size_t)(len - o), "  INT %d%%", int_pct);
    if (fps * 10 >= target * 9) return OV_WHITE;
    if (fps * 4 >= target * 3) return OV_YELLOW;
    return OV_RED;
}

void ov_fps(Ov *o, const char *text, uint32_t c)
{
    int w = font_width(text) + 8, x = o->uw - w - 4, y = 4;
    ov_rect(o, x + 1, y + 1, w, 13, 0x07040Cu);               /* shadow */
    ov_rect(o, x, y, w, 13, 0x140C1Cu);                       /* outline */
    ov_rect(o, x + 1, y + 1, w - 2, 11, 0x26204Au);           /* panel */
    ov_text(o, x + 4, y + 3, text, c);
}

void ov_toast(Ov *o, const char *s, int left)
{
    if (left <= 0 || !*s) return;
    int w = font_width(s) + 12;
    if (w > o->uw - 8) w = o->uw - 8;
    int x = (o->uw - w) / 2, y = o->uh - 24;
    /* slide down out of view as it fades */
    if (left < 32) y += (32 - left) / 2;
    ov_box(o, x, y, w, 15);
    ov_text(o, x + 6, y + 4, s, OV_WHITE);
}

void ov_layer(const Ov *o, int keep, uint32_t *out)
{
    uint32_t dim = (uint32_t)(256 - keep > 255 ? 255 : 256 - keep) << 24 | (keep < 256 ? 14u : 0);   /* a touch of blue, as ov_dim */
    for (int y = 0; y < o->h; y++)
        for (int x = 0; x < o->w; x++) {
            uint32_t c = o->px[y * o->pitch + x];
            out[y * o->w + x] = c >> 24 ? c : dim;
        }
}
