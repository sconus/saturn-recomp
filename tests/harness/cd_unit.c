/* Step 10 unit tests from C: CD-ROM sectors, cue sheets with several
 * tracks, and the CD block driven register by register (no CPU program).
 * See plans/10-cd-block.md.
 *
 *   cd_unit DIR      (DIR: a scratch folder for the image files)
 */
#include "../../runtime/disc/disc.h"
#include "../../runtime/disc/cdsector.h"
#include "../../runtime/saturn/saturn.h"
#include "../../runtime/saturn/cdblock.h"
#include "../../runtime/sh2/sh2_isa.h"
#include "../../tools/mkdisc/mkdisc_lib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *dir;
static int group_bad;
static char why[512];

#define CHECK(cond, ...) do { if (!(cond)) { if (!group_bad) snprintf(why, sizeof why, __VA_ARGS__); group_bad++; } } while (0)

static void report(const char *name, const char *what)
{
    if (group_bad) printf("FAIL cd-unit/%s: %s (%d problem(s))\n", name, why, group_bad);
    else printf("PASS cd-unit/%s: %s\n", name, what);
    group_bad = 0;
}

static char *path(const char *name)
{
    static char p[8][1024];
    static int k;
    k = (k + 1) & 7;
    snprintf(p[k], sizeof p[k], "%s/%s", dir, name);
    return p[k];
}

/* ---- independent checks of a sector: a bitwise EDC and the P/Q
 * syndromes ---- */

static uint32_t edc_bitwise(const uint8_t *p, uint32_t n)
{
    uint32_t r = 0;
    for (uint32_t i = 0; i < n; i++) {
        r ^= p[i];
        for (int b = 0; b < 8; b++) r = (r >> 1) ^ ((r & 1) ? 0xD8018001u : 0);
    }
    return r;
}

static uint8_t gmul(uint8_t a, uint8_t b)
{
    uint8_t r = 0;
    while (b) { if (b & 1) r ^= a; a = (uint8_t)((a << 1) ^ ((a & 0x80) ? 0x1D : 0)); b >>= 1; }
    return r;
}
static uint8_t gpow(int e) { uint8_t r = 1; while (e--) r = gmul(r, 2); return r; }

/* number of P and Q code words whose syndromes are not zero */
static int syndromes(const uint8_t *raw)
{
    uint8_t s[2340];
    memcpy(s, raw + 12, sizeof s);
    if (raw[15] == 2) memset(s, 0, 4);
    int bad = 0;
    for (int m = 0; m < 86; m++) {
        uint8_t s0 = 0, s1 = 0;
        for (int k = 0; k < 26; k++) { uint8_t v = s[m + 86 * k]; s0 ^= v; s1 ^= gmul(v, gpow(25 - k)); }
        if (s0 || s1) bad++;
    }
    for (int m = 0; m < 52; m++) {
        uint8_t s0 = 0, s1 = 0;
        int idx = (m >> 1) * 86 + (m & 1);
        for (int k = 0; k < 43; k++) {
            uint8_t v = s[idx]; s0 ^= v; s1 ^= gmul(v, gpow(44 - k));
            idx += 88; if (idx >= 2236) idx -= 2236;
        }
        uint8_t q0 = s[2236 + m], q1 = s[2236 + 52 + m];
        s0 ^= q0 ^ q1; s1 ^= gmul(q0, 2) ^ q1;
        if (s0 || s1) bad++;
    }
    return bad;
}

static uint32_t le32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

static void test_sectors(void)
{
    uint8_t raw[CD_RAW], data[2324], sh[4] = { 3, 1, CD_SM_DATA, 0 };
    for (int i = 0; i < 2324; i++) data[i] = (uint8_t)(i * 13 + 5);
    /* mode 1 at 00:04:10 (FAD 310) */
    cd_build_sector(raw, 310, 1, NULL, data);
    static const uint8_t sync[12] = { 0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0 };
    CHECK(!memcmp(raw, sync, 12), "mode 1 sync");
    CHECK(raw[12] == 0x00 && raw[13] == 0x04 && raw[14] == 0x10 && raw[15] == 1, "mode 1 header %02x %02x %02x %02x",
          raw[12], raw[13], raw[14], raw[15]);
    CHECK(!memcmp(raw + 16, data, 2048), "mode 1 user data");
    CHECK(le32(raw + 2064) == edc_bitwise(raw, 2064), "mode 1 EDC");
    for (int i = 2068; i < 2076; i++) CHECK(raw[i] == 0, "mode 1 zero byte %d", i);
    CHECK(syndromes(raw) == 0, "mode 1 parity: %d bad code words", syndromes(raw));
    raw[100] ^= 1;
    CHECK(syndromes(raw) != 0, "a changed byte keeps the syndromes zero");
    /* mode 2 form 1 */
    cd_build_sector(raw, 150 + 75 * 60, 2, sh, data);
    CHECK(raw[12] == 0x01 && raw[13] == 0x02 && raw[14] == 0x00 && raw[15] == 2, "mode 2 header (01:02:00)");
    CHECK(!memcmp(raw + 16, sh, 4) && !memcmp(raw + 20, sh, 4), "subheader twice");
    CHECK(!memcmp(raw + 24, data, 2048), "form 1 user data");
    CHECK(le32(raw + 2072) == edc_bitwise(raw + 16, 2056), "form 1 EDC");
    CHECK(syndromes(raw) == 0, "form 1 parity (header as zero): %d bad", syndromes(raw));
    /* mode 2 form 2 */
    sh[2] = CD_SM_AUDIO | CD_SM_FORM2;
    cd_build_sector(raw, 151, 2, sh, data);
    CHECK(!memcmp(raw + 24, data, 2324), "form 2 user data");
    CHECK(le32(raw + 2348) == edc_bitwise(raw + 16, 2332), "form 2 EDC");
    CHECK(cd_bcd(59) == 0x59 && cd_unbcd(0x74) == 74, "BCD");
    report("sectors", "sync, BCD header, subheaders, EDC (bitwise CRC) and P/Q parity (syndromes) of mode 1 and mode 2 forms 1 and 2");
}

/* ---- the test discs ---- */

static uint8_t f0[3000], fbig[230 * 2048], fx[100], fs1[6 * 2048];
static Disc DA, DB, DI;        /* mode 1 + audio (cue), mode 2 (cue), mode 1 (.iso) */
static uint32_t f0_fad, big_fad, x_fad, str_fad;

