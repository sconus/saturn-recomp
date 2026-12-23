/* mkdisc: build a test disc image from our own files.
 *
 *   mkdisc [-o out.iso] [--cue out.cue] --first ADDR [--stackm ADDR]
 *          [--stacks ADDR] [--ipsize N] [--title TEXT]
 *          FILE[=NAME] ... [--fill NAME:SIZE] ...
 *
 * Files go in the root directory sorted by name; the first one is the
 * first-read file. A FILE without =NAME keeps its own name, upper case.
 * --fill adds a file of SIZE bytes of a counting pattern. With --cue the
 * image is written as NAME.bin (2352-byte sectors) next to the .cue.
 * See plans/05-loader-hle-bios.md.
 *
 * Step 10 (plans/10-cd-block.md):
 *   --mode2                 track 1 in CD-ROM XA mode 2 (form 1)
 *   --fill NAME:SIZE:FN     the file gets file number FN (mode 2)
 *   --stream NAME:SECTORS:CHANNELS[:FN]
 *                           an interleaved stream file (mode 2), its
 *                           data a counting pattern like --fill
 *   --audio SECTORS         an audio track (tracks 2, 3, ...) with the
 *                           test waveform; the .cue output only
 * Names may be DIR/NAME (a subdirectory of the root).
 */
#include "mkdisc_lib.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    fprintf(stderr, "usage: mkdisc [-o out.iso] [--cue out.cue] --first ADDR [--stackm A] [--stacks A] [--ipsize N] [--title T] FILE[=NAME]... [--fill NAME:SIZE[:FN]]... [--mode2] [--stream NAME:SECTORS:CH[:FN]]... [--audio SECTORS]...\n");
    exit(2);
}

static uint8_t *read_file(const char *path, uint32_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(n > 0 ? (size_t)n : 1);
    if (n > 0 && fread(b, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(b); return NULL; }
    fclose(f);
    *size = (uint32_t)n;
    return b;
}

int main(int argc, char **argv)
{
    const char *iso = NULL, *cue = NULL;
    MkIp ip = { 0 };
    MkFile files[64];
    int nfiles = 0, mode2 = 0;
    MkDisc disc;
    memset(&disc, 0, sizeof disc);
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-o") && i + 1 < argc) iso = argv[++i];
        else if (!strcmp(a, "--cue") && i + 1 < argc) cue = argv[++i];
        else if (!strcmp(a, "--first") && i + 1 < argc) ip.first_addr = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(a, "--stackm") && i + 1 < argc) ip.stack_m = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(a, "--stacks") && i + 1 < argc) ip.stack_s = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(a, "--ipsize") && i + 1 < argc) ip.ip_size = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(a, "--title") && i + 1 < argc) ip.title = argv[++i];
        else if (!strcmp(a, "--mode2")) mode2 = 1;
        else if (!strcmp(a, "--audio") && i + 1 < argc && disc.naudio < 8) disc.audio_frames[disc.naudio++] = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if ((!strcmp(a, "--fill") || !strcmp(a, "--stream")) && i + 1 < argc && nfiles < 64) {
            int stream = a[2] == 's';
            char *spec = argv[++i], *colon = strchr(spec, ':');
            if (!colon) usage();
            MkFile *f = &files[nfiles++];
            memset(f, 0, sizeof *f);
            snprintf(f->name, sizeof f->name, "%.*s", (int)(colon - spec), spec);
            char *end;
            unsigned long v = strtoul(colon + 1, &end, 0);
            if (stream) {
                f->size = (uint32_t)v * 2048u;
                if (*end != ':') usage();
                f->stream_channels = (uint32_t)strtoul(end + 1, &end, 0);
                if (!f->stream_channels) usage();
            } else f->size = (uint32_t)v;
            if (*end == ':') f->fn = (uint8_t)strtoul(end + 1, &end, 0);
            if (*end) usage();
            uint8_t *d = malloc(f->size ? f->size : 1);
            for (uint32_t k = 0; k < f->size; k++) d[k] = (uint8_t)(k * 7 + 0x41);
            f->data = d;
        } else if (a[0] == '-') usage();
        else if (nfiles < 64) {
            MkFile *f = &files[nfiles++];
            memset(f, 0, sizeof *f);
            char path[1024];
            snprintf(path, sizeof path, "%s", a);
            char *eq = strchr(path, '=');
            const char *name;
            if (eq) { *eq = 0; name = eq + 1; }
            else { const char *s = strrchr(path, '/'); name = s ? s + 1 : path; }
            snprintf(f->name, sizeof f->name, "%s", name);
            for (char *q = f->name; *q; q++) *q = (char)toupper((unsigned char)*q);
            f->data = read_file(path, &f->size);
            if (!f->data) { fprintf(stderr, "mkdisc: cannot read %s\n", path); return 1; }
        } else usage();
    }
    if (!nfiles || (!iso && !cue)) usage();
    char err[256];
    int naudio = disc.naudio;
    uint32_t frames[8];
    memcpy(frames, disc.audio_frames, sizeof frames);
    if (mkdisc_build_disc(&ip, files, nfiles, mode2, &disc, err, sizeof err)) { fprintf(stderr, "mkdisc: %s\n", err); return 1; }
    disc.naudio = naudio;
    memcpy(disc.audio_frames, frames, sizeof frames);
    uint8_t *img = disc.image;
    uint32_t n = disc.nsectors;
    if (iso && mkdisc_write_iso(iso, img, n)) { fprintf(stderr, "mkdisc: cannot write %s\n", iso); return 1; }
    if (cue) {
        char bin[1024];
        snprintf(bin, sizeof bin, "%s", cue);
        char *dot = strrchr(bin, '.');
        if (dot && !strchr(dot, '/')) *dot = 0;
        strncat(bin, ".bin", sizeof bin - strlen(bin) - 1);
        if (mkdisc_write_cue_disc(cue, bin, &disc)) { fprintf(stderr, "mkdisc: cannot write %s\n", cue); return 1; }
    }
    fprintf(stderr, "mkdisc: %u sectors, first-read file %s\n", n, files[0].name);
    return 0;
}
