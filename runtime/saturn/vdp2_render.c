/* VDP2 picture: back screen, NBG0-NBG3, RBG0-RBG1, priority, colour
 * calculation, colour offset, windows, and the VDP1 sprite layer with the
 * sprite window and shadows. See vdp2.h, plans/06-vdp2-display.md and
 * plans/07-vdp1.md.
 * Register names and bit positions follow Sega's VDP2 User's Manual.
 *
 * The whole picture is drawn from the registers and memory as they are
 * when vdp2_render is called (the machine calls it at V-blank IN).
 *
 * Step 14 (plans/14-speed-black-screens.md) made it faster without
 * changing a dot: colour RAM is turned into a table of colours once per
 * picture, each normal scroll screen is drawn a line at a time into a
 * line buffer (its pattern name read once per 8 x 8 cell), and the
 * priority and colour maths then read those buffers. The dot-by-dot
 * renderer it replaced is kept in tests/harness/vdp2_ref.c, and the
 * checks want both to give the same picture.
 */
#include "vdp2.h"
#include "saturn.h"
#include "vdp1_hi.h"
#include <string.h>
#ifdef __APPLE__
#include <dispatch/dispatch.h>
#endif

int vdp2_render_threads = 4;
int vdp2_vram_access = 0;

#define VRAM_MASK 0x7FFFFu        /* 4 Mbit VRAM (512 KB) */

typedef struct {
    const uint8_t *vram, *cram, *regs;
    const uint32_t *pal;    /* colour RAM entries 0-2047 as RGB (cram_color) */
    const uint8_t *msb;     /* their top bits (cram_msb) */
    unsigned coef_ok;       /* VRAM banks coefficient tables may be read from (access_setup) */
} Src;

static uint16_t R(const Src *s, uint32_t off) { return (uint16_t)((s->regs[off] << 8) | s->regs[off + 1]); }
static uint8_t  V8(const Src *s, uint32_t a) { return s->vram[a & VRAM_MASK]; }
static uint16_t V16(const Src *s, uint32_t a) { return (uint16_t)((V8(s, a) << 8) | V8(s, a + 1)); }
static uint32_t V32(const Src *s, uint32_t a) { return ((uint32_t)V16(s, a) << 16) | V16(s, a + 2); }

static uint32_t rgb555(uint16_t c)
{
    uint32_t r = (c & 31u) << 3, g = ((c >> 5) & 31u) << 3, b = ((c >> 10) & 31u) << 3;
    return (r << 16) | (g << 8) | b;
}

static uint32_t rgb888(uint32_t c)   /* VDP2 order: B in 23-16, G 15-8, R 7-0 */
{
    return ((c & 0xFFu) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFFu);
}

/* colour RAM entry for an 11-bit colour RAM address, worked out */
static uint32_t cram_color_calc(const Src *s, uint32_t addr)
{
    unsigned mode = (R(s, 0x00E) >> 12) & 3u;
    if (mode == 2) {
        uint32_t a = (addr & 0x3FFu) * 4u;
        uint32_t v = ((uint32_t)s->cram[a] << 24) | ((uint32_t)s->cram[a + 1] << 16) |
                     ((uint32_t)s->cram[a + 2] << 8) | s->cram[a + 3];
        return rgb888(v);
    }
    uint32_t a = (addr & (mode == 1 ? 0x7FFu : 0x3FFu)) * 2u;
    return rgb555((uint16_t)((s->cram[a] << 8) | s->cram[a + 1]));
}

/* ... and from the picture's table */
static uint32_t cram_color(const Src *s, uint32_t addr) { return s->pal[addr & 0x7FFu]; }

/* ---- one normal scroll screen ---- */

enum { CC16, CC256, CC2048, CC32K, CC16M };

typedef struct {
    int on;
    int id;                 /* 0-3, 4 = RBG0 (RBG1 uses NBG0's registers: id 0) */
    int bitmap;
    int colors;             /* CC16.. */
    int chsz;               /* 2x2 characters */
    int pn1;                /* 1-word pattern names */
    int cnsm;               /* character number supplement mode */
    uint16_t supp;          /* PNCN low 10 bits */
    unsigned plane_w, plane_h;   /* pixels */
    unsigned planes_x;      /* the map is planes_x x planes_x planes: 2 (NBG) or 4 (RBG) */
    uint32_t plane_addr[16];
    uint32_t page_bytes;
    unsigned bm_w, bm_h;
    uint32_t bm_addr;
    unsigned bm_pal;
    int tpon;
    unsigned caos;
    unsigned pri;
    int ccen;
    unsigned ccrt;
    int coen, cosl;
    /* scroll, as 11.8 fixed point (NBG2/3: integers << 8) */
    uint32_t sx, sy;
    uint32_t zx, zy;        /* coordinate increments, 3.8 */
    /* line scroll and vertical cell scroll (NBG0/NBG1) */
    int ls_x, ls_y, ls_zx, vcs;
    unsigned ls_interval;
    uint32_t ls_addr;
    int mosaic;
    /* windows: WCTL byte for this screen */
    unsigned wctl;
    /* rotation screens: screen-over mode and pattern name (PLSZ, OVPNRx) */
    int rot;
    unsigned ovr;
    uint16_t ovpn;
    /* VRAM banks (bit 0 = A0 .. 3 = B1) this screen has no time to read:
     * pattern names, and character or bitmap dots (access_setup) */
    unsigned no_pn, no_cg;
} Layer;

static void layer_setup(const Src *s, Layer *L, int id)
{
    memset(L, 0, sizeof *L);
    L->id = id;
    uint16_t bgon = R(s, 0x020);
    L->on = (bgon >> id) & 1;
    L->tpon = (bgon >> (8 + id)) & 1;

    uint16_t chctla = R(s, 0x028), chctlb = R(s, 0x02A);
    switch (id) {
    case 0:
        L->colors = (chctla >> 4) & 7; L->bitmap = (chctla >> 1) & 1; L->chsz = chctla & 1;
        L->bm_w = (chctla & 8) ? 1024 : 512; L->bm_h = (chctla & 4) ? 512 : 256;
        break;
    case 1:
        L->colors = (chctla >> 12) & 3; L->bitmap = (chctla >> 9) & 1; L->chsz = (chctla >> 8) & 1;
        L->bm_w = (chctla & 0x800) ? 1024 : 512; L->bm_h = (chctla & 0x400) ? 512 : 256;
        break;
    case 2:
        L->colors = (chctlb >> 1) & 1; L->chsz = chctlb & 1;
        break;
    case 3:
        L->colors = (chctlb >> 5) & 1; L->chsz = (chctlb >> 4) & 1;
        break;
    default:                                    /* RBG0 */
        L->colors = (chctlb >> 12) & 7; L->bitmap = (chctlb >> 9) & 1; L->chsz = (chctlb >> 8) & 1;
        L->bm_w = 512; L->bm_h = (chctlb & 0x400) ? 512 : 256;
        break;
    }
    if (L->colors > CC16M) L->colors = CC16M;   /* "setting prohibited" values */

    uint16_t pncn = R(s, 0x030 + 2u * (unsigned)id);
    L->pn1 = (pncn >> 15) & 1;
    L->cnsm = (pncn >> 14) & 1;
    L->supp = pncn & 0x3FFu;

    /* planes and map */
    unsigned plsz = (R(s, 0x03A) >> (2 * id)) & 3u;
    unsigned pw = plsz == 0 ? 1 : 2, ph = plsz == 3 ? 2 : 1;   /* 2 ("prohibited") as 2x1 */
    L->plane_w = 512 * pw;
    L->plane_h = 512 * ph;
    unsigned mpof = (R(s, 0x03C) >> (4 * id)) & 7u;
    unsigned used = L->pn1 ? (L->chsz ? 0x1FFu : 0x7Fu) : (L->chsz ? 0xFFu : 0x3Fu);
    L->page_bytes = L->pn1 ? (L->chsz ? 0x800u : 0x2000u) : (L->chsz ? 0x1000u : 0x4000u);
    unsigned pages = pw * ph;
    L->planes_x = 2;
    for (unsigned i = 0; i < 4; i++) {
        uint16_t m = R(s, 0x040 + 4u * (unsigned)id + (i >= 2 ? 2u : 0u));
        unsigned mp = (i & 1) ? (m >> 8) & 0x3Fu : m & 0x3Fu;
        unsigned v = ((mpof << 6) | mp) & used & ~(pages - 1u);
        L->plane_addr[i] = (v * L->page_bytes) & VRAM_MASK;
    }
    L->bm_addr = (mpof * 0x20000u) & VRAM_MASK;
    uint16_t bmpna = R(s, 0x02C);
    L->bm_pal = id == 1 ? (bmpna >> 8) & 7u : bmpna & 7u;

    L->caos = (R(s, 0x0E4) >> (4 * id)) & 7u;
    L->pri = (R(s, id < 2 ? 0x0F8 : 0x0FA) >> ((id & 1) ? 8 : 0)) & 7u;
    L->ccen = (R(s, 0x0EC) >> id) & 1;
    L->ccrt = (R(s, id < 2 ? 0x108 : 0x10A) >> ((id & 1) ? 8 : 0)) & 31u;
    L->coen = (R(s, 0x110) >> id) & 1;
    L->cosl = (R(s, 0x112) >> id) & 1;

    if (id < 2) {
        uint32_t b = id ? 0x080u : 0x070u;
        L->sx = ((R(s, b) & 0x7FFu) << 8) | (R(s, b + 2) >> 8);
        L->sy = ((R(s, b + 4) & 0x7FFu) << 8) | (R(s, b + 6) >> 8);
        L->zx = ((R(s, b + 8) & 7u) << 8) | (R(s, b + 10) >> 8);
        L->zy = ((R(s, b + 12) & 7u) << 8) | (R(s, b + 14) >> 8);
        uint16_t scr = (uint16_t)(R(s, 0x09A) >> (8 * id));
        L->vcs = scr & 1;
        L->ls_x = (scr >> 1) & 1;
        L->ls_y = (scr >> 2) & 1;
        L->ls_zx = (scr >> 3) & 1;
        L->ls_interval = 1u << ((scr >> 4) & 3u);
        L->ls_addr = ((((uint32_t)R(s, 0x0A0 + 4u * (unsigned)id) & 7u) << 16 | (R(s, 0x0A2 + 4u * (unsigned)id) & 0xFFFEu)) << 1) & VRAM_MASK;
    } else if (id < 4) {
        uint32_t b = id == 2 ? 0x090u : 0x094u;
        L->sx = (R(s, b) & 0x7FFu) << 8;
        L->sy = (R(s, b + 2) & 0x7FFu) << 8;
        L->zx = L->zy = 0x100;
        L->bitmap = 0;
    }
    L->mosaic = (R(s, 0x022) >> id) & 1;
    if (L->mosaic) L->vcs = 0;       /* mosaic wins over vertical cell scroll */
    L->wctl = (R(s, id < 2 ? 0x0D0 : 0x0D2) >> ((id & 1) ? 8 : 0)) & 0xFFu;
    if (id == 4) {                  /* RBG0's own registers */
        L->caos = R(s, 0x0E6) & 7u;
        L->pri = R(s, 0x0FC) & 7u;
        L->ccrt = R(s, 0x10C) & 31u;
        L->wctl = R(s, 0x0D4) & 0xFFu;
        L->bm_pal = R(s, 0x02E) & 7u;
        L->mosaic = 0;
    }
    if (L->pri == 0) L->on = 0;     /* priority 0: not shown */
}