static void make_discs(void)
{
    for (size_t i = 0; i < sizeof f0; i++) f0[i] = (uint8_t)(i * 3);
    for (size_t i = 0; i < sizeof fbig; i++) fbig[i] = (uint8_t)(i ^ (i >> 11));
    for (size_t i = 0; i < sizeof fx; i++) fx[i] = (uint8_t)(200 - i);
    for (size_t i = 0; i < sizeof fs1; i++) fs1[i] = (uint8_t)(i >> 3);
    MkIp ip = { 0x1000, 0, 0, 0x06010000u, "CD UNIT" };
    char err[256];
    MkFile fa[3] = { { "0.BIN", f0, sizeof f0, 0, 0 }, { "BIG.DAT", fbig, sizeof fbig, 0, 0 }, { "SUB/X.DAT", fx, sizeof fx, 0, 0 } };
    MkDisc a;
    if (mkdisc_build_disc(&ip, fa, 3, 0, &a, err, sizeof err)) { printf("FAIL cd-unit/setup: %s\n", err); exit(1); }
    a.naudio = 2; a.audio_frames[0] = 20; a.audio_frames[1] = 10;
    if (mkdisc_write_cue_disc(path("a.cue"), path("a.bin"), &a) || mkdisc_write_iso(path("a.iso"), a.image, a.nsectors)) {
        printf("FAIL cd-unit/setup: cannot write disc A\n"); exit(1);
    }
    mkdisc_free(&a);
    MkFile fb[2] = { { "0.BIN", f0, sizeof f0, 1, 0 }, { "STR.DAT", fs1, sizeof fs1, 2, 2 } };
    MkDisc b;
    if (mkdisc_build_disc(&ip, fb, 2, 1, &b, err, sizeof err) || mkdisc_write_cue_disc(path("b.cue"), path("b.bin"), &b)) {
        printf("FAIL cd-unit/setup: disc B: %s\n", err); exit(1);
    }
    mkdisc_free(&b);
    if (disc_open(&DA, path("a.cue"), err, sizeof err) || disc_open(&DB, path("b.cue"), err, sizeof err) ||
        disc_open(&DI, path("a.iso"), err, sizeof err)) {
        printf("FAIL cd-unit/setup: %s\n", err); exit(1);
    }
    DiscFile fl[8];
    int n;
    if (disc_root(&DA, fl, 8, &n, err, sizeof err) || n != 3) { printf("FAIL cd-unit/setup: root of A\n"); exit(1); }
    f0_fad = fl[0].lsn + 150;
    big_fad = fl[1].lsn + 150;
    uint8_t s[2048];
    disc_read(&DA, fl[2].lsn, s, err, sizeof err);   /* SUB: ., .., X.DAT */
    uint32_t off = s[0]; off += s[off];
    x_fad = le32(s + off + 2) + 150;
    if (disc_root(&DB, fl, 8, &n, err, sizeof err) || n != 2) { printf("FAIL cd-unit/setup: root of B\n"); exit(1); }
    str_fad = fl[1].lsn + 150;
}

static void test_cue(void)
{
    const Disc *d = &DA;
    CHECK(d->ntracks == 3, "%d tracks", d->ntracks);
    uint32_t n1 = d->sectors;
    CHECK(d->track[0].fad == 150 && d->track[0].end == 150 + n1, "track 1 %u-%u", d->track[0].fad, d->track[0].end);
    CHECK(d->track[1].type == TRACK_AUDIO && d->track[1].pregap_fad == 150 + n1 && d->track[1].fad == 300 + n1 &&
          d->track[1].end == 320 + n1, "track 2: pregap %u, fad %u, end %u", d->track[1].pregap_fad, d->track[1].fad, d->track[1].end);
    CHECK(d->track[2].pregap_fad == 320 + n1 && d->track[2].fad == 470 + n1 && d->leadout == 480 + n1,
          "track 3: pregap %u, fad %u, leadout %u", d->track[2].pregap_fad, d->track[2].fad, d->leadout);
    CHECK(disc_track_at(d, 149) == -1 && disc_track_at(d, 150) == 0 && disc_track_at(d, 150 + n1) == 1 &&
          disc_track_at(d, 470 + n1) == 2 && disc_track_at(d, 480 + n1) == -1, "disc_track_at");
    uint8_t raw[CD_RAW], raw2[CD_RAW];
    char err[256];
    int t, bad = 0;
    for (uint32_t f = 150; f < 150 + n1; f++) {
        if (disc_read_raw(d, f, raw, &t, err, sizeof err) || disc_read_raw(&DI, f, raw2, &t, err, sizeof err)) { bad++; continue; }
        if (memcmp(raw, raw2, CD_RAW) || syndromes(raw) || le32(raw + 2064) != edc_bitwise(raw, 2064)) bad++;
    }
    CHECK(!bad, "%d data sectors differ between .bin and .iso or have bad EDC/parity", bad);
    CHECK(disc_read_raw(d, d->track[1].fad - 1, raw, &t, err, sizeof err) == 0 && t == 1, "pregap sector");
    int zero = 1;
    for (unsigned i = 0; i < CD_RAW; i++) if (raw[i]) zero = 0;
    CHECK(zero, "pregap not silent");
    CHECK(disc_read_raw(d, d->track[2].fad + 3, raw, &t, err, sizeof err) == 0 && t == 2, "audio sector");
    int16_t l, r;
    mkdisc_audio_sample(3, 3 * 588 + 5, &l, &r);
    CHECK((int16_t)(raw[20] | raw[21] << 8) == l && (int16_t)(raw[22] | raw[23] << 8) == r, "audio sample of track 3");
    CHECK(DB.track[0].type == TRACK_MODE2_2352 && DB.ntracks == 1, "mode 2 track type %d", DB.track[0].type);
    /* a PREGAP line: frames that are not in the file push the track on */
    FILE *g = fopen(path("g.cue"), "w");
    if (g) {
        fprintf(g, "FILE \"a.iso\" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n"
                   "FILE \"a.iso\" BINARY\n  TRACK 02 AUDIO\n    PREGAP 00:02:00\n    INDEX 01 00:00:00\n");
        fclose(g);
    }
    Disc G;
    if (disc_open(&G, path("g.cue"), err, sizeof err)) { CHECK(0, "PREGAP cue: %s", err); }
    else {
        CHECK(G.ntracks == 2 && G.track[1].pregap_fad == 150 + n1 && G.track[1].fad == 300 + n1,
              "PREGAP: track 2 pregap %u, fad %u", G.track[1].pregap_fad, G.track[1].fad);
        disc_close(&G);
    }
    report("cue", "several files, INDEX 00 and PREGAP pregaps, FADs of every track, .bin data sectors equal the .iso's with good EDC/parity, audio samples");
}

/* ---- driving the block ---- */

static CdState C;
static const Disc *CD;
static int16_t ex[2];
static uint64_t T;              /* samples since the test began */

static void tick(void) { cd_sample(&C, CD, ex); T++; }
static void ticks(uint64_t n) { while (n--) tick(); }
static uint16_t rd(uint32_t r) { return cd_read(&C, CD, r); }
static void wr(uint32_t r, uint16_t v) { cd_write(&C, CD, r, v); }

/* wait (at most max samples) for a HIRQ bit; returns the samples waited */
static uint64_t wait_for(uint16_t bit, uint64_t max)
{
    uint64_t n = 0;
    while (!(C.hirq & bit) && n < max) { tick(); n++; }
    return n;
}

