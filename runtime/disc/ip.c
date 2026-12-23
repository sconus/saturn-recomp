/* IP.BIN system ID. See ip.h. */
#include "ip.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

static int fail(char *err, int errlen, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, (size_t)errlen, fmt, ap);
    va_end(ap);
    return -1;
}

static void text(char *out, const uint8_t *p, int n)
{
    memcpy(out, p, (size_t)n);
    out[n] = 0;
    for (int i = n - 1; i >= 0 && out[i] == ' '; i--) out[i] = 0;   /* padding */
}

/* high work RAM address, with or without the cache-through bit */
static int hwram_addr(uint32_t a, uint32_t lo, uint32_t hi)
{
    uint32_t top = a & 0xF8000000u;
    if (top != 0 && top != 0x20000000u) return 0;
    a &= 0x07FFFFFFu;
    return a >= lo && a <= hi;
}

int ip_parse(const uint8_t *s, IpInfo *ip, char *err, int errlen)
{
    memset(ip, 0, sizeof *ip);
    if (memcmp(s, "SEGA SEGASATURN ", 16)) return fail(err, errlen, "IP.BIN: hardware ID is not \"SEGA SEGASATURN \"");
    /* the text fields (0x4A-0x4F and 0xD0-0xDF are not fields) */
    for (int i = 0; i < 0xD0; i++)
        if ((i < 0x4A || i >= 0x50) && (s[i] < 0x20 || s[i] > 0x7E))
            return fail(err, errlen, "IP.BIN: byte 0x%02x of the text fields is not printable", i);
    text(ip->hardware, s + 0x00, 16);
    text(ip->maker, s + 0x10, 16);
    text(ip->product, s + 0x20, 10);
    text(ip->version, s + 0x2A, 6);
    text(ip->date, s + 0x30, 8);
    text(ip->device, s + 0x38, 8);
    text(ip->areas, s + 0x40, 10);
    text(ip->peripherals, s + 0x50, 16);
    text(ip->title, s + 0x60, 112);
    ip->ip_size = be32(s + 0xE0);
    ip->stack_m = be32(s + 0xE8);
    ip->stack_s = be32(s + 0xEC);
    ip->first_addr = be32(s + 0xF0);
    ip->first_size = be32(s + 0xF4);

    /* IP.BIN is the 0x100-byte header, the 0xD00-byte security code,
     * one 0x20-byte area code per area letter, then the program's own
     * code (AIP). Sega's manuals ask for 0x1000-0x8000, but discs made
     * with a smaller IP.BIN that still holds all of that exist (the
     * Pong homebrew of 2003: 8 areas, size 0xF0C), so the real
     * minimum is what the area codes need. */
    unsigned areas = 0;
    for (int i = 0; i < 10; i++) if (s[0x40 + i] != ' ') areas++;
    uint32_t min_size = 0xE00u + 0x20u * (areas ? areas : 1);
    if (ip->ip_size < min_size || ip->ip_size > 0x8000 || (ip->ip_size & 3))
        return fail(err, errlen, "IP.BIN: IP size 0x%x is not 0x%x-0x8000 and a multiple of 4", ip->ip_size, min_size);
    if (ip->stack_m && ((ip->stack_m & 3) || !hwram_addr(ip->stack_m, 0x06000000u + 4, IP_HWRAM_END)))
        return fail(err, errlen, "IP.BIN: master stack 0x%08x is not a long-aligned address in high work RAM", ip->stack_m);
    if (ip->stack_s && ((ip->stack_s & 3) || !hwram_addr(ip->stack_s, 0x06000000u + 4, IP_HWRAM_END)))
        return fail(err, errlen, "IP.BIN: slave stack 0x%08x is not a long-aligned address in high work RAM", ip->stack_s);
    if (!ip->first_addr)
        return fail(err, errlen, "IP.BIN: first-read address is 0 (nothing to run)");
    /* it may lie inside IP.BIN: Virtua Fighter, Virtua Cop and Sega Rally
     * give IP.BIN 0x8000 bytes and load the program over its tail, which
     * has done its work by then (plans/23) */
    if ((ip->first_addr & 3) || !hwram_addr(ip->first_addr, IP_LOAD_ADDR, IP_HWRAM_END - 4))
        return fail(err, errlen, "IP.BIN: first-read address 0x%08x is not long-aligned in 0x%08x-0x%08x",
                    ip->first_addr, IP_LOAD_ADDR, IP_HWRAM_END - 4);
    if (ip->first_size & 3)
        return fail(err, errlen, "IP.BIN: first-read size 0x%x is not a multiple of 4", ip->first_size);
    return 0;
}

uint32_t ip_stack_m(const IpInfo *ip) { return ip->stack_m ? ip->stack_m : IP_DEFAULT_STACK_M; }
uint32_t ip_stack_s(const IpInfo *ip) { return ip->stack_s ? ip->stack_s : IP_DEFAULT_STACK_S; }