/* ---- rotation screens ---- */

static int name_dot(const Src *s, const Layer *L, uint32_t pnv, int one_word, unsigned px, unsigned py, uint32_t *rgb);

/* The 8 x 8 map cell last looked up: what name_dot works out from the
 * pattern name, kept while the dots stay in the same cell. */
typedef struct {
    uint32_t key;               /* (map y / 8) << 16 | map x / 8, or ~0 */
    uint32_t base;              /* the 8 x 8 cell's dot data */
    unsigned pal, hf, vf;
} CellCache;

static int layer_dot_cached(const Src *s, const Layer *L, CellCache *cc, uint32_t x, uint32_t y, uint32_t *rgb);

/* The map of rotation parameter p (0 = A, 1 = B): 4 x 4 planes, plane
 * size, map offset or bitmap boundary, screen-over mode and name. The
 * character settings already in L stay (RBG0's own, or NBG0's for RBG1). */
static void rot_map(const Src *s, Layer *L, int p)
{
    uint16_t plsz_r = R(s, 0x03A);
    unsigned plsz = (plsz_r >> (p ? 12 : 8)) & 3u;
    unsigned pw = plsz == 0 ? 1 : 2, ph = plsz == 3 ? 2 : 1;
    L->rot = 1;
    L->planes_x = 4;
    L->plane_w = 512 * pw;
    L->plane_h = 512 * ph;
    L->ovr = (plsz_r >> (p ? 14 : 10)) & 3u;
    L->ovpn = R(s, p ? 0x0BA : 0x0B8);
    unsigned mpof = (R(s, 0x03E) >> (p ? 4 : 0)) & 7u;
    unsigned used = L->pn1 ? (L->chsz ? 0x1FFu : 0x7Fu) : (L->chsz ? 0xFFu : 0x3Fu);
    L->page_bytes = L->pn1 ? (L->chsz ? 0x800u : 0x2000u) : (L->chsz ? 0x1000u : 0x4000u);
    unsigned pages = pw * ph;
    for (unsigned i = 0; i < 16; i++) {
        uint16_t m = R(s, 0x050 + 0x10u * (unsigned)p + 2u * (i / 2));
        unsigned mp = (i & 1) ? (m >> 8) & 0x3Fu : m & 0x3Fu;
        unsigned v = ((mpof << 6) | mp) & used & ~(pages - 1u);
        L->plane_addr[i] = (v * L->page_bytes) & VRAM_MASK;
    }
    L->bm_addr = (mpof * 0x20000u) & VRAM_MASK;
    /* no scroll registers, line scroll or mosaic on a rotation screen */
    L->ls_x = L->ls_y = L->ls_zx = L->vcs = L->mosaic = 0;
}

/* ---- VRAM access timing (plans/20, off unless vdp2_vram_access) ----
 * VRAM has four banks, each with eight reading slots per character width
 * (four in the high resolutions). CYCA0L-CYCB1U say who reads in each
 * slot; a normal screen can read its pattern names, its dots or its
 * vertical cell scroll table only from banks with a slot of that kind.
 * The banks RBG0 uses go by RAMCTL instead. What cannot be read reads as
 * zeros (Mednafen's measurements). How many slots a screen would need is
 * not checked. */
static unsigned bank_of(uint32_t a) { return (a >> 17) & 3u; }

/* the slots of a bank: an undivided half of VRAM goes by its first bank */
static unsigned bank_regs(const Src *s, unsigned bank)
{
    return bank & (2u | ((R(s, 0x00E) >> (8 + (bank >> 1))) & 1u));
}

static int has_slot(const Src *s, unsigned bank, unsigned kind)
{
    uint32_t r = 0x010u + 4u * bank_regs(s, bank);
    uint32_t slots = (uint32_t)R(s, r) << 16 | R(s, r + 2);
    unsigned n = (R(s, 0x000) & 6u) ? 4 : 8;
    for (unsigned i = 0; i < n; i++)
        if (((slots >> (28 - 4 * i)) & 15u) == kind) return 1;
    return 0;
}

/* The vertical cell scroll value of every column of a line (plans/23, the
 * order of reads as in Mednafen). In each round of 8 access cycles (4 in
 * hi-res) every slot for a screen that scrolls so reads the next entry of
 * the one table both screens share. A value read in the first cycles is
 * for this column, a later one for the next, a late one for the one after.
 * Two slots for a screen step over every other entry (Mega Man 8). A
 * program that gives a screen no slot gets one entry per column, as
 * before (access_setup turns it off with --vram-timing). */
#define VCS_COLS (VDP2_MAX_W / 8 + 2)
static void vcs_read(const Src *s, const Layer *L, uint32_t addr, uint32_t out[2][VCS_COLS])
{
    int on[2] = { L[0].on && !L[0].rot && L[0].vcs, L[1].on && !L[1].rot && L[1].vcs };
    int both = on[0] && on[1];
    unsigned n = (R(s, 0x000) & 6u) ? 4 : 8;
    unsigned kind[4][8];
    unsigned found = 0;
    for (unsigned b = 0; b < 4; b++) {
        uint32_t r = 0x010u + 4u * bank_regs(s, b), slots = (uint32_t)R(s, r) << 16 | R(s, r + 2);
        for (unsigned c = 0; c < n; c++) {
            kind[b][c] = (slots >> (28 - 4 * c)) & 15u;
            if (b == bank_of(addr)) found |= (kind[b][c] == 12u) | (kind[b][c] == 13u) << 1;
        }
    }
    for (int i = 0; i < 2; i++) {
        if (!on[i] || (found >> i & 1u)) continue;
        for (unsigned x = 0; x < VCS_COLS; x++) {
            uint32_t a = addr + (both ? 8u : 4u) * x + (both && i == 1 ? 4u : 0u);
            out[i][x] = ((V16(s, a) & 0x7FFu) << 8) | (V16(s, a + 2) >> 8);
        }
        on[i] = 0;
    }
    if (!on[0] && !on[1]) return;
    uint32_t last[2] = { 0, 0 }, now[2] = { 0, 0 };
    for (int pass = 0; pass < 2; pass++) {       /* a line starts with what the line before read last */
        uint32_t a = addr;
        now[0] = last[0]; now[1] = last[1];
        for (unsigned x = 0; x < VCS_COLS; x++)
            for (unsigned c = 0; c < n; c++) {
                unsigned k = kind[bank_of(a)][c], step = 0;
                for (unsigned i = 0; i < 2; i++) {
                    if (!on[i]) continue;
                    if (c == 3 + i) { out[i][x] = now[i]; now[i] = last[i]; }
                    if (k == 12u + i) {
                        last[i] = ((V16(s, a) & 0x7FFu) << 8) | (V16(s, a + 2) >> 8);
                        if (c <= (i ? 2u : x ? 1u : 2u)) now[i] = last[i];
                    }
                    for (unsigned b = 0; b < 4; b++) step |= kind[b][c] == 12u + i;
                }
                a = (a + 4u * step) & VRAM_MASK;
            }
    }
}