static uint16_t R[4];

/* issue a command and wait for its response (in R); returns the samples */
static uint64_t cmd(uint16_t a, uint16_t b, uint16_t c, uint16_t d)
{
    wr(CD_R_HIRQ, (uint16_t)~(CD_CMOK));
    wr(CD_R_CR1, a); wr(CD_R_CR2, b); wr(CD_R_CR3, c); wr(CD_R_CR4, d);
    uint64_t n = wait_for(CD_CMOK, 100000);
    R[0] = rd(CD_R_CR1); R[1] = rd(CD_R_CR2); R[2] = rd(CD_R_CR3); R[3] = rd(CD_R_CR4);
    return n;
}

static void ready(const Disc *d)
{
    CD = d;
    memset(&C, 0, sizeof C);
    cd_hle_ready(&C, d);
    T = 0;
}

static void clear(uint16_t bits) { wr(CD_R_HIRQ, (uint16_t)~bits); }

static void play_fad(uint32_t fad, uint32_t count, uint8_t mode)
{
    cmd((uint16_t)(0x1080 | ((fad >> 16) & 0x7F)), (uint16_t)fad, (uint16_t)(mode << 8 | 0x80 | ((count >> 16) & 0x7F)), (uint16_t)count);
}

static unsigned count_in(unsigned p) { cmd(0x5100, 0, (uint16_t)(p << 8), 0); return R[3]; }

static uint32_t sector_fad(unsigned p, unsigned pos)
{
    cmd(0x5400, (uint16_t)pos, (uint16_t)(p << 8), 0);
    return (uint32_t)(R[0] & 0xFF) << 16 | R[1];
}

static void get_words(uint16_t *w, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) w[i] = cd_data_read(&C);
}

static void test_registers(void)
{
    CD = &DA;
    memset(&C, 0, sizeof C);
    cd_reset(&C, 1);
    CHECK(C.cr[0] == 0x0043 && C.cr[1] == 0x4442 && C.cr[2] == 0x4C4F && C.cr[3] == 0x434B, "power-on signature");
    CHECK(rd(CD_R_HIRQ) == 0x0BE1, "power-on HIRQ %04x", rd(CD_R_HIRQ));
    wr(CD_R_HIRQ, 0xFFFE);
    CHECK(rd(CD_R_HIRQ) == 0x0BE0, "writing 1 to HIRQ changed a bit / 0 did not clear (%04x)", rd(CD_R_HIRQ));
    wr(CD_R_MASK, 0x1234);
    CHECK(rd(CD_R_MASK) == 0x1234 && rd(CD_R_MASK + 0x40) == 0x1234, "mask register");
    /* power on: the TOC read, 50 drive cycles of 294 samples */
    T = 0;
    while (C.status != CD_PAUSE && T < 100000) tick();
    CHECK(T == 50 * 294, "TOC read took %llu samples", (unsigned long long)T);
    CHECK(C.fad == 150, "pickup at %u after the TOC read", C.fad);
    cd_reset(&C, 0);
    CD = NULL;
    ticks(51 * 294);
    CHECK(C.status == CD_NODISC, "no disc: status %u", C.status);
    report("registers", "power-on signature and HIRQ, HIRQ clearing, the mask, the TOC read time, no disc");
}

static void test_status(void)
{
    ready(&DA);
    CHECK(rd(CD_R_CR1) == 0x2180 && rd(CD_R_CR2) == 0x4101 && rd(CD_R_CR3) == 0x0100 && rd(CD_R_CR4) == 0x0096,
          "after the HLE boot: %04x %04x %04x %04x", C.cr[0], C.cr[1], C.cr[2], C.cr[3]);
    uint64_t n = cmd(0x0000, 0, 0, 0);
    CHECK(n == CD_RESP_SAMPLES, "status answered after %llu samples", (unsigned long long)n);
    CHECK(R[0] == 0x0180 && R[1] == 0x4101 && R[2] == 0x0100 && R[3] == 0x0096, "status: %04x %04x %04x %04x", R[0], R[1], R[2], R[3]);
    /* CMOK is cleared when a command is written and comes with the response */
    wr(CD_R_CR1, 0); wr(CD_R_CR2, 0); wr(CD_R_CR3, 0); wr(CD_R_CR4, 0);
    CHECK(!(C.hirq & CD_CMOK), "CMOK still set after a command was written");
    tick(); tick();
    CHECK(!(C.hirq & CD_CMOK), "CMOK set before the third sample");
    tick();
    CHECK(C.hirq & CD_CMOK, "CMOK not set at the third sample");
    rd(CD_R_CR4);
    cmd(0x0100, 0, 0, 0);
    CHECK(R[1] == 0x0002 && R[2] == 0 && R[3] == 0x0600, "hardware info %04x %04x %04x", R[1], R[2], R[3]);
    cmd(0x0300, 0, 0, 0);
    CHECK(R[2] == (0x0100 | (DA.leadout >> 16)) && R[3] == (uint16_t)DA.leadout, "session info %04x %04x", R[2], R[3]);
    cmd(0x0301, 0, 0, 0);
    CHECK(R[2] == 0x0100 && R[3] == 0x0000, "session 1 start %04x %04x", R[2], R[3]);
    cmd(0x9000, 0, 0, 0);
    CHECK((R[0] >> 8) == 0xFF, "an unknown command is not rejected (%04x)", R[0]);
    /* the periodic response: every 735 samples while paused, once read */
    clear(CD_SCDQ);
    uint64_t w = wait_for(CD_SCDQ, 5000);
    CHECK(w > 0 && w <= 735, "periodic response after %llu samples", (unsigned long long)w);
    CHECK(rd(CD_R_CR1) == 0x2180, "periodic CR1 %04x", C.cr[0]);
    rd(CD_R_CR4);
    clear(CD_SCDQ);
    w = wait_for(CD_SCDQ, 5000);
    CHECK(w == 735, "next periodic response after %llu samples", (unsigned long long)w);
    /* an unread response is not overwritten */
    cmd(0x0100, 0, 0, 0);
    wr(CD_R_CR1, 0x0100); wr(CD_R_CR2, 0); wr(CD_R_CR3, 0); wr(CD_R_CR4, 0);
    ticks(2000);
    CHECK(C.cr[1] == 0x0002, "an unread response was overwritten by a periodic one");
    report("status", "report fields, response after 3 samples, CMOK, hardware and session info, reject, periodic responses (735 samples)");
}

