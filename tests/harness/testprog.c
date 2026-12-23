/* Shared test helpers. See testprog.h. */
#include "testprog.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t ram_rd8(void *x, uint32_t a)
{
    TestRam *r = x;
    return r->mem[a & TEST_RAM_MASK];
}
static uint16_t ram_rd16(void *x, uint32_t a)
{
    TestRam *r = x;
    a &= TEST_RAM_MASK;
    return (uint16_t)((r->mem[a] << 8) | r->mem[(a + 1) & TEST_RAM_MASK]);
}
static uint32_t ram_rd32(void *x, uint32_t a)
{
    return ((uint32_t)ram_rd16(x, a) << 16) | ram_rd16(x, a + 2);
}
static void ram_wr8(void *x, uint32_t a, uint8_t v)
{
    TestRam *r = x;
    r->mem[a & TEST_RAM_MASK] = v;
}
static void ram_wr16(void *x, uint32_t a, uint16_t v)
{
    ram_wr8(x, a, (uint8_t)(v >> 8));
    ram_wr8(x, a + 1, (uint8_t)v);
}
static void ram_wr32(void *x, uint32_t a, uint32_t v)
{
    ram_wr16(x, a, (uint16_t)(v >> 16));
    ram_wr16(x, a + 2, (uint16_t)v);
}

void test_bus_init(SH2Bus *bus, TestRam *ram)
{
    bus->ctx = ram;
    bus->rd8 = ram_rd8; bus->rd16 = ram_rd16; bus->rd32 = ram_rd32;
    bus->wr8 = ram_wr8; bus->wr16 = ram_wr16; bus->wr32 = ram_wr32;
    bus->fetch16 = NULL;
    bus->trap = NULL;
    bus->stable = NULL;
    bus->wait = NULL;
    bus->ifetch = NULL;
}

char *read_text_file(const char *path)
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

static const char *base_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

