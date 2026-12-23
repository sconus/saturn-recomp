/* SMPC. See smpc.h. */
#include "smpc.h"
#include <string.h>

/* ---- calendar (proleptic Gregorian), days since 1900-01-01 ---- */

static int64_t days_from_civil(int64_t y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t)doe - 719468 + 25567;   /* 1970 -> 1900 */
}

static void civil_from_days(int64_t z, int *y, int *m, int *d)
{
    z += 719468 - 25567;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned dd = doy - (153 * mp + 2) / 5 + 1;
    const unsigned mm = mp < 10 ? mp + 3 : mp - 9;
    *y = (int)((int64_t)yoe + era * 400 + (mm <= 2));
    *m = (int)mm;
    *d = (int)dd;
}

static uint8_t bcd(int x) { return (uint8_t)(((x / 10) % 10) << 4 | (x % 10)); }
static int unbcd(uint8_t x) { return (x >> 4) * 10 + (x & 15); }

void smpc_set_clock(SmpcState *s, int year, int month, int day, int hour, int min, int sec, uint64_t t)
{
    s->rtc_secs = days_from_civil(year, (unsigned)month, (unsigned)day) * 86400 + hour * 3600 + min * 60 + sec;
    s->rtc_cycle = t;
}

void smpc_clock(const SmpcState *s, uint64_t t, int *year, int *month, int *day,
                int *wday, int *hour, int *min, int *sec)
{
    int64_t secs = s->rtc_secs + (int64_t)((t - s->rtc_cycle) / SMPC_CPU_HZ);
    int64_t days = secs / 86400, rest = secs % 86400;
    civil_from_days(days, year, month, day);
    *wday = (int)((days + 1) % 7);          /* 1900-01-01 was a Monday; 0 = Sunday */
    *hour = (int)(rest / 3600);
    *min = (int)(rest / 60 % 60);
    *sec = (int)(rest % 60);
}

/* ---- registers ---- */

void smpc_reset(SmpcState *s)
{
    memset(s, 0, sizeof *s);
    s->done_at = SMPC_NEVER;
    s->cd_on = 1;
    s->area = SMPC_AREA_NA;
    s->pad_on[0] = 1;
    smpc_set_clock(s, 2000, 1, 1, 0, 0, 0, 0);
}

void smpc_set_pad(SmpcState *s, int port, int connected, uint16_t pressed)
{
    if (port < 0 || port > 1) return;
    s->pad_on[port] = connected ? 1 : 0;
    s->pad[port] = pressed & PAD_ALL;
}

/* Direct mode (IOSEL bit set for the port): the program drives TH (bit
 * 6) and TR (bit 5) through PDR/DDR and reads the pad's four data lines
 * (bits 0-3) itself, a nibble per TH/TR setting, active low:
 *   TH TR = 0 0: Z Y X R        0 1: Up Down Left Right
 *           1 0: B C A Start    1 1: 0 0 1 L       (D0..D3)
 * TL (bit 4) reads 1. Output lines read back what is driven; lines set as
 * inputs (DDR bit 0) read the pad, or 1 (pulled up) with no pad. This is
 * Mednafen's digital pad (tested on hardware) and Sega's pad timing
 * sheets; Charles MacDonald's 480P mode demo reads its pad this way. */
uint8_t smpc_pad_bus(const SmpcState *s, int port)
{
    uint8_t dir = s->ddr[port] & 0x7Fu;
    uint8_t out = (uint8_t)((s->pdr[port] | ~dir) & 0x7Fu);
    if (!s->pad_on[port]) return (uint8_t)((out & dir) | (0x7Fu & ~dir));
    uint16_t pr = s->pad[port];
    unsigned sel = (out >> 5) & 3u, on = 0;
    switch (sel) {
    case 0: on = (pr & PAD_Z ? 1u : 0) | (pr & PAD_Y ? 2u : 0) | (pr & PAD_X ? 4u : 0) | (pr & PAD_R ? 8u : 0); break;
    case 1: on = (pr & PAD_UP ? 1u : 0) | (pr & PAD_DOWN ? 2u : 0) | (pr & PAD_LEFT ? 4u : 0) | (pr & PAD_RIGHT ? 8u : 0); break;
    case 2: on = (pr & PAD_B ? 1u : 0) | (pr & PAD_C ? 2u : 0) | (pr & PAD_A ? 4u : 0) | (pr & PAD_START ? 8u : 0); break;
    default: on = 3u | (pr & PAD_L ? 8u : 0); break;       /* D0, D1 always 0: the pad's ID */
    }
    uint8_t nib = (uint8_t)(~on & 0xFu);
    return (uint8_t)(0x10u | (out & (dir | 0x60u)) | (nib & ~dir & 0x0Fu));
}

