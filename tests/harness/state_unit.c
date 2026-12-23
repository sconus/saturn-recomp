/* Checks save states and rewind (runtime/saturn/state.c,
 * runtime/frontend/rewind.c). See plans/13-gui.md.
 *
 *   state_unit DISC DIR        (DIR: an empty scratch folder)
 *   state_unit --save DISC N FILE       boot, run N frames, save, print a sum
 *   state_unit --load DISC FILE M       boot, load FILE, run M frames, print a sum
 *   state_unit --run DISC N             boot, run N frames, print a sum
 *
 * The --save/--load/--run forms are for the file round trip through two
 * processes (scripts/check.sh): saving after N frames in one process and
 * running M more after loading in another must give the same machine as
 * running N + M frames straight.
 */
#include "../../runtime/saturn/state.h"
#include "../../runtime/frontend/rewind.h"
#include "../../runtime/hle/hle_bios.h"
#include "../../runtime/sh2/sh2_isa.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static int fails;
static void group(const char *name, int bad, const char *first)
{
    if (bad) { printf("FAIL state/%s: %s\n", name, first); fails++; }
    else printf("PASS state/%s\n", name);
}

#define CHECK(c, ...) do { if (!(c) && !bad++) snprintf(first, sizeof first, __VA_ARGS__); } while (0)

static Disc disc;
static IpInfo ip;

static Saturn *boot(const char *path)
{
    char err[256];
    Saturn *s = calloc(1, sizeof *s);
    if (!s) { fprintf(stderr, "out of memory\n"); exit(1); }
    saturn_init(s, 16);
    if (disc_open(&disc, path, err, sizeof err) || hle_boot(s, &disc, &ip, NULL, err, sizeof err)) {
        fprintf(stderr, "state_unit: %s: %s\n", path, err);
        exit(1);
    }
    return s;
}

static void run_frames(Saturn *s, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        uint32_t f0 = s->st.vdp2.frames;
        while (s->st.vdp2.frames == f0)
            if (saturn_run(s, s->d.chip[0].cpu.cycles + 4096)) return;
    }
}

/* a sum of the machine without host fields */
static uint32_t sum_of(const Saturn *s)
{
    static uint8_t *buf;
    if (!buf) buf = malloc(state_size());
    state_capture(s, buf);
    return (uint32_t)adler32(adler32(0, NULL, 0), buf, (uInt)state_size());
}