static void access_setup(const Src *s, Layer *L, uint32_t vcs_addr)
{
    uint16_t bgon = R(s, 0x020), ramctl = R(s, 0x00E);
    unsigned id = (unsigned)L->id;
    L->no_pn = L->no_cg = 15;
    for (unsigned b = 0; b < 4; b++) {
        unsigned rot_use = (ramctl >> (2 * bank_regs(s, b))) & 3u;   /* 1 coefficients, 2 names, 3 dots */
        int pn, cg;
        if (id == 4) {
            int mine = b < 2 || !(bgon & 0x20u);                     /* RBG1 has the B banks */
            pn = mine && rot_use == 2; cg = mine && rot_use == 3;
        } else if (L->rot) {
            pn = b == 3; cg = b == 2;
        } else if (((bgon & 0x20u) && b >= 2) || ((bgon & 0x10u) && rot_use)) {
            pn = cg = 0;
        } else {
            pn = has_slot(s, b, id); cg = has_slot(s, b, 4u + id);
        }
        if (pn) L->no_pn &= ~(1u << b);
        if (cg) L->no_cg &= ~(1u << b);
    }
    if (L->vcs && !has_slot(s, bank_of(vcs_addr), 12u + id)) L->vcs = 0;   /* reads 0: no scroll */
}

static unsigned coef_banks(const Src *s)
{
    unsigned ok = 0;
    for (unsigned b = 0; b < 4; b++)
        if (((R(s, 0x00E) >> (2 * bank_regs(s, b))) & 3u) == 1) ok |= 1u << b;
    return ok;
}

/* signed field: bits hi..lo of v (lo bits below cleared), sign at hi */
static int64_t sfield(uint32_t v, int hi, int lo)
{
    uint64_t m = ((hi == 31 ? 0xFFFFFFFFull : ((1ull << (hi + 1)) - 1))) & ~((1ull << lo) - 1);
    int64_t x = (int64_t)(v & m);
    if (v & (1u << hi)) x -= (int64_t)1 << (hi + 1);
    return x;
}

/* a * b for numbers with 16 fraction bits, rounded down */
static int64_t fmul(int64_t a, int64_t b)
{
    int64_t p = a * b;
    return p >= 0 ? p >> 16 : -((-p + 65535) >> 16);
}

/* One rotation parameter table (figure 6.2/6.3 of the manual), every
 * value with 16 fraction bits. */
typedef struct {
    int64_t xst, yst, zst, dxst, dyst, dx, dy, a, b, c, d, e, f;
    int64_t px, py, pz, cx, cy, cz, mx, my, kx, ky, kast, dkast, dkax;
    /* KTCTL / KTAOF for this table */
    int kte, kword, kmode;
    uint32_t kbase;
} RotParam;

static void rot_read(const Src *s, int p, RotParam *P)
{
    uint32_t t = (((((uint32_t)R(s, 0x0BC) & 7u) << 16) | (R(s, 0x0BE) & 0xFFFEu)) << 1) & ~0x80u;
    if (p) t += 0x80u;
#define L32(o) V32(s, t + (o))
#define I14(o) (sfield(V16(s, t + (o)), 13, 0) * 65536)
    P->xst = sfield(L32(0x00), 28, 6); P->yst = sfield(L32(0x04), 28, 6); P->zst = sfield(L32(0x08), 28, 6);
    P->dxst = sfield(L32(0x0C), 18, 6); P->dyst = sfield(L32(0x10), 18, 6);
    P->dx = sfield(L32(0x14), 18, 6);   P->dy = sfield(L32(0x18), 18, 6);
    P->a = sfield(L32(0x1C), 19, 6); P->b = sfield(L32(0x20), 19, 6); P->c = sfield(L32(0x24), 19, 6);
    P->d = sfield(L32(0x28), 19, 6); P->e = sfield(L32(0x2C), 19, 6); P->f = sfield(L32(0x30), 19, 6);
    P->px = I14(0x34); P->py = I14(0x36); P->pz = I14(0x38);
    P->cx = I14(0x3C); P->cy = I14(0x3E); P->cz = I14(0x40);
    P->mx = sfield(L32(0x44), 29, 6); P->my = sfield(L32(0x48), 29, 6);
    P->kx = sfield(L32(0x4C), 23, 0); P->ky = sfield(L32(0x50), 23, 0);
    P->kast = (int64_t)(L32(0x54) & 0xFFFFFFC0u);
    P->dkast = sfield(L32(0x58), 25, 6); P->dkax = sfield(L32(0x5C), 25, 6);
#undef L32
#undef I14
    unsigned kt = (R(s, 0x0B4) >> (p ? 8 : 0)) & 0xFFu, of = (R(s, 0x0B6) >> (p ? 8 : 0)) & 7u;
    P->kte = kt & 1;
    P->kword = (kt >> 1) & 1;
    P->kmode = (kt >> 2) & 3;
    P->kbase = P->kword ? of * 0x20000u : (of & 3u) * 0x40000u;
}

/* the line's part of the coordinate formula (section 6.1) */
typedef struct { int64_t xsp, ysp, xp, yp, ddx, ddy, ka; } RotLine;

static void rot_line(const RotParam *P, unsigned v, RotLine *o)
{
    int64_t sx = P->xst + P->dxst * (int64_t)v, sy = P->yst + P->dyst * (int64_t)v;
    o->xsp = fmul(P->a, sx - P->px) + fmul(P->b, sy - P->py) + fmul(P->c, P->zst - P->pz);
    o->ysp = fmul(P->d, sx - P->px) + fmul(P->e, sy - P->py) + fmul(P->f, P->zst - P->pz);
    o->xp = fmul(P->a, P->px - P->cx) + fmul(P->b, P->py - P->cy) + fmul(P->c, P->pz - P->cz) + P->cx + P->mx;
    o->yp = fmul(P->d, P->px - P->cx) + fmul(P->e, P->py - P->cy) + fmul(P->f, P->pz - P->cz) + P->cy + P->my;
    o->ddx = fmul(P->a, P->dx) + fmul(P->b, P->dy);
    o->ddy = fmul(P->d, P->dx) + fmul(P->e, P->dy);
    o->ka = P->kast + P->dkast * (int64_t)v;
}

/* Coefficient data at table address ka (figure 6.7): returns its top bit,
 * the value in *val (16 fraction bits). */
static int coef_read(const Src *s, const RotParam *P, int64_t ka, int64_t *val)
{
    uint32_t idx = (uint32_t)(ka >> 16);
    uint32_t raw;
    unsigned size = P->kword ? 2u : 4u;
    if (R(s, 0x00E) & 0x8000u) {                    /* CRKTE: second half of colour RAM */
        uint32_t a = 0x800u + ((idx & 0x3FFu) * size & 0x7FFu);
        raw = size == 4 ? ((uint32_t)s->cram[a] << 24 | (uint32_t)s->cram[a + 1] << 16 |
                           (uint32_t)s->cram[a + 2] << 8 | s->cram[(a + 3) & 0xFFFu])
                        : (uint32_t)(s->cram[a] << 8 | s->cram[a + 1]);
    } else {
        uint32_t a = P->kbase + idx * size;
        raw = !((s->coef_ok >> bank_of(a)) & 1u) ? 0 : size == 4 ? V32(s, a) : V16(s, a);
    }
    if (size == 4) {
        *val = sfield(raw, 23, 0) * (P->kmode == 3 ? 256 : 1);
        return (int)(raw >> 31);
    }
    *val = sfield(raw, 14, 0) * (P->kmode == 3 ? 16384 : 64);
    return (int)((raw >> 15) & 1);
}

/* Map coordinates of dot x of a line; 0 if the coefficient data makes the
 * dot transparent. per_dot = 0: the coefficient is read once a line. */
static int rot_coords(const Src *s, const RotParam *P, const RotLine *ln, unsigned x, int per_dot,
                      int64_t *mx, int64_t *my)
{
    int64_t kx = P->kx, ky = P->ky, xp = ln->xp;
    if (P->kte) {
        int64_t v;
        if (coef_read(s, P, ln->ka + (per_dot ? P->dkax * (int64_t)x : 0), &v)) return 0;
        switch (P->kmode) {
        case 0:  kx = ky = v; break;
        case 1:  kx = v; break;
        case 2:  ky = v; break;
        default: xp = v; break;
        }
    }
    int64_t X = fmul(kx, ln->xsp + ln->ddx * (int64_t)x) + xp;
    int64_t Y = fmul(ky, ln->ysp + ln->ddy * (int64_t)x) + ln->yp;
    *mx = X >= 0 ? X >> 16 : -((-X + 65535) >> 16);
    *my = Y >= 0 ? Y >> 16 : -((-Y + 65535) >> 16);
    return 1;
}

