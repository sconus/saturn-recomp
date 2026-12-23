/* See padmap.h. */
#include "padmap.h"
#include "../saturn/smpc.h"
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_gamepad.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint16_t padmap_key(int sc)
{
    switch (sc) {
    case SDL_SCANCODE_UP:     return PAD_UP;
    case SDL_SCANCODE_DOWN:   return PAD_DOWN;
    case SDL_SCANCODE_LEFT:   return PAD_LEFT;
    case SDL_SCANCODE_RIGHT:  return PAD_RIGHT;
    case SDL_SCANCODE_Z:      return PAD_A;
    case SDL_SCANCODE_X:      return PAD_B;
    case SDL_SCANCODE_C:      return PAD_C;
    case SDL_SCANCODE_A:      return PAD_X;
    case SDL_SCANCODE_S:      return PAD_Y;
    case SDL_SCANCODE_D:      return PAD_Z;
    case SDL_SCANCODE_Q:      return PAD_L;
    case SDL_SCANCODE_W:      return PAD_R;
    case SDL_SCANCODE_RETURN: return PAD_START;
    default:                  return 0;
    }
}

uint16_t padmap_button(int b)
{
    switch (b) {
    case SDL_GAMEPAD_BUTTON_SOUTH:          return PAD_A;
    case SDL_GAMEPAD_BUTTON_EAST:           return PAD_B;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return PAD_C;
    case SDL_GAMEPAD_BUTTON_WEST:           return PAD_X;
    case SDL_GAMEPAD_BUTTON_NORTH:          return PAD_Y;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:  return PAD_Z;
    case SDL_GAMEPAD_BUTTON_START:          return PAD_START;
    case SDL_GAMEPAD_BUTTON_DPAD_UP:        return PAD_UP;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:      return PAD_DOWN;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:      return PAD_LEFT;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:     return PAD_RIGHT;
    default:                                return 0;
    }
}

uint16_t padmap_axes(int lx, int ly, int lt, int rt)
{
    const int half = 16384;
    uint16_t b = 0;
    if (lx <= -half) b |= PAD_LEFT;
    if (lx >= half)  b |= PAD_RIGHT;
    if (ly <= -half) b |= PAD_UP;       /* SDL: negative Y is up */
    if (ly >= half)  b |= PAD_DOWN;
    if (lt >= half)  b |= PAD_L;
    if (rt >= half)  b |= PAD_R;
    return b;
}

/* ---- layouts (plans/19-polish.md) ---- */

static const char *const pb_names[PB_COUNT] = PB_NAMES;
static const char *const src_names[PM_COUNT] = { "keys1", "pad1", "keys2", "pad2" };

uint16_t pb_bit(int b)
{
    static const uint16_t bit[PB_COUNT] = { PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_A, PAD_B, PAD_C,
                                            PAD_X, PAD_Y, PAD_Z, PAD_L, PAD_R, PAD_START };
    return b >= 0 && b < PB_COUNT ? bit[b] : 0;
}

void padlayout_default(PadLayout *l)
{
    memset(l, 0xFF, sizeof *l);                      /* all -1 */
    for (int b = 0; b < PB_COUNT; b++) {
        for (int k = 0; k < PM_KEYS; k++)
            if (padmap_key(k) == pb_bit(b)) l->code[PM_KEYS1][b] = (int16_t)k;
        for (int k = 0; k < SDL_GAMEPAD_BUTTON_COUNT; k++)
            if (padmap_button(k) == pb_bit(b)) l->code[PM_PAD1][b] = l->code[PM_PAD2][b] = (int16_t)k;
    }
    l->code[PM_PAD1][PB_L] = l->code[PM_PAD2][PB_L] = PC_LT;
    l->code[PM_PAD1][PB_R] = l->code[PM_PAD2][PB_R] = PC_RT;
}

int padmap_app_key(int sc)
{
    switch (sc) {
    case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_TAB: case SDL_SCANCODE_BACKSPACE:
    case SDL_SCANCODE_F: case SDL_SCANCODE_V: case SDL_SCANCODE_P:
    case SDL_SCANCODE_LGUI: case SDL_SCANCODE_RGUI: case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL:
    case SDL_SCANCODE_CAPSLOCK:
        return 1;
    default:
        return 0;
    }
}

int padmap_app_pad(int c)
{
    switch (c) {
    case SDL_GAMEPAD_BUTTON_BACK: case SDL_GAMEPAD_BUTTON_GUIDE: case SDL_GAMEPAD_BUTTON_LEFT_STICK:
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: case SDL_GAMEPAD_BUTTON_MISC1:
        return 1;
    default:
        return 0;
    }
}

