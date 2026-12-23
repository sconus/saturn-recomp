/* m68kasm command line: m68kasm input.s -o output.bin [-l symbols.txt] */
#include "m68kasm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = malloc((size_t)n + 1);
    if (fread(buf, 1, (size_t)n, f) != (size_t)n) { fclose(f); free(buf); return NULL; }
    buf[n] = 0;
    fclose(f);
    return buf;
}

int main(int argc, char **argv)
{
    const char *in = NULL, *out = NULL, *syms = NULL;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(argv[i], "-l") && i + 1 < argc) syms = argv[++i];
        else in = argv[i];
    }
    if (!in || !out) {
        fprintf(stderr, "usage: m68kasm input.s -o output.bin [-l symbols.txt]\n");
        return 2;
    }
    char *src = read_file(in);
    if (!src) { fprintf(stderr, "m68kasm: cannot read %s\n", in); return 1; }
    M68KAsmOut res;
    if (m68kasm_assemble(src, &res)) {
        fprintf(stderr, "%s: %s\n", in, res.error);
        free(src);
        return 1;
    }
    FILE *f = fopen(out, "wb");
    if (!f || fwrite(res.image, 1, res.size, f) != res.size) {
        fprintf(stderr, "m68kasm: cannot write %s\n", out);
        return 1;
    }
    fclose(f);
    if (syms) {
        FILE *s = fopen(syms, "w");
        if (!s) { fprintf(stderr, "m68kasm: cannot write %s\n", syms); return 1; }
        for (int i = 0; i < res.nsyms; i++) fprintf(s, "%08x %s\n", res.syms[i].value, res.syms[i].name);
        fclose(s);
    }
    m68kasm_free(&res);
    free(src);
    return 0;
}
