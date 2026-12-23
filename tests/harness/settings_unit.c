/* Checks the front end's settings and backup RAM files
 * (runtime/frontend/settings.c). See plans/11-macos-app.md.
 *
 *   settings_unit DIR      (DIR: an empty scratch folder)
 */
#include "../../runtime/frontend/settings.h"
#include "../../runtime/frontend/video.h"
#include <stdio.h>
#include <string.h>

static int fails;
static void group(const char *name, int bad, const char *first)
{
    if (bad) { printf("FAIL settings/%s: %s\n", name, first); fails++; }
    else printf("PASS settings/%s\n", name);
}

#define CHECK(c, what) do { if (!(c) && !bad++) snprintf(first, sizeof first, "%s", what); } while (0)

static int write_text(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fputs(text, f);
    return fclose(f);
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: settings_unit DIR\n"); return 2; }
    char path[1024], first[256];
    int bad;

    /* defaults, and a missing file is not an error */
    {
        bad = 0; first[0] = 0;
        FeSettings s;
        memset(&s, 0x55, sizeof s);
        snprintf(path, sizeof path, "%s/none.txt", argv[1]);
        CHECK(fe_settings_load(&s, path) == 0, "a missing file is an error");
        CHECK(s.scale == 3, "default scale is not 3");
        CHECK(s.fullscreen == 0, "default is not windowed");
        CHECK(s.volume == 100, "default volume is not 100");
        CHECK(s.mute == 0, "default is muted");
        CHECK(s.rewind == 1, "rewind is not on by default");
        CHECK(s.slot == 1, "default slot is not 1");
        CHECK(s.fps == 0, "the FPS box is on by default");
        CHECK(s.scaling == VID_SHARP && s.shape == VID_SQUARE && s.filter == VID_NO_FILTER && s.polygons == 1, "the picture is not as before by default");
        group("defaults", bad, first);
    }
    /* saved and read back */
    {
        bad = 0; first[0] = 0;
        FeSettings s = { 5, 1, 40, 1, 0, 3, 1, VID_STRETCH, VID_43, VID_CRT, 3 }, r;
        snprintf(path, sizeof path, "%s/s.txt", argv[1]);
        CHECK(fe_settings_save(&s, path) == 0, "cannot save");
        CHECK(fe_settings_load(&r, path) == 0, "cannot read back");
        CHECK(r.scale == 5 && r.fullscreen == 1 && r.volume == 40 && r.mute == 1 &&
              r.rewind == 0 && r.slot == 3 && r.fps == 1 &&
              r.scaling == VID_STRETCH && r.shape == VID_43 && r.filter == VID_CRT && r.polygons == 3, "values read back differ");
        char tmp[1100];
        snprintf(tmp, sizeof tmp, "%s.tmp", path);
        FILE *f = fopen(tmp, "r");
        CHECK(!f, "the temporary file was left behind");
        if (f) fclose(f);
        group("save-load", bad, first);
    }
    /* lines: bad values and unknown keys keep the defaults, edges kept */
    {
        bad = 0; first[0] = 0;
        FeSettings s;
        fe_settings_default(&s);
        CHECK(fe_settings_line(&s, "scale=8") && s.scale == 8, "scale=8 not taken");
        CHECK(fe_settings_line(&s, "scale=1") && s.scale == 1, "scale=1 not taken");
        CHECK(!fe_settings_line(&s, "scale=0") && s.scale == 1, "scale=0 taken");
        CHECK(!fe_settings_line(&s, "scale=9") && s.scale == 1, "scale=9 taken");
        CHECK(!fe_settings_line(&s, "scale=2x") && s.scale == 1, "scale=2x taken");
        CHECK(!fe_settings_line(&s, "scale=") && s.scale == 1, "empty scale taken");
        CHECK(fe_settings_line(&s, "volume=0") && s.volume == 0, "volume=0 not taken");
        CHECK(fe_settings_line(&s, "volume=100\n") && s.volume == 100, "volume=100 with a newline not taken");
        CHECK(!fe_settings_line(&s, "volume=101") && s.volume == 100, "volume=101 taken");
        CHECK(!fe_settings_line(&s, "volume=-1") && s.volume == 100, "volume=-1 taken");
        CHECK(!fe_settings_line(&s, "fullscreen=2") && s.fullscreen == 0, "fullscreen=2 taken");
        CHECK(fe_settings_line(&s, "fullscreen=1") && s.fullscreen == 1, "fullscreen=1 not taken");
        CHECK(fe_settings_line(&s, "mute=1") && s.mute == 1, "mute=1 not taken");
        CHECK(fe_settings_line(&s, "rewind=0") && s.rewind == 0, "rewind=0 not taken");
        CHECK(!fe_settings_line(&s, "rewind=2") && s.rewind == 0, "rewind=2 taken");
        CHECK(fe_settings_line(&s, "slot=4") && s.slot == 4, "slot=4 not taken");
        CHECK(!fe_settings_line(&s, "slot=5") && s.slot == 4, "slot=5 taken");
        CHECK(!fe_settings_line(&s, "slot=0") && s.slot == 4, "slot=0 taken");
        CHECK(fe_settings_line(&s, "fps=1") && s.fps == 1, "fps=1 not taken");
        CHECK(!fe_settings_line(&s, "fps=2") && s.fps == 1, "fps=2 taken");
        CHECK(fe_settings_line(&s, "fps=0") && s.fps == 0, "fps=0 not taken");
        CHECK(fe_settings_line(&s, "scaling=1") && s.scaling == 1 && !fe_settings_line(&s, "scaling=3") && s.scaling == 1, "scaling=");
        CHECK(fe_settings_line(&s, "shape=1") && s.shape == 1 && !fe_settings_line(&s, "shape=2") && s.shape == 1, "shape=");
        CHECK(fe_settings_line(&s, "filter=2") && s.filter == 2 && !fe_settings_line(&s, "filter=3") && s.filter == 2, "filter=");
        CHECK(fe_settings_line(&s, "polygons=4") && s.polygons == 4 && !fe_settings_line(&s, "polygons=0") && !fe_settings_line(&s, "polygons=10") &&
              s.polygons == 4, "polygons=");
        CHECK(!fe_settings_line(&s, "mutex=0") && s.mute == 1, "mutex= read as mute");
        CHECK(!fe_settings_line(&s, "scales=4") && s.scale == 1, "scales= read as scale");
        CHECK(!fe_settings_line(&s, "nonsense"), "a line without = taken");
        snprintf(path, sizeof path, "%s/mixed.txt", argv[1]);
        write_text(path, "# comment\nvolume=70\nscale=12\nwhatever=1\nmute=1\r\n");
        CHECK(fe_settings_load(&s, path) == 0, "cannot read mixed.txt");
        CHECK(s.volume == 70 && s.scale == 3 && s.mute == 1 && s.fullscreen == 0, "mixed.txt read wrong");
        group("lines", bad, first);
    }
    /* backup file names */
    {
        bad = 0; first[0] = 0;
        char n[160];
        fe_backup_name("T-00000   ", "V1.000", n, sizeof n);
        CHECK(!strcmp(n, "T-00000_V1000.bup"), "T-00000 V1.000 named wrong");
        fe_backup_name("MK-81/0?5", "", n, sizeof n);
        CHECK(!strcmp(n, "MK-8105.bup"), "MK-81/0?5 named wrong");
        fe_backup_name("../..", "V1", n, sizeof n);
        CHECK(!strcmp(n, "disc_V1.bup"), "../.. named wrong");
        fe_backup_name(NULL, NULL, n, sizeof n);
        CHECK(!strcmp(n, "disc.bup"), "no product named wrong");
        group("backup-name", bad, first);
    }
    /* formatted backup RAM, and files of the wrong size */
    {
        bad = 0; first[0] = 0;
        static uint8_t b[FE_BACKUP_SIZE], r[FE_BACKUP_SIZE];
        memset(b, 0xEE, sizeof b);
        fe_backup_format(b);
        for (int i = 0; i < 4; i++) CHECK(!memcmp(b + 16 * i, "BackUpRam Format", 16), "header missing");
        int zero = 1;
        for (unsigned i = 64; i < FE_BACKUP_SIZE; i++) if (b[i]) zero = 0;
        CHECK(zero, "not zero after the header");
        snprintf(path, sizeof path, "%s/none.bup", argv[1]);
        memset(r, 0xEE, sizeof r);
        CHECK(fe_backup_load(r, path) == 1, "a missing file is not reported as missing");
        CHECK(!memcmp(r, b, sizeof b), "a missing file does not give formatted RAM");
        b[0x80] = 7; b[FE_BACKUP_SIZE - 1] = 0x5A;
        snprintf(path, sizeof path, "%s/a.bup", argv[1]);
        CHECK(fe_backup_save(b, path) == 0, "cannot save");
        memset(r, 0, sizeof r);
        CHECK(fe_backup_load(r, path) == 0 && !memcmp(r, b, sizeof b), "saved backup RAM read back differs");
        snprintf(path, sizeof path, "%s/short.bup", argv[1]);
        write_text(path, "short");
        memset(r, 0xEE, sizeof r);
        CHECK(fe_backup_load(r, path) == -1, "a short file is not refused");
        CHECK(!memcmp(r, "BackUpRam Format", 16) && r[0x80] == 0, "a short file does not give formatted RAM");
        static uint8_t big[FE_BACKUP_SIZE + 1];
        snprintf(path, sizeof path, "%s/long.bup", argv[1]);
        FILE *f = fopen(path, "wb");
        if (f) { fwrite(big, 1, sizeof big, f); fclose(f); }
        CHECK(fe_backup_load(r, path) == -1, "a long file is not refused");
        group("backup-file", bad, first);
    }
    return fails ? 1 : 0;
}
