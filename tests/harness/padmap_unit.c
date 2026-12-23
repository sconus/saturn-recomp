/* Checks the keyboard and controller map of the front end
 * (runtime/frontend/padmap.c) key by key. See plans/06-vdp2-display.md. */
#include "../../runtime/frontend/padmap.h"
#include "../../runtime/saturn/smpc.h"
#include <SDL3/SDL_scancode.h>
#include <SDL3/SDL_gamepad.h>
#include <stdio.h>
#include <string.h>

static int bad;
static char first[256];
static void check(int ok, const char *what)
{
    if (!ok && !bad++) snprintf(first, sizeof first, "%s", what);
}

int main(int argc, char **argv)
{
    static const struct { int sc; uint16_t want; const char *what; } k[] = {
        { SDL_SCANCODE_UP, PAD_UP, "Up" }, { SDL_SCANCODE_DOWN, PAD_DOWN, "Down" },
        { SDL_SCANCODE_LEFT, PAD_LEFT, "Left" }, { SDL_SCANCODE_RIGHT, PAD_RIGHT, "Right" },
        { SDL_SCANCODE_Z, PAD_A, "Z = A" }, { SDL_SCANCODE_X, PAD_B, "X = B" }, { SDL_SCANCODE_C, PAD_C, "C = C" },
        { SDL_SCANCODE_A, PAD_X, "A = X" }, { SDL_SCANCODE_S, PAD_Y, "S = Y" }, { SDL_SCANCODE_D, PAD_Z, "D = Z" },
        { SDL_SCANCODE_Q, PAD_L, "Q = L" }, { SDL_SCANCODE_W, PAD_R, "W = R" },
        { SDL_SCANCODE_RETURN, PAD_START, "Return = Start" },
        { SDL_SCANCODE_SPACE, 0, "Space unused" }, { SDL_SCANCODE_ESCAPE, 0, "Escape unused" },
    };
    uint16_t all = 0;
    for (unsigned i = 0; i < sizeof k / sizeof k[0]; i++) {
        check(padmap_key(k[i].sc) == k[i].want, k[i].what);
        all |= padmap_key(k[i].sc);
    }
    check(all == PAD_ALL, "keyboard does not reach every button");

    static const struct { int b; uint16_t want; const char *what; } g[] = {
        { SDL_GAMEPAD_BUTTON_SOUTH, PAD_A, "south = A" }, { SDL_GAMEPAD_BUTTON_EAST, PAD_B, "east = B" },
        { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PAD_C, "right shoulder = C" },
        { SDL_GAMEPAD_BUTTON_WEST, PAD_X, "west = X" }, { SDL_GAMEPAD_BUTTON_NORTH, PAD_Y, "north = Y" },
        { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, PAD_Z, "left shoulder = Z" },
        { SDL_GAMEPAD_BUTTON_START, PAD_START, "start" },
        { SDL_GAMEPAD_BUTTON_DPAD_UP, PAD_UP, "d-pad up" }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN, PAD_DOWN, "d-pad down" },
        { SDL_GAMEPAD_BUTTON_DPAD_LEFT, PAD_LEFT, "d-pad left" }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT, PAD_RIGHT, "d-pad right" },
        { SDL_GAMEPAD_BUTTON_BACK, 0, "back unused" }, { SDL_GAMEPAD_BUTTON_GUIDE, 0, "guide unused" },
    };
    all = 0;
    for (unsigned i = 0; i < sizeof g / sizeof g[0]; i++) {
        check(padmap_button(g[i].b) == g[i].want, g[i].what);
        all |= padmap_button(g[i].b);
    }
    all |= padmap_axes(0, 0, 32767, 32767);
    check(all == PAD_ALL, "controller does not reach every button");

    check(padmap_axes(0, 0, 0, 0) == 0, "centred stick");
    check(padmap_axes(-16383, 16383, 16383, 0) == 0, "just under half way");
    check(padmap_axes(-16384, 0, 0, 0) == PAD_LEFT, "stick left");
    check(padmap_axes(16384, 16384, 0, 16384) == (PAD_RIGHT | PAD_DOWN | PAD_R), "exactly half way right, down and right trigger");
    check(padmap_axes(0, -16384, 0, 0) == PAD_UP, "exactly half way up");
    check(padmap_axes(32767, 0, 0, 0) == PAD_RIGHT, "stick right");
    check(padmap_axes(0, -32768, 0, 0) == PAD_UP, "stick up (negative Y)");
    check(padmap_axes(0, 20000, 0, 0) == PAD_DOWN, "stick down");
    check(padmap_axes(0, 0, 16384, 0) == PAD_L, "left trigger = L");
    check(padmap_axes(0, 0, 0, 30000) == PAD_R, "right trigger = R");

    if (bad) printf("FAIL frontend/padmap: %d wrong; first: %s\n", bad, first);
    else printf("PASS frontend/padmap: every key, controller button, stick direction and trigger maps as the plan says\n");
    int fails = bad != 0;

    /* ---- layouts (plans/19-polish.md) ---- */
    bad = 0;
    static int down[PM_KEYS];
    PadLayout l, d, r;
    padlayout_default(&d);
    for (int k = 0; k < PM_KEYS; k++) {                  /* the built-in layout is padmap_key / padmap_button */
        memset(down, 0, sizeof down);
        down[k] = 1;
        check(padmap_keys(&d, PM_KEYS1, down) == padmap_key(k), "the default keys are not padmap_key's");
        check(padmap_keys(&d, PM_KEYS2, down) == 0, "player 2 has keys by default");
    }
    for (int c = 0; c < SDL_GAMEPAD_BUTTON_COUNT; c++)
        check(padmap_pad(&d, PM_PAD1, 1u << c) == padmap_button(c) && padmap_pad(&d, PM_PAD2, 1u << c) == padmap_button(c),
              "the default pad buttons are not padmap_button's");
    check(padmap_pad(&d, PM_PAD1, 1u << PC_LT) == PAD_L && padmap_pad(&d, PM_PAD2, 1u << PC_RT) == PAD_R, "triggers");
    l = d;
    check(padlayout_set(&l, PM_KEYS1, PB_A, SDL_SCANCODE_K) == PL_OK, "a free key is not taken");
    memset(down, 0, sizeof down);
    down[SDL_SCANCODE_K] = 1;
    check(padmap_keys(&l, PM_KEYS1, down) == PAD_A, "K is not A");
    memset(down, 0, sizeof down);
    down[SDL_SCANCODE_Z] = 1;
    check(padmap_keys(&l, PM_KEYS1, down) == 0, "Z is still A");
    /* a key in use: the two swap, nothing is left without one or doubled */
    check(padlayout_set(&l, PM_KEYS1, PB_B, SDL_SCANCODE_RETURN) == PL_SWAPPED &&
          l.code[PM_KEYS1][PB_B] == SDL_SCANCODE_RETURN && l.code[PM_KEYS1][PB_START] == SDL_SCANCODE_X, "B and START do not swap");
    check(padlayout_set(&l, PM_KEYS1, PB_B, SDL_SCANCODE_RETURN) == PL_OK, "its own key again");
    check(padlayout_set(&l, PM_PAD1, PB_A, PC_RT) == PL_SWAPPED && l.code[PM_PAD1][PB_R] == SDL_GAMEPAD_BUTTON_SOUTH &&
          l.code[PM_PAD2][PB_A] == SDL_GAMEPAD_BUTTON_SOUTH, "pad 1 swaps alone");
    /* the app's own keys and buttons */
    static const int own[] = { SDL_SCANCODE_ESCAPE, SDL_SCANCODE_TAB, SDL_SCANCODE_BACKSPACE, SDL_SCANCODE_F, SDL_SCANCODE_V,
                               SDL_SCANCODE_P, SDL_SCANCODE_LGUI, SDL_SCANCODE_RGUI, SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL };
    static const int ownp[] = { SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_GUIDE, SDL_GAMEPAD_BUTTON_LEFT_STICK,
                                SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_MISC1 };
    r = l;
    for (unsigned i = 0; i < sizeof own / sizeof own[0]; i++)
        check(padlayout_set(&l, PM_KEYS1, PB_C, own[i]) == PL_APP, "an app key was taken");
    for (unsigned i = 0; i < sizeof ownp / sizeof ownp[0]; i++)
        check(padlayout_set(&l, PM_PAD1, PB_C, ownp[i]) == PL_APP, "an app pad button was taken");
    /* player 2 on the same keyboard: cannot leave player 1 without a key */
    check(padlayout_set(&l, PM_KEYS2, PB_A, SDL_SCANCODE_C) == PL_TAKEN && !memcmp(&l, &r, sizeof l), "a refused key changed something");
    check(padlayout_set(&l, PM_KEYS2, PB_A, SDL_SCANCODE_M) == PL_OK, "player 2's first key");
    check(padlayout_set(&l, PM_KEYS2, PB_A, SDL_SCANCODE_C) == PL_SWAPPED && l.code[PM_KEYS1][PB_C] == SDL_SCANCODE_M, "players swap a key");
    /* whatever is asked for, in any order, no source has a key twice or a gap */
    {
        unsigned seed = 19;
        PadLayout x = d;
        for (int i = 0; i < 20000; i++) {
            seed = seed * 1103515245u + 12345u;
            int s = (int)(seed >> 16) % PM_COUNT, b = (int)(seed >> 8 & 0xFF) % PB_COUNT;
            seed = seed * 1103515245u + 12345u;
            padlayout_set(&x, s, b, (int)(seed >> 16) % (PM_IS_KEYS(s) ? 90 : 32));
            for (int a = 0; a < PM_COUNT * PB_COUNT; a++) {
                int sa = a / PB_COUNT, ca = x.code[sa][a % PB_COUNT];
                check(ca >= 0 || sa == PM_KEYS2, "a button was left without a key");
                check(ca < 0 || !(PM_IS_KEYS(sa) ? padmap_app_key(ca) : padmap_app_pad(ca)), "an app key is in the layout");
                for (int c = 0; c < a; c++) {
                    int sc = c / PB_COUNT;
                    if (ca >= 0 && ca == x.code[sc][c % PB_COUNT] && (sc == sa || (PM_IS_KEYS(sc) && PM_IS_KEYS(sa))))
                        check(0, "two buttons on one key");
                }
            }
        }
    }
    if (bad) printf("FAIL frontend/layout: %d wrong; first: %s\n", bad, first);
    else printf("PASS frontend/layout: changed, swapped, app keys refused, never two on one key or one without\n");
    fails |= bad != 0;

    /* files: written, read back, and broken ones not used */
    if (argc > 1) {
        bad = 0;
        char path[1024], buf[2048];
        snprintf(path, sizeof path, "%s/layout.txt", argv[1]);
        int n = padlayout_text(&l, buf, sizeof buf);
        FILE *f = fopen(path, "w");
        if (f) { fwrite(buf, 1, (size_t)n, f); fclose(f); }
        padlayout_default(&r);
        check(padlayout_load(&r, path) == 0 && !memcmp(&r, &l, sizeof l), "a layout read back differs");
        static const char *const broken[] = {
            "keys1.A=29\n",                             /* one line: the rest missing */
            "@.A=27\n@.B=27\n",                         /* the file as it was, then B on A's key */
            "@.A=41\n",                                 /* Escape */
            "@.A=999\n", "@.A=-1\n",
        };
        for (unsigned i = 0; i < sizeof broken / sizeof broken[0]; i++) {
            f = fopen(path, "w");
            if (!f) { check(0, "cannot write"); break; }
            if (broken[i][0] == '@') {
                if (!strstr(broken[i], "999")) {
                    padlayout_text(&d, buf, sizeof buf);
                    fputs(buf, f);
                }
                for (const char *c = broken[i]; *c; c++) if (*c == '@') fputs("keys1", f); else fputc(*c, f);
            } else fputs(broken[i], f);
            fclose(f);
            r = l;
            check(padlayout_load(&r, path) == 0 && !memcmp(r.code[PM_KEYS1], l.code[PM_KEYS1], sizeof l.code[0]), "a broken layout file was used");
        }
        snprintf(path, sizeof path, "%s/no-such.txt", argv[1]);
        check(padlayout_load(&r, path) == 1, "a missing file");
        if (bad) printf("FAIL frontend/layout-file: %d wrong; first: %s\n", bad, first);
        else printf("PASS frontend/layout-file: saved and read back; files that break the rules are not used\n");
        fails |= bad != 0;
    }
    return fails;
}