static int code_ok(int src, int code)
{
    if (PM_IS_KEYS(src)) return code > 0 && code < PM_KEYS && !padmap_app_key(code);
    return code >= 0 && code <= PC_RT && !padmap_app_pad(code);
}

int padlayout_set(PadLayout *l, int src, int b, int code)
{
    if (!code_ok(src, code)) return PL_APP;
    int16_t *mine = &l->code[src][b];
    /* both players share the one keyboard; each pad is its own */
    for (int s = 0; s < PM_COUNT; s++) {
        if (s != src && !(PM_IS_KEYS(s) && PM_IS_KEYS(src))) continue;
        for (int k = 0; k < PB_COUNT; k++) {
            int16_t *other = &l->code[s][k];
            if (other == mine || *other != code) continue;
            if (*mine < 0) return PL_TAKEN;
            *other = *mine;
            *mine = (int16_t)code;
            return PL_SWAPPED;
        }
    }
    *mine = (int16_t)code;
    return PL_OK;
}

uint16_t padmap_keys(const PadLayout *l, int src, const int *down)
{
    uint16_t bits = 0;
    for (int b = 0; b < PB_COUNT; b++)
        if (l->code[src][b] >= 0 && down[l->code[src][b]]) bits |= pb_bit(b);
    return bits;
}

uint16_t padmap_pad(const PadLayout *l, int src, uint32_t held)
{
    uint16_t bits = 0;
    for (int b = 0; b < PB_COUNT; b++)
        if (l->code[src][b] >= 0 && (held >> l->code[src][b] & 1u)) bits |= pb_bit(b);
    return bits;
}

const char *padmap_pad_name(int c)
{
    static const char *const n[32] = {
        "A", "B", "X", "Y", "BACK", "HOME", "START", "L3", "R3", "LB", "RB", "UP", "DOWN", "LEFT", "RIGHT",
        "SHARE", "PADDLE 1", "PADDLE 3", "PADDLE 2", "PADDLE 4", "TOUCHPAD", "MISC 2", "MISC 3", "MISC 4", "MISC 5", "MISC 6",
        [PC_LT] = "LT", [PC_RT] = "RT" };
    return c >= 0 && c < 32 && n[c] ? n[c] : "-";
}

int padlayout_text(const PadLayout *l, char *buf, int len)
{
    int n = snprintf(buf, (size_t)len, "# which key (SDL scancode) or pad button each Saturn button is on; -1 none\n");
    for (int s = 0; s < PM_COUNT; s++)
        for (int b = 0; b < PB_COUNT && n < len; b++)
            n += snprintf(buf + n, (size_t)(len - n), "%s.%s=%d\n", src_names[s], pb_names[b], l->code[s][b]);
    return n < len ? n : len - 1;
}

/* A source read from a file obeys the rules: all buttons there (player 2's
 * keys may have gaps), no app keys, nothing twice. */
static int source_ok(const PadLayout *l, int s)
{
    for (int b = 0; b < PB_COUNT; b++) {
        int c = l->code[s][b];
        if (c < 0) { if (s == PM_KEYS2) continue; return 0; }
        if (!code_ok(s, c)) return 0;
        for (int k = 0; k < b; k++) if (l->code[s][k] == c) return 0;
    }
    return 1;
}

int padlayout_load(PadLayout *l, const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return 1;
    PadLayout r;
    memset(&r, 0xFF, sizeof r);
    char line[256];
    while (fgets(line, sizeof line, f)) {
        char *dot = strchr(line, '.'), *eq = strchr(line, '='), *end;
        if (!dot || !eq || eq < dot) continue;
        *dot = *eq = 0;
        long v = strtol(eq + 1, &end, 10);
        if (end == eq + 1 || v < -1 || v >= PM_KEYS) continue;
        for (int s = 0; s < PM_COUNT; s++)
            for (int b = 0; b < PB_COUNT; b++)
                if (!strcmp(line, src_names[s]) && !strcmp(dot + 1, pb_names[b])) r.code[s][b] = (int16_t)v;
    }
    int bad = ferror(f);
    fclose(f);
    if (bad) return -1;
    PadLayout was = *l;
    for (int s = 0; s < PM_COUNT; s++)
        if (source_ok(&r, s)) memcpy(l->code[s], r.code[s], sizeof r.code[s]);
    /* one key for both players: the file's keys are not used */
    for (int a = 0; a < PB_COUNT; a++)
        for (int b = 0; b < PB_COUNT; b++)
            if (l->code[PM_KEYS1][a] >= 0 && l->code[PM_KEYS1][a] == l->code[PM_KEYS2][b]) {
                memcpy(l->code[PM_KEYS1], was.code[PM_KEYS1], sizeof was.code[0]);
                memcpy(l->code[PM_KEYS2], was.code[PM_KEYS2], sizeof was.code[0]);
            }
    return 0;
}
