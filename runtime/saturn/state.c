/* Save states (state.h, plans/13-gui.md). */
#include "state.h"
#include "vdp1_hi.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

size_t state_size(void) { return sizeof(Saturn); }

/* This run's fields: everything that points into this process (functions,
 * contexts, buffers) or only says how this run watches the machine. */
typedef struct {
    struct {
        const SH2Bus *cpu_bus;
        void (*irq_taken)(struct SH2 *c);
        void *owner;
        SH2Bus bus;
        const SH2Bus *ext;
        void (*irl_ack)(void *ctx, struct SH2Chip *ch);
        void *irl_ack_ctx;
        uint32_t cache_gen;
    } chip[2];
    DualRunFn run;
    void *run_ctx;
    SH2Bus ext;
    uint8_t *ram;
    void *mctx;
    void (*msync)(void *mctx, uint64_t t);
    uint64_t (*mnext)(void *mctx, unsigned min_level);
    SatPage page[SAT_PAGES];
    SH2Bus bus;
    uint32_t code_gen;
    uint8_t watch_lw[0x10000], watch_hw[0x10000];
    void (*audio)(void *ctx, int16_t left, int16_t right);
    void *audio_ctx;
    const Disc *disc;
} Host;

static void host_get(const Saturn *s, Host *h)
{
    for (int i = 0; i < 2; i++) {
        const SH2Chip *c = &s->d.chip[i];
        h->chip[i].cpu_bus = c->cpu.bus;
        h->chip[i].irq_taken = c->cpu.irq_taken;
        h->chip[i].owner = c->cpu.owner;
        h->chip[i].bus = c->bus;
        h->chip[i].ext = c->ext;
        h->chip[i].irl_ack = c->irl_ack;
        h->chip[i].irl_ack_ctx = c->irl_ack_ctx;
        h->chip[i].cache_gen = c->cache_gen;
    }
    h->run = s->d.run;
    h->run_ctx = s->d.run_ctx;
    h->ext = s->d.ext;
    h->ram = s->d.ram;
    h->mctx = s->d.mctx;
    h->msync = s->d.msync;
    h->mnext = s->d.mnext;
    memcpy(h->page, s->page, sizeof h->page);
    h->bus = s->bus;
    h->code_gen = s->code_gen;
    memcpy(h->watch_lw, s->watch_lw, sizeof h->watch_lw);
    memcpy(h->watch_hw, s->watch_hw, sizeof h->watch_hw);
    h->audio = s->audio;
    h->audio_ctx = s->audio_ctx;
    h->disc = s->disc;
}

static void host_put(Saturn *s, const Host *h)
{
    for (int i = 0; i < 2; i++) {
        SH2Chip *c = &s->d.chip[i];
        c->cpu.bus = h->chip[i].cpu_bus;
        c->cpu.irq_taken = h->chip[i].irq_taken;
        c->cpu.owner = h->chip[i].owner;
        c->bus = h->chip[i].bus;
        c->ext = h->chip[i].ext;
        c->irl_ack = h->chip[i].irl_ack;
        c->irl_ack_ctx = h->chip[i].irl_ack_ctx;
        c->cache_gen = h->chip[i].cache_gen;
    }
    s->d.run = h->run;
    s->d.run_ctx = h->run_ctx;
    s->d.ext = h->ext;
    s->d.ram = h->ram;
    s->d.mctx = h->mctx;
    s->d.msync = h->msync;
    s->d.mnext = h->mnext;
    memcpy(s->page, h->page, sizeof h->page);
    s->bus = h->bus;
    s->code_gen = h->code_gen;
    memcpy(s->watch_lw, h->watch_lw, sizeof h->watch_lw);
    memcpy(s->watch_hw, h->watch_hw, sizeof h->watch_hw);
    s->audio = h->audio;
    s->audio_ctx = h->audio_ctx;
    s->disc = h->disc;
}

void state_capture(const Saturn *s, void *buf)
{
    static Host zero;                         /* all host fields cleared */
    memcpy(buf, s, sizeof *s);
    host_put((Saturn *)buf, &zero);
}

void state_restore(Saturn *s, const void *buf)
{
    static Host h;                            /* 180 KB: not on the stack */
    host_get(s, &h);
    memcpy(s, buf, sizeof *s);
    h.code_gen++;                             /* memory changed: check recompiled code again */
    host_put(s, &h);
    saturn_set_cart(s, s->st.cart);           /* the state's cartridge, not this run's */
    vdp1_hi_clear(&s->st);                    /* the large polygons are not in a state (plans/24) */
}

/* ---- files ---- */

#define HDR_SIZE 64u
static const char MAGIC[8] = { 'S', 'A', 'T', 'S', 'T', 'A', 'T', 'E' };

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* header: magic[8] version[4] size[4] product[16] version[8] packed[4]
 * adler32 of the unpacked state[4], zeros to 64 */
