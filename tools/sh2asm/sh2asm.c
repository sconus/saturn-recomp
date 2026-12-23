/* sh2asm: two-pass SH-2 assembler. See sh2asm.h. */
#include "sh2asm.h"
#include "../../runtime/sh2/sh2_isa.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_IMAGE (16u * 1024u * 1024u)

typedef struct {
    int        pass;        /* 1 or 2 */
    uint32_t   pc;
    SH2AsmSym *syms;
    int        nsyms, cap;
    uint8_t   *image;
    uint32_t   size;        /* bytes from base */
    uint32_t   base;        /* address of image[0] (.base) */
    int        started;     /* a label, instruction or data has been seen */
    int        line;
    char       error[256];
    int        failed;
} Ctx;

static void fail(Ctx *c, const char *fmt, ...)
{
    if (c->failed) return;
    char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    if (c->line > 0) snprintf(c->error, sizeof c->error, "line %d: %s", c->line, msg);
    else snprintf(c->error, sizeof c->error, "%s", msg);
    c->failed = 1;
}

static int ident_start(int ch) { return isalpha(ch) || ch == '_' || ch == '.'; }
static int ident_char(int ch)  { return isalnum(ch) || ch == '_' || ch == '.'; }

static const char *skipws(const char *s) { while (*s == ' ' || *s == '\t') s++; return s; }

static SH2AsmSym *find_sym(Ctx *c, const char *name, int len)
{
    for (int i = 0; i < c->nsyms; i++)
        if ((int)strlen(c->syms[i].name) == len && !strncmp(c->syms[i].name, name, (size_t)len))
            return &c->syms[i];
    return NULL;
}

static void define_sym(Ctx *c, const char *name, int len, uint32_t value)
{
    if (len >= 64) { fail(c, "symbol name too long"); return; }
    SH2AsmSym *s = find_sym(c, name, len);
    if (s) {
        if (c->pass == 1) { fail(c, "duplicate symbol '%.*s'", len, name); return; }
        s->value = value;
        return;
    }
    if (c->nsyms == c->cap) {
        c->cap = c->cap ? c->cap * 2 : 64;
        c->syms = realloc(c->syms, (size_t)c->cap * sizeof *c->syms);
    }
    s = &c->syms[c->nsyms++];
    memcpy(s->name, name, (size_t)len);
    s->name[len] = 0;
    s->value = value;
}

/* ---- registers ---- */

static int is_reserved(const char *s, int len)
{
    static const char *words[] = { "pc", "gbr", "vbr", "sr", "mach", "macl", "pr", NULL };
    if (len >= 2 && len <= 3 && (s[0] == 'r' || s[0] == 'R')) {
        int ok = 1;
        for (int i = 1; i < len; i++) if (!isdigit((unsigned char)s[i])) ok = 0;
        if (ok) return 1;
    }
    for (int i = 0; words[i]; i++)
        if ((int)strlen(words[i]) == len && !strncasecmp(words[i], s, (size_t)len)) return 1;
    return 0;
}

/* Parse "rN". Returns register number or -1. */
static int parse_reg(const char **ps)
{
    const char *s = skipws(*ps);
    if (*s != 'r' && *s != 'R') return -1;
    s++;
    if (!isdigit((unsigned char)*s)) return -1;
    int v = 0;
    while (isdigit((unsigned char)*s)) v = v * 10 + (*s++ - '0');
    if (ident_char((unsigned char)*s) || v > 15) return -1;
    *ps = s;
    return v;
}

/* ---- expressions ---- */

typedef struct {
    Ctx        *c;
    const char *s;
    int         err;        /* syntax error */
    int         undefined;  /* used a symbol that is not defined (yet) */
    char        undef_name[64];
} Expr;

static int64_t e_or(Expr *e);