/* the dot at map coordinates (x, y) of a rotation screen, with its
 * screen-over mode (PLSZ RxOVR) */
static int rot_dot(const Src *s, const Layer *L, CellCache *cc, int64_t x, int64_t y, uint32_t *rgb)
{
    int64_t w = L->bitmap ? L->bm_w : (int64_t)(L->planes_x * L->plane_w);
    int64_t h = L->bitmap ? L->bm_h : (int64_t)(L->planes_x * L->plane_h);
    switch (L->ovr) {
    case 1:                         /* the screen-over character outside (cells) */
        if (!L->bitmap && (x < 0 || y < 0 || x >= w || y >= h))
            return name_dot(s, L, L->ovpn, 1, (unsigned)(x & 15), (unsigned)(y & 15), rgb);
        break;
    case 2:                         /* transparent outside */
        if (x < 0 || y < 0 || x >= w || y >= h) return 0;
        break;
    case 3:                         /* 512 x 512, transparent outside */
        if (x < 0 || y < 0 || x >= 512 || y >= 512) return 0;
        break;
    default:
        break;
    }
    return layer_dot_cached(s, L, cc, (uint32_t)x, (uint32_t)y, rgb);
}

/* dot colour data of a character or bitmap dot: returns 0 if transparent,
 * else 1 with the colour in *rgb */
typedef struct { unsigned dot; uint32_t raw; } Dot;

static int fetch_dot(const Src *s, const Layer *L, uint32_t base, unsigned dx, unsigned dy, unsigned row_dots, Dot *d)
{
    uint32_t idx = (uint32_t)dy * row_dots + dx;
    if (L->no_cg) {
        static const uint8_t bits[5] = { 4, 8, 16, 16, 32 };
        if ((L->no_cg >> bank_of(base + idx * bits[L->colors] / 8)) & 1u) return L->tpon;   /* dot 0 */
    }
    switch (L->colors) {
    case CC16: {
        uint8_t b = V8(s, base + idx / 2);
        d->dot = (idx & 1) ? b & 15u : b >> 4;
        return L->tpon || d->dot != 0;
    }
    case CC256:
        d->dot = V8(s, base + idx);
        return L->tpon || d->dot != 0;
    case CC2048:
        d->dot = V16(s, base + idx * 2) & 0x7FFu;
        return L->tpon || d->dot != 0;
    case CC32K:
        d->raw = V16(s, base + idx * 2);
        return L->tpon || (d->raw & 0x8000u);
    default:
        d->raw = V32(s, base + idx * 4);
        return L->tpon || (d->raw & 0x80000000u);
    }
}

static uint32_t dot_color(const Src *s, const Layer *L, const Dot *d, unsigned pal)
{
    uint32_t a;
    switch (L->colors) {
    case CC16:   a = (pal << 4) | d->dot; break;
    case CC256:  a = ((pal & 0x70u) << 4) | d->dot; break;
    case CC2048: a = d->dot; break;
    case CC32K:  return rgb555((uint16_t)d->raw);
    default:     return rgb888(d->raw);
    }
    return cram_color(s, (a + (L->caos << 8)) & 0x7FFu);
}

static const unsigned cell_bytes[5] = { 32, 64, 128, 128, 256 };

/* the dot (px, py) of the cell a pattern name points at (1- or 2-word
 * form); px, py count within the plane, so only their low bits matter */
static int name_dot(const Src *s, const Layer *L, uint32_t pnv, int one_word, unsigned px, unsigned py, uint32_t *rgb)
{
    Dot d = { 0, 0 };
    unsigned charnum, pal, hf = 0, vf = 0;
    if (!one_word) {
        uint32_t pn = pnv;
        vf = (pn >> 31) & 1; hf = (pn >> 30) & 1;
        pal = (pn >> 16) & 0x7Fu;
        charnum = pn & 0x7FFFu;
    } else {
        uint16_t pn = (uint16_t)pnv;
        unsigned sp = L->supp;
        pal = L->colors == CC16 ? ((pn >> 12) & 15u) | (((sp >> 5) & 7u) << 4) : ((pn >> 12) & 7u) << 4;
        if (!L->cnsm) {
            vf = (pn >> 11) & 1; hf = (pn >> 10) & 1;
            unsigned lo = pn & 0x3FFu;
            charnum = L->chsz ? ((sp & 0x1Cu) << 10) | (lo << 2) | (sp & 3u)
                              : ((sp & 0x1Fu) << 10) | lo;
        } else {
            unsigned lo = pn & 0xFFFu;
            charnum = L->chsz ? ((sp & 0x10u) << 10) | (lo << 2) | (sp & 3u)
                              : ((sp & 0x1Cu) << 10) | lo;
        }
    }
    unsigned size = L->chsz ? 16 : 8;
    unsigned tx = px % size, ty = py % size;
    if (hf) tx = size - 1 - tx;
    if (vf) ty = size - 1 - ty;
    unsigned cell = (ty / 8) * 2 + tx / 8;
    uint32_t base = charnum * 0x20u + cell * cell_bytes[L->colors];
    if (!fetch_dot(s, L, base, tx & 7, ty & 7, 8, &d)) return 0;
    *rgb = dot_color(s, L, &d, pal);
    return 1;
}

/* ---- a normal screen a line at a time ---- */

/* the colour of the screen at map coordinates (x, y), 0 if transparent;
 * cc keeps the last 8 x 8 cell looked up */
static int layer_dot_cached(const Src *s, const Layer *L, CellCache *cc, uint32_t x, uint32_t y, uint32_t *rgb)
{
    Dot d = { 0, 0 };
    if (L->bitmap) {
        x &= L->bm_w - 1;
        y &= L->bm_h - 1;
        if (!fetch_dot(s, L, L->bm_addr, x, y, L->bm_w, &d)) return 0;
        *rgb = dot_color(s, L, &d, L->bm_pal << 4);
        return 1;
    }
    /* the map and plane sizes are powers of two */
    unsigned mw = L->planes_x * L->plane_w, mh = L->planes_x * L->plane_h;
    x &= mw - 1;
    y &= mh - 1;
    uint32_t key = (y >> 3) << 16 | (x >> 3);
    if (key != cc->key) {
        unsigned plane = x / L->plane_w + L->planes_x * (y / L->plane_h);
        unsigned px = x & (L->plane_w - 1), py = y & (L->plane_h - 1);
        unsigned page = px / 512 + (py / 512) * (L->plane_w / 512);
        unsigned cx = (px & 511) / 8, cy = (py & 511) / 8;
        unsigned idx = L->chsz ? (cy / 2) * 32 + cx / 2 : cy * 64 + cx;
        uint32_t ea = L->plane_addr[plane] + page * L->page_bytes + idx * (L->pn1 ? 2u : 4u);
        uint32_t pnv = L->pn1 ? V16(s, ea) : V32(s, ea);
        if ((L->no_pn >> bank_of(ea)) & 1u) pnv = 0;
        /* as name_dot */
        unsigned charnum, pal, hf = 0, vf = 0;
        if (!L->pn1) {
            vf = (pnv >> 31) & 1; hf = (pnv >> 30) & 1;
            pal = (pnv >> 16) & 0x7Fu;
            charnum = pnv & 0x7FFFu;
        } else {
            uint16_t pn = (uint16_t)pnv;
            unsigned sp = L->supp;
            pal = L->colors == CC16 ? ((pn >> 12) & 15u) | (((sp >> 5) & 7u) << 4) : ((pn >> 12) & 7u) << 4;
            if (!L->cnsm) {
                vf = (pn >> 11) & 1; hf = (pn >> 10) & 1;
                unsigned lo = pn & 0x3FFu;
                charnum = L->chsz ? ((sp & 0x1Cu) << 10) | (lo << 2) | (sp & 3u)
                                  : ((sp & 0x1Fu) << 10) | lo;
            } else {
                unsigned lo = pn & 0xFFFu;
                charnum = L->chsz ? ((sp & 0x10u) << 10) | (lo << 2) | (sp & 3u)
                                  : ((sp & 0x1Cu) << 10) | lo;
            }
        }
        unsigned size = L->chsz ? 16 : 8;
        unsigned tx = px % size, ty = py % size;
        if (hf) tx = size - 1 - tx;
        if (vf) ty = size - 1 - ty;
        unsigned cell = (ty / 8) * 2 + tx / 8;
        cc->key = key;
        cc->base = charnum * 0x20u + cell * cell_bytes[L->colors];
        cc->pal = pal; cc->hf = hf; cc->vf = vf;
    }
    /* within an 8 x 8 cell, size - 1 - t keeps the low 3 bits as 7 - t */
    unsigned tx = x & 7u, ty = y & 7u;
    if (cc->hf) tx = 7u - tx;
    if (cc->vf) ty = 7u - ty;
    if (!fetch_dot(s, L, cc->base, tx, ty, 8, &d)) return 0;
    *rgb = dot_color(s, L, &d, cc->pal);
    return 1;
}