uint8_t smpc_read(const SmpcState *s, uint32_t off)
{
    off &= 0x7Fu;
    if (!(off & 1)) return 0xFF;
    if (off <= 0x0D) return s->ireg[off >> 1];
    if (off == 0x1F) return s->comreg;
    if (off >= 0x21 && off <= 0x5F) return s->oreg[(off - 0x21) >> 1];
    switch (off) {
    case 0x61: return s->sr;
    case 0x63: return s->sf;
    case 0x75: return (s->iosel & 1u) ? smpc_pad_bus(s, 0) : s->pdr[0];
    case 0x77: return (s->iosel & 2u) ? smpc_pad_bus(s, 1) : s->pdr[1];
    case 0x79: return s->ddr[0];
    case 0x7B: return s->ddr[1];
    case 0x7D: return s->iosel;
    case 0x7F: return s->exle;
    default:   return 0xFF;
    }
}

static unsigned cmd_cycles(const SmpcState *s)
{
    unsigned clk;
    switch (s->cmd) {
    case SMPC_INTBACK: clk = s->phase == 1 ? SMPC_CLK_STATUS : s->phase == 3 ? SMPC_CLK_STOP : SMPC_CLK_PADS; break;
    case SMPC_SETTIME: clk = SMPC_CLK_SETTIME; break;
    case SMPC_SETSMEM: clk = SMPC_CLK_SETSMEM; break;
    default:           clk = SMPC_CLK_CMD; break;
    }
    return SMPC_CLOCKS_TO_CYCLES(clk, s->dotsel ? SMPC_HZ_352 : SMPC_HZ_320);
}

/* INTBACK's pad part is free to run at time t. The pads are never read
 * during V-blank: they wait for its end, so a program that asks in V-blank
 * IN gets them after V-blank OUT. With the time optimization, when the last
 * frame's pads were read too, they wait until just before the next V-blank
 * IN, for the freshest buttons (Mednafen's smpc.c, plans/23). */
static void read_pads(SmpcState *s, uint64_t t)
{
    if (s->vblank) { s->done_at = SMPC_NEVER; return; }
    int32_t wait = (int32_t)(s->opt_at - (uint32_t)t);
    if (s->opt == 2 && !(s->ireg[1] & 2u) && wait > 0) t += (uint32_t)wait;
    s->opt = 0;
    s->done_at = t + cmd_cycles(s);
}

/* take the command in COMREG at time t */
static void start_command(SmpcState *s, uint64_t t)
{
    s->busy = 1;
    s->cmd = s->comreg;
    s->phase = 0;
    s->vblank_in = 0;
    if (s->cmd == SMPC_INTBACK) s->phase = (s->ireg[0] & 1) ? 1 : (s->ireg[1] & 8) ? 2 : 0;
    if (s->phase == 2) read_pads(s, t);
    else s->done_at = t + cmd_cycles(s);
}

/* SF clears; a command written meanwhile starts now (plans/20, Mednafen:
 * COMREG holds it until the SMPC is free, it is not lost) */
static void end_command(SmpcState *s, uint64_t t)
{
    s->busy = 0;
    s->waiting = 0;
    s->phase = 0;
    s->sf = 0;
    s->done_at = SMPC_NEVER;
    if (s->queued) { s->queued = 0; start_command(s, t); }
}