int testprog_load(TestProg *t, const char *path, char *err, int errlen)
{
    memset(t, 0, sizeof *t);
    t->max_fallback = -1;
    const char *b = base_name(path);
    snprintf(t->name, sizeof t->name, "%.*s", (int)(strlen(b) > 2 ? strlen(b) - 2 : strlen(b)), b);
    t->src = read_text_file(path);
    if (!t->src) { snprintf(err, (size_t)errlen, "cannot read %s", path); return -1; }
    if (sh2asm_assemble(t->src, &t->asmout)) {
        snprintf(err, (size_t)errlen, "assembly failed: %s", t->asmout.error);
        return -1;
    }
    if (!sh2asm_symbol(&t->asmout, "start", &t->start)) t->start = 0;

    const char *p = t->src;
    while (p && *p) {
        const char *nl = strchr(p, '\n');
        int len = nl ? (int)(nl - p) : (int)strlen(p);
        char line[1024];
        snprintf(line, sizeof line, "%.*s", len < 1023 ? len : 1023, p);
        char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        if (*s == ';') {
            s++;
            while (*s == ' ' || *s == '\t') s++;
            if (!strncmp(s, "TEST", 4) && (s[4] == ' ' || s[4] == '\t')) {
                snprintf(t->desc, sizeof t->desc, "%s", s + 5);
            } else if (!strncmp(s, "EXPECT", 6) && (s[6] == ' ' || s[6] == '\t')) {
                strncat(t->expect, s + 6, sizeof t->expect - strlen(t->expect) - 2);
                strncat(t->expect, " ", sizeof t->expect - strlen(t->expect) - 1);
            } else if (!strncmp(s, "ENTRY", 5) && (s[5] == ' ' || s[5] == '\t')) {
                char nm[64];
                if (sscanf(s + 5, " %63s", nm) == 1) {
                    uint32_t v;
                    if (!sh2asm_symbol(&t->asmout, nm, &v)) {
                        snprintf(err, (size_t)errlen, "ENTRY label '%s' not found", nm);
                        return -1;
                    }
                    if (t->nentries < 32) t->entries[t->nentries++] = v;
                }
            } else if (!strncmp(s, "SLAVE", 5) && (s[5] == ' ' || s[5] == '\t')) {
                char nm[64];
                if (sscanf(s + 5, " %63s", nm) == 1) {
                    if (!sh2asm_symbol(&t->asmout, nm, &t->slave_start)) {
                        snprintf(err, (size_t)errlen, "SLAVE label '%s' not found", nm);
                        return -1;
                    }
                    t->has_slave = 1;
                }
            } else if (!strncmp(s, "SATURN", 6) && (s[6] == ' ' || s[6] == '\t' || s[6] == 0 || s[6] == '\r')) {
                t->is_saturn = 1;
                strncat(t->saturn_opts, s + 6, sizeof t->saturn_opts - strlen(t->saturn_opts) - 2);
                strncat(t->saturn_opts, " ", sizeof t->saturn_opts - strlen(t->saturn_opts) - 1);
            } else if (line[0] == ';' && !strncmp(s, "VDP2", 4) && (s[4] == ' ' || s[4] == '\t' || s[4] == 0 || s[4] == '\r')) {
                t->is_vdp2 = 1;
                t->is_saturn = 1;
                strncat(t->saturn_opts, s + 4, sizeof t->saturn_opts - strlen(t->saturn_opts) - 2);
                strncat(t->saturn_opts, " ", sizeof t->saturn_opts - strlen(t->saturn_opts) - 1);
            } else if (line[0] == ';' && !strncmp(s, "PIXEL", 5) && (s[5] == ' ' || s[5] == '\t')) {
                char buf[1024];
                snprintf(buf, sizeof buf, "%s", s + 5);
                for (char *tok = strtok(buf, " \t\r"); tok; tok = strtok(NULL, " \t\r")) {
                    unsigned x, y, c;
                    char tail;
                    if (sscanf(tok, "%u,%u=%x%c", &x, &y, &c, &tail) != 3 || c > 0xFFFFFFu) {
                        snprintf(err, (size_t)errlen, "bad PIXEL entry '%s' (want x,y=RRGGBB)", tok);
                        return -1;
                    }
                    if (t->npixels >= (int)(sizeof t->pixels / sizeof t->pixels[0])) {
                        snprintf(err, (size_t)errlen, "too many PIXEL entries");
                        return -1;
                    }
                    t->pixels[t->npixels].x = x;
                    t->pixels[t->npixels].y = y;
                    t->pixels[t->npixels].rgb = c;
                    t->npixels++;
                }
            } else if (line[0] == ';' && !strncmp(s, "M68K", 4) && (s[4] == ' ' || s[4] == '\t')) {
                char nm[200];
                long a;
                if (sscanf(s + 4, " %199s %li", nm, &a) != 2 || a < 0) {
                    snprintf(err, (size_t)errlen, "bad M68K line (want FILE ADDRESS)");
                    return -1;
                }
                const char *slash = strrchr(path, '/');
                snprintf(t->m68k_file, sizeof t->m68k_file, "%.*s%s", slash ? (int)(slash - path + 1) : 0, path, nm);
                t->m68k_addr = (uint32_t)a;
                t->is_saturn = 1;
            } else if (line[0] == ';' && !strncmp(s, "SOUND", 5) && (s[5] == ' ' || s[5] == '\t' || s[5] == 0 || s[5] == '\r')) {
                char buf[1024];
                t->is_sound = 1;
                t->is_saturn = 1;
                snprintf(buf, sizeof buf, "%s", s + 5);
                for (char *tok = strtok(buf, " \t\r"); tok; tok = strtok(NULL, " \t\r")) {
                    int l, r;
                    char tail;
                    if (!strncmp(tok, "first=", 6)) tok += 6;
                    if (sscanf(tok, "%d,%d%c", &l, &r, &tail) != 2 || l < -32768 || l > 32767 || r < -32768 || r > 32767) {
                        snprintf(err, (size_t)errlen, "bad SOUND entry '%s' (want L,R)", tok);
                        return -1;
                    }
                    if (t->nsounds >= 64) { snprintf(err, (size_t)errlen, "too many SOUND entries"); return -1; }
                    t->sounds[t->nsounds][0] = (int16_t)l;
                    t->sounds[t->nsounds][1] = (int16_t)r;
                    t->nsounds++;
                }
            } else if (!strncmp(s, "DISC", 4) && (s[4] == ' ' || s[4] == '\t' || s[4] == 0 || s[4] == '\r')) {
                t->is_disc = 1;
                strncat(t->disc_opts, s + 4, sizeof t->disc_opts - strlen(t->disc_opts) - 2);
                strncat(t->disc_opts, " ", sizeof t->disc_opts - strlen(t->disc_opts) - 1);
            } else if (!strncmp(s, "RECOMP", 6) && (s[6] == ' ' || s[6] == '\t')) {
                char buf[256];
                snprintf(buf, sizeof buf, "%s", s + 6);
                for (char *tok = strtok(buf, " \t\r"); tok; tok = strtok(NULL, " \t\r")) {
                    int v;
                    if (sscanf(tok, "fallback=%d", &v) == 1) t->max_fallback = v;
                    else if (sscanf(tok, "changed=%d", &v) == 1) t->min_changed = v;
                }
            }
        }
        p = nl ? nl + 1 : NULL;
    }
    return 0;
}