/* ---- windows ---- */

typedef struct {
    unsigned sx[2], ex[2], sy[2], ey[2];
    int line[2];
    uint32_t lwta[2];
    int hires;
    int dd;             /* double-density interlace: Y bit 0 ignored */
    int sw;             /* the current dot is inside the sprite window */
} Windows;

static void windows_setup(const Src *s, Windows *w, int hires, int dd)
{
    w->hires = hires;
    w->dd = dd;
    for (int i = 0; i < 2; i++) {
        uint32_t b = 0x0C0u + 8u * (unsigned)i;
        unsigned sx = R(s, b) & 0x3FFu, ex = R(s, b + 4) & 0x3FFu;
        w->sx[i] = hires ? sx : sx >> 1;
        w->ex[i] = hires ? ex : ex >> 1;
        w->sy[i] = R(s, b + 2) & 0x1FFu;
        w->ey[i] = R(s, b + 6) & 0x1FFu;
        uint16_t u = R(s, 0x0D8 + 4u * (unsigned)i), l = R(s, 0x0DA + 4u * (unsigned)i);
        w->line[i] = (u >> 15) & 1;
        w->lwta[i] = ((((uint32_t)u & 7u) << 16 | (l & 0xFFFEu)) << 1) & VRAM_MASK;
    }
}

/* is (x, y) inside normal window i (borders inside) */
static int win_inside(const Src *s, const Windows *w, int i, unsigned x, unsigned y)
{
    /* double-density interlace: the registers hold the field's line
     * number in bits 8-1, bit 0 is ignored (VDP2 manual table 8.2), so
     * a window covers both lines of a pair */
    unsigned wy = w->dd ? y & ~1u : y, sy = w->dd ? w->sy[i] & ~1u : w->sy[i], ey = w->dd ? w->ey[i] & ~1u : w->ey[i];
    if (sy > ey || wy < sy || wy > ey) return 0;
    unsigned sx = w->sx[i], ex = w->ex[i];
    if (w->line[i]) {
        uint32_t a = w->lwta[i] + 4u * y;
        sx = V16(s, a) & 0x3FFu;
        ex = V16(s, a + 2) & 0x3FFu;
        if (!w->hires) { sx >>= 1; ex >>= 1; }
    }
    return sx <= ex && x >= sx && x <= ex;
}

/* is (x, y) in the window effective area given a WCTL byte */
static int win_effective(const Src *s, const Windows *w, unsigned wctl, unsigned x, unsigned y)
{
    int use0 = (wctl >> 1) & 1, use1 = (wctl >> 3) & 1, usesw = (wctl >> 5) & 1;
    int and_logic = (wctl >> 7) & 1;
    if (!use0 && !use1 && !usesw) return and_logic;
    int e0 = use0 ? win_inside(s, w, 0, x, y) ^ (int)(wctl & 1) : and_logic;
    int e1 = use1 ? win_inside(s, w, 1, x, y) ^ (int)((wctl >> 2) & 1) : and_logic;
    int es = usesw ? w->sw ^ (int)((wctl >> 4) & 1) : and_logic;
    return and_logic ? (e0 && e1 && es) : (e0 || e1 || es);
}

/* ---- colour maths ---- */

static uint32_t blend(uint32_t top, uint32_t second, unsigned ratio, int add)
{
    uint32_t out = 0;
    for (int sh = 0; sh < 24; sh += 8) {
        unsigned a = (top >> sh) & 0xFFu, b = (second >> sh) & 0xFFu, c;
        if (add) { c = a + b; if (c > 255) c = 255; }
        else c = (a * (31u - ratio) + b * (ratio + 1u)) >> 5;
        out |= (uint32_t)c << sh;
    }
    return out;
}

static int sext9(unsigned v) { v &= 0x1FFu; return (v & 0x100u) ? (int)v - 512 : (int)v; }

/* colour offset A or B (COAR..COBB): R G B */
static void offset_read(const Src *s, int sel, int o[3])
{
    uint32_t b = sel ? 0x11Au : 0x114u;
    o[0] = sext9(R(s, b)); o[1] = sext9(R(s, b + 2)); o[2] = sext9(R(s, b + 4));
}

static uint32_t offset(const int o[3], uint32_t c)
{
    uint32_t out = 0;
    for (int i = 0; i < 3; i++) {
        int sh = 16 - 8 * i;
        int v = (int)((c >> sh) & 0xFFu) + o[i];
        if (v < 0) v = 0;
        if (v > 255) v = 255;
        out |= (uint32_t)v << sh;
    }
    return out;
}

/* ---- the sprite layer (VDP2 manual chapters 9 and 14) ---- */

/* the top bit of a colour RAM entry (colour calculation condition 3) */
static int cram_msb_calc(const Src *s, uint32_t addr)
{
    unsigned mode = (R(s, 0x00E) >> 12) & 3u;
    if (mode == 2) return s->cram[(addr & 0x3FFu) * 4u] >> 7;
    return s->cram[(addr & (mode == 1 ? 0x7FFu : 0x3FFu)) * 2u] >> 7;
}

static int cram_msb(const Src *s, uint32_t addr) { return s->msb[addr & 0x7FFu]; }

/* bit positions of the sprite types: priority, ratio and dot colour
 * fields as (shift, width); sd = the type has the shadow/window bit 15 */
typedef struct { uint8_t prs, prw, ccs, ccw, dcw, sd; } SprType;
static const SprType spr_types[16] = {
    { 14, 2, 11, 3, 11, 0 }, { 13, 3, 11, 2, 11, 0 },   /* 0, 1 */
    { 14, 1, 11, 3, 11, 1 }, { 13, 2, 11, 2, 11, 1 },   /* 2, 3 */
    { 13, 2, 10, 3, 10, 1 }, { 12, 3, 11, 1, 11, 1 },   /* 4, 5 */
    { 12, 3, 10, 2, 10, 1 }, { 12, 3,  9, 3,  9, 1 },   /* 6, 7 */
    {  7, 1,  0, 0,  7, 0 }, {  7, 1,  6, 1,  6, 0 },   /* 8, 9 */
    {  6, 2,  0, 0,  6, 0 }, {  0, 0,  6, 2,  6, 0 },   /* A, B */
    {  7, 1,  0, 0,  8, 0 }, {  7, 1,  6, 1,  8, 0 },   /* C, D: shared bits */
    {  6, 2,  0, 0,  8, 0 }, {  0, 0,  6, 2,  8, 0 },   /* E, F */
};

enum { SPR_NONE, SPR_DOT, SPR_NORMAL_SHADOW, SPR_SPRITE_SHADOW, SPR_TP_SHADOW };

typedef struct {
    int kind;           /* SPR_* */
    unsigned pri;       /* priority number (0: not shown) */
    unsigned ccrt;      /* colour calculation ratio */
    int ccok;           /* the colour calculation condition holds */
    uint32_t col;       /* RGB 8:8:8 */
    int win;            /* inside the sprite window */
} SprDot;

typedef struct {
    const uint8_t *fb;
    unsigned fbw, fbh;
    int bpp8, rot, hires;
    unsigned type, spwin, mixed, ccc, ccn, caos;
    uint8_t pri[8], ccrt[8];    /* PRISA-D and CCRSA-D by number */
} Sprites;

#define SPR_OUTSIDE 0x10000u      /* no framebuffer there */

/* the sprite dot at screen (x, y): VDP2 manual 9.1, 9.2 and 14.1 */
static inline uint32_t sprite_value(const Sprites *sp, unsigned x, unsigned y)
{
    uint32_t v;
    if (!sp->rot) {
        /* VDP1 sends VDP2 one 16-bit framebuffer word per normal-width
         * dot (rows of 512 words), whatever either side's mode: a hi-res
         * screen (640/704) shows each word on two dots. In VDP1's 8-bit
         * hi-res mode a word holds two dots, high byte first; a hi-res
         * screen shows both, a normal one only the high byte. (Mednafen,
         * VDP1_GetLine and DrawSpriteData; the 480P mode demo's 640-dot
         * modes with VDP1 left in its 512 x 256 mode.) */
        unsigned wx = sp->hires ? x >> 1 : x;
        if (wx >= 512u || y >= 256u) return SPR_OUTSIDE;
        const uint8_t *w = sp->fb + (y * 512u + wx) * 2u;
        v = sp->bpp8 ? w[sp->hires ? (x & 1u) : 0u] : (uint32_t)((w[0] << 8) | w[1]);
    } else {
        if (x >= sp->fbw || y >= sp->fbh) return SPR_OUTSIDE;
        v = sp->bpp8 ? sp->fb[y * sp->fbw + x]
                     : (uint32_t)((sp->fb[(y * sp->fbw + x) * 2u] << 8) | sp->fb[(y * sp->fbw + x) * 2u + 1u]);
    }
    return v;
}

