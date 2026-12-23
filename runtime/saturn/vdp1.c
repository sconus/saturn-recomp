/* VDP1 registers, field changes, erase and drawing time. See vdp1.h and
 * plans/07-vdp1.md. */
#include "vdp1.h"
#include "vdp1_hi.h"
#include "saturn.h"
#include "../util/prof.h"
#include <string.h>

void vdp1_reset(Vdp1State *v)
{
    memset(v, 0, sizeof *v);
    v->draw = 0;                  /* framebuffer 0 drawn, 1 shown */
    v->field_mode = VDP1_ONE_CYCLE;
    v->end = VDP1_NEVER;
}

void vdp1_fb_shape(unsigned tvm, unsigned *w, unsigned *h, int *bpp8)
{
    switch (tvm & 7u) {
    case 1:  *w = 1024; *h = 256; *bpp8 = 1; break;     /* high resolution */
    case 3:  *w = 512;  *h = 512; *bpp8 = 1; break;     /* rotation 8 */
    default: *w = 512;  *h = 256; *bpp8 = 0; break;     /* normal, rotation 16, HDTV */
    }
}

uint16_t vdp1_read(const Vdp1State *v, uint32_t off, uint64_t t)
{
    switch (off & 0x1Eu) {
    case VDP1_EDSR: {
        uint16_t e = v->edsr;
        if (v->busy && t >= v->end) e |= 2u;     /* the end is due: CEF */
        return e;
    }
    case VDP1_LOPR: return v->lopr;
    case VDP1_COPR: return v->copr;
    case VDP1_MODR:
        /* VER 1, PTM1, EOS DIE DIL FCM (FBCR bits 4-1), VBE, TVM */
        return (uint16_t)(0x1000u | ((v->ptmr & 2u) << 7) | ((v->fbcr & 0x1Eu) << 3) | (v->tvmr & 0xFu));
    default:        return 0;                    /* write-only registers */
    }
}

int vdp1_write(Vdp1State *v, uint32_t off, uint16_t val)
{
    switch (off & 0x1Eu) {
    case VDP1_TVMR: v->tvmr = val & 0xFu; return 0;
    case VDP1_FBCR: v->fbcr = val & 0x1Fu; v->fbcr_new = 1; return 0;
    case VDP1_PTMR:
        v->ptmr = val & 3u;
        v->ptm = (uint8_t)v->ptmr;     /* 0 and 2 matter only at the next change */
        return v->ptm == 1;
    case VDP1_EWDR: v->ewdr = val; return 0;
    case VDP1_EWLR: v->ewlr = val & 0x7FFFu; return 0;
    case VDP1_EWRR: v->ewrr = val; return 0;
    case VDP1_ENDR:
        if (v->busy) { v->busy = 0; v->end = VDP1_NEVER; }
        return 0;
    default:
        return 0;                                /* read-only registers */
    }
}

void vdp1_start(SaturnState *st, uint64_t t)
{
    Vdp1State *v = &st->vdp1;
    /* "initialized to 0 when drawing starts"; BEF gets CEF */
    v->edsr = (uint16_t)((v->edsr >> 1) & 1u);
    if (v->busy && t >= v->end) v->edsr = 1;     /* the old drawing had ended */
    int ended = 0;
    int pv = prof_to(PROF_VDP1);
    uint32_t work = vdp1_draw_list(st, &ended);
    prof_to(pv);
    v->draws++;
    v->work = work;
    if (ended) { v->busy = 1; v->end = t + work; }
    else       { v->busy = 0; v->end = VDP1_NEVER; }
}

uint64_t vdp1_next(const Vdp1State *v) { return v->busy ? v->end : VDP1_NEVER; }

unsigned vdp1_event(Vdp1State *v)
{
    if (!v->busy) return 0;
    v->busy = 0;
    v->end = VDP1_NEVER;
    v->edsr |= 2u;
    return VDP1_ACT_END;
}

static void put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