static int64_t e_primary(Expr *e)
{
    e->s = skipws(e->s);
    const char *s = e->s;
    if (*s == '(') {
        e->s++;
        int64_t v = e_or(e);
        e->s = skipws(e->s);
        if (*e->s != ')') { e->err = 1; return 0; }
        e->s++;
        return v;
    }
    if (isdigit((unsigned char)*s)) {
        int64_t v = 0;
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
            s += 2;
            if (!isxdigit((unsigned char)*s)) { e->err = 1; return 0; }
            while (isxdigit((unsigned char)*s)) {
                int d = isdigit((unsigned char)*s) ? *s - '0' : (tolower((unsigned char)*s) - 'a' + 10);
                v = v * 16 + d; s++;
            }
        } else if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) {
            s += 2;
            if (*s != '0' && *s != '1') { e->err = 1; return 0; }
            while (*s == '0' || *s == '1') v = v * 2 + (*s++ - '0');
        } else {
            while (isdigit((unsigned char)*s)) v = v * 10 + (*s++ - '0');
        }
        if (ident_char((unsigned char)*s)) { e->err = 1; return 0; }
        e->s = s;
        return v;
    }
    if (*s == '.' && !ident_char((unsigned char)s[1])) { e->s = s + 1; return e->c->pc; }
    if (ident_start((unsigned char)*s)) {
        const char *b = s;
        while (ident_char((unsigned char)*s)) s++;
        int len = (int)(s - b);
        if (is_reserved(b, len)) { e->err = 1; return 0; }
        e->s = s;
        SH2AsmSym *sym = find_sym(e->c, b, len);
        if (!sym) {
            if (!e->undefined) snprintf(e->undef_name, sizeof e->undef_name, "%.*s", len < 63 ? len : 63, b);
            e->undefined = 1;
            return 0;
        }
        return sym->value;
    }
    e->err = 1;
    return 0;
}

static int64_t e_unary(Expr *e)
{
    e->s = skipws(e->s);
    if (*e->s == '-') { e->s++; return -e_unary(e); }
    if (*e->s == '+') { e->s++; return e_unary(e); }
    if (*e->s == '~') { e->s++; return ~e_unary(e); }
    return e_primary(e);
}

static int64_t e_mul(Expr *e)
{
    int64_t v = e_unary(e);
    for (;;) {
        e->s = skipws(e->s);
        char op = *e->s;
        if (op != '*' && op != '/' && op != '%') return v;
        e->s++;
        int64_t r = e_unary(e);
        if (op == '*') v *= r;
        else if (r == 0) { if (!e->undefined) e->err = 1; v = 0; }
        else v = (op == '/') ? v / r : v % r;
    }
}

static int64_t e_add(Expr *e)
{
    int64_t v = e_mul(e);
    for (;;) {
        e->s = skipws(e->s);
        char op = *e->s;
        if (op != '+' && op != '-') return v;
        e->s++;
        int64_t r = e_mul(e);
        v = (op == '+') ? v + r : v - r;
    }
}

static int64_t e_shift(Expr *e)
{
    int64_t v = e_add(e);
    for (;;) {
        e->s = skipws(e->s);
        if (e->s[0] == '<' && e->s[1] == '<') { e->s += 2; v = (int64_t)((uint64_t)v << (e_add(e) & 63)); }
        else if (e->s[0] == '>' && e->s[1] == '>') { e->s += 2; v >>= (e_add(e) & 63); }
        else return v;
    }
}

static int64_t e_and(Expr *e)
{
    int64_t v = e_shift(e);
    for (;;) {
        e->s = skipws(e->s);
        if (*e->s != '&') return v;
        e->s++; v &= e_shift(e);
    }
}

static int64_t e_xor(Expr *e)
{
    int64_t v = e_and(e);
    for (;;) {
        e->s = skipws(e->s);
        if (*e->s != '^') return v;
        e->s++; v ^= e_and(e);
    }
}

static int64_t e_or(Expr *e)
{
    int64_t v = e_xor(e);
    for (;;) {
        e->s = skipws(e->s);
        if (*e->s != '|') return v;
        e->s++; v |= e_xor(e);
    }
}

/* Parse an expression at *ps. Returns 0 on a syntax error. In pass 2 an
 * undefined symbol is an error; in pass 1 its value is taken as 0. */
static int parse_expr(Ctx *c, const char **ps, int64_t *val, int *undefined, char *undef_name)
{
    Expr e = { c, *ps, 0, 0, {0} };
    int64_t v = e_or(&e);
    if (e.err) return 0;
    *ps = e.s;
    *val = v;
    if (undefined) *undefined = e.undefined;
    if (undef_name) snprintf(undef_name, 64, "%s", e.undef_name);
    return 1;
}

/* ---- instruction operands ---- */

typedef struct {
    int     n, m;
    int64_t val;
    int     has_val;
    int     val_is_addr;   /* PC-relative written as an address (label form) */
    int     undefined;
    char    undef_name[64];
} Operands;

static int word_len(const char *t)
{
    int i = 0;
    while (isalnum((unsigned char)t[i])) i++;
    return i;
}