/* what a framebuffer value means */
static inline void sprite_dot(const Src *s, const Sprites *sp, uint32_t v, SprDot *o)
{
    o->kind = SPR_NONE;
    o->win = 0;
    if (v == SPR_OUTSIDE) return;
    const SprType *t = &spr_types[sp->type];
    unsigned prn = 0, ccn = 0;
    if (!sp->bpp8 && sp->mixed && (v & 0x8000u)) {
        /* RGB dot: priority and ratio registers 0, condition 3 always met */
        o->kind = SPR_DOT;
        o->col = rgb555((uint16_t)v);
        o->ccok = 1;
    } else {
        int sd = t->sd && !sp->bpp8 && (v & 0x8000u);
        if (sd && sp->spwin) {               /* the sprite window bit */
            o->win = 1;
            v &= 0x7FFFu;
        }
        uint32_t dcmask = (1u << t->dcw) - 1u;
        uint32_t dc = v & dcmask;
        prn = t->prw ? (v >> t->prs) & ((1u << t->prw) - 1u) : 0;
        ccn = t->ccw ? (v >> t->ccs) & ((1u << t->ccw) - 1u) : 0;
        if (dc == dcmask - 1u) {
            o->kind = SPR_NORMAL_SHADOW;
        } else if (sd && !sp->spwin) {
            if (v & 0x7FFFu) o->kind = SPR_SPRITE_SHADOW;   /* the bits under the MSB decode as usual */
            else { o->kind = SPR_TP_SHADOW; prn = 0; }
        } else if (dc == 0) {
            return;                            /* transparent */
        } else {
            o->kind = SPR_DOT;
        }
        if (o->kind == SPR_DOT || o->kind == SPR_SPRITE_SHADOW) {
            uint32_t a = (dc + (sp->caos << 8)) & 0x7FFu;
            o->col = cram_color(s, a);
            o->ccok = cram_msb(s, a);          /* condition 3, replaced below */
        }
    }
    o->pri = sp->pri[prn];
    o->ccrt = sp->ccrt[ccn];
    if (sp->ccc == 0) o->ccok = o->pri <= sp->ccn;
    else if (sp->ccc == 1) o->ccok = o->pri == sp->ccn;
    else if (sp->ccc == 2) o->ccok = o->pri >= sp->ccn;
    if (o->pri == 0) o->kind = SPR_NONE;      /* priority 0: transparent */
}

static uint32_t halve(uint32_t c) { return (c >> 1) & 0x7F7F7Fu; }

/* ---- the picture ---- */

static uint32_t back_color(const Src *s, unsigned y)
{
    uint32_t u = R(s, 0x0AC), l = R(s, 0x0AE);
    uint32_t a = (((u & 7u) << 16) | l) * 2u;
    if (u & 0x8000u) a += 2u * y;
    return rgb555(V16(s, a));
}


/* What every line of a picture needs: set up once, then read by the
 * lines (which may be drawn by several threads at once, see below). */
typedef struct {
    Src s;
    Layer L[5], LB;
    const RotParam *P;
    RotLine (*rln)[VDP2_MAX_H];
    unsigned rpmd, rp_wctl;
    Windows win;
    uint16_t ccctl, sdctl;
    unsigned cc_wctl, mz_h, mz_v, bk_ccrt, sp_wctl;
    const uint32_t (*vcs)[VCS_COLS];
    int bk_coen, bk_cosl, sp_ccen, sp_coen, sp_cosl;
    Sprites sp;
    uint32_t (*lx)[VDP2_MAX_H], (*lyc)[VDP2_MAX_H], (*lzx)[VDP2_MAX_H];
    int ofs[2][3];
    unsigned w, h, bands;
    int dd;
    Vdp2Frame *f;
    /* the picture at the large size (plans/24), kx x ky dots for each */
    int large;
    Vdp1HiView hv;
    unsigned kx, ky;
} Pic;

/* Where screen dot (x, y)'s finer dots are: returns the framebuffer dot,
 * and which of its columns and rows they show. As in sprite_value: a
 * hi-res screen shows a 16-bit dot over two screen dots, and both lines
 * of double interlace show the same row. */
static int large_dot(const Pic *pc, unsigned x, unsigned y, uint32_t *at, const uint8_t **cols, const uint8_t **rows,
                     const uint8_t (*colmap)[VDP1_HI_MAX], const uint8_t (*rowmap)[VDP1_HI_MAX])
{
    const Sprites *sp = &pc->sp;
    unsigned fy = pc->dd ? y >> 1 : y, fx = x;
    *rows = rowmap[pc->dd ? y & 1u : 0];
    *cols = colmap[0];
    if (!sp->rot) {
        if (sp->bpp8) fx = sp->hires ? x : 2u * x;
        else if (sp->hires) { fx = x >> 1; *cols = colmap[x & 1u]; }
    }
    if (fx >= pc->hv.w || fy >= pc->hv.h) return 0;
    *at = fy * pc->hv.w + fx;
    return pc->hv.detail[*at];
}