void vdp1_vblank(SaturnState *st, uint32_t cycles)
{
    Vdp1State *v = &st->vdp1;
    v->vbe = (v->tvmr >> 3) & 1u;
    cycles /= 4u;
    v->vbe_time = (uint16_t)(cycles > 0xFFFFu ? 0xFFFFu : cycles);
}

/* Time (plans/23, Mednafen): 8 cycles a line and one for each 16 bits; what
 * does not fit into a V-blank keeps its old picture (Mega Man 8 erases the
 * top half so and covers the rest with a polygon). */
void vdp1_erase(SaturnState *st, uint32_t cycles)
{
    Vdp1State *v = &st->vdp1;
    unsigned w, h;
    int bpp8;
    vdp1_fb_shape(v->tvmr, &w, &h, &bpp8);
    unsigned unit = bpp8 ? 16u : 8u;
    int x1 = (int)(((v->ewlr >> 9) & 0x3Fu) * unit), y1 = (int)(v->ewlr & 0x1FFu);
    int x3 = (int)(((v->ewrr >> 9) & 0x7Fu) * unit) - 1, y3 = (int)(v->ewrr & 0x1FFu);
    if (x1 >= x3 || y1 > y3) { x3 = x1; y3 = y1; }   /* the manual: one dot */
    if (x3 >= (int)w) x3 = (int)w - 1;
    if (y3 >= (int)h) y3 = (int)h - 1;
    uint8_t *fb = st->vdp1_fb[v->draw ^ 1u];
    int64_t left = cycles ? (int64_t)cycles : INT64_MAX;
    for (int y = y1; y <= y3; y++) {
        left -= 8;
        for (int x = x1; x <= x3; x++) {
            if ((unsigned)(x - x1) % unit == 0) {
                if (left <= 0 && (y > y1 || x > x1)) return;
                left -= 8;
            }
            if (bpp8) fb[(uint32_t)y * w + (uint32_t)x] = (uint8_t)((x & 1) ? v->ewdr : v->ewdr >> 8);
            else put16(fb + ((uint32_t)y * w + (uint32_t)x) * 2u, v->ewdr);
            if ((unsigned)(x - x1) % unit == 0)
                vdp1_hi_erased(st, v->draw ^ 1u, (uint32_t)y * w + (uint32_t)x, unit);
        }
    }
}

void vdp1_field_change(SaturnState *st, uint64_t t)
{
    Vdp1State *v = &st->vdp1;
    /* the field that ends erases the shown framebuffer */
    if (v->field_mode == VDP1_ONE_CYCLE || v->field_mode == VDP1_MANUAL_ERASE)
        vdp1_erase(st, 0);
    else if (v->vbe)
        vdp1_erase(st, v->vbe_time * 4u);
    v->vbe = 0;
    /* FBCR written during that field takes effect; manual FCT acts once */
    if (v->fbcr_new) {
        v->fbcr_new = 0;
        if (!(v->fbcr & 2u)) v->field_mode = VDP1_ONE_CYCLE;
        else v->field_mode = (v->fbcr & 1u) ? VDP1_MANUAL_CHANGE : VDP1_MANUAL_ERASE;
    } else if (v->field_mode != VDP1_ONE_CYCLE) {
        v->field_mode = VDP1_MANUAL_IDLE;
    }
    if (v->field_mode != VDP1_ONE_CYCLE && v->field_mode != VDP1_MANUAL_CHANGE) return;

    /* the change */
    int ended = v->busy && t >= v->end;
    if (v->busy && !ended) { v->busy = 0; v->end = VDP1_NEVER; }   /* cut off */
    uint16_t cef = (uint16_t)(((v->edsr >> 1) & 1u) | (unsigned)ended);
    v->edsr = cef;                              /* BEF = CEF, CEF = 0 */
    v->lopr = v->copr;
    v->draw ^= 1u;
    if (ended) { v->busy = 0; v->end = VDP1_NEVER; }
    if (v->ptm == 2) {
        vdp1_start(st, t);
        v->edsr = cef;                          /* the change has set BEF already */
    }
}