static void test_toc_subq(void)
{
    ready(&DA);
    cmd(0x0200, 0, 0, 0);
    CHECK(R[1] == 204 && (C.hirq & CD_DRDY), "TOC: %u words, DRDY %d", R[1], !!(C.hirq & CD_DRDY));
    uint16_t w[204];
    get_words(w, 204);
    uint32_t a2 = DA.track[1].fad, a3 = DA.track[2].fad;
    CHECK(w[0] == 0x4100 && w[1] == 0x0096, "TOC track 1 %04x %04x", w[0], w[1]);
    CHECK(w[2] == (0x0100 | (a2 >> 16)) && w[3] == (uint16_t)a2, "TOC track 2 %04x %04x", w[2], w[3]);
    CHECK(w[4] == (0x0100 | (a3 >> 16)) && w[5] == (uint16_t)a3, "TOC track 3");
    CHECK(w[6] == 0xFFFF && w[197] == 0xFFFF, "unused TOC entries");
    CHECK(w[198] == 0x4101 && w[199] == 0x0000 && w[200] == 0x0103 && w[201] == 0x0000, "first/last track %04x %04x %04x %04x",
          w[198], w[199], w[200], w[201]);
    CHECK(w[202] == (0x0100 | (DA.leadout >> 16)) && w[203] == (uint16_t)DA.leadout, "lead-out %04x %04x", w[202], w[203]);
    cmd(0x0600, 0, 0, 0);
    CHECK((R[0] & 0xFF) == 0 && R[1] == 204, "end transfer: %04x %04x words", R[0], R[1]);
    CHECK(!(C.hirq & CD_DRDY), "DRDY still set");
    cmd(0x0600, 0, 0, 0);
    CHECK((R[0] & 0xFF) == 0xFF && R[1] == 0xFFFF, "end transfer with none: %04x %04x", R[0], R[1]);
    cmd(0x2000, 0, 0, 0);
    CHECK(R[1] == 5, "subcode Q: %u words", R[1]);
    get_words(w, 5);
    CHECK(w[0] == 0x4101 && w[1] == 0x0100 && w[2] == 0 && w[3] == 0 && w[4] == 0x0096, "subcode Q %04x %04x %04x %04x %04x",
          w[0], w[1], w[2], w[3], w[4]);
    cmd(0x0600, 0, 0, 0);
    report("toc-subq", "TOC words (tracks, first/last, lead-out), end transfer counts, subcode Q");
}

static void test_play(void)
{
    ready(&DA);
    cmd(0x3000, 0, 0x0000, 0);              /* CD device -> filter 0 */
    CHECK(C.hirq & CD_ESEL, "ESEL not set by the connection command");
    cmd(0x3100, 0, 0, 0);
    CHECK(R[2] == 0x0000, "CD device connection %04x", R[2]);
    clear(CD_PEND | CD_CSCT);
    uint64_t t0 = T;
    play_fad(170, 3, 0);
    CHECK(R[0] >> 8 == CD_BUSY, "play response status %02x", R[0] >> 8);
    wait_for(CD_PEND, 100000);
    /* 16 seek cycles then 3 sectors, from the response 3 samples after */
    CHECK(T - t0 == 3 + 19 * 294, "PEND after %llu samples, expected %u", (unsigned long long)(T - t0), 3 + 19 * 294);
    CHECK(C.hirq & CD_CSCT, "CSCT not set");
    CHECK(count_in(0) == 3, "%u sectors in partition 0", count_in(0));
    CHECK(sector_fad(0, 0) == 170 && sector_fad(0, 2) == 172, "sector FADs %u %u", sector_fad(0, 0), sector_fad(0, 2));
    cmd(0x5000, 0, 0, 0);
    CHECK(R[1] == 197 && R[2] == 0x1800 && R[3] == 200, "buffer size %u %04x %u", R[1], R[2], R[3]);
    cmd(0x0000, 0, 0, 0);
    CHECK(R[0] >> 8 == CD_PAUSE && R[3] == 173, "after PEND: status %02x fad %u", R[0] >> 8, R[3]);
    /* get one sector (2048 bytes) and compare */
    cmd(0x6100, 1, 0x0000, 1);
    CHECK(C.hirq & CD_DRDY, "DRDY for get");
    uint16_t w[2048];
    get_words(w, 1024);
    uint8_t s[2048];
    char err[256];
    disc_read(&DA, 21, s, err, sizeof err);
    int same = 1;
    for (int i = 0; i < 1024; i++) if (w[i] != (s[2 * i] << 8 | s[2 * i + 1])) same = 0;
    CHECK(same, "sector data of FAD 171 differs");
    clear(CD_EHST);
    cmd(0x0600, 0, 0, 0);
    CHECK(R[1] == 1024 && (C.hirq & CD_EHST) && count_in(0) == 3, "end of get: %u words, EHST, %u left", R[1], count_in(0));
    /* the whole sector */
    cmd(0x6003, 0xFF00, 0, 0);
    cmd(0x6100, 0, 0x0000, 1);
    get_words(w, 1176);
    uint8_t raw[CD_RAW];
    int t;
    disc_read_raw(&DA, 170, raw, &t, err, sizeof err);
    same = 1;
    for (int i = 0; i < 1176; i++) if (w[i] != (raw[2 * i] << 8 | raw[2 * i + 1])) same = 0;
    CHECK(same && w[0] == 0x00FF, "2352-byte sector differs");
    cmd(0x0600, 0, 0, 0);
    CHECK(R[1] == 1176, "2352-byte get: %u words", R[1]);
    cmd(0x6001, 0xFF00, 0, 0);
    cmd(0x5200, 0, 0x0000, 2);
    cmd(0x5300, 0, 0, 0);
    CHECK(R[1] == 2336, "actual size of 2 sectors of 2336 bytes: %u words", R[1]);
    cmd(0x6000, 0xFF00, 0, 0);
    /* get and delete */
    cmd(0x6300, 0, 0x0000, 2);
    get_words(w, 2048);
    cmd(0x0600, 0, 0, 0);
    CHECK(count_in(0) == 1 && sector_fad(0, 0) == 172, "get-and-delete left %u, first FAD %u", count_in(0), sector_fad(0, 0));
    /* repeats: 2 sectors played 3 times (max repeat 2) */
    cmd(0x4800, 0, 0x0000, 0);
    clear(CD_PEND);
    play_fad(200, 2, 0x02);
    wait_for(CD_PEND, 100000);
    CHECK(count_in(0) == 6 && sector_fad(0, 2) == 200 && sector_fad(0, 5) == 201, "repeats: %u sectors", count_in(0));
    cmd(0x0000, 0, 0, 0);
    CHECK((R[0] & 0x0F) == 2, "repeat count in the report %02x", R[0] & 0xFF);
    /* track/index positions: track 1 index 1 to track 1 */
    cmd(0x4800, 0, 0x0000, 0);
    cmd(0x1000, 0x0101, 0x0000, 0x0101);
    CHECK(C.play_start == 150 && C.play_end == DA.track[0].end - 1, "track 1 range %u-%u", C.play_start, C.play_end);
    cmd(0x1100, 0xFFFF, 0, 0);    /* seek FFFFFF? no: CR1 low 00 -> pause below */
    cmd(0x11FF, 0xFFFF, 0, 0);
    CHECK(C.status == CD_PAUSE, "pause: status %u", C.status);
    report("play", "connection, play by FAD, PEND time (seek + sectors), CSCT, buffer size, get/delete, sector lengths, actual size, repeats, track positions");
}