static void make_header(uint8_t *h, const char *product, const char *version, uint32_t packed, uint32_t sum)
{
    memset(h, 0, HDR_SIZE);
    memcpy(h, MAGIC, 8);
    put32(h + 8, STATE_VERSION);
    put32(h + 12, (uint32_t)sizeof(Saturn));
    strncpy((char *)h + 16, product ? product : "", 15);
    strncpy((char *)h + 32, version ? version : "", 7);
    put32(h + 40, packed);
    put32(h + 44, sum);
}

int state_save_file(const Saturn *s, const char *path, const char *product, const char *version,
                    char *err, int errlen)
{
    size_t n = sizeof *s;
    uint8_t *raw = malloc(n);
    uLongf packed = compressBound((uLong)n);
    uint8_t *z = malloc(HDR_SIZE + packed);
    int rc = -1;
    if (!raw || !z) { snprintf(err, (size_t)errlen, "out of memory"); goto out; }
    state_capture(s, raw);
    if (compress2(z + HDR_SIZE, &packed, raw, (uLong)n, 1) != Z_OK) { snprintf(err, (size_t)errlen, "cannot pack the state"); goto out; }
    make_header(z, product, version, (uint32_t)packed, (uint32_t)adler32(adler32(0, NULL, 0), raw, (uInt)n));
    /* a temporary file renamed over the old one: never half a file */
    char tmp[1200];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) { snprintf(err, (size_t)errlen, "cannot write %s", tmp); goto out; }
    int ok = fwrite(z, 1, HDR_SIZE + packed, f) == HDR_SIZE + packed;
    if (fclose(f)) ok = 0;
    if (!ok || rename(tmp, path)) { remove(tmp); snprintf(err, (size_t)errlen, "cannot write %s", path); goto out; }
    rc = 0;
out:
    free(raw);
    free(z);
    return rc;
}

/* Older states are upgraded by inserting the fields added since, as
 * zeros (all offsets in today's layout):
 *   version 1 (steps 14-17) lacks step 18's first part: in each chip the
 *   division unit's and the external bus's busy times (zero = idle), in
 *   each stored bus table the memory-speed hook (a host pointer, put
 *   back on restore); the CPU's pipeline note (ldreg) sat in padding;
 *   version 2 lacks the instruction fetch unit of each CPU (set to "none")
 *   and the fetch hook in each bus table;
 *   version 3 lacks step 20's: the division unit's copies and the notes
 *   of unread flags (zero = all read) in each chip, and the DSP's
 *   position in time and its fetched instruction (zero = a NOP, as after
 *   a load of PC). A program that "runs" in an old state has already been
 *   run to its end: it ends at once;
 *   version 4 lacks the cartridge (zero = none). */
typedef struct { size_t at, len; } Insert;

static int inserts(uint32_t ver, Insert *ins)
{
    int n = 0;
    const size_t w = offsetof(SH2Bus, wait), wl = sizeof(void (*)(void)), f = offsetof(SH2Bus, ifetch);
    const size_t fu = offsetof(SH2, fetch_unit), ful = offsetof(SH2, bus) - offsetof(SH2, fetch_unit);
    for (int i = 0; i < 2; i++) {
        size_t chip = offsetof(Saturn, d.chip) + (size_t)i * sizeof(SH2Chip);
        if (ver < 2) {
            ins[n++] = (Insert){ chip + offsetof(SH2Chip, bus) + w, wl };
            ins[n++] = (Insert){ chip + offsetof(SH2Chip, st) + offsetof(SH2OnChip, div_end),
                                 offsetof(SH2OnChip, dvdnt) - offsetof(SH2OnChip, div_end) };
        }
        if (ver < 3) {
            ins[n++] = (Insert){ chip + offsetof(SH2Chip, cpu) + fu, ful };
            ins[n++] = (Insert){ chip + offsetof(SH2Chip, bus) + f, wl };
        }
        if (ver < 4)
            ins[n++] = (Insert){ chip + offsetof(SH2Chip, st) + offsetof(SH2OnChip, dvdnt),
                                 offsetof(SH2OnChip, dma) - offsetof(SH2OnChip, dvdnt) };
    }
    if (ver < 2) {
        ins[n++] = (Insert){ offsetof(Saturn, d.ext) + w, wl };
        ins[n++] = (Insert){ offsetof(Saturn, bus) + w, wl };
    }
    if (ver < 3) {
        ins[n++] = (Insert){ offsetof(Saturn, d.ext) + f, wl };
        ins[n++] = (Insert){ offsetof(Saturn, bus) + f, wl };
    }
    if (ver < 4)
        ins[n++] = (Insert){ offsetof(Saturn, st.scu.dsp) + offsetof(ScuDsp, run_t), sizeof(ScuDsp) - offsetof(ScuDsp, run_t) };
    if (ver < 5)
        ins[n++] = (Insert){ offsetof(Saturn, st.cart), sizeof(SaturnState) - offsetof(SaturnState, cart) };
    for (int i = 1; i < n; i++)                    /* by position */
        for (int j = i; j > 0 && ins[j].at < ins[j - 1].at; j--) { Insert t = ins[j]; ins[j] = ins[j - 1]; ins[j - 1] = t; }
    return n;
}

