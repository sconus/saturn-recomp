/* m68kasm: two-pass MC68000 assembler. See m68kasm.h.
 *
 * Encodings follow Motorola's M68000 Programmer's Reference Manual
 * (section 4 and the opcode map in section 8). Every instruction's length
 * depends only on its text (never on a symbol's value), so pass 1 can lay
 * out the addresses and pass 2 fills in the values.
 */
#include "m68kasm.h"
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_IMAGE (16u * 1024u * 1024u)

typedef struct {
    int         pass;
    uint32_t    pc;
    M68KAsmSym *syms;
    int         nsyms, cap;
    uint8_t    *image;
    uint32_t    size;
    uint32_t    base;
    int         started;
    int         line;
    char        error[256];
    int         failed;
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

/* Identifiers may start with a dot but not contain one, so that size
 * suffixes (label.w, d1.l) stay separate. */
static int ident_start(int ch) { return isalpha(ch) || ch == '_' || ch == '.'; }
static int ident_char(int ch)  { return isalnum(ch) || ch == '_'; }

static const char *skipws(const char *s) { while (*s == ' ' || *s == '\t') s++; return s; }

static M68KAsmSym *find_sym(Ctx *c, const char *name, int len)
{
    for (int i = 0; i < c->nsyms; i++)
        if ((int)strlen(c->syms[i].name) == len && !strncmp(c->syms[i].name, name, (size_t)len))
            return &c->syms[i];
    return NULL;
}

static void define_sym(Ctx *c, const char *name, int len, uint32_t value)
{
    if (len >= 64) { fail(c, "symbol name too long"); return; }
    M68KAsmSym *s = find_sym(c, name, len);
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

/* Register numbers: 0-7 d0-d7, 8-15 a0-a7, 16 pc, 17 sr, 18 ccr, 19 usp. */
enum { R_PC = 16, R_SR = 17, R_CCR = 18, R_USP = 19 };

static int reg_word(const char *s, int len)
{
    if (len == 2 && (s[0] == 'd' || s[0] == 'D') && s[1] >= '0' && s[1] <= '7') return s[1] - '0';
    if (len == 2 && (s[0] == 'a' || s[0] == 'A') && s[1] >= '0' && s[1] <= '7') return 8 + s[1] - '0';
    if (len == 2 && !strncasecmp(s, "sp", 2)) return 15;
    if (len == 2 && !strncasecmp(s, "pc", 2)) return R_PC;
    if (len == 2 && !strncasecmp(s, "sr", 2)) return R_SR;
    if (len == 3 && !strncasecmp(s, "ccr", 3)) return R_CCR;
    if (len == 3 && !strncasecmp(s, "usp", 3)) return R_USP;
    return -1;
}

/* A register name at *ps (not followed by more identifier characters). */
static int parse_reg(const char **ps)
{
    const char *s = skipws(*ps), *b = s;
    if (!isalpha((unsigned char)*s)) return -1;
    while (ident_char((unsigned char)*s)) s++;
    int r = reg_word(b, (int)(s - b));
    if (r >= 0) *ps = s;
    return r;
}

/* ---- expressions ---- */

typedef struct {
    Ctx        *c;
    const char *s;
    int         err;
    int         undefined;
    char        undef_name[64];
} Expr;

static int64_t e_or(Expr *e);

static int digit_val(int ch)
{
    if (isdigit(ch)) return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return 99;
}

static int64_t e_number(Expr *e, const char *s, int radix)
{
    int64_t v = 0;
    if (digit_val((unsigned char)*s) >= radix) { e->err = 1; return 0; }
    while (digit_val((unsigned char)*s) < radix) {
        v = v * radix + digit_val((unsigned char)*s);
        if (v > 0xFFFFFFFFLL) { e->err = 1; return 0; }
        s++;
    }
    if (ident_char((unsigned char)*s)) { e->err = 1; return 0; }
    e->s = s;
    return v;
}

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
    if (*s == '$') return e_number(e, s + 1, 16);
    if (*s == '%') return e_number(e, s + 1, 2);
    if (isdigit((unsigned char)*s)) {
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) return e_number(e, s + 2, 16);
        if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) return e_number(e, s + 2, 2);
        return e_number(e, s, 10);
    }
    if (*s == '.' && !ident_char((unsigned char)s[1])) { e->s = s + 1; return e->c->pc; }
    if (ident_start((unsigned char)*s)) {
        const char *b = s++;
        while (ident_char((unsigned char)*s)) s++;
        int len = (int)(s - b);
        if (reg_word(b, len) >= 0) { e->err = 1; return 0; }
        e->s = s;
        M68KAsmSym *sym = find_sym(e->c, b, len);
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

/* ---- operands ---- */

/* Operand kinds; the order gives the bit used in the mode masks. */
enum {
    K_DN, K_AN, K_IND, K_POST, K_PRE, K_D16, K_IDX, K_ABSW, K_ABSL,
    K_PCD, K_PCX, K_IMM, K_SR, K_CCR, K_USP, K_LIST
};

#define B(k) (1u << (k))
#define M_ALL     0x0FFFu                       /* every effective address  */
#define M_DATA    (M_ALL & ~B(K_AN))
#define M_MEM     (M_ALL & ~(B(K_DN) | B(K_AN)))
#define M_ALT     0x01FFu                       /* no PC-relative, no #     */
#define M_DATAALT (M_ALT & ~B(K_AN))
#define M_MEMALT  (M_ALT & ~(B(K_DN) | B(K_AN)))
#define M_CTRL    (B(K_IND) | B(K_D16) | B(K_IDX) | B(K_ABSW) | B(K_ABSL) | B(K_PCD) | B(K_PCX))

typedef struct {
    int      kind;
    int      reg;        /* 0-7 for Dn/An/(An) forms                    */
    int      xreg;       /* index register 0-15                         */
    int      xlong;      /* index is .l                                 */
    int64_t  val;        /* displacement, address, immediate or target  */
    uint16_t list;       /* MOVEM mask, bit n = d0..d7 a0..a7           */
    int      undefined;
    char     undef_name[64];
} Op;

static int expr_into(Ctx *c, const char **ps, Op *o)
{
    int und = 0; char un[64];
    if (!parse_expr(c, ps, &o->val, &und, un)) return 0;
    if (und && !o->undefined) { o->undefined = 1; memcpy(o->undef_name, un, 64); }
    return 1;
}

/* Index register "dN", "aN", with optional .w / .l */
static int parse_index(const char **ps, Op *o)
{
    int r = parse_reg(ps);
    if (r < 0 || r > 15) return 0;
    const char *s = skipws(*ps);
    o->xreg = r;
    o->xlong = 0;
    if (s[0] == '.' && (s[1] == 'w' || s[1] == 'W') && !ident_char((unsigned char)s[2])) s += 2;
    else if (s[0] == '.' && (s[1] == 'l' || s[1] == 'L') && !ident_char((unsigned char)s[2])) { s += 2; o->xlong = 1; }
    *ps = s;
    return 1;
}

/* The inside of "( ... )" after an optional outside displacement:
 * "An", "pc", "An,Xn", "pc,Xn". */
static int parse_base(const char **ps, Op *o, int have_disp)
{
    const char *s = *ps;
    int r = parse_reg(&s);
    if (r != R_PC && (r < 8 || r > 15)) return 0;
    s = skipws(s);
    int idx = 0;
    if (*s == ',') {
        s++;
        if (!parse_index(&s, o)) return 0;
        idx = 1;
        s = skipws(s);
    }
    if (*s != ')') return 0;
    s++;
    if (r == R_PC) o->kind = idx ? K_PCX : K_PCD;
    else {
        o->reg = r - 8;
        o->kind = idx ? K_IDX : (have_disp ? K_D16 : K_IND);
    }
    *ps = s;
    return 1;
}

/* A MOVEM register list: d0-d3/a0/a2-a4. */
static int parse_list(const char *s, uint16_t *mask)
{
    uint16_t m = 0;
    for (;;) {
        int r1 = parse_reg(&s);
        if (r1 < 0 || r1 > 15) return 0;
        int r2 = r1;
        s = skipws(s);
        if (*s == '-') {
            s++;
            r2 = parse_reg(&s);
            if (r2 < 0 || r2 > 15 || r2 < r1) return 0;
            s = skipws(s);
        }
        for (int r = r1; r <= r2; r++) m |= (uint16_t)(1u << r);
        if (!*s) break;
        if (*s != '/') return 0;
        s++;
    }
    *mask = m;
    return 1;
}

static int parse_op(Ctx *c, const char *s, Op *o)
{
    memset(o, 0, sizeof *o);
    s = skipws(s);
    const char *t = s;
    int r = parse_reg(&t);
    if (r >= 0 && !*skipws(t)) {
        if (r < 8) { o->kind = K_DN; o->reg = r; }
        else if (r < 16) { o->kind = K_AN; o->reg = r - 8; }
        else if (r == R_SR) o->kind = K_SR;
        else if (r == R_CCR) o->kind = K_CCR;
        else if (r == R_USP) o->kind = K_USP;
        else return 0;
        return 1;
    }
    if (r >= 0 && r < 16 && parse_list(s, &o->list)) { o->kind = K_LIST; return 1; }
    if (*s == '#') {
        s++;
        if (!expr_into(c, &s, o) || *skipws(s)) return 0;
        o->kind = K_IMM;
        return 1;
    }
    if (s[0] == '-' && skipws(s + 1)[0] == '(') {
        t = skipws(s + 1) + 1;
        r = parse_reg(&t);
        t = skipws(t);
        if (r >= 8 && r < 16 && *t == ')' && !*skipws(t + 1)) {
            o->kind = K_PRE; o->reg = r - 8;
            return 1;
        }
    }
    if (*s == '(') {
        /* (An) (An)+ (An,Xn) (pc,Xn) (d,An) (d,An,Xn) (d,pc) (d,pc,Xn) */
        t = s + 1;
        if (parse_base(&t, o, 0)) {
            t = skipws(t);
            if (o->kind == K_IND && *t == '+') { o->kind = K_POST; t = skipws(t + 1); }
            if (o->kind == K_PCD) return 0;            /* "(pc)" alone */
            return *t == 0;
        }
        memset(o, 0, sizeof *o);
        t = s + 1;
        const char *u = t;
        if (expr_into(c, &u, o) && *skipws(u) == ',') {
            u = skipws(u) + 1;
            if (!parse_base(&u, o, 1)) return 0;
            return *skipws(u) == 0;
        }
        memset(o, 0, sizeof *o);   /* a bracketed expression: fall through */
    }
    if (!expr_into(c, &s, o)) return 0;
    s = skipws(s);
    if (!*s) { o->kind = K_ABSL; return 1; }
    if (s[0] == '.' && (s[1] == 'w' || s[1] == 'W') && !*skipws(s + 2)) { o->kind = K_ABSW; return 1; }
    if (s[0] == '.' && (s[1] == 'l' || s[1] == 'L') && !*skipws(s + 2)) { o->kind = K_ABSL; return 1; }
    if (*s == '(') {
        s++;
        if (!parse_base(&s, o, 1)) return 0;
        return *skipws(s) == 0;
    }
    return 0;
}

/* Split operands at top-level commas. */
static int split_ops(const char *args, char out[][128], int max)
{
    int n = 0, depth = 0;
    const char *b = args = skipws(args);
    if (!*args) return 0;
    for (const char *p = args;; p++) {
        if (*p == '(') depth++;
        else if (*p == ')') depth--;
        if ((*p == ',' && depth == 0) || !*p) {
            if (n == max) return -1;
            int len = (int)(p - b);
            if (len > 127) return -1;
            memcpy(out[n], b, (size_t)len);
            out[n][len] = 0;
            char *e = out[n] + len;
            while (e > out[n] && (e[-1] == ' ' || e[-1] == '\t')) *--e = 0;
            n++;
            if (!*p) break;
            b = p + 1;
        }
    }
    return n;
}

/* ---- encoding ---- */

typedef struct {
    Ctx      *c;
    uint32_t  pc;         /* address of the instruction */
    uint16_t  w[11];
    int       n;
} Enc;

static void put(Enc *e, uint32_t v) { if (e->n < 11) e->w[e->n++] = (uint16_t)v; }

static int pass2(Enc *e) { return e->c->pass == 2; }

static int need_defined(Enc *e, const Op *o)
{
    if (o->undefined && pass2(e)) { fail(e->c, "undefined symbol '%s'", o->undef_name); return 0; }
    return 1;
}

static int mode_ok(Enc *e, const Op *o, unsigned mask)
{
    if (o->kind >= 0 && o->kind <= K_IMM && (mask & B(o->kind))) return 1;
    fail(e->c, "addressing mode not allowed here");
    return 0;
}

static unsigned ea_bits(const Op *o)
{
    switch (o->kind) {
    case K_DN:   return 0u << 3 | (unsigned)o->reg;
    case K_AN:   return 1u << 3 | (unsigned)o->reg;
    case K_IND:  return 2u << 3 | (unsigned)o->reg;
    case K_POST: return 3u << 3 | (unsigned)o->reg;
    case K_PRE:  return 4u << 3 | (unsigned)o->reg;
    case K_D16:  return 5u << 3 | (unsigned)o->reg;
    case K_IDX:  return 6u << 3 | (unsigned)o->reg;
    case K_ABSW: return 7u << 3 | 0;
    case K_ABSL: return 7u << 3 | 1;
    case K_PCD:  return 7u << 3 | 2;
    case K_PCX:  return 7u << 3 | 3;
    default:     return 7u << 3 | 4;   /* K_IMM */
    }
}

static int range(Enc *e, int64_t v, int64_t lo, int64_t hi, const char *what)
{
    if (pass2(e) && (v < lo || v > hi)) { fail(e->c, "%s %lld out of range", what, (long long)v); return 0; }
    return 1;
}

/* Extension words of an effective address; sz is the operand size for #. */
static int ea_ext(Enc *e, const Op *o, int sz)
{
    if (!need_defined(e, o)) return 0;
    uint32_t here = e->pc + 2u * (uint32_t)e->n;
    int64_t v = o->val, d;
    switch (o->kind) {
    case K_D16:
        if (!range(e, v, -32768, 32767, "displacement")) return 0;
        put(e, (uint32_t)v);
        break;
    case K_IDX: case K_PCX:
        d = o->kind == K_PCX ? v - (int64_t)here : v;
        if (!range(e, d, -128, 127, "index displacement")) return 0;
        put(e, (uint32_t)(o->xreg >= 8 ? 0x8000 : 0) | (uint32_t)(o->xreg & 7) << 12 |
               (o->xlong ? 0x0800u : 0) | ((uint32_t)d & 0xFF));
        break;
    case K_ABSW:
        if (pass2(e) && !((v >= -32768 && v <= 32767) || (v >= 0xFF8000 && v <= 0xFFFFFF) ||
                          (v >= 0xFFFF8000LL && v <= 0xFFFFFFFFLL))) {
            fail(e->c, "address 0x%llx does not fit a short absolute", (long long)v);
            return 0;
        }
        put(e, (uint32_t)v);
        break;
    case K_ABSL:
        if (!range(e, v, -2147483648LL, 0xFFFFFFFFLL, "address")) return 0;
        put(e, (uint32_t)((uint64_t)v >> 16)); put(e, (uint32_t)v);
        break;
    case K_PCD:
        d = v - (int64_t)here;
        if (!range(e, d, -32768, 32767, "PC displacement")) return 0;
        put(e, (uint32_t)d);
        break;
    case K_IMM:
        if (sz == 1) { if (!range(e, v, -128, 255, "immediate")) return 0; put(e, (uint32_t)v & 0xFF); }
        else if (sz == 2) { if (!range(e, v, -32768, 65535, "immediate")) return 0; put(e, (uint32_t)v); }
        else { if (!range(e, v, -2147483648LL, 0xFFFFFFFFLL, "immediate")) return 0;
               put(e, (uint32_t)((uint64_t)v >> 16)); put(e, (uint32_t)v); }
        break;
    default:
        break;
    }
    return 1;
}

static unsigned ss(int sz) { return sz == 1 ? 0u : sz == 2 ? 1u : 2u; }

static const char *const conds[16] = {
    "t", "f", "hi", "ls", "cc", "cs", "ne", "eq", "vc", "vs", "pl", "mi", "ge", "lt", "gt", "le"
};

static int cond_code(const char *s, int len)
{
    if (len == 2 && !strncasecmp(s, "hs", 2)) return 4;
    if (len == 2 && !strncasecmp(s, "lo", 2)) return 5;
    for (int i = 0; i < 16; i++)
        if ((int)strlen(conds[i]) == len && !strncasecmp(conds[i], s, (size_t)len)) return i;
    return -1;
}

static int is(const char *m, const char *name) { return !strcasecmp(m, name); }

/* size: 0 none, 1 b, 2 w, 4 l, 3 s (short branch) */
static int sized(Enc *e, int *sz, int allowed, int dflt)
{
    if (*sz == 0) *sz = dflt;
    if (*sz == 3 || !(allowed & *sz)) { fail(e->c, "size not allowed here"); return 0; }
    return 1;
}

static int no_byte_an(Enc *e, const Op *o, int sz)
{
    if (sz == 1 && o->kind == K_AN) { fail(e->c, "byte size with an address register"); return 0; }
    return 1;
}

static int nops(Enc *e, int have, int want)
{
    if (have != want) { fail(e->c, "expected %d operand%s", want, want == 1 ? "" : "s"); return 0; }
    return 1;
}

static int branch_disp(Enc *e, const Op *o, int64_t *d)
{
    if (o->kind != K_ABSL) { fail(e->c, "branch needs a label"); return 0; }
    if (!need_defined(e, o)) return 0;
    if (pass2(e) && (o->val & 1)) { fail(e->c, "branch target 0x%llx is odd", (long long)o->val); return 0; }
    *d = o->val - (int64_t)(e->pc + 2);
    return 1;
}

/* Encode one instruction. Returns 1 on success. */
static int encode(Enc *e, const char *mnem, int sz, const char *args)
{
    Ctx *c = e->c;
    char txt[4][128];
    int n = split_ops(args, txt, 4);
    if (n < 0) { fail(c, "too many operands"); return 0; }
    Op op[4];
    for (int i = 0; i < 4; i++) { memset(&op[i], 0, sizeof op[i]); op[i].kind = -1; }
    for (int i = 0; i < n; i++)
        if (!parse_op(c, txt[i], &op[i])) { fail(c, "bad operand '%s'", txt[i]); return 0; }
    Op *a = &op[0], *b = &op[1];
    e->n = 0;
    int len = (int)strlen(mnem);

    /* ---- no operands ---- */
    static const struct { const char *m; uint16_t w; } plain[] = {
        { "nop", 0x4E71 }, { "reset", 0x4E70 }, { "rte", 0x4E73 }, { "rtr", 0x4E77 },
        { "rts", 0x4E75 }, { "trapv", 0x4E76 }, { "illegal", 0x4AFC }
    };
    for (unsigned i = 0; i < sizeof plain / sizeof plain[0]; i++)
        if (is(mnem, plain[i].m)) {
            if (sz) { fail(c, "size not allowed here"); return 0; }
            if (!nops(e, n, 0)) return 0;
            put(e, plain[i].w);
            return 1;
        }

    if (is(mnem, "stop")) {
        if (sz || !nops(e, n, 1) || a->kind != K_IMM) { fail(c, "stop needs #value"); return 0; }
        put(e, 0x4E72);
        return ea_ext(e, a, 2);
    }
    if (is(mnem, "trap")) {
        if (sz || !nops(e, n, 1) || a->kind != K_IMM) { fail(c, "trap needs #vector"); return 0; }
        if (!need_defined(e, a) || !range(e, a->val, 0, 15, "trap vector")) return 0;
        put(e, 0x4E40 | ((unsigned)a->val & 15));
        return 1;
    }

    /* ---- branches ---- */
    {
        int cc = -1;
        if (is(mnem, "bra")) cc = 0;
        else if (is(mnem, "bsr")) cc = 1;
        else if ((mnem[0] == 'b' || mnem[0] == 'B') && len >= 3) {
            int k = cond_code(mnem + 1, len - 1);
            if (k >= 2) cc = k;
        }
        if (cc >= 0) {
            if (!nops(e, n, 1)) return 0;
            int64_t d;
            if (!branch_disp(e, a, &d)) return 0;
            if (sz == 3 || sz == 1) {
                if (pass2(e) && (d == 0 || d < -128 || d > 127)) {
                    fail(c, d == 0 ? "short branch to the next instruction (use a word branch)" : "short branch out of range");
                    return 0;
                }
                put(e, 0x6000u | (unsigned)cc << 8 | ((unsigned)d & 0xFF));
            } else if (sz == 0 || sz == 2) {
                if (!range(e, d, -32768, 32767, "branch displacement")) return 0;
                put(e, 0x6000u | (unsigned)cc << 8);
                put(e, (uint32_t)d);
            } else { fail(c, "size not allowed here"); return 0; }
            return 1;
        }
    }
    if ((mnem[0] == 'd' || mnem[0] == 'D') && (mnem[1] == 'b' || mnem[1] == 'B') && len >= 3) {
        int cc = is(mnem, "dbra") ? 1 : cond_code(mnem + 2, len - 2);
        if (cc >= 0) {
            if ((sz && sz != 2) || !nops(e, n, 2) || a->kind != K_DN) { fail(c, "db%s needs Dn,label", conds[cc < 0 ? 0 : cc]); return 0; }
            int64_t d;
            if (!branch_disp(e, b, &d) || !range(e, d, -32768, 32767, "branch displacement")) return 0;
            put(e, 0x50C8u | (unsigned)cc << 8 | (unsigned)a->reg);
            put(e, (uint32_t)d);
            return 1;
        }
    }
    if ((mnem[0] == 's' || mnem[0] == 'S') && len >= 2 && !is(mnem, "sub") && !is(mnem, "swap") &&
        !is(mnem, "stop") && !is(mnem, "sbcd") && !is(mnem, "subq") && !is(mnem, "suba") &&
        !is(mnem, "subi") && !is(mnem, "subx")) {
        int cc = cond_code(mnem + 1, len - 1);
        if (cc >= 0) {
            if (!sized(e, &sz, 1, 1) || !nops(e, n, 1) || !mode_ok(e, a, M_DATAALT)) return 0;
            put(e, 0x50C0u | (unsigned)cc << 8 | ea_bits(a));
            return ea_ext(e, a, 1);
        }
    }

    /* ---- moves ---- */
    if (is(mnem, "moveq")) {
        if (!sized(e, &sz, 4, 4) || !nops(e, n, 2) || a->kind != K_IMM || b->kind != K_DN) { fail(c, "moveq needs #value,Dn"); return 0; }
        if (!need_defined(e, a) || !range(e, a->val, -128, 255, "moveq value")) return 0;
        put(e, 0x7000u | (unsigned)b->reg << 9 | ((unsigned)a->val & 0xFF));
        return 1;
    }
    if (is(mnem, "move") || is(mnem, "movea")) {
        if (!nops(e, n, 2)) return 0;
        if (b->kind == K_SR || b->kind == K_CCR) {
            if (!sized(e, &sz, 2, 2) || !mode_ok(e, a, M_DATA)) return 0;
            put(e, (b->kind == K_SR ? 0x46C0u : 0x44C0u) | ea_bits(a));
            return ea_ext(e, a, 2);
        }
        if (a->kind == K_SR) {
            if (!sized(e, &sz, 2, 2) || !mode_ok(e, b, M_DATAALT)) return 0;
            put(e, 0x40C0u | ea_bits(b));
            return ea_ext(e, b, 2);
        }
        if (a->kind == K_USP || b->kind == K_USP) {
            if (!sized(e, &sz, 4, 4)) return 0;
            if (a->kind == K_USP && b->kind == K_AN) put(e, 0x4E68u | (unsigned)b->reg);
            else if (b->kind == K_USP && a->kind == K_AN) put(e, 0x4E60u | (unsigned)a->reg);
            else { fail(c, "move usp needs an address register"); return 0; }
            return 1;
        }
        if (is(mnem, "movea") && b->kind != K_AN) { fail(c, "movea needs An as destination"); return 0; }
        if (b->kind == K_AN) { if (!sized(e, &sz, 6, 2)) return 0; }
        else if (!sized(e, &sz, 7, 2)) return 0;
        if (!mode_ok(e, a, M_ALL) || !no_byte_an(e, a, sz)) return 0;
        if (b->kind != K_AN && !mode_ok(e, b, M_DATAALT)) return 0;
        unsigned size = sz == 1 ? 1u : sz == 2 ? 3u : 2u;
        unsigned dst = ea_bits(b);
        put(e, size << 12 | (dst & 7) << 9 | (dst >> 3) << 6 | ea_bits(a));
        if (!ea_ext(e, a, sz)) return 0;
        return ea_ext(e, b, sz);
    }
    if (is(mnem, "movem")) {
        if (!sized(e, &sz, 6, 2) || !nops(e, n, 2)) return 0;
        int to_mem;
        Op *list, *mem;
        if ((a->kind == K_LIST || a->kind == K_DN || a->kind == K_AN) && b->kind > K_AN) { to_mem = 1; list = a; mem = b; }
        else if ((b->kind == K_LIST || b->kind == K_DN || b->kind == K_AN) && a->kind > K_AN) { to_mem = 0; list = b; mem = a; }
        else { fail(c, "movem needs a register list and memory"); return 0; }
        uint16_t m = list->kind == K_LIST ? list->list
                   : (uint16_t)(1u << (list->kind == K_AN ? 8 + list->reg : list->reg));
        unsigned allowed = to_mem ? (M_CTRL & M_ALT) | B(K_PRE) : M_CTRL | B(K_POST);
        if (!mode_ok(e, mem, allowed)) return 0;
        if (mem->kind == K_PRE) {          /* bit 0 = a7 ... bit 15 = d0 */
            uint16_t r = 0;
            for (int i = 0; i < 16; i++) if (m & (1u << i)) r |= (uint16_t)(1u << (15 - i));
            m = r;
        }
        put(e, 0x4880u | (to_mem ? 0u : 0x400u) | (sz == 4 ? 0x40u : 0u) | ea_bits(mem));
        put(e, m);
        return ea_ext(e, mem, sz);
    }
    if (is(mnem, "movep")) {
        if (!sized(e, &sz, 6, 2) || !nops(e, n, 2)) return 0;
        Op *mem; int dn; unsigned mode;
        if (a->kind == K_DN && (b->kind == K_D16 || b->kind == K_IND)) { dn = a->reg; mem = b; mode = sz == 2 ? 6 : 7; }
        else if (b->kind == K_DN && (a->kind == K_D16 || a->kind == K_IND)) { dn = b->reg; mem = a; mode = sz == 2 ? 4 : 5; }
        else { fail(c, "movep needs Dn and (d,An)"); return 0; }
        if (!need_defined(e, mem) || !range(e, mem->val, -32768, 32767, "displacement")) return 0;
        put(e, 0x0008u | (unsigned)dn << 9 | mode << 6 | (unsigned)mem->reg);
        put(e, mem->kind == K_D16 ? (uint32_t)mem->val : 0);
        return 1;
    }

    /* ---- one control-address operand ---- */
    if (is(mnem, "lea")) {
        if (!sized(e, &sz, 4, 4) || !nops(e, n, 2) || !mode_ok(e, a, M_CTRL) || b->kind != K_AN) { fail(c, "lea needs <ea>,An"); return 0; }
        put(e, 0x41C0u | (unsigned)b->reg << 9 | ea_bits(a));
        return ea_ext(e, a, 4);
    }
    if (is(mnem, "pea") || is(mnem, "jmp") || is(mnem, "jsr")) {
        if (is(mnem, "pea")) { if (!sized(e, &sz, 4, 4)) return 0; }
        else if (sz) { fail(c, "size not allowed here"); return 0; }
        if (!nops(e, n, 1) || !mode_ok(e, a, M_CTRL)) return 0;
        put(e, (is(mnem, "pea") ? 0x4840u : is(mnem, "jmp") ? 0x4EC0u : 0x4E80u) | ea_bits(a));
        return ea_ext(e, a, 4);
    }

    /* ---- one data-alterable operand ---- */
    {
        static const struct { const char *m; uint16_t w; int sizes; } one[] = {
            { "clr", 0x4200, 7 }, { "neg", 0x4400, 7 }, { "negx", 0x4000, 7 }, { "not", 0x4600, 7 },
            { "tst", 0x4A00, 7 }, { "nbcd", 0x4800, 1 }, { "tas", 0x4AC0, 1 }
        };
        for (unsigned i = 0; i < sizeof one / sizeof one[0]; i++)
            if (is(mnem, one[i].m)) {
                if (!sized(e, &sz, one[i].sizes, one[i].sizes == 1 ? 1 : 2) || !nops(e, n, 1) ||
                    !mode_ok(e, a, M_DATAALT)) return 0;
                unsigned w = one[i].w | ea_bits(a);
                if (one[i].sizes == 7) w |= ss(sz) << 6;
                put(e, w);
                return ea_ext(e, a, sz);
            }
    }

    /* ---- register-only ---- */
    if (is(mnem, "swap")) {
        if (!sized(e, &sz, 2, 2) || !nops(e, n, 1) || a->kind != K_DN) { fail(c, "swap needs Dn"); return 0; }
        put(e, 0x4840u | (unsigned)a->reg);
        return 1;
    }
    if (is(mnem, "ext")) {
        if (!sized(e, &sz, 6, 2) || !nops(e, n, 1) || a->kind != K_DN) { fail(c, "ext needs Dn"); return 0; }
        put(e, (sz == 2 ? 0x4880u : 0x48C0u) | (unsigned)a->reg);
        return 1;
    }
    if (is(mnem, "link")) {
        if (!sized(e, &sz, 2, 2) || !nops(e, n, 2) || a->kind != K_AN || b->kind != K_IMM) { fail(c, "link needs An,#displacement"); return 0; }
        if (!need_defined(e, b) || !range(e, b->val, -32768, 32767, "displacement")) return 0;
        put(e, 0x4E50u | (unsigned)a->reg);
        put(e, (uint32_t)b->val);
        return 1;
    }
    if (is(mnem, "unlk")) {
        if (sz || !nops(e, n, 1) || a->kind != K_AN) { fail(c, "unlk needs An"); return 0; }
        put(e, 0x4E58u | (unsigned)a->reg);
        return 1;
    }
    if (is(mnem, "exg")) {
        if (!sized(e, &sz, 4, 4) || !nops(e, n, 2)) return 0;
        if (a->kind == K_DN && b->kind == K_DN) put(e, 0xC140u | (unsigned)a->reg << 9 | (unsigned)b->reg);
        else if (a->kind == K_AN && b->kind == K_AN) put(e, 0xC148u | (unsigned)a->reg << 9 | (unsigned)b->reg);
        else if (a->kind == K_DN && b->kind == K_AN) put(e, 0xC188u | (unsigned)a->reg << 9 | (unsigned)b->reg);
        else if (a->kind == K_AN && b->kind == K_DN) put(e, 0xC188u | (unsigned)b->reg << 9 | (unsigned)a->reg);
        else { fail(c, "exg needs two registers"); return 0; }
        return 1;
    }

    /* ---- <data>,Dn word operations ---- */
    {
        static const struct { const char *m; uint16_t w; } wd[] = {
            { "chk", 0x4180 }, { "divu", 0x80C0 }, { "divs", 0x81C0 }, { "mulu", 0xC0C0 }, { "muls", 0xC1C0 }
        };
        for (unsigned i = 0; i < sizeof wd / sizeof wd[0]; i++)
            if (is(mnem, wd[i].m)) {
                if (!sized(e, &sz, 2, 2) || !nops(e, n, 2) || !mode_ok(e, a, M_DATA) || b->kind != K_DN) {
                    fail(c, "%s needs <ea>,Dn", wd[i].m); return 0;
                }
                put(e, wd[i].w | (unsigned)b->reg << 9 | ea_bits(a));
                return ea_ext(e, a, 2);
            }
    }

    /* ---- immediate to <ea> ---- */
    {
        static const struct { const char *m; uint16_t w; int ccr_sr; } im[] = {
            { "ori", 0x0000, 1 }, { "andi", 0x0200, 1 }, { "subi", 0x0400, 0 }, { "addi", 0x0600, 0 },
            { "eori", 0x0A00, 1 }, { "cmpi", 0x0C00, 0 }
        };
        for (unsigned i = 0; i < sizeof im / sizeof im[0]; i++)
            if (is(mnem, im[i].m)) {
                if (!nops(e, n, 2) || a->kind != K_IMM) { fail(c, "%s needs #value,<ea>", im[i].m); return 0; }
                if (im[i].ccr_sr && (b->kind == K_CCR || b->kind == K_SR)) {
                    int s2 = b->kind == K_CCR ? 1 : 2;
                    if (!sized(e, &sz, s2, s2)) return 0;
                    put(e, im[i].w | (b->kind == K_CCR ? 0x003Cu : 0x007Cu));
                    return ea_ext(e, a, s2);
                }
                if (!sized(e, &sz, 7, 2) || !mode_ok(e, b, M_DATAALT)) return 0;
                put(e, im[i].w | ss(sz) << 6 | ea_bits(b));
                if (!ea_ext(e, a, sz)) return 0;
                return ea_ext(e, b, sz);
            }
    }
    if (is(mnem, "addq") || is(mnem, "subq")) {
        if (!sized(e, &sz, 7, 2) || !nops(e, n, 2) || a->kind != K_IMM) { fail(c, "%s needs #1-8,<ea>", mnem); return 0; }
        if (!mode_ok(e, b, M_ALT) || !no_byte_an(e, b, sz)) return 0;
        if (!need_defined(e, a) || !range(e, a->val, 1, 8, "quick value")) return 0;
        put(e, (is(mnem, "addq") ? 0x5000u : 0x5100u) | ((unsigned)a->val & 7) << 9 | ss(sz) << 6 | ea_bits(b));
        return ea_ext(e, b, sz);
    }

    /* ---- two-operand arithmetic and logic ---- */
    {
        static const struct { const char *m; uint16_t w; int kind; } ar[] = {
            /* kind: 0 add/sub, 1 and/or, 2 cmp, 3 eor, 4 adda/suba/cmpa */
            { "add", 0xD000, 0 }, { "sub", 0x9000, 0 }, { "and", 0xC000, 1 }, { "or", 0x8000, 1 },
            { "cmp", 0xB000, 2 }, { "eor", 0xB000, 3 },
            { "adda", 0xD000, 4 }, { "suba", 0x9000, 4 }, { "cmpa", 0xB000, 4 }
        };
        for (unsigned i = 0; i < sizeof ar / sizeof ar[0]; i++) {
            if (!is(mnem, ar[i].m)) continue;
            if (!nops(e, n, 2)) return 0;
            int k = ar[i].kind;
            if (k == 4 && b->kind != K_AN) { fail(c, "%s needs An as destination", mnem); return 0; }
            if ((k == 0 || k == 2) && b->kind == K_AN) k = 4;
            if (k == 4) {
                if (!sized(e, &sz, 6, 2) || !mode_ok(e, a, M_ALL)) return 0;
                put(e, ar[i].w | (unsigned)b->reg << 9 | (sz == 4 ? 0x1C0u : 0x0C0u) | ea_bits(a));
                return ea_ext(e, a, sz);
            }
            if (!sized(e, &sz, 7, 2)) return 0;
            if (k != 3 && b->kind == K_DN) {      /* <ea>,Dn */
                if (!mode_ok(e, a, k == 1 ? M_DATA : M_ALL) || !no_byte_an(e, a, sz)) return 0;
                put(e, ar[i].w | (unsigned)b->reg << 9 | ss(sz) << 6 | ea_bits(a));
                return ea_ext(e, a, sz);
            }
            if (k != 2 && a->kind == K_DN) {      /* Dn,<ea> */
                if (!mode_ok(e, b, k == 3 ? M_DATAALT : M_MEMALT)) return 0;
                put(e, ar[i].w | (unsigned)a->reg << 9 | 0x100u | ss(sz) << 6 | ea_bits(b));
                return ea_ext(e, b, sz);
            }
            fail(c, "%s needs a data register operand", mnem);
            return 0;
        }
    }

    /* ---- register/predecrement pairs ---- */
    {
        static const struct { const char *m; uint16_t w; int sized; } xp[] = {
            { "addx", 0xD100, 1 }, { "subx", 0x9100, 1 }, { "abcd", 0xC100, 0 }, { "sbcd", 0x8100, 0 }
        };
        for (unsigned i = 0; i < sizeof xp / sizeof xp[0]; i++)
            if (is(mnem, xp[i].m)) {
                if (!sized(e, &sz, xp[i].sized ? 7 : 1, xp[i].sized ? 2 : 1) || !nops(e, n, 2)) return 0;
                unsigned rm;
                if (a->kind == K_DN && b->kind == K_DN) rm = 0;
                else if (a->kind == K_PRE && b->kind == K_PRE) rm = 8;
                else { fail(c, "%s needs Dy,Dx or -(Ay),-(Ax)", xp[i].m); return 0; }
                put(e, xp[i].w | (unsigned)b->reg << 9 | (xp[i].sized ? ss(sz) << 6 : 0) | rm | (unsigned)a->reg);
                return 1;
            }
    }
    if (is(mnem, "cmpm")) {
        if (!sized(e, &sz, 7, 2) || !nops(e, n, 2) || a->kind != K_POST || b->kind != K_POST) { fail(c, "cmpm needs (Ay)+,(Ax)+"); return 0; }
        put(e, 0xB108u | (unsigned)b->reg << 9 | ss(sz) << 6 | (unsigned)a->reg);
        return 1;
    }

    /* ---- shifts and rotates ---- */
    {
        static const char *const sh[8] = { "asr", "asl", "lsr", "lsl", "roxr", "roxl", "ror", "rol" };
        for (unsigned i = 0; i < 8; i++) {
            if (!is(mnem, sh[i])) continue;
            unsigned type = i >> 1, left = i & 1;
            if (n == 1 && a->kind != K_DN) {      /* memory, by one */
                if (!sized(e, &sz, 2, 2) || !mode_ok(e, a, M_MEMALT)) return 0;
                put(e, 0xE0C0u | type << 9 | left << 8 | ea_bits(a));
                return ea_ext(e, a, 2);
            }
            if (!sized(e, &sz, 7, 2)) return 0;
            if (n == 1) {                         /* "asl d0" = "asl #1,d0" */
                put(e, 0xE000u | 1u << 9 | left << 8 | ss(sz) << 6 | type << 3 | (unsigned)a->reg);
                return 1;
            }
            if (!nops(e, n, 2) || b->kind != K_DN) { fail(c, "%s needs #n,Dy or Dx,Dy", mnem); return 0; }
            if (a->kind == K_IMM) {
                if (!need_defined(e, a) || !range(e, a->val, 1, 8, "shift count")) return 0;
                put(e, 0xE000u | ((unsigned)a->val & 7) << 9 | left << 8 | ss(sz) << 6 | type << 3 | (unsigned)b->reg);
            } else if (a->kind == K_DN) {
                put(e, 0xE020u | (unsigned)a->reg << 9 | left << 8 | ss(sz) << 6 | type << 3 | (unsigned)b->reg);
            } else { fail(c, "%s needs #n,Dy or Dx,Dy", mnem); return 0; }
            return 1;
        }
    }

    /* ---- bit operations ---- */
    {
        static const char *const bo[4] = { "btst", "bchg", "bclr", "bset" };
        for (unsigned i = 0; i < 4; i++) {
            if (!is(mnem, bo[i])) continue;
            if (!nops(e, n, 2)) return 0;
            if (b->kind == K_DN) { if (!sized(e, &sz, 4, 4)) return 0; }
            else if (!sized(e, &sz, 1, 1)) return 0;
            unsigned mask = i == 0 ? M_DATA : M_DATAALT;
            if (a->kind == K_DN) {
                if (!mode_ok(e, b, mask)) return 0;
                put(e, 0x0100u | (unsigned)a->reg << 9 | i << 6 | ea_bits(b));
                return ea_ext(e, b, 1);
            }
            if (a->kind == K_IMM) {
                if (!mode_ok(e, b, mask & ~B(K_IMM))) return 0;
                if (!need_defined(e, a) || !range(e, a->val, 0, 255, "bit number")) return 0;
                put(e, 0x0800u | i << 6 | ea_bits(b));
                put(e, (uint32_t)a->val & 0xFF);
                return ea_ext(e, b, 1);
            }
            fail(c, "%s needs Dn or #bit as the first operand", mnem);
            return 0;
        }
    }

    fail(c, "unknown mnemonic '%s'", mnem);
    return 0;
}

/* Split "move.w" into "move" and a size. Returns 0 on a bad suffix. */
static int split_mnem(Ctx *c, const char *mn, int mlen, char *base, int *sz)
{
    if (mlen > 15) { fail(c, "unknown mnemonic '%.*s'", mlen, mn); return 0; }
    memcpy(base, mn, (size_t)mlen);
    base[mlen] = 0;
    *sz = 0;
    char *dot = strchr(base, '.');
    if (dot) {
        *dot = 0;
        const char *s = dot + 1;
        if (!strcasecmp(s, "b")) *sz = 1;
        else if (!strcasecmp(s, "w")) *sz = 2;
        else if (!strcasecmp(s, "l")) *sz = 4;
        else if (!strcasecmp(s, "s")) *sz = 3;
        else { fail(c, "bad size suffix '.%s'", s); return 0; }
    }
    return 1;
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
    if (size > 1 && (c->pc & 1)) { fail(c, "misaligned .%s", size == 2 ? "word" : "long"); return; }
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

static int dir_is(const char *mn, int mlen, const char *name)
{
    return (int)strlen(name) == mlen && !strncasecmp(mn, name, (size_t)mlen);
}

static void do_line(Ctx *c, char *line)
{
    char *semi = strchr(line, ';');
    if (semi) *semi = 0;
    char *s = (char *)skipws(line);
    if (*s == '*') return;

    for (;;) {
        char *p = s;
        if (!ident_start((unsigned char)*p)) break;
        p++;
        while (ident_char((unsigned char)*p)) p++;
        if (*p != ':') break;
        if (reg_word(s, (int)(p - s)) >= 0) { fail(c, "label uses a register name"); return; }
        define_sym(c, s, (int)(p - s), c->pc);
        c->started = 1;
        s = (char *)skipws(p + 1);
    }
    if (!*s) return;

    char *mn = s;
    while (*s && *s != ' ' && *s != '\t') s++;
    int mlen = (int)(s - mn);
    const char *args = skipws(s);
    char *end = (char *)args + strlen(args);
    while (end > args && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r')) *--end = 0;

    if (mn[0] == '.') {
        int64_t v;
        if (dir_is(mn, mlen, ".base")) {
            if (const_expr(c, args, &v, ".base")) {
                if (c->started) fail(c, ".base must come before any label, code or data");
                else if (v < 0 || v > 0xFFFFFFFFLL || (v & 1)) fail(c, ".base must be an even address");
                else c->pc = c->base = (uint32_t)v;
            }
            return;
        }
        c->started = 1;
        if (dir_is(mn, mlen, ".org")) {
            if (const_expr(c, args, &v, ".org")) {
                if (v < (int64_t)c->base || v - (int64_t)c->base >= MAX_IMAGE) fail(c, ".org out of range");
                else c->pc = (uint32_t)v;
            }
        } else if (dir_is(mn, mlen, ".byte")) data_list(c, args, 1);
        else if (dir_is(mn, mlen, ".word")) data_list(c, args, 2);
        else if (dir_is(mn, mlen, ".long")) data_list(c, args, 4);
        else if (dir_is(mn, mlen, ".even")) { if (*args) fail(c, "junk after .even"); else advance(c, c->pc & 1); }
        else if (dir_is(mn, mlen, ".space")) {
            if (const_expr(c, args, &v, ".space")) {
                if (v < 0 || v > MAX_IMAGE) fail(c, ".space size out of range");
                else advance(c, (uint32_t)v);
            }
        } else if (dir_is(mn, mlen, ".align")) {
            if (const_expr(c, args, &v, ".align")) {
                if (v <= 0 || (v & (v - 1)) || v > 4096) fail(c, ".align needs a power of two");
                else advance(c, (uint32_t)((v - (c->pc % v)) % v));
            }
        } else if (dir_is(mn, mlen, ".equ")) {
            const char *p = args;
            if (!ident_start((unsigned char)*p)) { fail(c, ".equ needs a name"); return; }
            const char *nb = p++;
            while (ident_char((unsigned char)*p)) p++;
            int nl = (int)(p - nb);
            p = skipws(p);
            if (*p != ',') { fail(c, ".equ needs name,value"); return; }
            p++;
            int und; char un[64];
            if (!parse_expr(c, &p, &v, &und, un) || *skipws(p)) { fail(c, "bad expression in .equ"); return; }
            if (und && c->pass == 2) { fail(c, "undefined symbol '%s'", un); return; }
            if (reg_word(nb, nl) >= 0) { fail(c, ".equ name is a register name"); return; }
            if (c->pass == 1 && find_sym(c, nb, nl)) { fail(c, "duplicate symbol '%.*s'", nl, nb); return; }
            define_sym(c, nb, nl, (uint32_t)v);
        } else {
            fail(c, "unknown directive '%.*s'", mlen, mn);
        }
        return;
    }

    c->started = 1;
    if (c->pc & 1) { fail(c, "instruction at odd address 0x%x", c->pc); return; }
    char base[16];
    int sz;
    if (!split_mnem(c, mn, mlen, base, &sz)) return;
    Enc e = { c, c->pc, {0}, 0 };
    if (!encode(&e, base, sz, args)) return;
    for (int i = 0; i < e.n; i++) {
        emit_byte(c, c->pc, (uint8_t)(e.w[i] >> 8));
        emit_byte(c, c->pc + 1, (uint8_t)e.w[i]);
        c->pc += 2;
    }
}

int m68kasm_assemble(const char *src, M68KAsmOut *out)
{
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

void m68kasm_free(M68KAsmOut *out)
{
    free(out->image);
    free(out->syms);
    memset(out, 0, sizeof *out);
}

int m68kasm_symbol(const M68KAsmOut *out, const char *name, uint32_t *value)
{
    for (int i = 0; i < out->nsyms; i++)
        if (!strcmp(out->syms[i].name, name)) { *value = out->syms[i].value; return 1; }
    return 0;
}

int m68kasm_one(const char *text, uint32_t pc, uint16_t *words, char *err, int errlen)
{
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
    char *args = (char *)skipws(s);
    char *end = args + strlen(args);
    while (end > args && (end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
    char base[16];
    int sz;
    Enc e = { &c, pc, {0}, 0 };
    int ok = split_mnem(&c, mn, mlen, base, &sz) && encode(&e, base, sz, args);
    if (!ok) {
        if (err) snprintf(err, (size_t)errlen, "%s", c.error);
        return -1;
    }
    memcpy(words, e.w, (size_t)e.n * sizeof *words);
    return e.n;
}