/* draw lines y0 .. y1 - 1 */
static void draw_lines(const Pic *pc, unsigned y0, unsigned y1)
{
    const Src s = pc->s;
    const Layer *L = pc->L, LB = pc->LB;
    const RotParam *P = pc->P;
    RotLine (*rln)[VDP2_MAX_H] = pc->rln;
    const unsigned rpmd = pc->rpmd, rp_wctl = pc->rp_wctl;
    Windows win = pc->win;
    const uint16_t ccctl = pc->ccctl, sdctl = pc->sdctl;
    const unsigned cc_wctl = pc->cc_wctl, mz_h = pc->mz_h, mz_v = pc->mz_v, bk_ccrt = pc->bk_ccrt, sp_wctl = pc->sp_wctl;
    const int bk_coen = pc->bk_coen, bk_cosl = pc->bk_cosl;
    const int sp_ccen = pc->sp_ccen, sp_coen = pc->sp_coen, sp_cosl = pc->sp_cosl;
    const Sprites sp = pc->sp;
    uint32_t (*lx)[VDP2_MAX_H] = pc->lx, (*lyc)[VDP2_MAX_H] = pc->lyc, (*lzx)[VDP2_MAX_H] = pc->lzx;
    const int (*ofs)[3] = pc->ofs;
    const unsigned w = pc->w;
    const int dd = pc->dd;
    Vdp2Frame *f = pc->f;
    /* line buffers of the normal screens: colour, and 1 where not
     * transparent */
    uint32_t lcol[4][VDP2_MAX_W];
    uint8_t lok[4][VDP2_MAX_W];
    /* finer columns and rows of a framebuffer dot, per half of it */
    const unsigned kx = pc->kx, ky = pc->ky, lw = w * kx;
    uint8_t colmap[2][VDP1_HI_MAX], rowmap[2][VDP1_HI_MAX];
    if (pc->large) {
        unsigned hc = !pc->sp.rot && !pc->sp.bpp8 && pc->sp.hires ? 2 : 1, hr = dd ? 2 : 1;
        for (unsigned p = 0; p < 2; p++) {
            for (unsigned k = 0; k < kx; k++) colmap[p][k] = (uint8_t)(hc == 2 ? (p * kx + k) * pc->hv.sx / (2u * kx) : k * pc->hv.sx / kx);
            for (unsigned k = 0; k < ky; k++) rowmap[p][k] = (uint8_t)(hr == 2 ? (p * ky + k) * pc->hv.sy / (2u * ky) : k * pc->hv.sy / ky);
        }
    }

    for (unsigned y = y0; y < y1; y++) {
        uint32_t bk = back_color(&s, y);
        for (int i = 0; i < 4; i++) {
            const Layer *l = &L[i];
            if (!l->on || l->rot) continue;
            CellCache cc = { ~0u, 0, 0, 0, 0 };
            unsigned my = l->mosaic ? (dd ? y - y % (2u * mz_v) : y - y % mz_v) : y;
            uint32_t vcell = ~0u, vscr = 0;
            int vzoom = i < 2 && ((R(&s, 0x098) >> (8 * i)) & 3u);
            for (unsigned x = 0; x < w; x++) {
                /* mosaic: every dot of a block shows the block's first dot */
                unsigned mx = l->mosaic ? x - x % mz_h : x;
                /* in double-density interlace a mosaic screen shows as
                 * single-density: blocks of mz_v field lines (manual 4.11) */
                uint32_t yc = lyc[i][my];
                uint32_t xc = lx[i][my] + lzx[i][my] * mx;
                if (l->vcs) {
                    /* a column is a cell of the screen, where that is not shrunk */
                    uint32_t cell = vzoom ? x >> 3 : xc >> 11;
                    if (cell != vcell) { vcell = cell; vscr = pc->vcs[i][vzoom ? x >> 3 : (x + 7) >> 3]; }
                    yc += vscr;
                }
                lok[i][x] = (uint8_t)layer_dot_cached(&s, l, &cc, xc >> 8, yc >> 8, &lcol[i][x]);
            }
        }
        CellCache rcc[3] = { { ~0u, 0, 0, 0, 0 }, { ~0u, 0, 0, 0, 0 }, { ~0u, 0, 0, 0, 0 } };   /* RBG1, RBG0 by A, by B */
        for (unsigned x = 0; x < w; x++) {
            /* With a large picture every different value in the dot's
             * block goes through all of this once; the normal one first. */
            uint32_t vals[1 + VDP1_HI_MAX * VDP1_HI_MAX], outs[1 + VDP1_HI_MAX * VDP1_HI_MAX];
            uint8_t which[VDP1_HI_MAX * VDP1_HI_MAX];
            unsigned nv = 1, iv = 0;
            int det = 0;
            vals[0] = sprite_value(&sp, x, dd ? y >> 1 : y);
            if (pc->large) {
                uint32_t at;
                const uint8_t *cols, *rows;
                det = large_dot(pc, x, y, &at, &cols, &rows, (const uint8_t (*)[VDP1_HI_MAX])colmap, (const uint8_t (*)[VDP1_HI_MAX])rowmap);
                if (det) {
                    const uint16_t *blk = pc->hv.px + (size_t)at * pc->hv.sx * pc->hv.sy;
                    unsigned lv = 0;
                    for (unsigned b = 0; b < ky; b++)
                        for (unsigned a = 0; a < kx; a++) {
                            uint32_t v = blk[rows[b] * pc->hv.sx + cols[a]];
                            if (v != vals[lv]) {
                                for (lv = 0; lv < nv && vals[lv] != v; lv++) ;
                                if (lv == nv) vals[nv++] = v;
                            }
                            which[b * kx + a] = (uint8_t)lv;
                        }
                }
            }
        next_value:;
            SprDot sd;
            sprite_dot(&s, &sp, vals[iv], &sd);
            win.sw = sd.win;
            if (sd.kind == SPR_TP_SHADOW && !(sdctl & 0x100u)) sd.kind = SPR_NONE;   /* TPSDSL */
            if (sd.kind != SPR_NONE && sp_wctl && win_effective(&s, &win, sp_wctl, x, y)) sd.kind = SPR_NONE;
            /* the top two images among the scroll screens */
            uint32_t col[2] = { bk, bk };
            int who[2] = { -1, -1 };      /* -1 = back screen */
            unsigned prio[2] = { 0, 0 };
            static const int order[5] = { 4, 0, 1, 2, 3 };   /* equal numbers: RBG0, NBG0/RBG1, NBG1-3 */
            for (int k = 0; k < 5; k++) {
                int i = order[k];
                const Layer *l = &L[i];
                if (!l->on) continue;
                if (l->pri < prio[1] || (who[1] >= 0 && l->pri == prio[1])) continue;   /* cannot be in the top two */
                if (l->wctl && win_effective(&s, &win, l->wctl, x, y)) continue;
                uint32_t c;
                if (l->rot) {
                    /* which rotation parameter: RBG1 always B; RBG0 by RPMD */
                    int p = i == 0 ? 1 : 0, per_dot = 1;
                    if (i == 4) {
                        if (rpmd == 1) p = 1;
                        else if (rpmd == 3) p = rp_wctl && win_effective(&s, &win, rp_wctl, x, y);
                        else if (rpmd == 2 && P[0].kte) {
                            int64_t v;
                            p = coef_read(&s, &P[0], rln[0][y].ka + P[0].dkax * (int64_t)x, &v);
                            per_dot = !p;     /* B's coefficients only line by line in mode 2 */
                        }
                    }
                    int64_t mx, my;
                    if (!rot_coords(&s, &P[p], &rln[p][y], x, per_dot, &mx, &my)) continue;
                    if (!rot_dot(&s, p && i == 4 ? &LB : l, &rcc[i == 0 ? 0 : 1 + p], mx, my, &c)) continue;
                    goto have_dot;
                }
                if (!lok[i][x]) continue;
                c = lcol[i][x];
            have_dot:
                /* insert: higher number first; equal numbers keep NBG0..3 order */
                if (who[0] < 0 || l->pri > prio[0]) {
                    col[1] = col[0]; who[1] = who[0]; prio[1] = prio[0];
                    col[0] = c; who[0] = i; prio[0] = l->pri;
                } else {
                    col[1] = c; who[1] = i; prio[1] = l->pri;
                }
            }
            /* the sprite: it wins ties (VDP2 manual table 11.1); a shadow
             * sprite acts only as the top image and is never shown */
            int shadow = 0;
            if (sd.kind != SPR_NONE && (who[0] < 0 || sd.pri >= prio[0])) {
                if (sd.kind == SPR_DOT || sd.kind == SPR_SPRITE_SHADOW) {
                    col[1] = col[0]; who[1] = who[0]; prio[1] = prio[0];
                    col[0] = sd.col; who[0] = 5; prio[0] = sd.pri;
                    shadow = sd.kind == SPR_SPRITE_SHADOW;
                } else {
                    /* normal and transparent shadow: the screen below, if its SDEN is set */
                    shadow = (sdctl >> (who[0] < 0 ? 5 : who[0])) & 1u;
                }
            } else if (sd.kind == SPR_DOT && (who[1] < 0 || sd.pri >= prio[1])) {
                col[1] = sd.col; who[1] = 5; prio[1] = sd.pri;
            }
            uint32_t out = col[0];
            int coen, cosl;
            int ccwin = cc_wctl && win_effective(&s, &win, cc_wctl, x, y);
            unsigned second_ccrt = who[1] == 5 ? sd.ccrt : who[1] >= 0 ? L[who[1]].ccrt : bk_ccrt;
            if (who[0] == 5) {
                if (sp_ccen && sd.ccok && !ccwin) {
                    unsigned ratio = (ccctl & 0x200u) ? second_ccrt : sd.ccrt;
                    out = blend(col[0], col[1], ratio, (ccctl & 0x100u) != 0);
                }
                coen = sp_coen; cosl = sp_cosl;
            } else if (who[0] >= 0) {
                const Layer *t = &L[who[0]];
                if (t->ccen && !ccwin) {
                    unsigned ratio = (ccctl & 0x200u) ? second_ccrt : t->ccrt;
                    out = blend(col[0], col[1], ratio, (ccctl & 0x100u) != 0);
                }
                coen = t->coen; cosl = t->cosl;
            } else {
                coen = bk_coen; cosl = bk_cosl;
            }
            if (coen) out = offset(ofs[cosl], out);
            if (shadow) out = halve(out);     /* after colour calculation and offset */
            if (!iv) f->px[y * w + x] = out;
            if (pc->large) {
                outs[iv] = out;
                if (++iv < nv) goto next_value;
                uint32_t *lp = vdp1_hi_picture.px + (size_t)(y * ky) * lw + x * kx;
                if (det) {
                    for (unsigned b = 0; b < ky; b++)
                        for (unsigned a = 0; a < kx; a++) lp[b * lw + a] = outs[which[b * kx + a]];
                } else {
                    for (unsigned b = 0; b < ky; b++)
                        for (unsigned a = 0; a < kx; a++) lp[b * lw + a] = outs[0];
                }
            }
        }
    }
}

/* Lines are drawn in bands, several at once on the Mac (Grand Central
 * Dispatch); each line depends only on the picture's set-up, so the
 * picture is the same however the bands are shared out. */
static void draw_band(void *ctx, size_t i)
{
    const Pic *pc = ctx;
    unsigned per = (pc->h + pc->bands - 1) / pc->bands;
    unsigned y0 = (unsigned)i * per, y1 = y0 + per;
    if (y1 > pc->h) y1 = pc->h;
    if (y0 < y1) draw_lines(pc, y0, y1);
}