static size_t old_size(uint32_t ver)
{
    Insert ins[24];
    int n = inserts(ver, ins);
    size_t sz = sizeof(Saturn);
    for (int i = 0; i < n; i++) sz -= ins[i].len;
    return sz;
}

static uint8_t *upgrade(const uint8_t *old, uint32_t ver)
{
    uint8_t *raw = calloc(1, sizeof(Saturn));
    if (!raw) return NULL;
    Insert ins[24];
    int n = inserts(ver, ins);
    size_t from = 0, to = 0;
    for (int i = 0; i < n; i++) {
        memcpy(raw + to, old + from, ins[i].at - to);
        from += ins[i].at - to;
        to = ins[i].at + ins[i].len;               /* the new bytes stay zero */
    }
    memcpy(raw + to, old + from, sizeof(Saturn) - to);
    if (ver >= 4) return raw;
    Saturn *s = (Saturn *)raw;
    for (int i = 0; i < 2; i++) {
        if (ver < 2) s->d.chip[i].cpu.ldreg = 0;
        if (ver < 3) {
            s->d.chip[i].cpu.fetch_unit = SH2_NO_UNIT;
            s->d.chip[i].cpu.fetch_mask = ~3u;
        }
        SH2OnChip *c = &s->d.chip[i].st;
        c->dvdnt = c->dvdntl_copy = c->dvdntl;
        c->dvdnth_copy = c->dvdnth;
        if (i == 1 && !s->st.blank.hperiod) c->irl_max = 6;
    }
    CdState *cd = &s->st.cd;                       /* close enough: playing or paused = data */
    cd->is_data = cd->audio_pos >= 588 && cd->status != CD_SEEK && cd->status != CD_SCAN;
    ScuDsp *d = &s->st.scu.dsp;
    int endi = d->unused;                          /* was: the program ends with ENDI */
    if (d->ex && endi) { d->e = 1; scu_raise(&s->st.scu, SCU_DSP_END); }
    d->ex = d->looped = d->paused = d->unused = 0;
    d->end = SCU_NEVER;
    d->run_t = s->d.chip[0].cpu.cycles;
    return raw;
}

int state_load_file(Saturn *s, const char *path, const char *product, const char *version,
                    char *err, int errlen)
{
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, (size_t)errlen, "no saved state in this slot"); return -1; }
    uint8_t h[HDR_SIZE], want[HDR_SIZE];
    uint8_t *z = NULL, *raw = NULL;
    int rc = -1;
    if (fread(h, 1, HDR_SIZE, f) != HDR_SIZE || memcmp(h, MAGIC, 8)) { snprintf(err, (size_t)errlen, "not a state file"); goto out; }
    uint32_t size = get32(h + 12);
    uint32_t ver = get32(h + 8);
    int old = ver >= 1u && ver < STATE_VERSION && size == old_size(ver);
    if (!old && (ver != STATE_VERSION || size != sizeof *s)) {
        snprintf(err, (size_t)errlen, "this state was saved by another version of the runtime");
        goto out;
    }
    make_header(want, product, version, 0, 0);
    if (memcmp(h + 16, want + 16, 24)) { snprintf(err, (size_t)errlen, "this state belongs to another disc"); goto out; }
    uint32_t packed = get32(h + 40), sum = get32(h + 44);
    z = malloc(packed ? packed : 1);
    raw = malloc(size);
    if (!z || !raw) { snprintf(err, (size_t)errlen, "out of memory"); goto out; }
    if (fread(z, 1, packed, f) != packed) { snprintf(err, (size_t)errlen, "the state file is cut short"); goto out; }
    uLongf n = size;
    if (uncompress(raw, &n, z, packed) != Z_OK || n != size ||
        (uint32_t)adler32(adler32(0, NULL, 0), raw, (uInt)n) != sum) {
        snprintf(err, (size_t)errlen, "the state file is damaged");
        goto out;
    }
    if (old) {
        uint8_t *up = upgrade(raw, ver);
        if (!up) { snprintf(err, (size_t)errlen, "out of memory"); goto out; }
        free(raw);
        raw = up;
    }
    state_restore(s, raw);
    rc = 0;
out:
    fclose(f);
    free(z);
    free(raw);
    return rc;
}