static void test_filters(void)
{
    ready(&DA);
    cmd(0x3000, 0, 0x0000, 0);
    /* filter 0: FAD 170-171 -> partition 0, false -> filter 1 (no condition) -> partition 1 */
    cmd(0x4000, 170, 0x0000, 2);
    cmd(0x4440, 0, 0x0000, 0);
    cmd(0x4603, 0x0001, 0x0000, 0);
    cmd(0x4100, 0, 0x0000, 0);
    CHECK(R[1] == 170 && R[3] == 2, "get range %u %u", R[1], R[3]);
    /* plans/20: the answers name the filter, and a mode is kept whole */
    cmd(0x4460, 0, 0x0500, 0);
    static const uint16_t gets[4] = { 0x4100, 0x4300, 0x4500, 0x4700 };
    for (int i = 0; i < 4; i++) {
        cmd(gets[i], 0, 0x0500, 0);
        CHECK((R[2] >> 8) == 5, "%04x names filter %u", gets[i], R[2] >> 8);
        if (i == 2) CHECK((R[0] & 0xFF) == 0x60, "mode 60 read back as %02x", R[0] & 0xFF);
    }
    cmd(0x4500, 0, 0x0000, 0);
    CHECK((R[0] & 0xFF) == 0x40, "get mode %02x", R[0] & 0xFF);
    cmd(0x4700, 0, 0x0000, 0);
    CHECK(R[1] == 0x0001, "get connections %04x", R[1]);
    clear(CD_PEND);
    play_fad(170, 4, 0);
    wait_for(CD_PEND, 100000);
    CHECK(count_in(0) == 2 && count_in(1) == 2, "range: %u and %u", count_in(0), count_in(1));
    CHECK(sector_fad(0, 1) == 171 && sector_fad(1, 0) == 172, "range FADs %u %u", sector_fad(0, 1), sector_fad(1, 0));
    cmd(0x3200, 0, 0, 0);
    CHECK(R[2] == 0x0100, "last buffer destination %04x", R[2]);
    /* reverse: the subheader conditions inverted (mode 1 sectors have
     * file number 0) */
    cmd(0x48FC, 0, 0, 0);       /* clear all: data, outputs, conditions, inputs, true/false */
    CHECK(count_in(0) == 0 && count_in(1) == 0, "reset selector left sectors");
    cmd(0x3000, 0, 0x0000, 0);
    cmd(0x4000, 170, 0x0000, 2);
    cmd(0x4200, 0, 0x0001, 0);  /* file number 1 */
    cmd(0x4441, 0, 0x0000, 0);
    clear(CD_PEND);
    play_fad(170, 4, 0);
    wait_for(CD_PEND, 100000);
    CHECK(count_in(0) == 0, "file number 1 matched mode 1 sectors: %u", count_in(0));
    cmd(0x4451, 0, 0x0000, 0);
    clear(CD_PEND);
    play_fad(170, 4, 0);
    wait_for(CD_PEND, 100000);
    CHECK(count_in(0) == 2 && sector_fad(0, 0) == 170, "reverse: %u, first %u", count_in(0), sector_fad(0, 0));
    cmd(0x5000, 0, 0, 0);
    CHECK(R[1] == 198, "unconnected false output did not drop: %u free", R[1]);
    /* search */
    cmd(0x5500, 0, 0x0000, 172);
    cmd(0x5600, 0, 0, 0);
    CHECK(R[1] == 1 && R[3] == 171, "FAD search 172: pos %u fad %u", R[1], R[3]);
    cmd(0x5500, 0, 0x0000, 171);
    cmd(0x5600, 0, 0, 0);
    CHECK(R[1] == 1 && R[3] == 171, "FAD search 171 (exact): pos %u fad %u", R[1], R[3]);
    cmd(0x5500, 0, 0x0000, 169);
    cmd(0x5600, 0, 0, 0);
    CHECK(R[1] == 0xFFFF, "FAD search 169 found %u", R[1]);
    /* copy and move */
    cmd(0x6501, 0, 0x0000, 2);
    cmd(0x6700, 0, 0, 0);
    CHECK((R[0] & 0xFF) == 0 && count_in(0) == 2 && count_in(1) == 2, "copy: err %u, %u %u", R[0] & 0xFF, count_in(0), count_in(1));
    cmd(0x6602, 0, 0x0000, 1);
    CHECK(count_in(0) == 1 && count_in(2) == 1 && sector_fad(0, 0) == 171 && sector_fad(2, 0) == 170, "move");
    cmd(0x5000, 0, 0, 0);
    CHECK(R[1] == 196, "after copy and move: %u free", R[1]);
    /* delete keeps the order */
    cmd(0x6601, 0, 0x0000, 1);      /* partition 1: 170 171 171 */
    cmd(0x6200, 1, 0x0100, 1);
    CHECK(count_in(1) == 2 && sector_fad(1, 0) == 170 && sector_fad(1, 1) == 171, "delete order");
    /* put: one 2048-byte sector into filter 3 */
    cmd(0x6400, 0, 0x0300, 1);
    for (int i = 0; i < 1024; i++) cd_data_write(&C, (uint16_t)(i * 7));
    clear(CD_EHST);
    cmd(0x0600, 0, 0, 0);
    CHECK(R[1] == 1024 && (C.hirq & CD_EHST) && count_in(3) == 1, "put: %u words, %u sectors", R[1], count_in(3));
    cmd(0x6100, 0, 0x0300, 1);
    uint16_t w[1024];
    get_words(w, 1024);
    cmd(0x0600, 0, 0, 0);
    int same = 1;
    for (int i = 0; i < 1024; i++) if (w[i] != (uint16_t)(i * 7)) same = 0;
    CHECK(same, "put sector read back differs");
    /* the buffer full: 205 sectors into partition 0 */
    cmd(0x48FC, 0, 0, 0);
    cmd(0x3000, 0, 0x0000, 0);
    clear(CD_PEND | CD_BFUL);
    play_fad(big_fad, 205, 0);
    wait_for(CD_BFUL, 200000);
    ticks(2000);
    cmd(0x0000, 0, 0, 0);
    CHECK((C.hirq & CD_BFUL) && count_in(0) == 200 && R[0] >> 8 == CD_PAUSE, "buffer full: %u sectors, status %u",
          count_in(0), R[0] >> 8);
    cmd(0x6200, 0, 0x0000, 10);
    wait_for(CD_PEND, 100000);
    CHECK((C.hirq & CD_PEND) && count_in(0) == 195 && sector_fad(0, 194) == big_fad + 204 && sector_fad(0, 0) == big_fad + 10,
          "after freeing: %u sectors, last %u", count_in(0), sector_fad(0, 194));
    report("filters", "range, reverse, false-output chains, unconnected outputs, last buffer, FAD search, copy, move, delete order, put, buffer full pause and resume");
}