/* give up the pad part of an INTBACK */
static void stop_intback(SmpcState *s, uint64_t t)
{
    s->waiting = 0;
    s->phase = 3;
    s->done_at = t + cmd_cycles(s);
}

void smpc_vblank_out(SmpcState *s, uint64_t t)
{
    s->vblank = 0;
    if (s->busy && s->cmd == SMPC_INTBACK && s->phase == 2 && !s->waiting) read_pads(s, t);
}

void smpc_vblank_in(SmpcState *s, uint64_t t, uint32_t frame)
{
    unsigned hz = s->dotsel ? SMPC_HZ_352 : SMPC_HZ_320;
    uint32_t early = SMPC_CLOCKS_TO_CYCLES(SMPC_CLK_PADS + SMPC_CLK_MARGIN, hz);
    s->vblank = 1;
    s->opt = s->opt == 1 && frame > early ? 2 : 0;
    s->opt_at = s->opt ? (uint32_t)t + frame - early : 0;
    if (!s->busy || s->cmd != SMPC_INTBACK) return;
    if (s->phase == 1) s->vblank_in = 1;
    else if (s->phase == 2) stop_intback(s, t);
}

void smpc_write(SmpcState *s, uint32_t off, uint8_t v, uint64_t t)
{
    off &= 0x7Fu;
    if (!(off & 1)) return;
    if (off <= 0x0D) {
        s->ireg[off >> 1] = v;
        /* INTBACK handshake: IREG0 bit 6 = break, bit 7 = continue */
        if (off == 0x01 && s->waiting) {
            if (v & 0x40) end_command(s, t);
            else if (v & 0x80) {
                s->waiting = 0;
                s->sf = 1;
                read_pads(s, t);
            }
        }
        return;
    }
    switch (off) {
    case 0x1F:
        s->comreg = v;
        if (s->busy) { s->queued = 1; return; }
        s->sf = 1;
        start_command(s, t);
        return;
    case 0x63: s->sf = v & 1; return;
    case 0x75: s->pdr[0] = v & 0x7F; return;
    case 0x77: s->pdr[1] = v & 0x7F; return;
    case 0x79: s->ddr[0] = v & 0x7F; return;
    case 0x7B: s->ddr[1] = v & 0x7F; return;
    case 0x7D: s->iosel = v & 3; return;
    case 0x7F: s->exle = v & 3; return;
    default:   return;     /* OREG, SR and unused bytes are read-only */
    }
}

uint64_t smpc_next(const SmpcState *s)
{
    return s->busy && !s->waiting ? s->done_at : SMPC_NEVER;
}

/* ---- INTBACK ---- */

static void put_status(SmpcState *s, uint64_t t)
{
    int y, mo, d, wd, h, mi, se;
    smpc_clock(s, t, &y, &mo, &d, &wd, &h, &mi, &se);
    uint8_t *o = s->oreg;
    o[0] = (uint8_t)((s->ste << 7) | (s->resd << 6));
    o[1] = bcd(y / 100);
    o[2] = bcd(y % 100);
    o[3] = (uint8_t)((wd << 4) | mo);
    o[4] = bcd(d);
    o[5] = bcd(h);
    o[6] = bcd(mi);
    o[7] = bcd(se);
    o[8] = s->cart;
    o[9] = s->area;
    o[10] = (uint8_t)((s->dotsel << 6) | 0x34 | (s->sound_on ? 0 : 1));
    o[11] = (uint8_t)(s->cd_on ? 0 : 0x40);
    for (int i = 0; i < 4; i++) o[12 + i] = s->smem[i];
}

/* Port mode from IREG1: bits 5-4 port 1, bits 7-6 port 2.
 * 0 = 15-byte mode, 1 = 255-byte mode, 2 (reserved) and 3 = 0-byte mode. */
