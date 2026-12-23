/* Saturn Recomp: the launcher (plans/13-gui.md).
 *
 * A pixel-art room at night: drop a Saturn disc image on the TV and it is
 * recompiled into a game app of its own (scripts/mkapp.sh); every game
 * built so far stands on the shelf as a jewel case with its title screen,
 * last played first. Mouse, keyboard or a controller picks one to play.
 *
 *   launcher [options]
 *
 * Options, for checks without a person:
 *   --headless       SDL's offscreen video driver
 *   --frames N       stop after N frames (no pacing)
 *   --root DIR       the library (default: ~/Library/Application Support/
 *                    SaturnRecomp/Launcher)
 *   --art DIR        the art (default: the bundle's Resources/art)
 *   --kit DIR        the build kit (default: the bundle's Resources/kit)
 *   --shot F         write the room as shown (480x270) to F when it stops
 *   --keys LIST      FRAME:+NAME / FRAME:-NAME key presses (SDL key names)
 *   --drop LIST      FRAME:PATH  a file dropped on the window
 *   --drag LIST      FRAME:X,Y   a file held over the window at X,Y (dots)
 *   --click LIST     FRAME:X,Y   a left click at X,Y (dots); FRAME:rX,Y right
 *   --vpad LIST      a virtual controller: FRAME:+NAME / FRAME:-NAME
 *   --wait-build     with --frames: keep going until a build has ended
 *   --build-frames N how long a build's pass 1 runs (default 600)
 *   --no-launch      print "LAUNCH path" instead of starting a game, and
 *                    "OPEN what" instead of the file dialog, the build log
 *                    or the tools installer (nothing waits on a person)
 *   --list           print the shelf ("SHELF n name") when it stops
 */
#define _XOPEN_SOURCE 700
#define _DARWIN_C_SOURCE
#include "layout.h"
#include "library.h"
#include "build.h"
#include "../runtime/frontend/font.h"
#include "../runtime/frontend/pads.h"
#include "../runtime/saturn/smpc.h"
#include "../runtime/util/png.h"
#include <SDL3/SDL.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define MAX_SCRIPT 64

typedef struct { uint32_t *px; unsigned w, h; } Img;

/* a game's pictures, made once from its cover.png */
typedef struct {
    char key[1100];               /* the game's folder: whose these are */
    int  ok;
    uint32_t insert[COVER_W * COVER_H];   /* the case's cover */
    uint32_t tv[TV_W * TV_H];             /* the TV's picture */
} Cover;

enum { TV_IDLE, TV_DRAG, TV_GAME, TV_BUILD, TV_FAILED, TV_CONFIRM };

typedef struct { unsigned frame; int down; int code; int x, y; int right; char *text; } Step;

typedef struct {
    Library lib;
    Img room, glass, kase, glare, empty, hi, cled, pled;
    uint32_t scene[ROOM_W * ROOM_H];
    uint32_t tvbuf[TV_W * TV_H];
    Cover *covers;                /* one per game, by index */
    int  sel;                     /* the picked game, -1 none */
    int  page;
    int  hover_tv;
    int  dragging;                /* a file is held over the window */
    int  confirm;                 /* asking to take sel off the shelf */
    int  tools;                   /* build_tools() */
    Build b;
    int  show_failed;             /* the last build failed: the TV says so */
    unsigned done_at;             /* frame a build ended */
    char kit[1024], art[1024];
    unsigned build_frames;
    int  no_launch;
    pid_t game_pid;               /* a game running */
    char playing[64];
    Pads pads;
    unsigned frame;
    unsigned ev_open;
    SDL_Window *win;
} L;

/* ---- pictures ---- */

static int load(L *l, const char *name, Img *im)
{
    char p[1200], err[256];
    snprintf(p, sizeof p, "%s/%s", l->art, name);
    if (png_read_rgba(p, &im->px, &im->w, &im->h, err, sizeof err)) { fprintf(stderr, "launcher: %s\n", err); return -1; }
    return 0;
}

static inline uint32_t over(uint32_t dst, uint32_t src)
{
    uint32_t a = src >> 24;
    if (a == 255) return src & 0xFFFFFFu;
    if (!a) return dst;
    uint32_t r = (((src >> 16) & 255) * a + ((dst >> 16) & 255) * (255 - a)) / 255;
    uint32_t g = (((src >> 8) & 255) * a + ((dst >> 8) & 255) * (255 - a)) / 255;
    uint32_t b = ((src & 255) * a + (dst & 255) * (255 - a)) / 255;
    return r << 16 | g << 8 | b;
}

static void blit(uint32_t *dst, int dw, int dh, const Img *im, int x, int y)
{
    for (unsigned j = 0; j < im->h; j++) {
        int yy = y + (int)j;
        if (yy < 0 || yy >= dh) continue;
        for (unsigned i = 0; i < im->w; i++) {
            int xx = x + (int)i;
            if (xx < 0 || xx >= dw) continue;
            dst[yy * dw + xx] = over(dst[yy * dw + xx], im->px[j * im->w + i]);
        }
    }
}

static void put(uint32_t *dst, int dw, int dh, const uint32_t *src, int sw, int sh, int x, int y)
{
    for (int j = 0; j < sh; j++)
        for (int i = 0; i < sw; i++) {
            int xx = x + i, yy = y + j;
            if (xx >= 0 && yy >= 0 && xx < dw && yy < dh) dst[yy * dw + xx] = src[j * sw + i];
        }
}

static void fill(uint32_t *dst, int dw, int dh, int x, int y, int w, int h, uint32_t c)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            if (i >= 0 && j >= 0 && i < dw && j < dh) dst[j * dw + i] = c;
}

static uint32_t scale_rgb(uint32_t c, int k)    /* k/256 */
{
    uint32_t r = ((c >> 16) & 255) * (uint32_t)k >> 8, g = ((c >> 8) & 255) * (uint32_t)k >> 8, b = (c & 255) * (uint32_t)k >> 8;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return r << 16 | g << 8 | b;
}

