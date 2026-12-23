/* VDP2 display timing and registers. See vdp2.h. */
#include "vdp2.h"
#include <string.h>

static uint16_t reg(const uint8_t *regs, uint32_t off) { return (uint16_t)((regs[off] << 8) | regs[off + 1]); }

unsigned vdp2_width(const uint8_t *regs)
{
    static const unsigned w[4] = { 320, 352, 640, 704 };
    return w[reg(regs, VDP2_TVMD) & 3u];
}

unsigned vdp2_height(const uint8_t *regs, int pal)
{
    (void)pal;
    switch ((reg(regs, VDP2_TVMD) >> 4) & 3u) {
    case 0:  return 224;
    case 2:  return 256;
    default: return 240;     /* 1, and 3 ("setting prohibited") */
    }
}

int vdp2_double(const uint8_t *regs) { return ((reg(regs, VDP2_TVMD) >> 6) & 3u) == 3u; }

/* the frame's numbers, taken from TVMD at the start of each frame */
static void frame_params(Vdp2Timing *v, const uint8_t *regs)
{
    unsigned hreso = reg(regs, VDP2_TVMD) & 1u;          /* 0: 320/640, 1: 352/704 */
    unsigned dots = hreso ? 455u : 427u;
    unsigned shown_dots = hreso ? 352u : 320u;
    v->lines = (uint16_t)(v->pal ? VDP2_PAL_LINES : VDP2_NTSC_LINES);
    if (reg(regs, VDP2_TVMD) & 0x80u) {                  /* interlaced: a new field */
        v->odd ^= 1u;
        if (v->odd) v->lines--;
    } else {
        v->odd = 1;
    }
    v->dd = (uint8_t)vdp2_double(regs);
    v->shown = (uint16_t)vdp2_height(regs, v->pal);
    v->line_cycles = dots * VDP2_CYCLES_PER_DOT;
    v->hbl_at = shown_dots * VDP2_CYCLES_PER_DOT;
}

void vdp2_reset(Vdp2Timing *v, const uint8_t *regs, int pal, uint64_t t)
{
    memset(v, 0, sizeof *v);
    v->pal = (uint8_t)(pal != 0);
    v->odd = 1;
    frame_params(v, regs);
    v->line_start = t;
    v->next = t + v->hbl_at;
}

uint64_t vdp2_next(const Vdp2Timing *v) { return v->next; }

unsigned vdp2_event(Vdp2Timing *v, const uint8_t *regs)
{
    if (!v->hblank) {
        v->hblank = 1;
        v->next = v->line_start + v->line_cycles;
        /* the VDP1 changes frames at the H-blank after the V-blank OUT
         * interrupt, so FBCR written by its handler still counts (Mednafen,
         * plans/21) */
        return VDP2_ACT_HBLANK_IN | (v->line == v->lines - 1u ? VDP2_ACT_VDP1_CHANGE : 0)
             | (v->line == v->shown ? VDP2_ACT_VDP1_VBLANK : 0);
    }
    unsigned act = 0;
    v->line_start += v->line_cycles;
    v->hblank = 0;
    if (++v->line >= v->lines) {
        v->line = 0;
        frame_params(v, regs);
    }
    /* plans/18: the V-blank OUT signal (SCU interrupt, timer 0 reset)
     * comes with the last line, 262 NTSC / 312 PAL; the
     * TVSTAT bit clears with the new frame at line 0 (Mednafen) */
    if (v->line == v->lines - 1u) act |= VDP2_ACT_VBLANK_OUT;
    if (v->line == v->shown) {
        v->frames++;
        act |= VDP2_ACT_VBLANK_IN;
    }
    v->next = v->line_start + v->hbl_at;
    return act;
}

/* VCNT for the current line (plans/18, Mednafen's VTimings): from the
 * start of vertical sync it jumps so that the last line reads 0x1FF */
static unsigned vcnt_line(const Vdp2Timing *v, const uint8_t *regs)
{
    unsigned vs;
    if (!v->pal) vs = v->shown == 240 ? 245u : 237u;
    else vs = v->shown == 224 ? 259u : v->shown == 240 ? 267u : 275u;
    if (reg(regs, VDP2_TVMD) & 0xC0u) vs--;              /* interlaced: a line earlier */
    return v->line >= vs ? v->line + 0x200u - v->lines : v->line;
}

/* the dot within the line at time t (320/352-mode dots) */
static unsigned dot_at(const Vdp2Timing *v, uint64_t t)
{
    if (t <= v->line_start) return 0;
    uint64_t d = (t - v->line_start) / VDP2_CYCLES_PER_DOT;
    uint64_t max = v->line_cycles / VDP2_CYCLES_PER_DOT - 1;
    return (unsigned)(d > max ? max : d);
}

uint16_t vdp2_read(Vdp2Timing *v, const uint8_t *regs, uint32_t off, uint64_t t)
{
    off &= 0x1FEu;
    switch (off) {
    case VDP2_EXTEN:
        /* EXLTEN = 0: reading this register latches the HV counters */
        if (!(reg(regs, VDP2_EXTEN) & 0x0200u)) {
            unsigned dot = dot_at(v, t);
            unsigned hi = (reg(regs, VDP2_TVMD) & 2u) != 0;
            /* normal modes: H8..H0 in bits 9..1; hi-res: H9..H0 in 9..0 */
            v->hcnt = (uint16_t)((hi ? dot * 2u : dot << 1) & 0x3FFu);
            unsigned l = vcnt_line(v, regs);
            v->vcnt = (uint16_t)((v->dd ? (l << 1) | (v->odd ^ 1u) : l) & 0x3FFu);
        }
        return reg(regs, off);
    case VDP2_TVSTAT: {
        int disp = (reg(regs, VDP2_TVMD) & 0x8000u) != 0;
        int vbl = !disp || v->line >= v->shown;
        int hbl = t >= v->line_start ? (t - v->line_start) >= v->hbl_at : v->hblank;
        return (uint16_t)((vbl ? 8u : 0u) | (hbl ? 4u : 0u) | (v->odd ? 2u : 0u) | v->pal);
    }
    case VDP2_HCNT:   return v->hcnt;
    case VDP2_VCNT:   return v->vcnt;
    case VDP2_VRSIZE: return (uint16_t)(reg(regs, off) & 0x8000u);   /* version 0 */
    default:          return reg(regs, off);
    }
}

void vdp2_write(uint8_t *regs, uint32_t off, uint16_t val)
{
    off &= 0x1FEu;
    switch (off) {
    case VDP2_TVSTAT: case VDP2_HCNT: case VDP2_VCNT:
        return;                                  /* read only */
    case VDP2_VRSIZE:
        val &= 0x8000u;
        break;
    default:
        break;
    }
    regs[off] = (uint8_t)(val >> 8);
    regs[off + 1] = (uint8_t)val;
}