static uint32_t info_word32(const uint16_t *w) { return (uint32_t)w[0] << 16 | w[1]; }

static void test_fs(void)
{
    ready(&DA);
    clear(CD_EFLS);
    cmd(0x7000, 0, 0x00FF, 0xFFFF);
    CHECK(R[0] >> 8 == CD_BUSY, "change dir status %02x", R[0] >> 8);
    wait_for(CD_EFLS, 100000);
    cmd(0x7200, 0, 0, 0);
    CHECK(R[1] == 3 && R[2] == 0x0100 && R[3] == 2, "root scope %u %04x %u", R[1], R[2], R[3]);
    cmd(0x7300, 0, 0, 2);
    uint16_t w[64];
    get_words(w, 6);
    cmd(0x0600, 0, 0, 0);
    CHECK(info_word32(w) == f0_fad && info_word32(w + 2) == sizeof f0 && w[4] == 0 && w[5] == 0, "0.BIN info %u %u",
          info_word32(w), info_word32(w + 2));
    cmd(0x73FF, 0, 0x00FF, 0xFFFF);
    CHECK(R[1] == 18, "all file info: %u words", R[1]);
    get_words(w, 18);
    cmd(0x0600, 0, 0, 0);
    CHECK(info_word32(w + 6) == big_fad && (w[17] & 0xFF) == 0x02, "BIG.DAT fad %u, SUB attr %02x", info_word32(w + 6), w[17] & 0xFF);
    /* into SUB (file 4) and read X.DAT into partition 5 */
    clear(CD_EFLS);
    cmd(0x7000, 0, 0x0000, 4);
    wait_for(CD_EFLS, 100000);
    cmd(0x7200, 0, 0, 0);
    CHECK(R[1] == 1, "SUB holds %u files", R[1]);
    cmd(0x7300, 0, 0, 2);
    get_words(w, 6);
    cmd(0x0600, 0, 0, 0);
    CHECK(info_word32(w) == x_fad && info_word32(w + 2) == sizeof fx, "X.DAT info %u %u", info_word32(w), info_word32(w + 2));
    clear(CD_EFLS);
    cmd(0x7400, 0, 0x0500, 2);
    wait_for(CD_EFLS, 100000);
    CHECK(count_in(5) == 1, "read file: %u sectors", count_in(5));
    cmd(0x4500, 0, 0x0500, 0);
    CHECK((R[0] & 0xFF) == 0x40, "read file filter mode %02x", R[0] & 0xFF);
    cmd(0x6100, 0, 0x0500, 1);
    get_words(w, 50);
    cmd(0x0600, 0, 0, 0);
    int same = 1;
    for (int i = 0; i < 50; i++) if (w[i] != (fx[2 * i] << 8 | fx[2 * i + 1])) same = 0;
    CHECK(same, "X.DAT bytes differ");
    /* read directory from file 3 of the root */
    clear(CD_EFLS);
    cmd(0x7000, 0, 0x00FF, 0xFFFF);
    wait_for(CD_EFLS, 100000);
    clear(CD_EFLS);
    cmd(0x7100, 0, 0x0000, 3);
    wait_for(CD_EFLS, 100000);
    cmd(0x7200, 0, 0, 0);
    CHECK(R[1] == 2 && R[3] == 3, "read directory from 3: %u files from %u", R[1], R[3]);
    cmd(0x7400, 0, 0x0000, 2);
    CHECK((R[0] >> 8) == 0xFF, "reading a file not in the table was not rejected");
    /* plans/20: a directory can be read like a file */
    clear(CD_EFLS | CD_PEND);
    cmd(0x7400, 0, 0x0600, 0);
    CHECK((R[0] >> 8) != 0xFF, "reading file 0 (the directory) was rejected");
    wait_for(CD_EFLS, 100000);
    CHECK(count_in(6) == 1, "directory read: %u sectors", count_in(6));
    /* abort */
    clear(CD_EFLS);
    cmd(0x7400, 0, 0x0000, 3);
    cmd(0x7500, 0, 0, 0);
    CHECK((C.hirq & CD_EFLS) && !C.file_read && C.status == CD_PAUSE, "abort");
    report("fs", "change directory, scope, file information (one, all), subdirectories, read file into a partition, read directory, abort");
}

static void test_mode2(void)
{
    ready(&DB);
    cmd(0x3000, 0, 0x0000, 0);
    /* channel 0 only */
    cmd(0x4200, 0x0000, 0x0000, 0x0000);   /* CN 0, masks 0 */
    cmd(0x4402, 0, 0x0000, 0);
    clear(CD_PEND);
    play_fad(str_fad, 6, 0);
    wait_for(CD_PEND, 100000);
    CHECK(count_in(0) == 3, "channel 0: %u sectors", count_in(0));
    cmd(0x5400, 1, 0x0000, 0);
    CHECK(R[1] == (uint16_t)(str_fad + 2) && R[2] == 0x0200 && (R[3] >> 8) == CD_SM_DATA, "sector info %04x %04x %04x", R[1], R[2], R[3]);
    cmd(0x4300, 0, 0x0000, 0);
    CHECK((R[0] & 0xFF) == 0 && R[1] == 0 && R[2] == 0 && R[3] == 0, "subheader conditions read back");
    /* form 2 sectors by submode */
    cmd(0x48FC, 0, 0, 0);
    cmd(0x3000, 0, 0x0000, 0);
    cmd(0x4200, (uint16_t)(CD_SM_FORM2 << 8), 0x0000, (uint16_t)(CD_SM_FORM2 << 8));
    cmd(0x4404, 0, 0x0000, 0);
    clear(CD_PEND);
    play_fad(str_fad, 6, 0);
    wait_for(CD_PEND, 100000);
    CHECK(count_in(0) == 3 && sector_fad(0, 0) == str_fad + 1, "form 2: %u sectors", count_in(0));
    cmd(0x5200, 0, 0x0000, 1);
    cmd(0x5300, 0, 0, 0);
    CHECK(R[1] == 1162, "form 2 sector: %u words", R[1]);
    cmd(0x6100, 0, 0x0000, 1);
    uint16_t w[1162];
    get_words(w, 1162);
    cmd(0x0600, 0, 0, 0);
    int same = 1;
    for (int i = 0; i < 1024; i++) if (w[i] != (fs1[2048 + 2 * i] << 8 | fs1[2048 + 2 * i + 1])) same = 0;
    CHECK(same && w[1100] == 0, "form 2 data differs");
    /* read file on mode 2: FAD range and file number */
    cmd(0x48FC, 0, 0, 0);
    clear(CD_EFLS);
    cmd(0x7000, 0, 0x00FF, 0xFFFF);
    wait_for(CD_EFLS, 100000);
    cmd(0x7300, 0, 0, 3);
    get_words(w, 6);
    cmd(0x0600, 0, 0, 0);
    CHECK((w[5] >> 8) == 2 && (w[5] & 0xFF) == 0x3D, "STR.DAT fn/attr %04x", w[5]);
    cmd(0x7300, 0, 0, 2);
    get_words(w, 6);
    cmd(0x0600, 0, 0, 0);
    CHECK((w[5] >> 8) == 1 && (w[5] & 0x08), "0.BIN fn/attr %04x", w[5]);
    clear(CD_EFLS);
    cmd(0x7400, 0, 0x0200, 2);
    wait_for(CD_EFLS, 100000);
    cmd(0x4502, 0, 0x0200, 0);
    CHECK((R[0] & 0xFF) == 0x41 && count_in(2) == 2, "read file: mode %02x, %u sectors", R[0] & 0xFF, count_in(2));
    cmd(0xE000, 0, 0, 0);
    cmd(0xE100, 0, 0, 0);
    CHECK(R[1] == 4, "authentication %u", R[1]);
    report("mode2", "channel and submode filters, subheader in sector info, form 2 length, XA file numbers and attributes, read file sets FN, authentication");
}