/* box-filter src (sw x sh, region rx,ry,rw,rh) into dst (dw x dh) */
static void shrink(const uint32_t *src, int sw, int rx, int ry, int rw, int rh, uint32_t *dst, int dw, int dh)
{
    for (int y = 0; y < dh; y++)
        for (int x = 0; x < dw; x++) {
            int x0 = rx + x * rw / dw, x1 = rx + (x + 1) * rw / dw, y0 = ry + y * rh / dh, y1 = ry + (y + 1) * rh / dh;
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int yy = y0; yy < y1; yy++)
                for (int xx = x0; xx < x1; xx++) {
                    uint32_t c = src[yy * sw + xx];
                    r += (c >> 16) & 255; g += (c >> 8) & 255; b += c & 255; n++;
                }
            dst[y * dw + x] = (r / n) << 16 | (g / n) << 8 | (b / n);
        }
}

/* text at scale 1 with a 1-dot shadow */
static void text(uint32_t *dst, int dw, int dh, int x, int y, const char *s, uint32_t c, uint32_t shadow)
{
    if (shadow != 0xFFFFFFFFu) font_draw(dst, dw, dh, dw, x + 1, y + 1, s, shadow);
    font_draw(dst, dw, dh, dw, x, y, s, c);
}

static void text_c(uint32_t *dst, int dw, int dh, int y, const char *s, uint32_t c, uint32_t shadow)
{
    text(dst, dw, dh, (dw - font_width(s)) / 2, y, s, c, shadow);
}

/* ---- covers ---- */

static void make_cover(L *l, int i)
{
    Cover *cv = &l->covers[i];
    const Game *g = &l->lib.games[i];
    if (!strcmp(cv->key, g->dir)) return;
    snprintf(cv->key, sizeof cv->key, "%s", g->dir);
    cv->ok = 0;
    char p[1200], err[256];
    lib_cover_path(g, p, sizeof p);
    uint32_t *px = NULL;
    unsigned w, h;
    int have = png_read(p, &px, &w, &h, err, sizeof err) == 0 && w >= 22 && h >= 16;
    /* the TV: the whole picture, shape kept, centred on black */
    for (int k = 0; k < TV_W * TV_H; k++) cv->tv[k] = 0x000000;
    unsigned avg = 0x203060;
    if (have) {
        unsigned lw = w >= 640 ? w / 2 : w, lh = h >= 400 ? h / 2 : h;     /* hi-res shapes */
        int th = (int)(TV_W * lh / lw);
        if (th > TV_H) th = TV_H;
        static uint32_t tmp[TV_W * TV_H];
        shrink(px, (int)w, 0, 0, (int)w, (int)h, tmp, TV_W, th);
        put(cv->tv, TV_W, TV_H, tmp, TV_W, th, 0, (TV_H - th) / 2);
        uint32_t one;
        shrink(px, (int)w, 0, 0, (int)w, (int)h, &one, 1, 1);
        avg = one;
    }
    /* the case's insert, in the style of a Saturn jewel case cover but
     * generic: a striped field in the picture's own colour, two lines of
     * "title", the picture in a white frame, a line of "print" and a
     * small badge. No logos or names. */
    uint32_t *ins = cv->insert;
    unsigned ar = avg >> 16 & 255, ag = avg >> 8 & 255, ab = avg & 255;
    unsigned mx = ar > ag ? (ar > ab ? ar : ab) : (ag > ab ? ag : ab);
    if (mx < 24) { ar = ag = ab = 24; mx = 24; }
    uint32_t field = (ar * 170 / mx) << 16 | (ag * 170 / mx) << 8 | (ab * 170 / mx);
    uint32_t stripe = scale_rgb(field, 300) | 0x101010;
    for (int y = 0; y < COVER_H; y++)
        for (int x = 0; x < COVER_W; x++)
            ins[y * COVER_W + x] = (x + y) % 7 < 2 ? stripe : field;
    uint32_t ink = (ar + ag + ab) / 3 > 140 ? 0x201830 : 0xFFF4D0;
    fill(ins, COVER_W, COVER_H, 2, 2, 12, 2, 0xFFD860);            /* the "title" */
    fill(ins, COVER_W, COVER_H, 2, 4, 12, 1, 0xA05010);
    fill(ins, COVER_W, COVER_H, 4, 6, 8, 1, ink);
    fill(ins, COVER_W, COVER_H, 1, 9, 14, 11, 0xE8E8F0);           /* the frame */
    if (have) {
        static uint32_t tmp[12 * 9];
        /* the middle of the picture, 4:3 */
        int rw = (int)(h * 4 / 3) < (int)w ? (int)(h * 4 / 3) : (int)w;
        shrink(px, (int)w, ((int)w - rw) / 2, 0, rw, (int)h, tmp, 12, 9);
        put(ins, COVER_W, COVER_H, tmp, 12, 9, 2, 10);
    } else {
        fill(ins, COVER_W, COVER_H, 2, 10, 12, 9, 0x203060);
        fill(ins, COVER_W, COVER_H, 6, 12, 4, 4, 0x6A7AB0);
    }
    fill(ins, COVER_W, COVER_H, 2, 22, 10, 1, ink);                /* a line of "print" */
    fill(ins, COVER_W, COVER_H, 2, 24, 7, 1, scale_rgb(ink, 160));
    fill(ins, COVER_W, COVER_H, 11, 28, 3, 3, 0xE08820);           /* a small badge */
    ins[29 * COVER_W + 12] = 0xFFD070;
    free(px);
    cv->ok = have;
}

static void rescan(L *l, const char *select_dir)
{
    lib_scan(&l->lib, l->lib.root);
    free(l->covers);
    l->covers = calloc((size_t)(l->lib.count ? l->lib.count : 1), sizeof *l->covers);
    for (int i = 0; i < l->lib.count; i++) make_cover(l, i);
    l->sel = -1;
    if (select_dir)
        for (int i = 0; i < l->lib.count; i++)
            if (!strcmp(l->lib.games[i].dir, select_dir)) l->sel = i;
    if (l->sel >= l->lib.count) l->sel = -1;
    l->page = l->sel >= 0 ? l->sel / SHELF_PER_PAGE : 0;
    if (l->page >= lib_pages(&l->lib)) l->page = lib_pages(&l->lib) - 1;
}

/* ---- the TV ---- */