void vdp2_render(const SaturnState *st, Vdp2Frame *f)
{
    static uint32_t pal[0x800];
    static uint8_t msb[0x800];
    Src s = { st->vdp2_vram, st->vdp2_cram, st->vdp2_regs, pal, msb, 15 };
    for (uint32_t a = 0; a < 0x800u; a++) {
        pal[a] = cram_color_calc(&s, a);
        msb[a] = (uint8_t)cram_msb_calc(&s, a);
    }
    uint16_t tvmd = R(&s, 0x000);
    unsigned w = vdp2_width(st->vdp2_regs), h = vdp2_height(st->vdp2_regs, st->vdp2.pal);
    /* Double-density interlace: the picture holds both fields, 448/480/512
     * lines; screen line y is field line y / 2 of the odd field (y even)
     * or the even field (y odd). Scroll screens, line tables and the back
     * screen work in these lines (the manual: both fields' table entries
     * stored together); rotation parameters and VDP1's framebuffer go by
     * field line (Mednafen). */
    int dd = vdp2_double(st->vdp2_regs);
    if (dd) h *= 2;
    f->w = w;
    f->h = h;
    const int hi_n = vdp1_hi_size(st);
    if (hi_n) vdp1_hi_picture.on = 0;
    if (!(tvmd & 0x8000u)) {                        /* DISP = 0 */
        for (unsigned y = 0; y < h; y++) {
            uint32_t c = (tvmd & 0x100u) ? back_color(&s, y) : 0;
            for (unsigned x = 0; x < w; x++) f->px[y * w + x] = c;
        }
        return;
    }
    int hires = (tvmd & 2u) != 0;

    Layer L[5];                       /* NBG0-3 (NBG0's place: RBG1), RBG0 with rotation parameter A */
    for (int i = 0; i < 5; i++) layer_setup(&s, &L[i], i);
    /* screens that cannot be shown with these colour counts and reductions */
    uint16_t zmctl = R(&s, 0x098);
    if (L[0].colors == CC2048 || L[0].colors == CC32K) L[2].on = 0;
    if (L[0].colors == CC16M) L[1].on = L[2].on = L[3].on = 0;
    if (L[1].colors == CC2048 || L[1].colors == CC32K) L[3].on = 0;
    if ((zmctl & 2u) || ((zmctl & 1u) && L[0].colors == CC256)) L[2].on = 0;
    if ((zmctl & 0x200u) || ((zmctl & 0x100u) && L[1].colors == CC256)) L[3].on = 0;
    /* rotation screens: RBG0 (parameter A, and B where it switches), and
     * RBG1 (parameter B, NBG0's registers) which leaves no NBG */
    Layer LB;
    int rbg1 = L[4].on && (R(&s, 0x020) & 0x20u);
    if (L[4].on) {
        rot_map(&s, &L[4], 0);
        LB = L[4];
        rot_map(&s, &LB, 1);
    }
    if (rbg1) {
        L[1].on = L[2].on = L[3].on = 0;
        L[0].on = L[0].pri != 0;
        rot_map(&s, &L[0], 1);
    } else if ((R(&s, 0x020) & 0x20u)) {
        /* RBG1 without RBG0 cannot be shown; NBG0 stays as it is */
    }
    uint32_t vcs_addr = ((((uint32_t)R(&s, 0x09C) & 7u) << 16 | (R(&s, 0x09E) & 0xFFFEu)) << 1) & VRAM_MASK;
    if (vdp2_vram_access) {
        for (int i = 0; i < 5; i++) if (L[i].on) access_setup(&s, &L[i], vcs_addr);
        if (L[4].on) access_setup(&s, &LB, vcs_addr);
        s.coef_ok = coef_banks(&s);
    }
    static RotParam P[2];
    static RotLine rln[2][VDP2_MAX_H];
    unsigned rpmd = R(&s, 0x0B0) & 3u, rp_wctl = R(&s, 0x0D6) & 0xFFu;
    if (L[4].on) {
        rot_read(&s, 0, &P[0]);
        rot_read(&s, 1, &P[1]);
        for (unsigned y = 0; y < h; y++) {
            unsigned fl = dd ? y >> 1 : y;
            rot_line(&P[0], fl, &rln[0][y]); rot_line(&P[1], fl, &rln[1][y]);
        }
    }

    Windows win;
    windows_setup(&s, &win, hires, dd);
    uint16_t ccctl = R(&s, 0x0EC);
    unsigned cc_wctl = (R(&s, 0x0D6) >> 8) & 0xFFu;
    unsigned mz_h = ((R(&s, 0x022) >> 8) & 15u) + 1, mz_v = ((R(&s, 0x022) >> 12) & 15u) + 1;
    static uint32_t vcs[2][VCS_COLS];
    vcs_read(&s, L, vcs_addr, vcs);
    unsigned bk_ccrt = (R(&s, 0x10E) >> 8) & 31u;
    int bk_coen = (R(&s, 0x110) >> 5) & 1, bk_cosl = (R(&s, 0x112) >> 5) & 1;

    /* the sprite layer: the framebuffer VDP1 shows */
    Sprites sp;
    {
        unsigned tvm = st->vdp1.tvmr & 7u;
        vdp1_fb_shape(tvm, &sp.fbw, &sp.fbh, &sp.bpp8);
        sp.rot = (tvm & 2u) != 0;
        sp.hires = hires;
        sp.fb = st->vdp1_fb[(st->vdp1.draw ^ 1u) & 1u];
        uint16_t spctl = R(&s, 0x0E0);
        sp.type = spctl & 15u;
        sp.spwin = (spctl >> 4) & 1u;
        sp.mixed = (spctl >> 5) & 1u;
        sp.ccn = (spctl >> 8) & 7u;
        sp.ccc = (spctl >> 12) & 3u;
        sp.caos = (R(&s, 0x0E6) >> 4) & 7u;
        for (unsigned n = 0; n < 8; n++) {
            sp.pri[n] = (uint8_t)((R(&s, 0x0F0 + 2u * (n >> 1)) >> ((n & 1u) ? 8 : 0)) & 7u);
            sp.ccrt[n] = (uint8_t)((R(&s, 0x100 + 2u * (n >> 1)) >> ((n & 1u) ? 8 : 0)) & 31u);
        }
    }
    uint16_t sdctl = R(&s, 0x0E2);
    int sp_ccen = (ccctl >> 6) & 1, sp_coen = (R(&s, 0x110) >> 6) & 1, sp_cosl = (R(&s, 0x112) >> 6) & 1;
    unsigned sp_wctl = (R(&s, 0x0D4) >> 8) & 0xFFu;

    /* Each line's start coordinates and X increment per screen. The
     * vertical coordinate is an accumulator: it starts at the scroll value
     * and grows by the vertical increment each line; a line scroll table
     * read reloads it (scroll value + table value), as the manual's note
     * on lines between table reads describes. */
    static uint32_t lx[4][VDP2_MAX_H], lyc[4][VDP2_MAX_H], lzx[4][VDP2_MAX_H];
    for (int i = 0; i < 4; i++) {
        if (L[i].rot) continue;
        uint32_t yc = L[i].sy, xs = L[i].sx, zx = L[i].zx;
        for (unsigned y = 0; y < h; y++) {
            if (i < 2 && (L[i].ls_x || L[i].ls_y || L[i].ls_zx) && y % L[i].ls_interval == 0) {
                /* the line scroll table: X, then Y, then the X increment */
                uint32_t per = 4u * (uint32_t)(L[i].ls_x + L[i].ls_y + L[i].ls_zx);
                uint32_t a = L[i].ls_addr + per * (y / L[i].ls_interval);
                if (L[i].ls_x) { xs = L[i].sx + (((V16(&s, a) & 0x7FFu) << 8) | (V16(&s, a + 2) >> 8)); a += 4; }
                if (L[i].ls_y) { yc = L[i].sy + (((V16(&s, a) & 0x7FFu) << 8) | (V16(&s, a + 2) >> 8)); a += 4; }
                if (L[i].ls_zx) zx = ((V16(&s, a) & 7u) << 8) | (V16(&s, a + 2) >> 8);
            }
            lx[i][y] = xs; lyc[i][y] = yc; lzx[i][y] = zx;
            yc += L[i].zy;
        }
    }

    int ofs[2][3];
    offset_read(&s, 0, ofs[0]);
    offset_read(&s, 1, ofs[1]);
    Pic pic;
    Pic *pc = &pic;
    pc->s = s;
    memcpy(pc->L, L, sizeof pc->L);
    if (L[4].on) pc->LB = LB;
    pc->P = P; pc->rln = rln; pc->rpmd = rpmd; pc->rp_wctl = rp_wctl;
    pc->win = win;
    pc->ccctl = ccctl; pc->sdctl = sdctl;
    pc->cc_wctl = cc_wctl; pc->mz_h = mz_h; pc->mz_v = mz_v; pc->bk_ccrt = bk_ccrt; pc->sp_wctl = sp_wctl;
    pc->vcs = (const uint32_t (*)[VCS_COLS])vcs; pc->bk_coen = bk_coen; pc->bk_cosl = bk_cosl;
    pc->sp_ccen = sp_ccen; pc->sp_coen = sp_coen; pc->sp_cosl = sp_cosl;
    pc->sp = sp;
    pc->lx = lx; pc->lyc = lyc; pc->lzx = lzx;
    memcpy(pc->ofs, ofs, sizeof pc->ofs);
    pc->w = w; pc->h = h; pc->dd = dd; pc->f = f;
    /* the large picture: hi-res and interlaced ones have finer dots to
     * start with, so they grow half as much */
    pc->large = 0;
    pc->kx = w >= 640 ? ((unsigned)hi_n + 1u) / 2u : (unsigned)hi_n;
    pc->ky = dd ? ((unsigned)hi_n + 1u) / 2u : (unsigned)hi_n;
    if (hi_n && vdp1_hi_view(st, (st->vdp1.draw ^ 1u) & 1u, &pc->hv) && pc->hv.w == sp.fbw && pc->hv.h == sp.fbh &&
        pc->hv.bpp8 == sp.bpp8 && !vdp1_hi_picture_size(w * pc->kx, h * pc->ky))
        pc->large = vdp1_hi_picture.on = 1;
#ifdef __APPLE__
    pc->bands = vdp2_render_threads > 1 ? (unsigned)vdp2_render_threads * 2u : 1u;
    if (pc->bands > 1) {
        dispatch_apply_f(pc->bands, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), pc, draw_band);
        return;
    }
#endif
    pc->bands = 1;
    draw_band(pc, 0);
}