static void test_audio(void)
{
    ready(&DA);
    clear(CD_PEND);
    cmd(0x1000, 0x0201, 0x0000, 0x0201);          /* track 2 */
    uint32_t a2 = DA.track[1].fad;
    CHECK(C.play_start == a2 && C.play_end == DA.track[1].end - 1, "track 2 range %u-%u", C.play_start, C.play_end);
    /* the first sample of the track, then 20 sectors of samples in order */
    uint64_t n = 0;
    while (ex[0] == 0 && ex[1] == 0 && n < 100000) { tick(); n++; }
    int bad = 0;
    for (uint32_t k = 0; k < 20 * 588; k++) {
        int16_t l, r;
        mkdisc_audio_sample(2, k, &l, &r);
        if (ex[0] != l || ex[1] != r) { if (!bad) snprintf(why, sizeof why, "audio sample %u: %d %d, expected %d %d", k, ex[0], ex[1], l, r); bad++; }
        if (k == 588 * 5) {
            cmd(0x0000, 0, 0, 0);
            CHECK(R[0] >> 8 == CD_PLAY && (R[0] & 0x80) == 0 && R[1] == 0x0102, "audio report %04x %04x", R[0], R[1]);
            k += 3;       /* the command took 3 samples */
        }
        tick();
    }
    if (bad) group_bad++;
    CHECK(C.hirq & CD_PEND, "PEND at the end of the track");
    ticks(10);
    CHECK(ex[0] == 0 && ex[1] == 0, "sound after the end");
    report("audio", "audio track by track number, every sample into EXTS in order at normal speed, the report while playing, PEND");
}

static void test_drive(void)
{
    ready(&DA);
    CHECK(C.is_data, "data flag after the boot");
    cmd(0x1180, 300, 0, 0);
    CHECK(!(R[0] & 0x80), "data flag while seeking");
    CHECK(R[3] == 150, "plans/23: the answer to a seek has the old position: %u", R[3]);
    uint64_t t0 = T;
    while (C.status != CD_PAUSE && T - t0 < 100000) tick();
    CHECK(C.fad == 300 && T - t0 == 16 * 294, "seek: fad %u after %llu", C.fad, (unsigned long long)(T - t0));
    cmd(0x0000, 0, 0, 0);
    CHECK(R[0] == (CD_PAUSE << 8), "plans/20: the data flag comes back only with a data sector: %04x", R[0]);
    cmd(0x1180, 300 + 4000, 0, 0);
    t0 = T;
    while (C.status != CD_PAUSE && T - t0 < 100000) tick();
    CHECK(T - t0 == 18 * 294, "long seek took %llu", (unsigned long long)(T - t0));
    /* plans/23: from then on the target is reported, also going back, and
     * a play that does not move the pickup lets the seek go on */
    play_fad(170, 5, 0);
    cmd(0x0000, 0, 0, 0);
    CHECK(R[0] >> 8 == CD_SEEK && R[3] == 170, "while seeking back: status %02x fad %u, expected 170", R[0] >> 8, R[3]);
    cmd(0x1080, 168, 0x8080, 20);
    cmd(0x0000, 0, 0, 0);
    CHECK(R[0] >> 8 == CD_SEEK && R[3] == 170, "play without a move during a seek: status %02x fad %u", R[0] >> 8, R[3]);
    t0 = T;
    while (C.status == CD_SEEK && T - t0 < 100000) tick();
    CHECK(C.status == CD_PLAY && C.fad == 170, "then: status %02x fad %u", C.status, C.fad);
    cmd(0x11FF, 0xFFFF, 0, 0);
    cmd(0x1100, 0, 0, 0);
    cmd(0x0000, 0, 0, 0);
    CHECK(R[0] == (CD_STANDBY << 8 | 0xFF) && R[1] == 0xFFFF && R[3] == 0xFFFF, "standby report %04x %04x", R[0], R[1]);
    cmd(0x1180, 200, 0, 0);
    ticks(19 * 294);
    cmd(0x1200, 0, 0, 0);
    ticks(294 * 3);
    CHECK(C.status == CD_SCAN && C.fad == 230, "scan forward: fad %u", C.fad);
    cmd(0x1201, 0, 0, 0);
    ticks(294 * 2);
    CHECK(C.fad == 210, "scan back: fad %u", C.fad);
    clear(CD_DCHG);
    cmd(0x0500, 0, 0, 0);
    CHECK((C.hirq & CD_DCHG) && C.status == CD_OPEN, "open tray");
    cmd(0x0000, 0, 0, 0);
    CHECK(R[0] == (CD_OPEN << 8 | 0xFF), "open report %04x", R[0]);
    cmd(0x0400, 0xFFFF, 0, 0);
    t0 = T;
    while (C.status != CD_PAUSE && T - t0 < 100000) tick();
    CHECK(C.fad == 150 && T - t0 == 50 * 294, "close and TOC read: %llu", (unsigned long long)(T - t0));
    cmd(0x0401, 0xFFFF, 0, 0);
    CHECK(C.hirq & CD_ESEL, "soft reset");
    /* standby after the given seconds of pause */
    cmd(0x0400, 1, 0, 0);
    ticks(44100 + 800);
    CHECK(C.status == CD_STANDBY, "no standby after 1 s: %u", C.status);
    report("drive", "seek times, stop (standby report), scan both ways, open tray and close (TOC read), soft reset, standby time");
}