static int match_template(Ctx *c, const char *t, const char *s, Operands *o)
{
    memset(o, 0, sizeof *o);
    o->n = o->m = -1;
    for (;;) {
        s = skipws(s);
        if (!*t) return *s == 0;
        if ((t[0] == 'R' && (t[1] == 'n' || t[1] == 'm')) && !isalnum((unsigned char)t[2])) {
            int r = parse_reg(&s);
            if (r < 0) return 0;
            if (t[1] == 'n') o->n = r; else o->m = r;
            t += 2;
        } else if (!strncmp(t, "disp", 4) || !strncmp(t, "imm", 3) || !strncmp(t, "label", 5)) {
            int64_t v; int und = 0; char un[64];
            if (!parse_expr(c, &s, &v, &und, un)) return 0;
            o->val = v; o->has_val = 1;
            if (und) { o->undefined = 1; memcpy(o->undef_name, un, 64); }
            t += (t[0] == 'd') ? 4 : (t[0] == 'i') ? 3 : 5;
        } else if (isalpha((unsigned char)*t)) {
            int len = word_len(t);
            if (strncasecmp(t, s, (size_t)len) != 0 || ident_char((unsigned char)s[len])) return 0;
            t += len; s += len;
        } else {
            if (*s != *t) return 0;
            s++; t++;
        }
    }
}

static void put_field(uint16_t *op, const char *bits, char letter, uint32_t v, int width)
{
    int k = width - 1;
    for (int b = 0; b < 16; b++)
        if (bits[b] == letter) {
            if ((v >> k) & 1) *op |= (uint16_t)(1u << (15 - b));
            k--;
        }
}

static int field_width(const char *bits, char letter)
{
    int w = 0;
    for (int b = 0; b < 16; b++) if (bits[b] == letter) w++;
    return w;
}

/* Encode one instruction. Returns 1 if the mnemonic was found and encoded,
 * 0 on error (message in c->error). */
static int encode(Ctx *c, const char *mnem, int mlen, const char *operands, uint32_t pc, uint16_t *out)
{
    int found_mnem = 0;
    for (int i = 0; i < sh2_isa_count; i++) {
        const SH2Insn *in = &sh2_isa_table[i];
        if ((int)strlen(in->mnem) != mlen || strncasecmp(in->mnem, mnem, (size_t)mlen)) continue;
        found_mnem = 1;

        Operands o;
        int ok = match_template(c, in->syntax, operands, &o);
        const char *pcrel = strstr(in->syntax, "@(disp,PC)");
        if (!ok && pcrel) {
            /* label form: "mov.l label,rN" */
            char alt[64];
            snprintf(alt, sizeof alt, "label%s", pcrel + 10);
            ok = match_template(c, alt, operands, &o);
            if (ok) o.val_is_addr = 1;
        }
        if (!ok) continue;

        if (o.undefined && c->pass == 2) { fail(c, "undefined symbol '%s'", o.undef_name); return 0; }

        uint16_t op = in->match;
        if (o.n >= 0) put_field(&op, in->bits, 'n', (uint32_t)o.n, 4);
        if (o.m >= 0) put_field(&op, in->bits, 'm', (uint32_t)o.m, 4);

        int dw = field_width(in->bits, 'd'), iw = field_width(in->bits, 'i');
        if (iw) {
            int64_t v = o.val;
            int64_t lo = (in->flags & SH2F_SIMM) ? -128 : 0;
            if (v < lo || v > 255) { fail(c, "immediate %lld out of range", (long long)v); return 0; }
            put_field(&op, in->bits, 'i', (uint32_t)v & 0xFF, 8);
        }
        if (dw) {
            int64_t d;
            if (!strcmp(in->syntax, "label")) {
                int64_t target = o.val;
                if (target & 1) { fail(c, "branch target 0x%llx is odd", (long long)target); return 0; }
                d = (target - (int64_t)(pc + 4)) / 2;
                int64_t lim = (int64_t)1 << (dw - 1);
                if (c->pass == 2 && (d < -lim || d >= lim)) { fail(c, "branch out of range"); return 0; }
                put_field(&op, in->bits, 'd', (uint32_t)d & ((1u << dw) - 1), dw);
            } else {
                if (o.val_is_addr) {
                    int64_t target = o.val, base;
                    if (in->size == 4) base = (int64_t)((pc + 4) & ~3u); else base = (int64_t)pc + 4;
                    if (c->pass == 2 && (target % in->size)) { fail(c, "misaligned literal at 0x%llx", (long long)target); return 0; }
                    d = (target - base) / in->size;
                } else {
                    if (o.val % in->size) { fail(c, "displacement %lld is not a multiple of %d", (long long)o.val, in->size); return 0; }
                    d = o.val / in->size;
                }
                if (c->pass == 2 && (d < 0 || d >= ((int64_t)1 << dw))) {
                    fail(c, o.val_is_addr ? "literal out of range" : "displacement out of range");
                    return 0;
                }
                put_field(&op, in->bits, 'd', (uint32_t)d & ((1u << dw) - 1), dw);
            }
        }
        *out = op;
        return 1;
    }
    if (!found_mnem) fail(c, "unknown mnemonic '%.*s'", mlen, mnem);
    else fail(c, "bad operands for '%.*s'", mlen, mnem);
    return 0;
}

