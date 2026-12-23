/* Full comparison of two Saturn machines (both CPUs, peripherals,
 * caches, all Saturn memory and device state). See satcompare.h. */
#include "satcompare.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* names for the first differing byte of the Saturn state */
static const char *state_field(size_t off)
{
    static const struct { size_t off; const char *name; } f[] = {
        { offsetof(SaturnState, bios), "BIOS area" },
        { offsetof(SaturnState, lwram), "low work RAM" },
        { offsetof(SaturnState, hwram), "high work RAM" },
        { offsetof(SaturnState, backup), "backup RAM" },
        { offsetof(SaturnState, sound), "sound RAM" },
        { offsetof(SaturnState, vdp1_vram), "VDP1 VRAM" },
        { offsetof(SaturnState, vdp1_fb), "VDP1 framebuffer" },
        { offsetof(SaturnState, vdp2_vram), "VDP2 VRAM" },
        { offsetof(SaturnState, vdp2_cram), "VDP2 colour RAM" },
        { offsetof(SaturnState, vdp2_regs), "VDP2 registers" },
        { offsetof(SaturnState, snd), "SCSP and sound CPU" },
        { offsetof(SaturnState, cd), "CD block" },
        { offsetof(SaturnState, smpc), "SMPC" },
        { offsetof(SaturnState, scu), "SCU" },
        { offsetof(SaturnState, blank), "blanking" },
        { offsetof(SaturnState, vdp2), "VDP2 timing" },
        { offsetof(SaturnState, vdp1), "VDP1" },
        { offsetof(SaturnState, unmapped_reads), "access counters" },
    };
    const char *name = "?";
    for (size_t i = 0; i < sizeof f / sizeof f[0]; i++) if (off >= f[i].off) name = f[i].name;
    return name;
}

int sat_compare(const Saturn *sa, int fa, const Saturn *sb, int fb, char *msg, int len)
{
    int bad = 0, used = 0;
    msg[0] = 0;
#define NOTE(...) do { bad++; if (used < len - 120) used += snprintf(msg + used, (size_t)(len - used), __VA_ARGS__); } while (0)
#define DIFF(name, x, y) do { if ((x) != (y)) NOTE(" %s%s interp=0x%llx recomp=0x%llx", who, name, \
        (unsigned long long)(x), (unsigned long long)(y)); } while (0)
    for (int k = 0; k < 2; k++) {
        const char *who = k ? "s." : "";
        const SH2 *x = &sa->d.chip[k].cpu, *y = &sb->d.chip[k].cpu;
        char nm[8];
        for (int i = 0; i < 16; i++) { snprintf(nm, sizeof nm, "r%d", i); DIFF(nm, x->r[i], y->r[i]); }
        DIFF("sr", x->sr, y->sr);
        DIFF("gbr", x->gbr, y->gbr);
        DIFF("vbr", x->vbr, y->vbr);
        DIFF("mach", x->mach, y->mach);
        DIFF("macl", x->macl, y->macl);
        DIFF("pr", x->pr, y->pr);
        DIFF("pc", x->pc, y->pc);
        DIFF("cycles", x->cycles, y->cycles);
        DIFF("sleeping", x->sleeping, y->sleeping);
        DIFF("ev", x->ev, y->ev);
        DIFF("irq_level", x->irq_level, y->irq_level);
        if (memcmp(&sa->d.chip[k].st, &sb->d.chip[k].st, sizeof(SH2OnChip)))
            NOTE(" %speripherals or cache differ", who);
    }
    {
        const char *who = "";
        DIFF("switches", sa->d.switches, sb->d.switches);
        DIFF("finished", fa, fb);
        DIFF("slave_on", sa->d.slave_on, sb->d.slave_on);
    }
    const uint8_t *p = (const uint8_t *)&sa->st, *q = (const uint8_t *)&sb->st;
    int nbytes = 0;
    for (size_t i = 0; i < sizeof(SaturnState); i++)
        if (p[i] != q[i]) {
            if (!nbytes && used < len - 80)
                used += snprintf(msg + used, (size_t)(len - used), " %s differs (byte %zu: interp=0x%02x recomp=0x%02x)",
                                 state_field(i), i, p[i], q[i]);
            nbytes++;
        }
    if (nbytes) {
        bad += nbytes;
        if (used < len - 40) used += snprintf(msg + used, (size_t)(len - used), " (%d bytes differ)", nbytes);
    }
    return bad;
#undef DIFF
#undef NOTE
}