/* the CD interrupt reaches the SCU through the machine */
static void test_irq(void)
{
    static Saturn s;
    saturn_init(&s, 16);
    saturn_insert_disc(&s, &DA);
    cd_hle_ready(&s.st.cd, &DA);
    const SH2Bus *b = &s.d.ext;
    s.d.running = 0;
    s.d.chip[0].cpu.cycles = 1000;
    b->wr16(b->ctx, 0x25890008, 0x0000);
    b->wr16(b->ctx, 0x2589000C, CD_CMOK);
    b->wr32(b->ctx, 0x25FE00A0, 0x0000FFFF & ~0x8000u);   /* IMS: A-bus on */
    CHECK(!(s.st.scu.ist & (1u << SCU_CD)), "CD interrupt before a command");
    b->wr16(b->ctx, 0x25890018, 0); b->wr16(b->ctx, 0x2589001C, 0);
    b->wr16(b->ctx, 0x25890020, 0); b->wr16(b->ctx, 0x25890024, 0);
    /* go from machine event to machine event: the CD response must be
     * one of them, at the sample boundary that makes it */
    uint64_t e = 0, resp = s.st.cd.resp_at;
    int steps = 0;
    while (!(s.st.scu.ist & (1u << SCU_CD)) && steps < 100) {
        e = saturn_next_event(&s, 0);
        saturn_sync(&s, e - 1);
        CHECK(!(s.st.scu.ist & (1u << SCU_CD)), "CD interrupt between machine events");
        saturn_sync(&s, e);
        steps++;
    }
    CHECK(s.st.scu.ist & (1u << SCU_CD), "no CD interrupt");
    CHECK(s.st.cd.now == resp && e == s.st.snd.prev_time, "CD interrupt at sample %llu (response %llu), time %llu, boundary %llu",
          (unsigned long long)s.st.cd.now, (unsigned long long)resp, (unsigned long long)e, (unsigned long long)s.st.snd.prev_time);
    CHECK(s.st.cd.now == s.st.snd.samples, "CD time %llu, sound samples %llu", (unsigned long long)s.st.cd.now,
          (unsigned long long)s.st.snd.samples);
    s.d.chip[0].cpu.cycles = e + 10;
    uint16_t cr1 = b->rd16(b->ctx, 0x25890018);
    CHECK(cr1 == 0x0180, "CR1 through the bus %04x", cr1);
    uint32_t dt = b->rd32(b->ctx, 0x25818000);
    CHECK(dt == 0, "DATATRNS with no transfer %08x", dt);
    /* a CPU access brings the block up to that CPU's time first: a
     * command written now has its response 5 samples of cycles later,
     * with nothing else run in between */
    uint64_t c0 = s.d.chip[0].cpu.cycles;
    b->wr16(b->ctx, 0x25890018, 0); b->wr16(b->ctx, 0x2589001C, 0);
    b->wr16(b->ctx, 0x25890020, 0); b->wr16(b->ctx, 0x25890024, 0);
    uint16_t h0 = b->rd16(b->ctx, 0x25890008);
    s.d.chip[0].cpu.cycles = c0 + 5u * 700u;
    uint16_t h1 = b->rd16(b->ctx, 0x25890008);
    CHECK(!(h0 & CD_CMOK) && (h1 & CD_CMOK), "HIRQ through the bus: %04x then %04x", h0, h1);
    report("irq", "the CD interrupt reaches the SCU at its event time (no earlier), CD time is the sound sample count, bus access");
}

/* step 12: what freely released homebrew (SGL's file system) relies on */
static void test_homebrew(void)
{
    ready(&DA);
    CHECK(!(C.hirq & CD_DCHG), "disc changed still set after the HLE boot (HIRQ %04x)", C.hirq);
    /* commands that answer with data: CR1 = status << 8, low byte 0 */
    static const uint16_t data_cmds[] = { 0x0100, 0x0300, 0x0301, 0x3100, 0x3200, 0x4700, 0x5000, 0x5100 };
    for (unsigned i = 0; i < sizeof data_cmds / sizeof data_cmds[0]; i++) {
        cmd(data_cmds[i], 0, 0, 0);
        CHECK(R[0] == 0x0100, "command %04x: CR1 %04x, expected 0100", data_cmds[i], R[0]);
    }
    cmd(0x0200, 0, 0, 0);
    CHECK((R[0] & 0xFF) == 0 && R[1] == 204, "Get TOC: CR1 %04x CR2 %04x (SGL reads CR1 low:CR2 as the word count)", R[0], R[1]);
    cmd(0x0600, 0, 0, 0);
    cmd(0x7200, 0, 0, 0);
    if ((R[0] >> 8) != 0xFF) CHECK((R[0] & 0xFF) == 0, "Get File System Scope: CR1 %04x", R[0]);
    report("homebrew", "no disc-changed flag after boot, data answers with a status-only CR1 (TOC, info, session, buffers)");

    /* through the bus: the data port's mirrors and 32-bit reads */
    static Saturn s;
    saturn_init(&s, 16);
    saturn_insert_disc(&s, &DA);
    cd_hle_ready(&s.st.cd, &DA);
    const SH2Bus *b = &s.d.ext;
    s.d.running = 0;
    CdState *c = &s.st.cd;
    cd_write(c, &DA, CD_R_CR1, 0x0200); cd_write(c, &DA, CD_R_CR2, 0);
    cd_write(c, &DA, CD_R_CR3, 0); cd_write(c, &DA, CD_R_CR4, 0);
    for (int i = 0; i < 10; i++) cd_sample(c, &DA, ex);
    CHECK(c->xfer == CD_X_TOC, "no TOC transfer to read");
    uint16_t w0 = b->rd16(b->ctx, 0x25898000);                 /* mirror (SGL) */
    uint32_t d1 = b->rd32(b->ctx, 0x25898000);                 /* bit 19: one word, seen twice */
    uint32_t d2 = b->rd32(b->ctx, 0x25818000);                 /* two words */
    uint16_t nsel = b->rd16(b->ctx, 0x25819000);               /* not the CD block */
    uint16_t w5 = b->rd16(b->ctx, 0x25818000);
    uint32_t a2 = DA.track[1].fad;
    CHECK(w0 == 0x4100, "16-bit read of the mirror at 25898000: %04x", w0);
    CHECK(d1 == 0x00960096u, "32-bit read at 25898000: %08x, expected one word twice", d1);
    CHECK(d2 == ((uint32_t)(0x0100 | (a2 >> 16)) << 16 | (uint16_t)a2), "32-bit read at 25818000: %08x", d2);
    CHECK(nsel == 0xFFFF, "25819000 answered as the CD block (%04x)", nsel);
    CHECK(c->xfer_done == 5 && w5 == ((DA.track[2].fad >> 16) | 0x0100), "words taken %u (word 5 %04x)", c->xfer_done, w5);
    report("data-port", "the data port's mirror (25898000), 32-bit reads there take one word, other CS2 addresses do not");
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: cd_unit DIR\n"); return 2; }
    dir = argv[1];
    setvbuf(stdout, NULL, _IONBF, 0);
    sh2_isa_init();
    test_sectors();
    make_discs();
    test_cue();
    test_registers();
    test_status();
    test_toc_subq();
    test_play();
    test_filters();
    test_fs();
    test_mode2();
    test_audio();
    test_drive();
    test_irq();
    test_homebrew();
    disc_close(&DA); disc_close(&DB); disc_close(&DI);
    return 0;
}