static int tv_mode(const L *l)
{
    if (l->b.state == BUILD_RUNNING) return TV_BUILD;
    if (l->dragging) return TV_DRAG;
    if (l->confirm && l->sel >= 0) return TV_CONFIRM;
    if (l->show_failed) return TV_FAILED;
    if (l->sel >= 0) return TV_GAME;
    return TV_IDLE;
}

/* word-wrap s into lines of at most `cols` characters, drawn centred */
static void wrap(uint32_t *t, int y, const char *s, int cols, uint32_t c, int max_lines)
{
    char line[32];
    const char *p = s;
    for (int n = 0; *p && n < max_lines; n++) {
        while (*p == ' ') p++;
        int len = (int)strlen(p);
        int take = len <= cols ? len : cols;
        if (len > cols) {
            int k = take;
            while (k > 0 && p[k] != ' ') k--;
            if (k > 0) take = k;
        }
        snprintf(line, sizeof line, "%.*s", take, p);
        text_c(t, TV_W, TV_H, y + n * 9, line, c, 0x0A0A28);
        p += take;
    }
}

static void disc_icon(uint32_t *t, int cx, int cy, int r, unsigned frame, int spin)
{
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++) {
            int d = x * x + y * y;
            if (d > r * r) continue;
            uint32_t c = 0xC8CCE0;
            if (d <= 4) c = 0x202040;
            else if (d <= 10) c = 0x9098B8;
            else if (d > (r - 1) * (r - 1)) c = 0x6A70A0;
            /* a rainbow glint that turns */
            double a = atan2(y, x) - (spin ? frame * 0.15 : 0.6);
            double m = fmod(a + 20 * M_PI, M_PI);
            if (m < 0.35 && d > 10) c = 0xF0E0FF;
            else if (m < 0.6 && d > 10) c = 0xA0E0F0;
            int xx = cx + x, yy = cy + y;
            if (xx >= 0 && yy >= 0 && xx < TV_W && yy < TV_H) t[yy * TV_W + xx] = c;
        }
}

