/* CD-ROM sector layout, EDC and parity. See cdsector.h. */
#include "cdsector.h"
#include <string.h>

uint8_t  cd_bcd(unsigned v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }
unsigned cd_unbcd(uint8_t b) { return (b >> 4) * 10u + (b & 15u); }

uint32_t cd_edc(const uint8_t *p, uint32_t n)
{
    /* reflected form of 0x8001801B */
    uint32_t c = 0;
    for (uint32_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ ((c & 1u) ? 0xD8018001u : 0u);
    }
    return c;
}

/* multiply by alpha (x) in GF(2^8) with x^8 + x^4 + x^3 + x^2 + 1 */
static uint8_t gf_x(uint8_t a) { return (uint8_t)((a << 1) ^ ((a & 0x80u) ? 0x1Du : 0u)); }

/* the y with y + alpha*y = v */
static uint8_t gf_div_1x(uint8_t v)
{
    static uint8_t inv[256];
    static int ready;
    if (!ready) {
        for (unsigned y = 0; y < 256; y++) inv[(uint8_t)(y ^ gf_x((uint8_t)y))] = (uint8_t)y;
        ready = 1;
    }
    return inv[v];
}

/* One family of codewords: vector m takes `minor` bytes starting at
 * (m / 2) * mult + (m & 1), stepping by inc (mod major * minor); the
 * two parity bytes go to dst[m] and dst[m + major]. The parity makes
 * the sum of the vector's bytes and the sum weighted by alpha^(len-1-k)
 * both zero. */
static void ecc_family(const uint8_t *src, uint32_t major, uint32_t minor, uint32_t mult, uint32_t inc, uint8_t *dst)
{
    uint32_t size = major * minor;
    for (uint32_t m = 0; m < major; m++) {
        uint32_t idx = (m >> 1) * mult + (m & 1u);
        uint8_t a = 0, b = 0;
        for (uint32_t k = 0; k < minor; k++) {
            uint8_t v = src[idx];
            idx += inc;
            if (idx >= size) idx -= size;
            a = gf_x((uint8_t)(a ^ v));
            b ^= v;
        }
        uint8_t p0 = gf_div_1x((uint8_t)(gf_x(a) ^ b));
        dst[m] = p0;
        dst[m + major] = (uint8_t)(p0 ^ b);
    }
}

void cd_ecc(uint8_t raw[CD_RAW])
{
    uint8_t keep[4];
    int mode2 = raw[15] == 2;
    if (mode2) { memcpy(keep, raw + 12, 4); memset(raw + 12, 0, 4); }
    ecc_family(raw + 12, 86, 24, 2, 86, raw + 2076);
    ecc_family(raw + 12, 52, 43, 86, 88, raw + 2248);
    if (mode2) memcpy(raw + 12, keep, 4);
}

static void put_edc(uint8_t *p, uint32_t e)
{
    p[0] = (uint8_t)e; p[1] = (uint8_t)(e >> 8); p[2] = (uint8_t)(e >> 16); p[3] = (uint8_t)(e >> 24);
}

void cd_build_sector(uint8_t raw[CD_RAW], uint32_t fad, int mode, const uint8_t subh[4], const uint8_t *data)
{
    memset(raw, 0, CD_RAW);
    memset(raw + 1, 0xFF, 10);
    raw[12] = cd_bcd(fad / (75u * 60u));
    raw[13] = cd_bcd((fad / 75u) % 60u);
    raw[14] = cd_bcd(fad % 75u);
    raw[15] = (uint8_t)mode;
    if (mode == 1) {
        memcpy(raw + 16, data, 2048);
        put_edc(raw + 2064, cd_edc(raw, 2064));
        cd_ecc(raw);
        return;
    }
    memcpy(raw + 16, subh, 4);
    memcpy(raw + 20, subh, 4);
    if (subh[2] & CD_SM_FORM2) {
        memcpy(raw + 24, data, 2324);
        put_edc(raw + 2348, cd_edc(raw + 16, 2332));
    } else {
        memcpy(raw + 24, data, 2048);
        put_edc(raw + 2072, cd_edc(raw + 16, 2056));
        cd_ecc(raw);
    }
}