void testprog_free(TestProg *t)
{
    free(t->src);
    sh2asm_free(&t->asmout);
}

void testprog_setup(const TestProg *t, SH2 *c, const SH2Bus *bus, TestRam *ram)
{
    memset(ram->mem, 0, sizeof ram->mem);
    uint32_t n = t->asmout.size < TEST_RAM_SIZE ? t->asmout.size : TEST_RAM_SIZE;
    memcpy(ram->mem, t->asmout.image, n);
    sh2_reset(c, bus);
    c->r[15] = 0x000F0000;
    c->sr = 0x000000F0;
    c->vbr = 0;
    c->pc = t->start;
}

static int parse_value(const TestProg *t, const char *s, uint32_t *v)
{
    char *end;
    if (isdigit((unsigned char)*s) || *s == '-') {
        long long x = strtoll(s, &end, 0);
        if (*end) return 0;
        *v = (uint32_t)x;
        return 1;
    }
    return sh2asm_symbol(&t->asmout, s, v);
}

static uint8_t peek_ram(const void *ctx, uint32_t a)
{
    return ((const uint8_t *)ctx)[a & TEST_RAM_MASK];
}

int testprog_check(const TestProg *t, const SH2 *master, const SH2 *slave, const uint8_t *mem, char *msg, int msglen)
{
    return testprog_check_fn(t, master, slave, peek_ram, mem, msg, msglen);
}

int testprog_check_fn(const TestProg *t, const SH2 *master, const SH2 *slave, TestPeek peek, const void *ctx,
                      char *msg, int msglen)
{
    int bad = 0, used = 0;
    msg[0] = 0;
    char buf[4096];
    snprintf(buf, sizeof buf, "%s", t->expect);
    for (char *tok = strtok(buf, " \t"); tok; tok = strtok(NULL, " \t")) {
        char *eq = strchr(tok, '=');
        if (!eq) { bad++; used += snprintf(msg + used, (size_t)(msglen - used > 0 ? msglen - used : 0), " [bad EXPECT '%s']", tok); continue; }
        *eq = 0;
        const char *key = tok, *val = eq + 1;
        uint32_t want, got = 0;
        int known = 1;
        const SH2 *c = master;
        if (!strncmp(key, "s.", 2)) { c = slave; key += 2; }
        if (!parse_value(t, val, &want)) {
            bad++;
            used += snprintf(msg + used, (size_t)(msglen - used > 0 ? msglen - used : 0), " [bad value '%s']", val);
            continue;
        }
        if (!c) known = 0;
        else if (key[0] == 'r' && isdigit((unsigned char)key[1])) {
            int r = atoi(key + 1);
            if (r < 0 || r > 15) known = 0; else got = c->r[r];
        }
        else if (!strcmp(key, "sr"))   got = c->sr;
        else if (!strcmp(key, "gbr"))  got = c->gbr;
        else if (!strcmp(key, "vbr"))  got = c->vbr;
        else if (!strcmp(key, "mach")) got = c->mach;
        else if (!strcmp(key, "macl")) got = c->macl;
        else if (!strcmp(key, "pr"))   got = c->pr;
        else if (!strcmp(key, "pc"))   got = c->pc;
        else if (!strcmp(key, "t"))    got = (c->sr & SR_T) != 0;
        else if (!strcmp(key, "s"))    got = (c->sr & SR_S) != 0;
        else if (!strcmp(key, "q"))    got = (c->sr & SR_Q) != 0;
        else if (!strcmp(key, "m"))    got = (c->sr & SR_M) != 0;
        else if (!strcmp(key, "cycles")) got = (uint32_t)c->cycles;
        else if (!strncmp(key, "mem", 3)) {
            int size = atoi(key + 3);
            char *lb = strchr(key, '['), *rb = strchr(key, ']');
            uint32_t a;
            if (!lb || !rb || (size != 8 && size != 16 && size != 32)) known = 0;
            else {
                *rb = 0;
                if (!parse_value(t, lb + 1, &a)) known = 0;
                else {
                    got = 0;
                    for (int i = 0; i < size / 8; i++) got = (got << 8) | peek(ctx, a + (uint32_t)i);
                    *rb = ']';
                }
            }
        } else known = 0;
        if (!known) {
            bad++;
            used += snprintf(msg + used, (size_t)(msglen - used > 0 ? msglen - used : 0), " [unknown key '%s']", key);
        } else if (got != want) {
            bad++;
            used += snprintf(msg + used, (size_t)(msglen - used > 0 ? msglen - used : 0), " %s=0x%08x (expected 0x%08x)", key, got, want);
        }
        if (used >= msglen) used = msglen - 1;
    }
    return bad;
}