/* ---- output ---- */

static void emit_byte(Ctx *c, uint32_t addr, uint8_t v)
{
    if (addr < c->base) { fail(c, "address 0x%x below the .base 0x%x", addr, c->base); return; }
    addr -= c->base;
    if (addr >= MAX_IMAGE) { fail(c, "address 0x%x beyond the 16 MB limit", addr + c->base); return; }
    if (c->pass == 2) {
        if (addr >= c->size) {
            uint32_t ns = addr + 1;
            c->image = realloc(c->image, ns);
            memset(c->image + c->size, 0, ns - c->size);
            c->size = ns;
        }
        c->image[addr] = v;
    }
}

static void advance(Ctx *c, uint32_t bytes)
{
    if (c->pass == 2) for (uint32_t i = 0; i < bytes; i++) emit_byte(c, c->pc + i, 0);
    c->pc += bytes;
}

static void data_list(Ctx *c, const char *s, int size)
{
    if (c->pc % (uint32_t)size) { fail(c, "misaligned .%s", size == 2 ? "word" : "long"); return; }
    for (;;) {
        int64_t v; int und; char un[64];
        if (!parse_expr(c, &s, &v, &und, un)) { fail(c, "bad expression"); return; }
        if (und && c->pass == 2) { fail(c, "undefined symbol '%s'", un); return; }
        int64_t lo = size == 1 ? -128 : size == 2 ? -32768 : -2147483648LL;
        int64_t hi = size == 1 ? 255 : size == 2 ? 65535 : 4294967295LL;
        if (c->pass == 2 && (v < lo || v > hi)) { fail(c, "value %lld does not fit in %d byte(s)", (long long)v, size); return; }
        for (int i = 0; i < size; i++) emit_byte(c, c->pc + (uint32_t)i, (uint8_t)((uint64_t)v >> (8 * (size - 1 - i))));
        c->pc += (uint32_t)size;
        s = skipws(s);
        if (!*s) return;
        if (*s != ',') { fail(c, "junk after expression"); return; }
        s++;
    }
}

static int const_expr(Ctx *c, const char *s, int64_t *v, const char *what)
{
    int und; char un[64];
    if (!parse_expr(c, &s, v, &und, un)) { fail(c, "bad expression in %s", what); return 0; }
    if (*skipws(s)) { fail(c, "junk after %s", what); return 0; }
    if (und) { fail(c, "%s needs a value known in the first pass ('%s')", what, un); return 0; }
    return 1;
}

