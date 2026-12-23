#define _POSIX_C_SOURCE 200809L
/* Accuracy table: boot one measuring program of step 18 from its disc,
 * run it in the interpreter and print what it measured next to what real
 * hardware gives (plans/18-accuracy.md, tests/accuracy/gen.py).
 *
 *   acctest prog.s disc.iso
 *
 * The program's "; MEASURE" lines say what each result word holds. One
 * line per measurement:
 *   OK   name  measured  (hardware lo-hi, source)  what
 *   OFF  ...                 outside the hardware range
 */
#include "../../runtime/saturn/saturn.h"
#include "../../runtime/hle/hle_bios.h"
#include "../../runtime/sh2/sh2_isa.h"
#include "../../runtime/disc/disc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RES 0x06080000u
#define VAR 0x06080800u

typedef struct {
    int idx, div, n, k;
    char name[48], kind[8], rel[48], src[64], what[160];
    double lo, hi, val;
    int have;
} Meas;

static Meas ms[256];
static int nms;

static uint32_t peek32(const Saturn *s, uint32_t a)
{
    return ((uint32_t)saturn_peek8(s, a) << 24) | ((uint32_t)saturn_peek8(s, a + 1) << 16) |
           ((uint32_t)saturn_peek8(s, a + 2) << 8) | saturn_peek8(s, a + 3);
}

static int field(char **p, char *out, size_t len)
{
    char *bar = strchr(*p, '|');
    size_t n = bar ? (size_t)(bar - *p) : strcspn(*p, "\r\n");
    snprintf(out, len, "%.*s", (int)n, *p);
    *p = bar ? bar + 1 : *p + n;
    return bar != NULL;
}

static void load(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); exit(2); }
    char line[1024], tmp[64];
    while (fgets(line, sizeof line, f)) {
        char *p = strstr(line, "; MEASURE ");
        if (!p || p != line) continue;
        p += 10;
        Meas *m = &ms[nms++];
        field(&p, tmp, sizeof tmp); m->idx = atoi(tmp);
        field(&p, m->name, sizeof m->name);
        field(&p, m->kind, sizeof m->kind);
        field(&p, tmp, sizeof tmp); m->div = atoi(tmp);
        field(&p, tmp, sizeof tmp); m->n = atoi(tmp);
        field(&p, tmp, sizeof tmp); m->k = atoi(tmp);
        field(&p, m->rel, sizeof m->rel);
        field(&p, tmp, sizeof tmp); m->lo = strtod(tmp, NULL);
        field(&p, tmp, sizeof tmp); m->hi = strtod(tmp, NULL);
        field(&p, m->src, sizeof m->src);
        field(&p, m->what, sizeof m->what);
    }
    fclose(f);
}

static Meas *find(const char *name)
{
    for (int i = 0; i < nms; i++) if (!strcmp(ms[i].name, name)) return &ms[i];
    return NULL;
}

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "usage: acctest prog.s disc.iso\n"); return 2; }
    sh2_isa_init();
    load(argv[1]);
    static Saturn s;
    static Disc d;
    char err[256];
    saturn_init(&s, 1);
    if (disc_open(&d, argv[2], err, sizeof err) || hle_boot(&s, &d, NULL, NULL, err, sizeof err)) {
        printf("FAIL acc: %s\n", err);
        return 1;
    }
    int fin = saturn_run(&s, 400000000u);
    uint32_t done = peek32(&s, VAR);
    if ((int)done != nms) printf("NOTE the program did not finish: %u of %d measured (finished=%d), master at %08X, cycles %llu\n", done, nms, fin,
                                 s.d.chip[0].cpu.pc, (unsigned long long)s.d.chip[0].cpu.cycles);

    double empty = 0;
    for (int i = 0; i < nms; i++) {
        Meas *m = &ms[i];
        if (m->idx >= (int)done && !peek32(&s, RES + 4u * (uint32_t)m->idx)) continue;
        uint32_t raw = peek32(&s, RES + 4u * (uint32_t)m->idx);
        m->have = 1;
        if (!strcmp(m->kind, "value")) m->val = raw;
        else if (!strcmp(m->kind, "event")) m->val = (double)raw * m->div;
        else {
            double c = (double)raw * m->div;
            if (!strcmp(m->name, "empty")) { empty = c / m->n; m->val = empty; continue; }
            m->val = (c - empty * m->n) / ((double)m->n * m->k);   /* empty: one pass */
        }
    }
    int off = 0, ok = 0;
    for (int i = 0; i < nms; i++) {
        Meas *m = &ms[i];
        if (!strcmp(m->name, "empty")) continue;
        if (!m->have) { printf("MISS %-20s not measured\n", m->name); off++; continue; }
        double v = m->val;
        char shown[64];
        if (m->rel[0]) {
            Meas *r = find(m->rel);
            v = m->val - (r && r->have ? r->val : 0);
            snprintf(shown, sizeof shown, "+%.2f", v);
        } else if (!strcmp(m->kind, "value")) {
            snprintf(shown, sizeof shown, "%.0f (0x%X)", v, (unsigned)v);
        } else {
            snprintf(shown, sizeof shown, "%.2f", v);
        }
        int good = v >= m->lo - 0.26 && v <= m->hi + 0.26;   /* FRT ticks are 8 cycles */
        if (!strcmp(m->kind, "event")) good = v >= m->lo - 8 && v <= m->hi + 8;
        good ? ok++ : off++;
        printf("%-4s %-20s %-16s hw %g-%g (%s)  %s\n", good ? "OK" : "OFF", m->name, shown,
               m->lo, m->hi, m->src, m->what);
    }
    printf("TOTAL %d OK, %d OFF\n", ok, off);
    return 0;
}