static void put_pads(SmpcState *s)
{
    int n = 0;
    memset(s->oreg, 0, 31);
    for (int p = 0; p < 2; p++) {
        unsigned mode = (s->ireg[1] >> (4 + 2 * p)) & 3u;
        if (mode >= 2) continue;
        if (!s->pad_on[p]) { s->oreg[n++] = 0xF0; continue; }
        uint16_t data = (uint16_t)(~s->pad[p]) | 0x0007u;   /* active low */
        s->oreg[n++] = 0xF1;          /* directly connected, one device */
        s->oreg[n++] = 0x02;          /* standard pad, 2 bytes of data  */
        s->oreg[n++] = (uint8_t)(data >> 8);
        s->oreg[n++] = (uint8_t)data;
    }
}

unsigned smpc_complete(SmpcState *s, uint64_t t)
{
    if (!s->busy || s->waiting) return 0;
    unsigned act = 0;
    if (s->phase == 3) { end_command(s, t); return 0; }
    s->oreg[31] = s->cmd;
    switch (s->cmd) {
    case SMPC_MSHON: break;
    case SMPC_SSHON:  s->slave_on = 1; act |= SMPC_ACT_SLAVE_ON; break;
    case SMPC_SSHOFF: s->slave_on = 0; act |= SMPC_ACT_SLAVE_OFF; break;
    case SMPC_SNDON:  s->sound_on = 1; act |= SMPC_ACT_SOUND_ON; break;
    case SMPC_SNDOFF: s->sound_on = 0; act |= SMPC_ACT_SOUND_OFF; break;
    case SMPC_CDON:   s->cd_on = 1; break;
    case SMPC_CDOFF:  s->cd_on = 0; break;
    case SMPC_SYSRES: s->sysres_req = 1; break;
    case SMPC_CKCHG352:
    case SMPC_CKCHG320:
        /* a clock change stops the slave and the sound CPU, resets VDP1,
         * VDP2, the SCU and the SCSP, and ends with an NMI to the master
         * (SMPC manual; Mednafen's smpc.c, Yabause's smpc.c) */
        s->dotsel = s->cmd == SMPC_CKCHG352;
        s->slave_on = 0;
        s->sound_on = 0;
        act |= SMPC_ACT_SLAVE_OFF | SMPC_ACT_SOUND_OFF | SMPC_ACT_CLOCK | SMPC_ACT_NMI;
        break;
    case SMPC_NMIREQ:  s->nmi_req = 1; act |= SMPC_ACT_NMI; break;
    case SMPC_RESENAB: s->resd = 0; break;
    case SMPC_RESDISA: s->resd = 1; break;
    case SMPC_SETTIME:
        smpc_set_clock(s, unbcd(s->ireg[0]) * 100 + unbcd(s->ireg[1]), s->ireg[2] & 15,
                       unbcd(s->ireg[3]), unbcd(s->ireg[4]), unbcd(s->ireg[5]), unbcd(s->ireg[6]), t);
        s->ste = 1;
        break;
    case SMPC_SETSMEM:
        for (int i = 0; i < 4; i++) s->smem[i] = s->ireg[i];
        break;
    case SMPC_INTBACK: {
        unsigned modes = (s->ireg[1] >> 4) & 15u;
        if (s->phase == 1) {
            int more = (s->ireg[1] & 8) != 0;
            put_status(s, t);
            s->oreg[31] = s->cmd;
            /* bit 7 clear: status, not pad data (SGL's SMPC interrupt
             * tells the two apart by it); bit 6 set, bit 5 = pad data
             * follows, low bits read 1 (Yabause: 0x4F | more << 5) */
            s->sr = (uint8_t)(0x4F | (more ? 0x20 : 0));
            act |= SMPC_ACT_IRQ;
            if (more) {
                /* wait for continue (pads) or break */
                s->phase = 2;
                s->waiting = 1;
                s->sf = 0;
                s->done_at = SMPC_NEVER;
                if (s->vblank_in) stop_intback(s, t);
                return act;
            }
        } else if (s->phase == 2) {
            put_pads(s);
            s->opt = 1;
            s->oreg[31] = s->cmd;
            s->sr = (uint8_t)(0x80 | 0x40 | modes);
            act |= SMPC_ACT_IRQ;
        }
        break;
    }
    default: break;
    }
    end_command(s, t);
    return act;
}
