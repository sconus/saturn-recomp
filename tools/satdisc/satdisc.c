/* satdisc: look at a Saturn disc image and give the recompiler its input.
 *
 *   satdisc info DISC                 IP.BIN fields and the root directory
 *   satdisc extract DISC -o FILE      write the first-read file and print
 *                                     "-b ADDR -e ADDR" for sh2recomp
 *
 * DISC is .iso, .bin or .cue. The recompiler stays generic: it only ever
 * sees "image + load address + entry points".
 * See plans/05-loader-hle-bios.md.
 */
#include "../../runtime/disc/disc.h"
#include "../../runtime/disc/ip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    fprintf(stderr, "usage: satdisc info DISC | satdisc extract DISC -o FILE\n");
    exit(2);
}

int main(int argc, char **argv)
{
    if (argc < 3) usage();
    const char *cmd = argv[1], *path = argv[2], *out = NULL;
    if (!strcmp(cmd, "extract")) {
        if (argc != 5 || strcmp(argv[3], "-o")) usage();
        out = argv[4];
    } else if (strcmp(cmd, "info") || argc != 3) usage();

    char err[256];
    Disc d;
    if (disc_open(&d, path, err, sizeof err)) { fprintf(stderr, "satdisc: %s\n", err); return 1; }
    uint8_t s[DISC_SECTOR];
    IpInfo ip;
    if (disc_read(&d, 0, s, err, sizeof err) || ip_parse(s, &ip, err, sizeof err)) {
        fprintf(stderr, "satdisc: %s\n", err); disc_close(&d); return 1;
    }
    DiscFile first;
    if (disc_first_read(&d, &first, err, sizeof err)) { fprintf(stderr, "satdisc: %s\n", err); disc_close(&d); return 1; }

    if (!out) {
        printf("title       %s\nproduct     %s %s %s\nareas       %s\nIP size     0x%x\n",
               ip.title, ip.product, ip.version, ip.date, ip.areas, ip.ip_size);
        printf("stacks      master 0x%08x, slave 0x%08x%s\n", ip_stack_m(&ip), ip_stack_s(&ip),
               ip.stack_m || ip.stack_s ? "" : " (defaults)");
        printf("first read  %s, %u bytes, to 0x%08x\n", first.name, first.size, ip.first_addr);
        DiscFile files[64];
        int n;
        if (disc_root(&d, files, 64, &n, err, sizeof err) == 0)
            for (int i = 0; i < n; i++)
                printf("  %-12s %s sector %u, %u bytes\n", files[i].name, files[i].is_dir ? "dir " : "file", files[i].lsn, files[i].size);
        disc_close(&d);
        return 0;
    }
    uint32_t room = IP_HWRAM_END - (ip.first_addr & 0x07FFFFFFu);
    uint8_t *buf = malloc(room);
    if (disc_read_file(&d, &first, buf, room, err, sizeof err)) { fprintf(stderr, "satdisc: %s\n", err); return 1; }
    disc_close(&d);
    FILE *f = fopen(out, "wb");
    if (!f || fwrite(buf, 1, first.size, f) != first.size || fclose(f)) { fprintf(stderr, "satdisc: cannot write %s\n", out); return 1; }
    printf("-b 0x%08x -e 0x%08x\n", ip.first_addr, ip.first_addr);
    free(buf);
    return 0;
}