static void do_line(Ctx *c, char *line)
{
    /* strip comment */
    char *semi = strchr(line, ';');
    if (semi) *semi = 0;
    char *s = (char *)skipws(line);

    /* labels */
    for (;;) {
        char *p = s;
        if (!ident_start((unsigned char)*p)) break;
        while (ident_char((unsigned char)*p)) p++;
        if (*p != ':') break;
        if (is_reserved(s, (int)(p - s))) { fail(c, "label uses a register name"); return; }
        define_sym(c, s, (int)(p - s), c->pc);
        c->started = 1;
        s = (char *)skipws(p + 1);
    }
    if (!*s) return;

    char *mn = s;
    while (*s && *s != ' ' && *s != '\t') s++;
    int mlen = (int)(s - mn);
    const char *args = skipws(s);
    /* trim trailing space */
    char *end = (char *)args + strlen(args);
    while (end > args && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) *--end = 0;

    if (mn[0] == '.') {
        int64_t v;
        if (mlen == 5 && !strncmp(mn, ".base", 5)) {
            /* the image starts at this address; must come before anything else */
            if (const_expr(c, args, &v, ".base")) {
                if (c->started) fail(c, ".base must come before any label, code or data");
                else if (v < 0 || v > 0xFFFFFFFFLL || (v & 3)) fail(c, ".base must be a 4-byte aligned address");
                else c->pc = c->base = (uint32_t)v;
            }
            return;
        }
        c->started = 1;
        if (mlen == 4 && !strncmp(mn, ".org", 4)) {
            if (const_expr(c, args, &v, ".org")) {
                if (v < (int64_t)c->base || v - (int64_t)c->base >= MAX_IMAGE) fail(c, ".org out of range");
                else c->pc = (uint32_t)v;
            }
        } else if (mlen == 5 && !strncmp(mn, ".byte", 5)) data_list(c, args, 1);
        else if (mlen == 5 && !strncmp(mn, ".word", 5)) data_list(c, args, 2);
        else if (mlen == 5 && !strncmp(mn, ".long", 5)) data_list(c, args, 4);
        else if (mlen == 6 && !strncmp(mn, ".space", 6)) {
            if (const_expr(c, args, &v, ".space")) {
                if (v < 0 || v > MAX_IMAGE) fail(c, ".space size out of range");
                else advance(c, (uint32_t)v);
            }
        } else if (mlen == 6 && !strncmp(mn, ".align", 6)) {
            if (const_expr(c, args, &v, ".align")) {
                if (v <= 0 || (v & (v - 1)) || v > 4096) fail(c, ".align needs a power of two");
                else advance(c, (uint32_t)((v - (c->pc % v)) % v));
            }
        } else if (mlen == 4 && !strncmp(mn, ".equ", 4)) {
            const char *p = args;
            if (!ident_start((unsigned char)*p)) { fail(c, ".equ needs a name"); return; }
            const char *nb = p;
            while (ident_char((unsigned char)*p)) p++;
            int nl = (int)(p - nb);
            p = skipws(p);
            if (*p != ',') { fail(c, ".equ needs name,value"); return; }
            p++;
            int und; char un[64];
            if (!parse_expr(c, &p, &v, &und, un) || *skipws(p)) { fail(c, "bad expression in .equ"); return; }
            if (und && c->pass == 2) { fail(c, "undefined symbol '%s'", un); return; }
            if (is_reserved(nb, nl)) { fail(c, ".equ name is a register name"); return; }
            if (c->pass == 1 && find_sym(c, nb, nl)) { fail(c, "duplicate symbol '%.*s'", nl, nb); return; }
            define_sym(c, nb, nl, (uint32_t)v);
        } else {
            fail(c, "unknown directive '%.*s'", mlen, mn);
        }
        return;
    }

    c->started = 1;
    if (c->pc & 1) { fail(c, "instruction at odd address 0x%x", c->pc); return; }
    if (c->pass == 2) {
        uint16_t op;
        if (!encode(c, mn, mlen, args, c->pc, &op)) return;
        emit_byte(c, c->pc, (uint8_t)(op >> 8));
        emit_byte(c, c->pc + 1, (uint8_t)op);
    }
    c->pc += 2;
}

int sh2asm_assemble(const char *src, SH2AsmOut *out)
{
    sh2_isa_init();
    memset(out, 0, sizeof *out);
    Ctx c;
    memset(&c, 0, sizeof c);
    size_t len = strlen(src);
    char *buf = malloc(len + 1);

    for (c.pass = 1; c.pass <= 2 && !c.failed; c.pass++) {
        memcpy(buf, src, len + 1);
        c.pc = 0;
        c.base = 0;
        c.started = 0;
        c.line = 0;
        char *p = buf;
        while (p && !c.failed) {
            char *nl = strchr(p, '\n');
            if (nl) *nl = 0;
            c.line++;
            do_line(&c, p);
            p = nl ? nl + 1 : NULL;
        }
    }
    free(buf);
    if (c.failed) {
        snprintf(out->error, sizeof out->error, "%s", c.error);
        free(c.image);
        free(c.syms);
        return -1;
    }
    out->image = c.image;
    out->size = c.size;
    out->base = c.base;
    out->syms = c.syms;
    out->nsyms = c.nsyms;
    return 0;
}

void sh2asm_free(SH2AsmOut *out)
{
    free(out->image);
    free(out->syms);
    memset(out, 0, sizeof *out);
}

int sh2asm_symbol(const SH2AsmOut *out, const char *name, uint32_t *value)
{
    for (int i = 0; i < out->nsyms; i++)
        if (!strcmp(out->syms[i].name, name)) { *value = out->syms[i].value; return 1; }
    return 0;
}

int sh2asm_one(const char *text, uint32_t pc, uint16_t *opcode, char *err, int errlen)
{
    sh2_isa_init();
    Ctx c;
    memset(&c, 0, sizeof c);
    c.pass = 2;
    c.pc = pc;
    char line[256];
    snprintf(line, sizeof line, "%s", text);
    char *s = (char *)skipws(line);
    char *mn = s;
    while (*s && *s != ' ' && *s != '\t') s++;
    int mlen = (int)(s - mn);
    int ok = encode(&c, mn, mlen, skipws(s), pc, opcode);
    if (!ok && err) snprintf(err, (size_t)errlen, "%s", c.error);
    return ok ? 0 : -1;
}
