/* Step 5 unit tests from C: disc images (ISO, BIN/CUE, malformed input),
 * ISO 9660, IP.BIN checks and the state the HLE BIOS leaves behind.
 * See plans/05-loader-hle-bios.md.
 *
 *   disc_unit DIR      (DIR: a scratch folder for the image files)
 */
#include "../../runtime/disc/disc.h"
#include "../../runtime/disc/ip.h"
#include "../../runtime/hle/hle_bios.h"
#include "../../runtime/hle/hle_bup.h"
#include "../../runtime/sh2/sh2_isa.h"
#include "../../tools/mkdisc/mkdisc_lib.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char *dir;
static int group_bad;
static char why[512];

#define CHECK(cond, ...) do { if (!(cond)) { if (!group_bad) snprintf(why, sizeof why, __VA_ARGS__); group_bad++; } } while (0)

static void report(const char *name, const char *what)
{
    if (group_bad) printf("FAIL disc-unit/%s: %s (%d problem(s))\n", name, why, group_bad);
    else printf("PASS disc-unit/%s: %s\n", name, what);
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

static void write_file(const char *name, const void *data, size_t n)
{
    FILE *f = fopen(path(name), "wb");
    if (f) { fwrite(data, 1, n, f); fclose(f); }
}

static void write_text(const char *name, const char *text) { write_file(name, text, strlen(text)); }

static uint8_t prog[5000], data2[3000];

/* a disc image in memory: files 0.BIN (prog) and DATA.DAT */
static uint8_t *make_image(uint32_t *n, uint32_t first, uint32_t stackm)
{
    MkIp ip = { 0x1000, stackm, 0, first, "UNIT TEST" };
    MkFile f[2] = { { "DATA.DAT", data2, sizeof data2, 0, 0 }, { "0.BIN", prog, sizeof prog, 0, 0 } };
    uint8_t *img = NULL;
    char err[256];
    if (mkdisc_build(&ip, f, 2, &img, n, err, sizeof err)) { printf("FAIL disc-unit/setup: %s\n", err); exit(1); }
    return img;
}

static int opens(const char *name, Disc *d, char *err)
{
    return disc_open(d, path(name), err, 256) == 0;
}

static int fails_with(const char *name, const char *needle)
{
    Disc d;
    char err[256] = "";
    if (disc_open(&d, path(name), err, sizeof err) == 0) { disc_close(&d); return 0; }
    return strstr(err, needle) != NULL;
}

static void test_formats(void)
{
    uint32_t n;
    uint8_t *img = make_image(&n, 0x06004000u, 0);
    mkdisc_write_iso(path("a.iso"), img, n);
    mkdisc_write_cue(path("a.cue"), path("a.bin"), img, n);
    Disc di, dc, db;
    char err[256];
    CHECK(opens("a.iso", &di, err), "iso: %s", err);
    CHECK(opens("a.cue", &dc, err), "cue: %s", err);
    CHECK(opens("a.bin", &db, err), "bin alone: %s", err);
    if (group_bad) { report("formats", ""); return; }
    CHECK(di.sectors == n && dc.sectors == n && db.sectors == n, "sector counts %u %u %u, expected %u", di.sectors, dc.sectors, db.sectors, n);
    CHECK(di.sector_size == 2048 && dc.sector_size == 2352 && db.sector_size == 2352, "sector sizes");
    for (uint32_t k = 0; k < n; k++) {
        uint8_t a[2048], b[2048], c[2048];
        int ra = disc_read(&di, k, a, err, sizeof err), rb = disc_read(&dc, k, b, err, sizeof err), rc = disc_read(&db, k, c, err, sizeof err);
        CHECK(!ra && !rb && !rc, "sector %u: %s", k, err);
        CHECK(!memcmp(a, img + k * 2048, 2048), "iso sector %u differs from the image", k);
        CHECK(!memcmp(b, img + k * 2048, 2048), "cue sector %u differs from the image", k);
        CHECK(!memcmp(c, img + k * 2048, 2048), "bin sector %u differs from the image", k);
    }
    uint8_t x[2048];
    CHECK(disc_read(&di, n, x, err, sizeof err) != 0, "reading past the end of track 1 is not refused");
    disc_close(&di); disc_close(&dc); disc_close(&db);
    free(img);
    report("formats", "ISO, BIN/CUE and BIN alone read the same bytes sector by sector");
}

static void test_bad_images(void)
{
    uint32_t n;
    uint8_t *img = make_image(&n, 0x06004000u, 0);
    mkdisc_write_cue(path("b.cue"), path("b.bin"), img, n);
    FILE *f = fopen(path("b.bin"), "rb");
    size_t rawsize = (size_t)n * 2352;
    uint8_t *raw = malloc(rawsize);
    if (!f || fread(raw, 1, rawsize, f) != rawsize) { printf("FAIL disc-unit/bad-images: cannot read b.bin\n"); exit(1); }
    fclose(f);
    char err[256];
    Disc d;

    write_file("short.iso", img, 1000);
    CHECK(fails_with("short.iso", "multiple"), "a 1000-byte image is not refused");
    write_file("tiny.iso", img, 2048 * 4);
    CHECK(fails_with("tiny.iso", "too small"), "a 4-sector image is not refused");

    uint8_t *r2 = malloc(rawsize);
    memcpy(r2, raw, rawsize); r2[5 * 2352 + 3] = 0;           /* broken sync in sector 5 */
    write_file("sync.bin", r2, rawsize);
    if (opens("sync.bin", &d, err)) {
        uint8_t x[2048];
        CHECK(disc_read(&d, 5, x, err, sizeof err) != 0 && strstr(err, "sync"), "bad sync in sector 5 not noticed");
        CHECK(disc_read(&d, 4, x, err, sizeof err) == 0, "sector 4 next to a bad one does not read");
        disc_close(&d);
    } else CHECK(0, "sync.bin does not open: %s", err);
    memcpy(r2, raw, rawsize); r2[6 * 2352 + 15] = 2;          /* mode 2 sector */
    write_file("mode.bin", r2, rawsize);
    if (opens("mode.bin", &d, err)) {
        uint8_t x[2048];
        CHECK(disc_read(&d, 6, x, err, sizeof err) != 0 && strstr(err, "mode"), "a mode 2 sector is not refused");
        disc_close(&d);
    } else CHECK(0, "mode.bin does not open: %s", err);
    write_file("odd.bin", raw, rawsize - 100);
    CHECK(fails_with("odd.bin", "2352"), "a raw image of the wrong size is not refused");

    /* cue sheets */
    write_text("t1.cue", "FILE \"b.bin\" BINARY\n  TRACK 01 CDG\n    INDEX 01 00:00:00\n");
    CHECK(fails_with("t1.cue", "CDG"), "an unknown track type is not refused");
    write_text("t2.cue", "FILE \"b.bin\" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n");
    CHECK(fails_with("t2.cue", "audio"), "an audio track 1 is not refused");
    write_text("t3.cue", "FILE \"missing.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n");
    CHECK(fails_with("t3.cue", "missing.bin"), "a missing .bin is not refused");
    write_text("t4.cue", "FILE \"b.bin\" BINARY\n  TRACK 01 MODE1/2352\n");
    CHECK(fails_with("t4.cue", "INDEX"), "a track without INDEX 01 is not refused");
    write_text("t5.cue", "FILE \"b.bin\" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n");
    if (opens("t5.cue", &d, err)) {   /* raw sectors read as 2048: no PVD where expected */
        DiscFile fl;
        CHECK(disc_first_read(&d, &fl, err, sizeof err) != 0, "a MODE1/2048 track over raw sectors is not caught");
        disc_close(&d);
    }
    /* track 2 (audio) in the same file ends track 1 */
    write_text("t6.cue", "REM two tracks\nFILE \"b.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n"
                         "  TRACK 02 AUDIO\n    INDEX 00 00:00:20\n    INDEX 01 00:00:22\n");
    if (opens("t6.cue", &d, err)) {
        CHECK(d.ntracks == 2 && d.sectors == 20 && d.track[1].type == TRACK_AUDIO && d.track[1].start == 22,
              "two tracks: %d tracks, %u sectors in track 1 (expected 2 and 20)", d.ntracks, d.sectors);
        disc_close(&d);
    } else CHECK(0, "t6.cue does not open: %s", err);
    write_text("t7.cue", "FILE \"b.bin\" BINARY\n  TRACK 02 MODE1/2352\n    INDEX 01 00:00:00\n");
    CHECK(fails_with("t7.cue", "order"), "a sheet starting at track 2 is not refused");
    /* plans/23: the file named with another computer's folders lies beside the sheet */
    static const char *const far[] = { "C:\\SATURN\\b.bin", "/no such folder/b.bin", "rip/b.bin", "C:\\a/x\\b.bin" };
    for (int i = 0; i < 4; i++) {
        char text[256];
        snprintf(text, sizeof text, "FILE \"%s\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n", far[i]);
        write_text("t8.cue", text);
        if (opens("t8.cue", &d, err)) { CHECK(d.sectors == n, "%s: %u sectors", far[i], d.sectors); disc_close(&d); }
        else CHECK(0, "%s not found beside the sheet: %s", far[i], err);
    }
    write_text("t9.cue", "FILE \"C:\\SATURN\\missing.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n");
    CHECK(fails_with("t9.cue", "missing.bin"), "a missing .bin with folders is not refused");

    /* ISO 9660 */
    uint8_t *im = malloc((size_t)n * 2048);
    memcpy(im, img, (size_t)n * 2048); memset(im + 16 * 2048, 0, 2048);
    mkdisc_write_iso(path("nopvd.iso"), im, n);
    if (opens("nopvd.iso", &d, err)) {
        DiscFile fl;
        CHECK(disc_first_read(&d, &fl, err, sizeof err) != 0 && strstr(err, "volume descriptor"), "a missing volume descriptor is not refused");
        disc_close(&d);
    }
    memcpy(im, img, (size_t)n * 2048);
    im[20 * 2048 + 0] = 0;   /* "." record length 0: no records at all */
    mkdisc_write_iso(path("empty.iso"), im, n);
    if (opens("empty.iso", &d, err)) {
        DiscFile fl;
        CHECK(disc_first_read(&d, &fl, err, sizeof err) != 0, "a root directory without records is not refused");
        disc_close(&d);
    }
    {
        /* a record at offset 2040 with length 34 runs past the sector */
        memcpy(im, img, (size_t)n * 2048);
        uint8_t *root = im + 20 * 2048;
        uint32_t off = 0;
        while (root[off]) off += root[off];
        /* pad with a record that fills up to 2040, then a 34-byte one */
        memset(root + off, 0, 2048 - off);
        uint32_t pad = 2040 - off;
        while (pad > 0) {   /* filler records of up to 254 bytes, name "Z" */
            uint32_t len = pad > 254 ? 254 : pad;
            if (pad - len != 0 && pad - len < 34) len = pad - 34;
            root[off] = (uint8_t)len; root[off + 32] = 1; root[off + 33] = 'Z';
            off += len; pad -= len;
        }
        root[2040] = 34; root[2040 + 32] = 1; root[2040 + 33] = 'Y';
        mkdisc_write_iso(path("overrun.iso"), im, n);
        if (opens("overrun.iso", &d, err)) {
            DiscFile fl[40];
            int cnt;
            CHECK(disc_root(&d, fl, 40, &cnt, err, sizeof err) != 0 && strstr(err, "past its sector"),
                  "a directory record running past its sector is not refused (%s)", err);
            disc_close(&d);
        }
    }
    memcpy(im, img, (size_t)n * 2048);
    {   /* the second record is not ".." */
        uint8_t *root = im + 20 * 2048;
        root[root[0] + 33] = 'X';
    }
    mkdisc_write_iso(path("nodots.iso"), im, n);
    if (opens("nodots.iso", &d, err)) {
        DiscFile fl;
        CHECK(disc_first_read(&d, &fl, err, sizeof err) != 0 && strstr(err, "\"..\""), "a root directory without \"..\" is not refused");
        disc_close(&d);
    }
    memcpy(im, img, (size_t)n * 2048);
    {   /* the first file record is a directory */
        uint8_t *root = im + 20 * 2048;
        uint32_t off = root[0] + root[root[0]];
        root[off + 25] = 2;
    }
    mkdisc_write_iso(path("firstdir.iso"), im, n);
    if (opens("firstdir.iso", &d, err)) {
        DiscFile fl;
        CHECK(disc_first_read(&d, &fl, err, sizeof err) != 0 && strstr(err, "directory"), "a directory as the first-read file is not refused");
        disc_close(&d);
    }
    if (opens("a.iso", &d, err)) {
        DiscFile fl = { "BIG.BIN", n - 1, 3 * 2048, 0 };
        uint8_t buf[4 * 2048];
        CHECK(disc_read_file(&d, &fl, buf, sizeof buf, err, sizeof err) != 0 && strstr(err, "past the end"), "a file past the end of the disc is not refused");
        DiscFile f2 = { "BIG.BIN", 21, 5000, 0 };
        CHECK(disc_read_file(&d, &f2, buf, 4000, err, sizeof err) != 0, "a file bigger than its buffer is not refused");
        disc_close(&d);
    }
    free(im); free(r2); free(raw); free(img);
    report("bad-images", "short and odd-sized images, bad sync, mode 2, 7 bad cue sheets, track 2 ending track 1, "
                         "bad volume descriptor and directories, files past the end are each refused");
}

static void test_ip(void)
{
    uint8_t s[256];
    IpInfo ip;
    char err[256];
    MkIp base = { 0x1000, 0, 0, 0x06004000u, "TITLE" };
#define IP_OK(mk, ...) do { MkIp m_ = base; mk; mkdisc_ip(&m_, s); CHECK(ip_parse(s, &ip, err, sizeof err) == 0, __VA_ARGS__); } while (0)
#define IP_BAD(mk, ...) do { MkIp m_ = base; mk; mkdisc_ip(&m_, s); CHECK(ip_parse(s, &ip, err, sizeof err) != 0, __VA_ARGS__); } while (0)
    IP_OK((void)0, "a good header is refused: %s", err);
    CHECK(!strcmp(ip.title, "TITLE") && !strcmp(ip.product, "T-00000") && !strcmp(ip.areas, "JTUE"), "text fields read wrong");
    CHECK(ip_stack_m(&ip) == 0x06002000u && ip_stack_s(&ip) == 0x06001000u, "default stacks wrong");
    /* the smallest IP size holds the header, the security code and one
     * area code per area letter: 0xE00 + 4 * 0x20 for JTUE */
    IP_BAD(m_.ip_size = 0xE7C, "IP size 0xE7C accepted (4 areas need 0xE80)");
    IP_OK(m_.ip_size = 0xE80, "IP size 0xE80 refused (4 areas): %s", err);
    IP_OK(m_.ip_size = 0x1000, "IP size 0x1000 refused");
    {   /* 8 areas, as on the Pong homebrew disc (IP size 0xF0C) */
        MkIp m8 = base; m8.ip_size = 0xF0C; mkdisc_ip(&m8, s); memcpy(s + 0x40, "JTUBKAEL", 8);
        CHECK(ip_parse(s, &ip, err, sizeof err) == 0, "IP size 0xF0C with 8 areas refused: %s", err);
        m8.ip_size = 0xEFC; mkdisc_ip(&m8, s); memcpy(s + 0x40, "JTUBKAEL", 8);
        CHECK(ip_parse(s, &ip, err, sizeof err) != 0, "IP size 0xEFC with 8 areas accepted (they need 0xF00)");
    }
    IP_OK(m_.ip_size = 0x8000; m_.first_addr = 0x0600A000u, "IP size 0x8000 refused");
    IP_BAD(m_.ip_size = 0x8004, "IP size 0x8004 accepted");
    IP_BAD(m_.ip_size = 0x1002, "IP size 0x1002 accepted");
    IP_BAD(m_.first_addr = 0, "first-read address 0 accepted");
    IP_BAD(m_.first_addr = 0x06004002u, "an unaligned first-read address accepted");
    IP_OK(m_.first_addr = 0x06002000u, "a first-read address inside IP.BIN refused");   /* plans/23: Virtua Fighter */
    IP_BAD(m_.first_addr = 0x06001FFCu, "a first-read address below IP.BIN accepted");
    IP_OK(m_.first_addr = 0x06003000u, "a first-read address right after IP.BIN refused");
    IP_OK(m_.first_addr = 0x060FFFFCu, "the last first-read address refused");
    IP_BAD(m_.first_addr = 0x06100000u, "a first-read address past high work RAM accepted");
    IP_OK(m_.first_addr = 0x26004000u, "a cache-through first-read address refused");
    IP_BAD(m_.first_addr = 0x00204000u, "a low work RAM first-read address accepted");
    IP_OK(m_.stack_m = 0x06003F00u; m_.stack_s = 0x06003000u, "good stacks refused");
    CHECK(ip_stack_m(&ip) == 0x06003F00u && ip_stack_s(&ip) == 0x06003000u, "header stacks not used");
    IP_BAD(m_.stack_m = 0x06003F02u, "an unaligned master stack accepted");
    IP_BAD(m_.stack_s = 0x00203000u, "a slave stack outside high work RAM accepted");
    mkdisc_ip(&base, s); memcpy(s, "SEGA SEGASATURM ", 16);
    CHECK(ip_parse(s, &ip, err, sizeof err) != 0 && strstr(err, "hardware"), "a wrong hardware ID accepted");
    mkdisc_ip(&base, s); s[0x65] = 0x07;
    CHECK(ip_parse(s, &ip, err, sizeof err) != 0, "an unprintable title accepted");
    mkdisc_ip(&base, s); s[0xF7] = 2;
    CHECK(ip_parse(s, &ip, err, sizeof err) != 0, "an unaligned first-read size accepted");
    report("ip", "IP.BIN fields read; IP size, stacks and first-read address checked at both edges of each range");
}

static void test_first_read(void)
{
    static uint8_t a[100], b[2049], c[1];
    MkIp ip = { 0x1000, 0, 0, 0x06004000u, NULL };
    MkFile f[3] = { { "ZZ.BIN", a, sizeof a, 0, 0 }, { "MAIN.BIN", b, sizeof b, 0, 0 }, { "Q", c, 0, 0, 0 } };
    for (size_t i = 0; i < sizeof b; i++) b[i] = (uint8_t)(i * 3);
    uint8_t *img;
    uint32_t n;
    char err[256];
    CHECK(mkdisc_build(&ip, f, 3, &img, &n, err, sizeof err) == 0, "build: %s", err);
    if (group_bad) { report("first-read", ""); return; }
    mkdisc_write_iso(path("f.iso"), img, n);
    Disc d;
    DiscFile fl[8], first;
    int cnt;
    if (opens("f.iso", &d, err)) {
        CHECK(disc_root(&d, fl, 8, &cnt, err, sizeof err) == 0 && cnt == 3, "root: %d records, %s", cnt, err);
        CHECK(!strcmp(fl[0].name, "MAIN.BIN") && !strcmp(fl[1].name, "Q") && !strcmp(fl[2].name, "ZZ.BIN"),
              "records not in name order: %s %s %s", fl[0].name, fl[1].name, fl[2].name);
        CHECK(disc_first_read(&d, &first, err, sizeof err) == 0 && !strcmp(first.name, "MAIN.BIN") && first.size == sizeof b,
              "first-read file is %s", first.name);
        uint8_t buf[4096];
        CHECK(disc_read_file(&d, &first, buf, sizeof buf, err, sizeof err) == 0 && !memcmp(buf, b, sizeof b), "first-read bytes wrong");
        disc_close(&d);
    } else CHECK(0, "f.iso: %s", err);
    MkFile g[2] = { { "lower.bin", a, 1, 0, 0 }, { "A", a, 1, 0, 0 } };
    CHECK(mkdisc_build(&ip, g, 2, &img, &n, err, sizeof err) != 0, "mkdisc accepts a lower-case name");
    MkFile h[2] = { { "A", a, 1, 0, 0 }, { "A", a, 1, 0, 0 } };
    CHECK(mkdisc_build(&ip, h, 2, &img, &n, err, sizeof err) != 0, "mkdisc accepts a name twice");
    report("first-read", "the first-read file is the first record after \".\" and \"..\" (name order), read back exactly");
}

static uint32_t rd32(const Saturn *s, uint32_t a)
{
    return ((uint32_t)saturn_peek8(s, a) << 24) | ((uint32_t)saturn_peek8(s, a + 1) << 16) |
           ((uint32_t)saturn_peek8(s, a + 2) << 8) | saturn_peek8(s, a + 3);
}

/* once moved, a second call leaves everything alone */
static void w_gone(Saturn *s)
{
    s->st.hwram[HLE_UINT_TABLE & 0xFFFFFu] = 0x55;
    hle_upgrade_state(s);
    CHECK(s->st.hwram[HLE_UINT_TABLE & 0xFFFFFu] == 0x55, "a new state's tables were moved");
}

static void test_boot(void)
{
    static Saturn s;
    uint32_t n;
    for (size_t i = 0; i < sizeof prog; i++) prog[i] = (uint8_t)(i ^ (i >> 8));
    uint8_t *img = make_image(&n, 0x06010000u, 0x06003F00u);
    mkdisc_write_iso(path("boot.iso"), img, n);
    Disc d;
    char err[256];
    IpInfo ip;
    DiscFile first;
    saturn_init(&s, 1);
    if (!opens("boot.iso", &d, err) || hle_boot(&s, &d, &ip, &first, err, sizeof err)) {
        CHECK(0, "boot: %s", err); report("boot", ""); free(img); return;
    }
    disc_close(&d);
    SH2 *m = &s.d.chip[0].cpu;
    CHECK(m->pc == 0x06010000u && m->r[15] == 0x06003F00u && m->vbr == 0x06000000u && m->sr == 0 && s.d.chip[0].st.ccr == 1,
          "master pc=0x%08x r15=0x%08x vbr=0x%08x sr=0x%x ccr=0x%x", m->pc, m->r[15], m->vbr, m->sr, s.d.chip[0].st.ccr);
    CHECK(!s.d.slave_on, "the slave is on after boot");
    /* step 10: the CD block as the BIOS leaves it, the disc in the drive */
    CHECK(s.disc == &d && s.st.cd.status == CD_PAUSE && s.st.cd.fad == 150 && s.st.cd.cr[0] == 0x2180 &&
          s.st.cd.cr[3] == 0x0096, "CD block after boot: status %u fad %u CR1 %04x", s.st.cd.status, s.st.cd.fad, s.st.cd.cr[0]);
    CHECK(!strcmp(first.name, "0.BIN"), "first-read file %s", first.name);
    for (uint32_t i = 0; i < sizeof prog; i++) CHECK(saturn_peek8(&s, 0x06010000u + i) == prog[i], "first-read byte %u wrong", i);
    for (uint32_t i = 0; i < 0x1000; i++) CHECK(saturn_peek8(&s, 0x06002000u + i) == img[i], "IP.BIN byte 0x%x wrong", i);
    CHECK(rd32(&s, 0x06002000u) == 0x53454741u, "IP.BIN not at 0x06002000");
    CHECK(rd32(&s, 0) == HLE_TRAP(HT_SLAVE_RESET) && rd32(&s, 4) == 0x06001000u, "BIOS reset vector wrong");
    CHECK(rd32(&s, HLE_VEC_MASTER + 4 * 4) == HLE_TRAP(HT_HALT), "master illegal-instruction vector");
    CHECK(rd32(&s, HLE_VEC_MASTER + 4 * 9) == HLE_TRAP(HT_HALT), "master address-error vector");
    CHECK(rd32(&s, HLE_VEC_MASTER + 4 * 0x40) == HLE_TRAP(HT_SCU), "master vector 0x40");
    CHECK(rd32(&s, HLE_VEC_MASTER + 4 * 0x5F) == HLE_TRAP(HT_SCU + 0x1F), "master vector 0x5F");
    CHECK(rd32(&s, HLE_VEC_MASTER + 4 * 0x4E) == HLE_TRAP(HT_RTE), "master vector 0x4E (free)");
    CHECK(rd32(&s, HLE_VEC_MASTER + 4 * 0x94) == HLE_TRAP(HT_SLAVE_IDLE), "master vector 0x94 (slave entry)");
    CHECK(rd32(&s, HLE_VEC_SLAVE + 4 * 0x40) == HLE_TRAP(HT_RTE), "slave vector 0x40");
    CHECK(rd32(&s, HLE_VEC_SLAVE + 4 * 6) == HLE_TRAP(HT_HALT), "slave slot-illegal vector");
    CHECK(rd32(&s, HLE_VEC_MASTER + 4 * 0x20) == HLE_TRAP(HT_RTE), "master TRAPA vector 0x20");
    CHECK(rd32(&s, HLE_P_SETUINT) == HLE_TRAP(HT_SETUINT) && rd32(&s, HLE_P_GETUINT) == HLE_TRAP(HT_GETUINT) &&
          rd32(&s, HLE_P_SETSINT) == HLE_TRAP(HT_SETSINT) && rd32(&s, HLE_P_GETSINT) == HLE_TRAP(HT_GETSINT) &&
          rd32(&s, HLE_P_CHGSCUIM) == HLE_TRAP(HT_CHGSCUIM) && rd32(&s, HLE_P_SETSCUIM) == HLE_TRAP(HT_SETSCUIM) &&
          rd32(&s, HLE_P_TASSEM) == HLE_TRAP(HT_TASSEM) && rd32(&s, HLE_P_CLRSEM) == HLE_TRAP(HT_CLRSEM),
          "service pointers wrong");
    /* SGL calls SYS_CHGUIPR through 0x06000280 (Yabause bios.c; step 12:
     * Disasteroids halted on it). A literal, not HLE_P_CHGUIPR. */
    CHECK(rd32(&s, 0x06000280u) == HLE_TRAP(HT_CHGUIPR), "SYS_CHGUIPR pointer at 0x06000280: 0x%08x", rd32(&s, 0x06000280u));
    CHECK(rd32(&s, 0x0600026Cu) == HLE_TRAP(HT_UNSUPPORTED), "unsupported calls not logged");
    /* step 14: the backup library is provided (hle_bup.c) */
    CHECK(rd32(&s, 0x06000358u) == HLE_TRAP(HT_BUP + BUP_INIT) &&
          rd32(&s, rd32(&s, HLE_P_BUPVECT) + 8) == HLE_TRAP(HT_BUP + BUP_FORMAT) &&
          rd32(&s, rd32(&s, HLE_P_BUPVECT) + 40) == HLE_TRAP(HT_BUP + BUP_SETDATE),
          "backup library entries: init 0x%08x format 0x%08x", rd32(&s, 0x06000358u), rd32(&s, rd32(&s, HLE_P_BUPVECT) + 8));
    CHECK(rd32(&s, HLE_V_SCUMASK) == 0xBFFFu && s.st.scu.ims == 0xBFFFu, "SCU mask 0x%x / IMS 0x%x", rd32(&s, HLE_V_SCUMASK), s.st.scu.ims);
    CHECK(rd32(&s, HLE_IPR_TABLE) == 0x00F0FFFFu && rd32(&s, HLE_IPR_TABLE + 4) == 0x00E0FFFEu &&
          rd32(&s, HLE_IPR_TABLE + 8) == 0x00D0FFFCu, "priority table VBI/VBO/HBI 0x%08x 0x%08x 0x%08x",
          rd32(&s, HLE_IPR_TABLE), rd32(&s, HLE_IPR_TABLE + 4), rd32(&s, HLE_IPR_TABLE + 8));
    CHECK(rd32(&s, HLE_IPR_TABLE + 4 * 7) == 0x0080FF80u, "priority table SMPC 0x%08x", rd32(&s, HLE_IPR_TABLE + 4 * 7));
    CHECK(rd32(&s, HLE_IPR_TABLE + 4 * 0x1F) == 0x0070FE00u, "priority table external 15 0x%08x", rd32(&s, HLE_IPR_TABLE + 4 * 0x1F));
    CHECK(s.d.chip[0].st.icr & 1, "master ICR not in external vector mode");
    CHECK(s.d.chip[0].st.vcrc == 0x6465 && s.d.chip[0].st.vcrwdt == 0x6869 && s.d.chip[0].st.dma[1].vcr == 0x6C,
          "master on-chip vector numbers");
    CHECK(s.d.ext.trap != NULL, "trap points not installed");
    /* plans/23: what games read without asking: the interrupt functions at
     * 0x06000900 + 4 * vector, all set to a routine that only returns; the
     * disc's header at 0x06000C00; the room for IP.BIN's own routine; the
     * ROM's picture routines; NBG0 and NBG1 at their own size */
    for (uint32_t v = 0x40; v < 0x60; v++)
        CHECK(rd32(&s, 0x06000900u + 4 * v) == 0x0600088Cu, "interrupt function 0x%x: 0x%08x", v, rd32(&s, 0x06000900u + 4 * v));
    CHECK(rd32(&s, 0x0600088Cu) == 0x000B0009u, "the empty interrupt function is 0x%08x", rd32(&s, 0x0600088Cu));
    for (uint32_t i = 0; i < 0x100; i++) CHECK(saturn_peek8(&s, 0x06000C00u + i) == img[i], "header copy byte 0x%x", i);
    CHECK(rd32(&s, 0x06000260u) == HLE_IPROOM, "room for IP.BIN's routine: 0x%08x", rd32(&s, 0x06000260u));
    CHECK(rd32(&s, 0x5E4) == HLE_TRAP(HT_RETURN) && rd32(&s, 0x5E8) == HLE_TRAP(HT_RETURN) && rd32(&s, 0x5EC) == HLE_TRAP(HT_RETURN),
          "the ROM's picture routines");
    static const uint8_t step[4] = { 0x78, 0x7C, 0x88, 0x8C };
    for (int i = 0; i < 4; i++)
        CHECK(s.st.vdp2_regs[step[i]] == 0 && s.st.vdp2_regs[step[i] + 1] == 1 && s.st.vdp2_regs[step[i] + 2] == 0,
              "VDP2 register 0x%02x is not 1.0", step[i]);
    /* a disc with start-up code after the area codes starts there, and
     * finds the first-read address in PR */
    static Saturn s2;
    memcpy(img + 0xE00, "\xA0\x0E\x00\x09", 4);
    mkdisc_write_iso(path("boot2.iso"), img, n);
    saturn_init(&s2, 1);
    if (opens("boot2.iso", &d, err) && !hle_boot(&s2, &d, &ip, &first, err, sizeof err)) {
        CHECK(s2.d.chip[0].cpu.pc == 0x06002E00u && s2.d.chip[0].cpu.pr == 0x06010000u, "start-up code: pc 0x%08x pr 0x%08x",
              s2.d.chip[0].cpu.pc, s2.d.chip[0].cpu.pr);
        disc_close(&d);
    } else CHECK(0, "boot2: %s", err);
    /* a state with the tables in their places before plans/23: moved */
    static const struct { uint32_t at, v; } old[] = { { 0x06000354u, 0x06000A40u }, { 0x06000A00u, 7 }, { 0x06000A04u, 8 },
                                                      { 0x06000A08u, 0x06001000u }, { 0x06000904u, 0x06012344u }, { 0x06000900u, 0 } };
    for (size_t i = 0; i < sizeof old / sizeof old[0]; i++)
        for (uint32_t k = 0; k < 4; k++) s2.st.hwram[(old[i].at & 0xFFFFFu) + k] = (uint8_t)(old[i].v >> (24 - 8 * k));
    /* and it asked for the faster clock, which was only noted then */
    s2.st.hwram[(HLE_V_SYSCK & 0xFFFFFu) + 3] = 1;
    s2.st.hwram[(HLE_V_CLOCK & 0xFFFFFu) + 3] = 0;
    hle_upgrade_state(&s2);
    CHECK(s2.st.smpc.dotsel == 1 && rd32(&s2, HLE_V_CLOCK) == 1, "an old state's clock: %u", s2.st.smpc.dotsel);
    CHECK(rd32(&s2, HLE_V_UNSUP) == 7 && rd32(&s2, HLE_V_UNSUP_PR) == 8 && rd32(&s2, HLE_V_STACK_S) == 0x06001000u &&
          rd32(&s2, HLE_UINT_TABLE + 4) == 0x06012344u && rd32(&s2, HLE_UINT_TABLE) == HLE_UINT_DUMMY &&
          rd32(&s2, 0x06000354u) == HLE_BUP_TABLE, "an old state's tables: %08x %08x %08x", rd32(&s2, HLE_V_UNSUP),
          rd32(&s2, HLE_UINT_TABLE + 4), rd32(&s2, HLE_UINT_TABLE));
    w_gone(&s2);
    free(img);
    report("boot", "after boot: registers, IP.BIN and first-read file in RAM, both vector tables, service pointers, "
                   "mask, priority table and on-chip vectors, the header copy, start-up code; an old state's tables move");
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: disc_unit DIR\n"); return 2; }
    dir = argv[1];
    mkdir(dir, 0755);
    sh2_isa_init();
    for (size_t i = 0; i < sizeof prog; i++) prog[i] = (uint8_t)i;
    for (size_t i = 0; i < sizeof data2; i++) data2[i] = (uint8_t)(i * 5);
    test_formats();
    test_bad_images();
    test_ip();
    test_first_read();
    test_boot();
    return 0;
}