int main(int argc, char **argv)
{
    sh2_isa_init();
    char err[256], first[512], path[1024];
    if (argc == 5 && !strcmp(argv[1], "--save")) {
        Saturn *s = boot(argv[2]);
        run_frames(s, (unsigned)atoi(argv[3]));
        if (state_save_file(s, argv[4], ip.product, ip.version, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
        printf("%08x\n", sum_of(s));
        return 0;
    }
    if (argc == 5 && !strcmp(argv[1], "--load")) {
        Saturn *s = boot(argv[2]);
        if (state_load_file(s, argv[3], ip.product, ip.version, err, sizeof err)) { fprintf(stderr, "%s\n", err); return 1; }
        run_frames(s, (unsigned)atoi(argv[4]));
        printf("%08x\n", sum_of(s));
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "--run")) {
        Saturn *s = boot(argv[2]);
        run_frames(s, (unsigned)atoi(argv[3]));
        printf("%08x\n", sum_of(s));
        return 0;
    }
    if (argc != 3) { fprintf(stderr, "usage: state_unit DISC DIR\n"); return 2; }
    const char *dir = argv[2];
    size_t n = state_size();
    uint8_t *a = malloc(n), *b = malloc(n), *c = malloc(n);
    if (!a || !b || !c) return 1;

    /* in memory: save, run, load, run again: the same machine */
    {
        int bad = 0;
        Saturn *s = boot(argv[1]);
        run_frames(s, 30);
        uint8_t *saved = malloc(n);
        state_capture(s, saved);
        run_frames(s, 40);
        state_capture(s, a);
        uint32_t gen0 = s->code_gen;
        state_restore(s, saved);
        CHECK(s->code_gen == gen0 + 1, "loading did not bump code_gen (recompiled code would not be checked again)");
        state_capture(s, c);
        CHECK(!memcmp(c, saved, n), "the loaded machine is not the saved one");
        run_frames(s, 40);
        state_capture(s, b);
        size_t diff = 0;
        while (diff < n && a[diff] == b[diff]) diff++;
        CHECK(!memcmp(a, b, n), "40 frames after loading differ from 40 frames after saving (byte %zu of %zu)", diff, n);
        CHECK(s->d.chip[0].cpu.bus == &s->d.chip[0].bus && s->d.chip[0].bus.ctx == &s->d.chip[0] && s->page[0x600].mem,
              "host fields were not kept");
        CHECK(s->disc == &disc, "the disc pointer was not kept");
        /* the cartridge is the state's, not the one plugged in now (plans/23) */
        const SH2Bus *bus = &s->d.ext;
        saturn_set_cart(s, 1);
        bus->wr32(bus->ctx, 0x22600000u, 0x12345678u);
        state_capture(s, c);
        saturn_set_cart(s, 0);
        state_restore(s, c);
        CHECK(bus->rd8(bus->ctx, 0x24FFFFFFu) == 0x5A && bus->rd32(bus->ctx, 0x22680000u) == 0x12345678u,
              "1 MB cartridge after loading: number %02x, %08x", bus->rd8(bus->ctx, 0x24FFFFFFu), bus->rd32(bus->ctx, 0x22680000u));
        group("memory", bad, first);
        free(saved);
        free(s);
    }

    /* files: round trip, then everything that must be refused */
    {
        int bad = 0;
        Saturn *s = boot(argv[1]);
        run_frames(s, 20);
        snprintf(path, sizeof path, "%s/slot1.state", dir);
        CHECK(!state_save_file(s, path, ip.product, ip.version, err, sizeof err), "save: %s", err);
        state_capture(s, a);
        run_frames(s, 10);
        CHECK(!state_load_file(s, path, ip.product, ip.version, err, sizeof err), "load: %s", err);
        state_capture(s, b);
        CHECK(!memcmp(a, b, n), "the loaded file is not the saved machine");
        group("file", bad, first);

        bad = 0;
        run_frames(s, 5);
        state_capture(s, a);
        uint32_t gen = s->code_gen;
        CHECK(state_load_file(s, path, "T-99999", ip.version, err, sizeof err) && strstr(err, "another disc"),
              "a state of another disc was not refused (%s)", err);
        CHECK(state_load_file(s, path, ip.product, "V9.999", err, sizeof err) && strstr(err, "another disc"),
              "a state of another disc version was not refused");
        snprintf(path, sizeof path, "%s/none.state", dir);
        CHECK(state_load_file(s, path, ip.product, ip.version, err, sizeof err) && strstr(err, "no saved state"),
              "a missing file was not refused (%s)", err);
        /* damaged copies of the good file */
        char good[1024];
        snprintf(good, sizeof good, "%s/slot1.state", dir);
        FILE *f = fopen(good, "rb");
        static uint8_t file[64 << 20];
        size_t len = f ? fread(file, 1, sizeof file, f) : 0;
        if (f) fclose(f);
        CHECK(len > 64, "cannot read the state file back");
        struct { const char *name; size_t at; int cut; const char *msg; } dmg[] = {
            { "magic",   0,  0, "not a state file" },
            { "version", 11, 0, "another version" },
            { "size",    15, 0, "another version" },
            { "sum",     47, 0, "damaged" },
            { "data",    0,  0, "damaged" },             /* the packed data's first 32 bytes */
            { "short",   0,  1, "cut short" },
        };
        for (unsigned i = 0; i < sizeof dmg / sizeof dmg[0] && len > 64; i++) {
            static uint8_t copy[64 << 20];
            memcpy(copy, file, len);
            size_t l = len;
            if (dmg[i].cut) l = len - 10;
            else if (!strcmp(dmg[i].name, "data")) for (int k = 64; k < 96; k++) copy[k] ^= 0x5A;
            else copy[dmg[i].at] ^= 0x5A;
            snprintf(path, sizeof path, "%s/bad-%s.state", dir, dmg[i].name);
            f = fopen(path, "wb");
            if (f) { fwrite(copy, 1, l, f); fclose(f); }
            int r = state_load_file(s, path, ip.product, ip.version, err, sizeof err);
            CHECK(r && strstr(err, dmg[i].msg), "%s: not refused as expected (%s)", dmg[i].name, r ? err : "loaded");
        }
        state_capture(s, b);
        CHECK(!memcmp(a, b, n) && s->code_gen == gen, "a refused state changed the machine");
        group("refused", bad, first);
        free(s);
    }

    /* rewind: the packing, then a ring of real states */
    {
        int bad = 0;
        size_t bound = rewind_pack_bound(4096);
        uint8_t *x = calloc(1, 4096), *y = calloc(1, 4096), *z = malloc(4096), *pk = malloc(bound);
        CHECK(rewind_pack(x, y, 4096, pk) == 0, "equal blocks do not pack to nothing");
        y[0] = 1; y[100] = 7; y[4095] = 9; y[2000] = 3; y[2008] = 4;
        size_t pn = rewind_pack(x, y, 4096, pk);
        memcpy(z, x, 4096);
        rewind_unpack(z, 4096, pk, pn);
        CHECK(!memcmp(z, y, 4096), "unpacking does not give the other block back");
        CHECK(pn < 100, "a few changed bytes packed to %zu bytes", pn);
        for (int i = 0; i < 4096; i++) y[i] = (uint8_t)(i * 7 + 1);
        pn = rewind_pack(x, y, 4096, pk);
        memcpy(z, x, 4096);
        rewind_unpack(z, 4096, pk, pn);
        CHECK(!memcmp(z, y, 4096) && pn <= bound, "a block changed everywhere");
        group("rewind-pack", bad, first);
        free(x); free(y); free(z); free(pk);

        bad = 0;
        Saturn *s = boot(argv[1]);
        enum { STEPS = 200 };
        Rewind *r = rewind_new(n, 1000, (size_t)1 << 30);
        CHECK(r != NULL, "rewind_new");
        uint32_t sums[STEPS];
        for (int i = 0; i < STEPS && r; i++) {
            run_frames(s, 1);
            sums[i] = sum_of(s);
            state_capture(s, a);
            CHECK(!rewind_push(r, a), "push %d", i);
        }
        CHECK(r && rewind_count(r) == STEPS, "kept %u states, not %d", r ? rewind_count(r) : 0, STEPS);
        printf("INFO rewind: %d states of %zu bytes kept in %zu bytes of differences\n", STEPS, n, r ? rewind_bytes(r) : 0);
        for (int i = STEPS - 2; i >= 0 && r; i--) {
            CHECK(rewind_back(r, b) == 1, "cannot go back to state %d", i);
            state_restore(s, b);
            CHECK(sum_of(s) == sums[i], "state %d after rewinding is not the one kept", i);
        }
        CHECK(r && rewind_back(r, b) == 0 && rewind_count(r) == 1, "went back past the oldest state");
        /* run on after rewinding: the ring keeps working from there */
        if (r) {
            run_frames(s, 1);
            state_capture(s, a);
            rewind_push(r, a);
            uint32_t s1 = sum_of(s);
            run_frames(s, 1);
            state_capture(s, a);
            rewind_push(r, a);
            CHECK(rewind_back(r, b) == 1, "back after running on");
            state_restore(s, b);
            CHECK(sum_of(s) == s1, "running on after a rewind");
        }
        rewind_free(r);
        group("rewind-ring", bad, first);

        /* limits: at most max_states, and the memory cap drops the oldest */
        bad = 0;
        r = rewind_new(n, 10, (size_t)1 << 30);
        for (int i = 0; i < 25 && r; i++) { run_frames(s, 1); state_capture(s, a); rewind_push(r, a); }
        CHECK(r && rewind_count(r) == 10, "max_states: %u kept", r ? rewind_count(r) : 0);
        rewind_free(r);
        r = rewind_new(n, 1000, 1);              /* 1 byte: only one difference may stay */
        for (int i = 0; i < 25 && r; i++) { run_frames(s, 1); state_capture(s, a); rewind_push(r, a); }
        CHECK(r && rewind_count(r) == 2, "memory cap: %u kept", r ? rewind_count(r) : 0);
        rewind_clear(r);
        CHECK(r && rewind_count(r) == 0 && rewind_bytes(r) == 0 && rewind_back(r, b) == 0, "clear");
        rewind_free(r);
        group("rewind-limits", bad, first);
        free(s);
    }
    free(a); free(b); free(c);
    return fails ? 1 : 0;
}