static void draw_tv(L *l)
{
    uint32_t *t = l->tvbuf;
    int mode = tv_mode(l);
    unsigned fr = l->frame;
    if (mode == TV_GAME) {
        Cover *cv = &l->covers[l->sel];
        memcpy(t, cv->tv, sizeof cv->tv);
        const Game *g = &l->lib.games[l->sel];
        fill(t, TV_W, TV_H, 0, TV_H - 11, TV_W, 11, 0x0A0A1E);
        char nm[64];
        snprintf(nm, sizeof nm, "%s", g->name);
        for (char *c = nm; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
        int tw = font_width(nm);
        if (tw <= TV_W - 6) {
            text_c(t, TV_W, TV_H, TV_H - 9, nm, 0xF4F0FF, 0xFFFFFFFFu);
        } else {
            /* too long: it scrolls along, resting at each end */
            int run = tw - (TV_W - 6), period = 2 * run + 120, k = (int)(fr / 2 % (unsigned)period);
            int off = k < 60 ? 0 : k < 60 + run ? k - 60 : k < 120 + run ? run : period - k;
            text(t, TV_W, TV_H, 3 - off, TV_H - 9, nm, 0xF4F0FF, 0xFFFFFFFFu);
        }
        if (!g->app_ok) {
            fill(t, TV_W, TV_H, 0, 0, TV_W, 10, 0x501818);
            text_c(t, TV_W, TV_H, 2, "APP MISSING", 0xFFB0B0, 0xFFFFFFFFu);
        } else if (l->game_pid && !strcmp(l->playing, g->name)) {
            fill(t, TV_W, TV_H, 0, 0, TV_W, 10, 0x0A0A1E);
            text_c(t, TV_W, TV_H, 2, "NOW PLAYING", 0x70F080, 0xFFFFFFFFu);
        } else if ((fr / 30) % 2) {
            fill(t, TV_W, TV_H, 0, 0, TV_W, 10, 0x0A0A1E);
            text_c(t, TV_W, TV_H, 2, "> PLAY", 0xFFD860, 0xFFFFFFFFu);
        }
    } else {
        /* a blue screen, as old TVs showed with nothing on */
        uint32_t top = 0x3A64E0, bot = 0x2848B8;
        if (mode == TV_FAILED || mode == TV_CONFIRM) { top = 0x8A2A3A; bot = 0x5A1828; }
        if (mode == TV_BUILD) { top = 0x101838; bot = 0x080C20; }
        if (mode == TV_DRAG) { top = 0x5A88FF; bot = 0x3A64E0; }
        for (int y = 0; y < TV_H; y++) {
            uint32_t c = 0;
            for (int s = 0; s < 24; s += 8) {
                int a = (int)((top >> s) & 255), b = (int)((bot >> s) & 255);
                c |= (uint32_t)(a + (b - a) * y / TV_H) << s;
            }
            for (int x = 0; x < TV_W; x++) t[y * TV_W + x] = c;
        }
        if (mode == TV_IDLE) {
            int bob = (int)(fr / 20 % 4 == 3 ? 1 : 0) + (int)(fr / 20 % 4 == 1 ? -1 : 0);
            /* an arrow pointing down at a disc */
            for (int i = 0; i < 4; i++) fill(t, TV_W, TV_H, TV_W / 2 - 1, 4 + i + bob, 3, 1, 0xFFD040);
            for (int i = 0; i < 4; i++) fill(t, TV_W, TV_H, TV_W / 2 - 3 + i, 8 + i + bob, 7 - 2 * i, 1, 0xFFD040);
            disc_icon(t, TV_W / 2, 20, 7, fr, 0);
            if (l->tools == BUILD_NO_CC) {
                wrap(t, 32, "NEEDS APPLE'S C COMPILER: CLICK HERE", 15, 0xFFFFFF, 4);
            } else if (l->tools == BUILD_NO_SDL) {
                wrap(t, 32, "NEEDS SDL3: BREW INSTALL SDL3", 15, 0xFFFFFF, 4);
            } else {
                text_c(t, TV_W, TV_H, 32, "DRAG SATURN", 0xFFFFFF, 0x0A0A28);
                text_c(t, TV_W, TV_H, 42, "DISC HERE TO", 0xFFFFFF, 0x0A0A28);
                text_c(t, TV_W, TV_H, 52, "RECOMPILE", 0xFFFFFF, 0x0A0A28);
            }
        } else if (mode == TV_DRAG) {
            disc_icon(t, TV_W / 2, 18 + (int)(fr / 8 % 2), 9, fr, 1);
            text_c(t, TV_W, TV_H, 36, "LET GO TO", 0xFFFFFF, 0x0A0A28);
            text_c(t, TV_W, TV_H, 46, "RECOMPILE", 0xFFFFFF, 0x0A0A28);
            if ((fr / 10) % 2) {
                fill(t, TV_W, TV_H, 2, 2, TV_W - 4, 1, 0xFFE080);
                fill(t, TV_W, TV_H, 2, TV_H - 3, TV_W - 4, 1, 0xFFE080);
            }
        } else if (mode == TV_BUILD) {
            static const char *shortw[] = { "STARTING", "RUNTIME", "READING DISC", "PASS 1", "TEST RUN", "PASS 2", "MAKING APP" };
            disc_icon(t, TV_W / 2, 14, 7, fr, 1);
            text_c(t, TV_W, TV_H, 26, "RECOMPILING", 0xFFD860, 0x000000);
            char nm[20];
            snprintf(nm, sizeof nm, "%.15s", l->b.g.name);
            for (char *c = nm; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
            text_c(t, TV_W, TV_H, 36, nm, 0xF4F0FF, 0x000000);
            int st = l->b.step >= 0 && l->b.step <= 6 ? l->b.step : 0;
            char line[32];
            snprintf(line, sizeof line, "%d/6 %s", st, shortw[st]);
            text_c(t, TV_W, TV_H, 47, line, 0x9098C8, 0x000000);
            /* the bar: done steps, the current one creeping along */
            int bw = TV_W - 16, x0 = 8, y0 = 58;
            fill(t, TV_W, TV_H, x0 - 1, y0 - 1, bw + 2, 6, 0x5060A0);
            fill(t, TV_W, TV_H, x0, y0, bw, 4, 0x080C20);
            int done = bw * (st > 0 ? st - 1 : 0) / 6;
            int creep = (int)((fr / 4) % (unsigned)(bw / 6));
            fill(t, TV_W, TV_H, x0, y0, done + creep, 4, 0x70F080);
        } else if (mode == TV_FAILED) {
            text_c(t, TV_W, TV_H, 6, "BUILD FAILED", 0xFFD860, 0x200000);
            wrap(t, 18, l->b.err[0] ? l->b.err : "SEE THE LOG", 15, 0xFFFFFF, 4);
            text_c(t, TV_W, TV_H, 58, "CLICK: LOG", 0xFFC0C0, 0x200000);
        } else if (mode == TV_CONFIRM) {
            char nm[20];
            snprintf(nm, sizeof nm, "%.15s", l->lib.games[l->sel].name);
            for (char *c = nm; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
            text_c(t, TV_W, TV_H, 8, "TAKE", 0xFFFFFF, 0x200000);
            text_c(t, TV_W, TV_H, 18, nm, 0xFFD860, 0x200000);
            text_c(t, TV_W, TV_H, 28, "OFF THE SHELF?", 0xFFFFFF, 0x200000);
            text_c(t, TV_W, TV_H, 44, "RETURN: YES", 0xFFC0C0, 0x200000);
            text_c(t, TV_W, TV_H, 54, "ESC: NO", 0xFFC0C0, 0x200000);
        }
    }
    /* the tube: scan lines and a little shimmer */
    for (int y = 1; y < TV_H; y += 2)
        for (int x = 0; x < TV_W; x++) t[y * TV_W + x] = scale_rgb(t[y * TV_W + x], 205);
    int band = (int)(fr % 140) - 10;
    for (int y = band; y < band + 3; y++)
        if (y >= 0 && y < TV_H)
            for (int x = 0; x < TV_W; x++) t[y * TV_W + x] = scale_rgb(t[y * TV_W + x], 280);
    if (mode == TV_GAME && l->hover_tv) {
        for (int x = 0; x < TV_W; x++) { t[x] = 0xFFE080; t[(TV_H - 1) * TV_W + x] = 0xFFE080; }
    }
}

/* ---- the room ---- */

static void draw(L *l)
{
    memcpy(l->scene, l->room.px, sizeof l->scene);
    for (int k = 0; k < ROOM_W * ROOM_H; k++) l->scene[k] &= 0xFFFFFFu;
    draw_tv(l);
    put(l->scene, ROOM_W, ROOM_H, l->tvbuf, TV_W, TV_H, TV_X, TV_Y);
    blit(l->scene, ROOM_W, ROOM_H, &l->glass, TV_X, TV_Y);
    /* the TV lights the wall around it a little */
    /* lights */
    if (l->game_pid) blit(l->scene, ROOM_W, ROOM_H, &l->cled, CONSOLE_LED_X - 2, CONSOLE_LED_Y - 2);
    if (l->pads.slot[0].g) blit(l->scene, ROOM_W, ROOM_H, &l->pled, PAD1_LED_X - 2, PAD1_LED_Y - 2);
    if (l->pads.slot[1].g) blit(l->scene, ROOM_W, ROOM_H, &l->pled, PAD2_LED_X - 2, PAD2_LED_Y - 2);
    /* the shelf */
    int first = l->page * SHELF_PER_PAGE;
    for (int k = 0; k < SHELF_PER_PAGE; k++) {
        int i = first + k;
        if (i >= l->lib.count) break;
        int x = shelf_x(k % SHELF_COLS), y = shelf_y(k / SHELF_COLS);
        int lift = i == l->sel ? 2 : 0;
        if (lift) fill(l->scene, ROOM_W, ROOM_H, x, y + CASE_H - 2, CASE_W, 2, 0x0A0604);   /* its shadow */
        y -= lift;
        blit(l->scene, ROOM_W, ROOM_H, &l->kase, x, y);
        put(l->scene, ROOM_W, ROOM_H, l->covers[i].insert, COVER_W, COVER_H, x + COVER_X, y + COVER_Y);
        blit(l->scene, ROOM_W, ROOM_H, &l->glare, x, y);
        if (!l->lib.games[i].app_ok)
            for (int yy = y; yy < y + CASE_H; yy++)
                for (int xx = x; xx < x + CASE_W; xx++) l->scene[yy * ROOM_W + xx] = scale_rgb(l->scene[yy * ROOM_W + xx], 90);
        if (i == l->sel) blit(l->scene, ROOM_W, ROOM_H, &l->hi, x - 2, y - 2);
    }
    int pages = lib_pages(&l->lib);
    if (pages > 1) {
        char pg[32];
        snprintf(pg, sizeof pg, "%d/%d", l->page + 1, pages);
        text(l->scene, ROOM_W, ROOM_H, PAGE_X - font_width(pg) / 2, PAGE_Y, pg, 0xF0D8A0, 0x2E1A14);
    }
}

/* ---- doing things ---- */

static void launch(L *l, int i)
{
    if (i < 0 || i >= l->lib.count) return;
    Game *g = &l->lib.games[i];
    if (!g->app_ok) return;
    char app[1200];
    lib_app_path(g, app, sizeof app);
    if (l->no_launch) { printf("LAUNCH %s\n", app); fflush(stdout); }
    else if (!l->game_pid) {
        pid_t pid = fork();
        if (pid == 0) {
#ifdef __APPLE__
            char *argv[] = { "/usr/bin/open", "-W", "-n", app, NULL };
            execv(argv[0], argv);
#else
            char exe[1400];
            snprintf(exe, sizeof exe, "%s/Contents/MacOS/%s", app, g->name);
            char *argv[] = { exe, NULL };
            execv(exe, argv);
#endif
            _exit(127);
        }
        if (pid > 0) { l->game_pid = pid; snprintf(l->playing, sizeof l->playing, "%s", g->name); }
    }
    char dir[1100];
    snprintf(dir, sizeof dir, "%s", g->dir);
    lib_played(g, 0);
    rescan(l, dir);                        /* it moves to the front */
}

static void start_build(L *l, const char *path)
{
    if (l->b.state == BUILD_RUNNING) return;
    l->show_failed = 0;
    l->confirm = 0;
    build_start(&l->b, &l->lib, l->kit, path, l->build_frames);
    l->b.started_ms = (long long)SDL_GetTicks();
    if (l->b.state == BUILD_FAILED) {
        l->show_failed = 1;
        fprintf(stderr, "launcher: %s\n", l->b.err);
    }
}

static void SDLCALL dialog_done(void *ctx, const char *const *list, int filter)
{
    (void)filter;
    L *l = ctx;
    if (!list || !list[0]) return;
    SDL_Event e;
    SDL_zero(e);
    e.type = l->ev_open;
    e.user.data1 = strdup(list[0]);
    SDL_PushEvent(&e);
}

static void open_dialog(L *l)
{
    if (l->no_launch) { printf("OPEN dialog\n"); fflush(stdout); return; }
    static const SDL_DialogFileFilter filt[] = { { "Saturn disc images", "cue;iso;bin" } };
    SDL_ShowOpenFileDialog(dialog_done, l, l->win, filt, 1, NULL, false);
}

#ifdef __APPLE__
static void run_quiet(const L *l, const char *a0, const char *a1, const char *a2)
{
    if (l->no_launch) { printf("OPEN %s %s\n", a0, a1); fflush(stdout); return; }
    pid_t pid = fork();
    if (pid == 0) {
        char *argv[] = { (char *)a0, (char *)a1, (char *)a2, NULL };
        execv(a0, argv);
        _exit(127);
    }
}
#endif

static void click_tv(L *l)
{
    int m = tv_mode(l);
    if (m == TV_FAILED) {
#ifdef __APPLE__
        if (l->b.log_path[0]) run_quiet(l, "/usr/bin/open", "-t", l->b.log_path);
#endif
        l->show_failed = 0;
        return;
    }
    if (m == TV_GAME) { launch(l, l->sel); return; }
    if (m == TV_IDLE && l->tools == BUILD_NO_CC) {
#ifdef __APPLE__
        run_quiet(l, "/usr/bin/xcode-select", "--install", NULL);
#endif
        return;
    }
    if (m == TV_IDLE) open_dialog(l);
}

static int case_at(const L *l, int x, int y)
{
    for (int k = 0; k < SHELF_PER_PAGE; k++) {
        int cx = shelf_x(k % SHELF_COLS), cy = shelf_y(k / SHELF_COLS);
        if (x >= cx && x < cx + CASE_W && y >= cy - 2 && y < cy + CASE_H) {
            int i = l->page * SHELF_PER_PAGE + k;
            return i < l->lib.count ? i : -1;
        }
    }
    return -1;
}

static void move_sel(L *l, int dx, int dy)
{
    l->show_failed = 0;
    if (!l->lib.count) return;
    if (l->sel < 0) { l->sel = l->page * SHELF_PER_PAGE < l->lib.count ? l->page * SHELF_PER_PAGE : 0; return; }
    int k = l->sel % SHELF_PER_PAGE, page = l->sel / SHELF_PER_PAGE;
    int col = k % SHELF_COLS + dx, row = k / SHELF_COLS + dy;
    if (col < 0) { if (page > 0) { page--; col = SHELF_COLS - 1; } else col = 0; }
    if (col >= SHELF_COLS) { if (page + 1 < lib_pages(&l->lib)) { page++; col = 0; } else col = SHELF_COLS - 1; }
    if (row < 0) row = 0;
    if (row >= SHELF_ROWS) row = SHELF_ROWS - 1;
    int i = page * SHELF_PER_PAGE + row * SHELF_COLS + col;
    if (i >= l->lib.count) i = l->lib.count - 1;
    l->sel = i;
    l->page = i / SHELF_PER_PAGE;
}

static void flip(L *l, int d)
{
    int p = l->page + d;
    if (p < 0 || p >= lib_pages(&l->lib)) return;
    l->page = p;
    l->sel = p * SHELF_PER_PAGE < l->lib.count ? p * SHELF_PER_PAGE : -1;
}

static void take_off(L *l)
{
    if (l->sel < 0) return;
    if (lib_remove(&l->lib.games[l->sel])) fprintf(stderr, "launcher: cannot remove %s\n", l->lib.games[l->sel].dir);
    l->confirm = 0;
    rescan(l, NULL);
}

static void key(L *l, SDL_Scancode sc, SDL_Keymod mod)
{
    if (l->confirm) {
        if (sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER || sc == SDL_SCANCODE_Y) take_off(l);
        else if (sc == SDL_SCANCODE_ESCAPE || sc == SDL_SCANCODE_N) l->confirm = 0;
        return;
    }
    if ((mod & SDL_KMOD_GUI) && sc == SDL_SCANCODE_O) { open_dialog(l); return; }
    switch (sc) {
    case SDL_SCANCODE_LEFT:  move_sel(l, -1, 0); break;
    case SDL_SCANCODE_RIGHT: move_sel(l, 1, 0); break;
    case SDL_SCANCODE_UP:    move_sel(l, 0, -1); break;
    case SDL_SCANCODE_DOWN:  move_sel(l, 0, 1); break;
    case SDL_SCANCODE_PAGEUP: flip(l, -1); break;
    case SDL_SCANCODE_PAGEDOWN: flip(l, 1); break;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE:
        if (l->sel >= 0) launch(l, l->sel);
        else click_tv(l);
        break;
    case SDL_SCANCODE_DELETE: case SDL_SCANCODE_BACKSPACE:
        if (l->sel >= 0) l->confirm = 1;
        break;
    case SDL_SCANCODE_ESCAPE:
        l->sel = -1;
        l->show_failed = 0;
        break;
    default: break;
    }
}

static int parse(const char *list, Step *st, int *n, int kind)
{
    char buf[4096];
    snprintf(buf, sizeof buf, "%s", list);
    for (char *tok = strtok(buf, ","); tok; tok = strtok(NULL, ",")) {
        char *colon = strchr(tok, ':');
        if (!colon || *n >= MAX_SCRIPT) return -1;
        *colon = 0;
        Step *s = &st[(*n)++];
        memset(s, 0, sizeof *s);
        s->frame = (unsigned)strtoul(tok, NULL, 10);
        char *v = colon + 1;
        if (kind == 0 || kind == 3) {                 /* keys, vpad */
            if (*v != '+' && *v != '-') return -1;
            s->down = *v++ == '+';
            if (kind == 0) {
                SDL_Scancode sc = SDL_GetScancodeFromName(v);
                if (sc == SDL_SCANCODE_UNKNOWN) return -1;
                s->code = (int)sc;
            } else {
                SDL_GamepadButton b = SDL_GetGamepadButtonFromString(v);
                if (b == SDL_GAMEPAD_BUTTON_INVALID) return -1;
                s->code = (int)b;
            }
        } else if (kind == 1) {                       /* drop: a path */
            s->text = strdup(v);
        } else {                                      /* drag, click: X,Y */
            if (*v == 'r') { s->right = 1; v++; }
            if (sscanf(v, "%d;%d", &s->x, &s->y) != 2 && sscanf(v, "%d.%d", &s->x, &s->y) != 2) return -1;
        }
    }
    return 0;
}

static void usage(void)
{
    fprintf(stderr, "usage: launcher [--headless] [--frames N] [--root DIR] [--art DIR] [--kit DIR] [--shot F.png]\n"
                    "                [--keys LIST] [--drop LIST] [--drag LIST] [--click LIST] [--vpad LIST]\n"
                    "                [--wait-build] [--build-frames N] [--no-launch] [--list]\n"
                    "  (in --drag and --click lists, X;Y: the comma separates steps)\n");
    exit(2);
}

static int make_dirs(const char *p)
{
    char buf[1100];
    snprintf(buf, sizeof buf, "%s", p);
    for (char *q = buf + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(buf, 0755); *q = '/'; }
    mkdir(buf, 0755);
    struct stat st;
    return stat(buf, &st) == 0 ? 0 : -1;
}

int main(int argc, char **argv)
{
    static L lv;
    L *l = &lv;
    l->sel = -1;
    unsigned frames = 0;
    int headless = 0, wait_build = 0, list = 0;
    const char *root = NULL, *shot = NULL;
    static Step keys[MAX_SCRIPT], drops[MAX_SCRIPT], drags[MAX_SCRIPT], clicks[MAX_SCRIPT], vpad[MAX_SCRIPT];
    int nkeys = 0, ndrops = 0, ndrags = 0, nclicks = 0, nvpad = 0;
    const char *akeys = NULL, *adrops = NULL, *adrags = NULL, *aclicks = NULL, *avpad = NULL;
    for (int a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--headless")) headless = 1;
        else if (!strcmp(argv[a], "--frames") && a + 1 < argc) frames = (unsigned)strtoul(argv[++a], NULL, 10);
        else if (!strcmp(argv[a], "--root") && a + 1 < argc) root = argv[++a];
        else if (!strcmp(argv[a], "--art") && a + 1 < argc) snprintf(l->art, sizeof l->art, "%s", argv[++a]);
        else if (!strcmp(argv[a], "--kit") && a + 1 < argc) snprintf(l->kit, sizeof l->kit, "%s", argv[++a]);
        else if (!strcmp(argv[a], "--shot") && a + 1 < argc) shot = argv[++a];
        else if (!strcmp(argv[a], "--keys") && a + 1 < argc) akeys = argv[++a];
        else if (!strcmp(argv[a], "--drop") && a + 1 < argc) adrops = argv[++a];
        else if (!strcmp(argv[a], "--drag") && a + 1 < argc) adrags = argv[++a];
        else if (!strcmp(argv[a], "--click") && a + 1 < argc) aclicks = argv[++a];
        else if (!strcmp(argv[a], "--vpad") && a + 1 < argc) avpad = argv[++a];
        else if (!strcmp(argv[a], "--wait-build")) wait_build = 1;
        else if (!strcmp(argv[a], "--build-frames") && a + 1 < argc) l->build_frames = (unsigned)strtoul(argv[++a], NULL, 10);
        else if (!strcmp(argv[a], "--no-launch")) l->no_launch = 1;
        else if (!strcmp(argv[a], "--list")) list = 1;
        else if (!strncmp(argv[a], "-psn_", 5)) continue;
        else usage();
    }
    signal(SIGPIPE, SIG_IGN);

    if (headless) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
    }
    pads_hints();
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) { fprintf(stderr, "launcher: SDL_Init: %s\n", SDL_GetError()); return 1; }
    if ((akeys && parse(akeys, keys, &nkeys, 0)) || (adrops && parse(adrops, drops, &ndrops, 1)) ||
        (adrags && parse(adrags, drags, &ndrags, 2)) || (aclicks && parse(aclicks, clicks, &nclicks, 2)) ||
        (avpad && parse(avpad, vpad, &nvpad, 3)))
        usage();
    l->ev_open = SDL_RegisterEvents(1);

    /* where things are */
    const char *base = SDL_GetBasePath();
    if (!l->art[0]) snprintf(l->art, sizeof l->art, "%sart", base ? base : "./");
    if (!l->kit[0]) snprintf(l->kit, sizeof l->kit, "%skit", base ? base : "./");
    char rootbuf[1024];
    if (root) snprintf(rootbuf, sizeof rootbuf, "%s", root);
    else {
        char *p = SDL_GetPrefPath("", "SaturnRecomp");
        snprintf(rootbuf, sizeof rootbuf, "%sLauncher", p ? p : "./");
        SDL_free(p);
    }
    if (make_dirs(rootbuf)) { fprintf(stderr, "launcher: cannot make %s\n", rootbuf); return 1; }
    snprintf(l->lib.root, sizeof l->lib.root, "%s", rootbuf);
    if (load(l, "room.png", &l->room) || load(l, "glass.png", &l->glass) || load(l, "case.png", &l->kase) ||
        load(l, "case_glare.png", &l->glare) || load(l, "case_empty.png", &l->empty) || load(l, "case_hi.png", &l->hi) ||
        load(l, "console_led.png", &l->cled) || load(l, "pad_led.png", &l->pled))
        return 1;
    if (l->room.w != ROOM_W || l->room.h != ROOM_H || l->glass.w != TV_W || l->glass.h != TV_H ||
        l->kase.w != CASE_W || l->kase.h != CASE_H) {
        fprintf(stderr, "launcher: the art does not fit the layout (layout.h)\n");
        return 1;
    }
    rescan(l, NULL);
    l->tools = build_tools(l->kit);

    /* the window: the room at a whole-number scale */
    SDL_PropertiesID wp = SDL_CreateProperties();
    SDL_SetStringProperty(wp, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Saturn Recomp");
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, ROOM_W * 3);
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, ROOM_H * 3);
    SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, !headless);
    SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_HIGH_PIXEL_DENSITY_BOOLEAN, true);
    if (headless) SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_EXTERNAL_GRAPHICS_CONTEXT_BOOLEAN, true);
    l->win = SDL_CreateWindowWithProperties(wp);
    SDL_DestroyProperties(wp);
    if (!l->win) { fprintf(stderr, "launcher: cannot open a window: %s\n", SDL_GetError()); return 1; }
    SDL_SetWindowMinimumSize(l->win, ROOM_W, ROOM_H);
    SDL_Renderer *ren = SDL_CreateRenderer(l->win, headless ? "software" : NULL);
    if (!ren) { fprintf(stderr, "launcher: SDL_CreateRenderer: %s\n", SDL_GetError()); return 1; }
    SDL_SetRenderVSync(ren, headless ? 0 : 1);
    SDL_SetRenderLogicalPresentation(ren, ROOM_W, ROOM_H, SDL_LOGICAL_PRESENTATION_INTEGER_SCALE);
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, ROOM_W, ROOM_H);
    if (!tex) { fprintf(stderr, "launcher: SDL_CreateTexture: %s\n", SDL_GetError()); return 1; }
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);

    SDL_Joystick *vjoy = NULL;
    if (nvpad) {
        SDL_VirtualJoystickDesc desc;
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.name = "virtual pad";
        SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
        if (!id || !(vjoy = SDL_OpenJoystick(id))) { fprintf(stderr, "launcher: virtual pad: %s\n", SDL_GetError()); return 1; }
    }

    int quit = 0, status = 0;
    uint16_t pad_prev = 0;
    unsigned px_prev = 0;
    uint64_t next = SDL_GetTicksNS();
    while (!quit) {
        /* waiting past --frames for a build: the frame count holds still, so the
         * picture (the scrolling name, the spinning disc) does not depend on how
         * long the build took, and no scripted event fires */
        int held = 0;
        if (frames && l->frame >= frames) {
            if (!(wait_build && l->b.state == BUILD_RUNNING)) break;
            held = 1;
            /* waiting for a build: no need to spin */
            if (SDL_GetTicks() - l->b.started_ms > 1800000) { fprintf(stderr, "launcher: the build took over 30 minutes\n"); status = 1; break; }
            SDL_Delay(20);
        }
        unsigned fr = held ? ~0u : l->frame;
        for (int i = 0; i < nkeys; i++)
            if (keys[i].frame == fr) {
                SDL_Event e;
                SDL_zero(e);
                e.type = keys[i].down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
                e.key.scancode = (SDL_Scancode)keys[i].code;
                e.key.down = keys[i].down != 0;
                e.key.windowID = SDL_GetWindowID(l->win);
                SDL_PushEvent(&e);
            }
        for (int i = 0; i < ndrops; i++)
            if (drops[i].frame == fr) {
                SDL_Event e;
                SDL_zero(e);
                e.type = SDL_EVENT_DROP_FILE;
                e.drop.data = drops[i].text;
                e.drop.windowID = SDL_GetWindowID(l->win);
                SDL_PushEvent(&e);
            }
        for (int i = 0; i < ndrags; i++)
            if (drags[i].frame == fr) { l->dragging = 1; l->hover_tv = 1; }
        for (int i = 0; i < nclicks; i++)
            if (clicks[i].frame == fr) {
                /* straight to the handler, in room dots */
                SDL_Event e;
                SDL_zero(e);
                e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
                e.button.button = clicks[i].right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
                e.button.x = (float)clicks[i].x;
                e.button.y = (float)clicks[i].y;
                e.button.windowID = 0;         /* 0: already in room dots */
                e.button.down = true;
                SDL_PushEvent(&e);
            }
        for (int i = 0; i < nvpad; i++)
            if (vpad[i].frame == fr && vjoy) SDL_SetJoystickVirtualButton(vjoy, vpad[i].code, vpad[i].down != 0);

        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == l->ev_open) { start_build(l, e.user.data1); free(e.user.data1); continue; }
            if ((e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) && e.button.windowID)
                SDL_ConvertEventToRenderCoordinates(ren, &e);
            switch (e.type) {
            case SDL_EVENT_QUIT: quit = 1; break;
            case SDL_EVENT_DROP_BEGIN: l->dragging = 1; break;
            case SDL_EVENT_DROP_POSITION: l->dragging = 1; break;
            case SDL_EVENT_DROP_COMPLETE: l->dragging = 0; break;
            case SDL_EVENT_DROP_FILE:
                l->dragging = 0;
                if (e.drop.data) { char p[1024]; snprintf(p, sizeof p, "%s", e.drop.data); start_build(l, p); }
                break;
            case SDL_EVENT_KEY_DOWN:
                if (e.key.mod & SDL_KMOD_GUI && e.key.scancode == SDL_SCANCODE_Q) { quit = 1; break; }
                key(l, e.key.scancode, e.key.mod);
                break;
            case SDL_EVENT_MOUSE_MOTION: {
                int x = (int)e.motion.x, y = (int)e.motion.y;
                l->hover_tv = x >= TV_BOX_X && x < TV_BOX_X + TV_BOX_W && y >= TV_BOX_Y && y < TV_BOX_Y + TV_BOX_H;
                int c = case_at(l, x, y);
                if (c >= 0 && !l->confirm) { l->sel = c; l->show_failed = 0; }
                break;
            }
            case SDL_EVENT_MOUSE_BUTTON_DOWN: {
                int x = (int)e.button.x, y = (int)e.button.y;
                int c = case_at(l, x, y);
                if (l->confirm) { l->confirm = 0; break; }
                if (c >= 0) {
                    l->sel = c;
                    if (e.button.button == SDL_BUTTON_RIGHT) l->confirm = 1;
                    else launch(l, c);
                } else if (x >= TV_BOX_X && x < TV_BOX_X + TV_BOX_W && y >= TV_BOX_Y && y < TV_BOX_Y + TV_BOX_H) {
                    click_tv(l);
                } else if (y >= SHELF_ROW0_Y - 4) {
                    l->sel = -1;                     /* an empty place: nothing picked */
                }
                break;
            }
            case SDL_EVENT_GAMEPAD_ADDED: pads_added(&l->pads, e.gdevice.which); break;
            case SDL_EVENT_GAMEPAD_REMOVED: pads_removed(&l->pads, e.gdevice.which); break;
            default: break;
            }
        }
        if (ndrags && l->dragging) {
            int still = 0;
            for (int i = 0; i < ndrags; i++) if (drags[i].frame <= fr && drags[i].frame + 30 > fr) still = 1;
            if (!still) l->dragging = 0;
        }

        /* controllers: d-pad picks, south plays, east cancels, north takes
         * off the shelf, shoulders flip pages */
        uint16_t pb = (uint16_t)(pads_bits(&l->pads, 0) | pads_bits(&l->pads, 1));
        unsigned px = pads_extra(&l->pads, 0) | pads_extra(&l->pads, 1);
        uint16_t press = (uint16_t)(pb & ~pad_prev);
        unsigned xpress = px & ~px_prev;
        pad_prev = pb;
        px_prev = px;
        if (l->confirm) {
            if (xpress & PX_OK) take_off(l);
            else if (xpress & PX_BACK) l->confirm = 0;
        } else {
            if (press & PAD_LEFT) move_sel(l, -1, 0);
            if (press & PAD_RIGHT) move_sel(l, 1, 0);
            if (press & PAD_UP) move_sel(l, 0, -1);
            if (press & PAD_DOWN) move_sel(l, 0, 1);
            if (press & PAD_Z) flip(l, -1);          /* left shoulder */
            if (press & PAD_C) flip(l, 1);           /* right shoulder */
            if ((xpress & PX_OK) || (press & PAD_START)) { if (l->sel >= 0) launch(l, l->sel); else click_tv(l); }
            if (xpress & PX_BACK) { l->sel = -1; l->show_failed = 0; }
            if ((press & PAD_Y) && l->sel >= 0) l->confirm = 1;   /* north */
        }

        /* a build going on; a game that ended */
        if (l->b.state == BUILD_RUNNING) {
            int st = build_poll(&l->b, (long long)(SDL_GetTicks()));
            if (st == BUILD_DONE) {
                printf("BUILT %s\n", l->b.g.dir);
                fflush(stdout);
                rescan(l, l->b.g.dir);
                launch(l, l->sel);
            } else if (st == BUILD_FAILED) {
                fprintf(stderr, "launcher: build failed: %s (log: %s)\n", l->b.err, l->b.log_path);
                l->show_failed = 1;
                if (wait_build) status = 1;
            }
        }
        if (l->game_pid) {
            int ws;
            if (waitpid(l->game_pid, &ws, WNOHANG) == l->game_pid) { l->game_pid = 0; l->playing[0] = 0; }
        }

        draw(l);
        SDL_UpdateTexture(tex, NULL, l->scene, ROOM_W * 4);
        SDL_SetRenderDrawColor(ren, 12, 8, 24, 255);
        SDL_RenderClear(ren);
        SDL_RenderTexture(ren, tex, NULL, NULL);
        SDL_RenderPresent(ren);
        if (!held) l->frame++;
        if (!frames && headless) SDL_Delay(1);
        if (!frames && !headless) {
            next += 16666667ull;
            uint64_t now = SDL_GetTicksNS();
            if (next > now) SDL_DelayNS(next - now);
            else next = now;
        }
    }
    if (shot && png_write(shot, l->scene, ROOM_W, ROOM_H)) { fprintf(stderr, "launcher: cannot write %s\n", shot); status = 1; }
    if (list) {
        for (int i = 0; i < l->lib.count; i++)
            printf("SHELF %d %s%s\n", i + 1, l->lib.games[i].name, l->lib.games[i].app_ok ? "" : " (no app)");
        fflush(stdout);
    }
    build_cancel(&l->b);
    pads_close(&l->pads);
    if (vjoy) SDL_CloseJoystick(vjoy);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(l->win);
    SDL_Quit();
    return status;
}
