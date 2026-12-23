/* Game controllers as Saturn pads (pads.h, plans/13-gui.md). */
#include "pads.h"
#include "padmap.h"
#include "../saturn/smpc.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

void pads_hints(void)
{
    /* pads keep working while another window (the launcher) has the focus */
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    /* SDL's own drivers for PlayStation, Switch and Xbox pads, over USB and
     * Bluetooth (on by default; said here so it stays so), and Apple's Game
     * Controller framework for the rest */
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS4, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_SWITCH, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_MFI, "1");
    /* the DualSense's player lights show the player */
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI_PS5_PLAYER_LED, "1");
}

static void say(Pads *p, const char *fmt, int player, const char *name, const char *link)
{
    char who[80];
    if (link) snprintf(who, sizeof who, "%.48s (%s)", name, link);
    else snprintf(who, sizeof who, "%.48s", name);
    snprintf(p->msg, sizeof p->msg, fmt, player + 1, who);
    if (p->log) { printf("PAD %s\n", p->msg); fflush(stdout); }
}

static void key_of(SDL_Gamepad *g, char *out, size_t len)
{
    const char *serial = SDL_GetGamepadSerial(g);
    SDL_GUID guid = SDL_GetJoystickGUID(SDL_GetGamepadJoystick(g));
    char gs[33];
    SDL_GUIDToString(guid, gs, sizeof gs);
    const char *name = SDL_GetJoystickName(SDL_GetGamepadJoystick(g));
    snprintf(out, len, "%s|%s|%s", gs, serial ? serial : "", name ? name : "");
}

static void tell_player(PadSlot *s, int player)
{
    SDL_SetGamepadPlayerIndex(s->g, player);
    /* a light bar (DualShock 4, DualSense): blue for 1, red for 2 */
    SDL_SetGamepadLED(s->g, player ? 0xF0 : 0x20, player ? 0x30 : 0x50, player ? 0x30 : 0xF0);
}

void pads_added(Pads *p, SDL_JoystickID id)
{
    for (int i = 0; i < 2; i++)
        if (p->slot[i].g && SDL_GetGamepadID(p->slot[i].g) == id) return;   /* already ours */
    SDL_Gamepad *g = SDL_OpenGamepad(id);
    if (!g) return;
    char key[96];
    key_of(g, key, sizeof key);
    int pl = -1;
    for (int i = 0; i < 2; i++)                    /* its old player, if free */
        if (!p->slot[i].g && !strcmp(p->last_key[i], key)) { pl = i; break; }
    for (int i = 0; i < 2 && pl < 0; i++)
        if (!p->slot[i].g) pl = i;
    if (pl < 0) { SDL_CloseGamepad(g); return; }  /* both players taken */
    PadSlot *s = &p->slot[pl];
    s->g = g;
    snprintf(s->key, sizeof s->key, "%s", key);
    snprintf(p->last_key[pl], sizeof p->last_key[pl], "%s", key);
    const char *n = SDL_GetJoystickName(SDL_GetGamepadJoystick(g));     /* the pad's own name */
    if (!n || !*n) n = SDL_GetGamepadName(g);
    snprintf(s->name, sizeof s->name, "%s", n && *n ? n : "CONTROLLER");
    for (char *c = s->name; *c; c++) *c = (char)toupper((unsigned char)*c);
    tell_player(s, pl);
    say(p, "PLAYER %d: %s", pl, s->name, pads_link(p, pl));
}

void pads_removed(Pads *p, SDL_JoystickID id)
{
    for (int i = 0; i < 2; i++) {
        PadSlot *s = &p->slot[i];
        if (s->g && SDL_GetGamepadID(s->g) == id) {
            say(p, "PLAYER %d: %s LEFT", i, s->name, NULL);
            SDL_CloseGamepad(s->g);
            s->g = NULL;
        }
    }
}

void pads_close(Pads *p)
{
    for (int i = 0; i < 2; i++)
        if (p->slot[i].g) { SDL_CloseGamepad(p->slot[i].g); p->slot[i].g = NULL; }
}

void pads_swap(Pads *p)
{
    PadSlot t = p->slot[0];
    p->slot[0] = p->slot[1];
    p->slot[1] = t;
    for (int i = 0; i < 2; i++) {
        snprintf(p->last_key[i], sizeof p->last_key[i], "%s", p->slot[i].g ? p->slot[i].key : "");
        if (p->slot[i].g) tell_player(&p->slot[i], i);
    }
    snprintf(p->msg, sizeof p->msg, "PLAYERS SWAPPED");
    if (p->log) { printf("PAD %s\n", p->msg); fflush(stdout); }
}

uint32_t pads_held(const Pads *p, int player)
{
    SDL_Gamepad *g = p->slot[player].g;
    if (!g) return 0;
    uint32_t h = 0;
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT && i < PC_LT; i++)
        if (SDL_GetGamepadButton(g, (SDL_GamepadButton)i)) h |= 1u << i;
    uint16_t a = padmap_axes(SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTX), SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFTY),
                     SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_LEFT_TRIGGER),
                     SDL_GetGamepadAxis(g, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    if (a & PAD_UP)    h |= 1u << SDL_GAMEPAD_BUTTON_DPAD_UP;
    if (a & PAD_DOWN)  h |= 1u << SDL_GAMEPAD_BUTTON_DPAD_DOWN;
    if (a & PAD_LEFT)  h |= 1u << SDL_GAMEPAD_BUTTON_DPAD_LEFT;
    if (a & PAD_RIGHT) h |= 1u << SDL_GAMEPAD_BUTTON_DPAD_RIGHT;
    if (a & PAD_L)     h |= 1u << PC_LT;
    if (a & PAD_R)     h |= 1u << PC_RT;
    return h;
}

uint16_t pads_bits(const Pads *p, int player)
{
    static PadLayout d;
    static int have;
    if (!have) { padlayout_default(&d); have = 1; }
    return padmap_pad(&d, PM_PAD1, pads_held(p, player));
}

unsigned pads_extra(const Pads *p, int player)
{
    SDL_Gamepad *g = p->slot[player].g;
    if (!g) return 0;
    unsigned x = 0;
    if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_BACK) || SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_GUIDE)) x |= PX_MENU;
    if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_LEFT_STICK)) x |= PX_REWIND;
    if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_RIGHT_STICK)) x |= PX_FAST;
    if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_SOUTH)) x |= PX_OK;
    if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_EAST)) x |= PX_BACK;
    if (SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_MISC1)) x |= PX_SHARE;
    return x;
}

const char *pads_link(const Pads *p, int player)
{
    SDL_Gamepad *g = p->slot[player].g;
    if (!g) return NULL;
    switch (SDL_GetGamepadConnectionState(g)) {
    case SDL_JOYSTICK_CONNECTION_WIRELESS: return "BLUETOOTH";
    case SDL_JOYSTICK_CONNECTION_WIRED:    return "USB";
    default:                               return NULL;
    }
}

int pads_battery(const Pads *p, int player)
{
    SDL_Gamepad *g = p->slot[player].g;
    if (!g) return -1;
    int pct = -1;
    SDL_PowerState st = SDL_GetGamepadPowerInfo(g, &pct);
    return st == SDL_POWERSTATE_ON_BATTERY || st == SDL_POWERSTATE_CHARGING ? pct : -1;
}
