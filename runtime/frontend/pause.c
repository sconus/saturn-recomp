/* The pause menu (pause.h, plans/13-gui.md). */
#include "pause.h"
#include "font.h"
#include "video.h"
#include "../saturn/smpc.h"
#include <stdio.h>
#include <string.h>

/* main page rows */
enum { R_RESUME, R_SAVE, R_LOAD, R_SLOT, R_REWIND, R_SOUND, R_WINDOW, R_VIDEO, R_FPS, R_PADS, R_RECORD, R_PICTURE,
       R_KEYS, R_RESET, R_QUIT, R_COUNT };
/* controllers page rows */
enum { P_SWAP, P_REMAP, P_PAIR, P_BACK, P_COUNT };
/* video page rows */
enum { V_SIZE, V_FULL, V_SCALING, V_SHAPE, V_FILTER, V_POLYGONS, V_BACK, V_COUNT };
/* remap page rows: whose, the 13 buttons, and what to do with them */
enum { M_WHO, M_FIRST, M_ALL = M_FIRST + PB_COUNT, M_RESET, M_BACK, M_COUNT };
static const char *const pb_names[PB_COUNT] = PB_NAMES;
static const char *const WHO[PM_COUNT] = { "PLAYER 1 KEYBOARD", "PLAYER 1 PAD", "PLAYER 2 KEYBOARD", "PLAYER 2 PAD" };

static int rows(const Pause *p, const PauseInfo *in)
{
    if (p->page == PAGE_MAIN) return in->can_quit ? R_COUNT : R_COUNT - 1;
    if (p->page == PAGE_PADS) return P_COUNT;
    if (p->page == PAGE_VIDEO) return V_COUNT;
    if (p->page == PAGE_REMAP) return M_COUNT;
    return 1;
}

/* ALL KEYS (plans/13b-extras.md): the first five lines' keys and pad
 * buttons are the layout in use (plans/19; NULL here), the controller's
 * others pads.c's (Xbox names), the window's
 * fe_menu_items' and frontend.c's. */
static const char *const KEYS_GAME[][3] = {
    { "SATURN",  "KEYBOARD",  "CONTROLLER" },
    { "D-PAD",   NULL,        NULL },
    { "A B C",   NULL,        NULL },
    { "X Y Z",   NULL,        NULL },
    { "L R",     NULL,        NULL },
    { "START",   NULL,        NULL },
    { "MENU",    "ESC",       "BACK, HOME" },
    { "REWIND",  "BACKSPACE", "L3 (HELD)" },
    { "FAST X4", "TAB",       "R3 (HELD)" },
    { "PICTURE", "P",         "SHARE" },
    { "MOVIE",   "V",         "SHARE (HELD 1 S)" },
};
static const char *const KEYS_WINDOW[][2] = {
    { "ESC, CMD+P",    "PAUSE MENU" },
    { "CMD+S / CMD+L", "SAVE / LOAD STATE" },
    { "CTRL+1-4",      "PICK THE SLOT" },
    { "BACKSPACE",     "REWIND (HELD)" },
    { "TAB",           "FAST X4 (HELD)" },
    { "F",             "SHOW FPS" },
    { "V",             "MOVIE START / STOP" },
    { "P",             "SAVE A PICTURE" },
    { "CMD+1-6",       "WINDOW SIZE" },
    { "CMD+RETURN",    "FULL SCREEN" },
    { "CMD+UP / DOWN", "VOLUME" },
    { "SHIFT+CMD+M",   "SOUND OFF / ON" },
    { "CMD+R",         "RESET" },
    { "CMD+O",         "OPEN A DISC" },
    { "CMD+Q",         "QUIT" },
};
#define NKEYS_GAME   (int)(sizeof KEYS_GAME / sizeof KEYS_GAME[0])
#define NKEYS_WINDOW (int)(sizeof KEYS_WINDOW / sizeof KEYS_WINDOW[0])

/* names n of them from names[b] on, with spaces between, in room letters */
static void join(const char (*names)[12], int b, int n, int room, char *buf, int len)
{
    int full = n - 1, cut = (room - (n - 1)) / n;
    for (int k = 0; k < n; k++) full += (int)strlen(names[b + k]);
    buf[0] = 0;
    for (int k = 0, o = 0; k < n && o < len; k++)
        o += snprintf(buf + o, (size_t)(len - o), "%s%.*s", k ? " " : "", full > room ? cut : 11, names[b + k]);
}

const char *pause_keys_text(const PauseInfo *in, int pg, int i, int col, char *buf, int len)
{
    if (i < 0 || col < 0) return NULL;
    if (pg == 0) {
        static const struct { int first, n; } grp[] = { { PB_UP, 4 }, { PB_A, 3 }, { PB_X, 3 }, { PB_L, 2 }, { PB_START, 1 } };
        if (i >= NKEYS_GAME || col > 2) return NULL;
        if (KEYS_GAME[i][col]) return KEYS_GAME[i][col];
        join(in->map[col == 1 ? PM_KEYS1 : PM_PAD1], grp[i - 1].first, grp[i - 1].n, col == 1 ? 13 : 22, buf, len);
        if (i == 1 && !strcmp(in->map[col == 1 ? PM_KEYS1 : PM_PAD1][PB_UP], "UP") &&
            !strcmp(in->map[col == 1 ? PM_KEYS1 : PM_PAD1][PB_DOWN], "DOWN") &&
            !strcmp(in->map[col == 1 ? PM_KEYS1 : PM_PAD1][PB_LEFT], "LEFT") &&
            !strcmp(in->map[col == 1 ? PM_KEYS1 : PM_PAD1][PB_RIGHT], "RIGHT"))
            return col == 1 ? "ARROWS" : "D-PAD, L.STICK";
        return buf;
    }
    return i < NKEYS_WINDOW && col < 2 ? KEYS_WINDOW[i][col] : NULL;
}

void pause_open(Pause *p) { p->open = 1; p->page = PAGE_MAIN; p->sel = 0; p->wait = 0; p->note[0] = 0; }
void pause_close(Pause *p) { p->open = 0; p->wait = 0; }

const char *pause_row(const Pause *p, const PauseInfo *in, int i, char *buf, int len)
{
    buf[0] = 0;
    if (i < 0 || i >= rows(p, in)) return buf;
    if (p->page == PAGE_MAIN) {
        switch (i) {
        case R_RESUME: snprintf(buf, (size_t)len, "RESUME"); break;
        case R_SAVE:   snprintf(buf, (size_t)len, "SAVE STATE"); break;
        case R_LOAD:   snprintf(buf, (size_t)len, "LOAD STATE%s", in->slot_used ? "" : " (EMPTY)"); break;
        case R_SLOT:   snprintf(buf, (size_t)len, "SLOT  < %d >", in->slot); break;
        case R_REWIND: snprintf(buf, (size_t)len, "REWIND  %s", in->rewind ? "ON" : "OFF"); break;
        case R_SOUND:
            if (in->mute) snprintf(buf, (size_t)len, "SOUND  < OFF >");
            else snprintf(buf, (size_t)len, "SOUND  < %d%% >", in->volume);
            break;
        case R_WINDOW:
            if (in->fullscreen) snprintf(buf, (size_t)len, "WINDOW  < FULL >");
            else snprintf(buf, (size_t)len, "WINDOW  < %dX >", in->scale);
            break;
        case R_VIDEO:  snprintf(buf, (size_t)len, "VIDEO"); break;
        case R_FPS:    snprintf(buf, (size_t)len, "FPS  %s", in->fps ? "ON" : "OFF"); break;
        case R_PADS:   snprintf(buf, (size_t)len, "CONTROLLERS"); break;
        case R_RECORD: snprintf(buf, (size_t)len, "RECORD  %s", in->recording ? "ON" : "OFF"); break;
        case R_PICTURE: snprintf(buf, (size_t)len, "SAVE PICTURE"); break;
        case R_KEYS:   snprintf(buf, (size_t)len, "ALL KEYS"); break;
        case R_RESET:  snprintf(buf, (size_t)len, "RESET"); break;
        case R_QUIT:   snprintf(buf, (size_t)len, "QUIT"); break;
        }
    } else if (p->page == PAGE_PADS) {
        static const char *t[] = { "SWAP PLAYERS", "REMAP BUTTONS", "HOW TO PAIR A PAD", "BACK" };
        snprintf(buf, (size_t)len, "%s", t[i]);
    } else if (p->page == PAGE_VIDEO) {
        switch (i) {
        case V_SIZE:    snprintf(buf, (size_t)len, "WINDOW SIZE  < %dX >", in->scale); break;
        case V_FULL:    snprintf(buf, (size_t)len, "FULL SCREEN  %s", in->fullscreen ? "ON" : "OFF"); break;
        case V_SCALING: snprintf(buf, (size_t)len, "SCALING  < %s >", vid_scaling_names[in->scaling]); break;
        case V_SHAPE:   snprintf(buf, (size_t)len, "SHAPE  < %s >", vid_shape_names[in->shape]); break;
        case V_FILTER:  snprintf(buf, (size_t)len, "FILTER  < %s >", vid_filter_names[in->filter]); break;
        case V_POLYGONS:
            if (in->polygons > 1) snprintf(buf, (size_t)len, "POLYGONS  < %dX >", in->polygons);
            else snprintf(buf, (size_t)len, "POLYGONS  < ORIGINAL >");
            break;
        case V_BACK:    snprintf(buf, (size_t)len, "BACK"); break;
        }
    } else if (p->page == PAGE_REMAP) {
        if (i == M_WHO) snprintf(buf, (size_t)len, "< %s >", WHO[p->map_src]);
        else if (i < M_ALL) {
            int b = i - M_FIRST;
            snprintf(buf, (size_t)len, "%-7s%s", pb_names[b],
                     p->wait && p->wait_btn == b ? (PM_IS_KEYS(p->map_src) ? "PRESS A KEY..." : "PRESS A PAD BUTTON...")
                                                 : in->map[p->map_src][b]);
        } else snprintf(buf, (size_t)len, "%s", i == M_ALL ? "USE FOR ALL GAMES" : i == M_RESET ? "RESET TO DEFAULT" : "BACK");
    } else {
        snprintf(buf, (size_t)len, "BACK");
    }
    return buf;
}

int pause_key(Pause *p, int key, const PauseInfo *in)
{
    if (!p->open) return PA_NONE;
    if (p->wait) return PA_NONE;             /* the front end has the keys (plans/19) */
    int n = rows(p, in);
    if (p->page == PAGE_REMAP && key != PK_OK) p->note[0] = 0;
    switch (key) {
    case PK_CLOSE:
        p->open = 0;
        return PA_RESUME;
    case PK_UP:
        p->sel = (p->sel + n - 1) % n;
        return PA_NONE;
    case PK_DOWN:
        p->sel = (p->sel + 1) % n;
        return PA_NONE;
    case PK_BACK:
        if (p->page == PAGE_KEYS) { p->page = PAGE_MAIN; p->sel = R_KEYS; return PA_NONE; }
        if (p->page == PAGE_PAIR) { p->page = PAGE_PADS; p->sel = P_PAIR; return PA_NONE; }
        if (p->page == PAGE_REMAP) { p->page = PAGE_PADS; p->sel = P_REMAP; return PA_NONE; }
        if (p->page == PAGE_VIDEO) { p->page = PAGE_MAIN; p->sel = R_VIDEO; return PA_NONE; }
        if (p->page == PAGE_PADS) { p->page = PAGE_MAIN; p->sel = R_PADS; return PA_NONE; }
        p->open = 0;
        return PA_RESUME;
    case PK_LEFT:
    case PK_RIGHT:
        if (p->page == PAGE_MAIN && p->sel == R_SLOT) return key == PK_LEFT ? PA_SLOT_PREV : PA_SLOT_NEXT;
        if (p->page == PAGE_MAIN && p->sel == R_REWIND) return PA_REWIND;
        if (p->page == PAGE_MAIN && p->sel == R_SOUND) return key == PK_LEFT ? PA_VOL_DOWN : PA_VOL_UP;
        if (p->page == PAGE_MAIN && p->sel == R_WINDOW) return key == PK_LEFT ? PA_WIN_PREV : PA_WIN_NEXT;
        if (p->page == PAGE_MAIN && p->sel == R_FPS) return PA_FPS;
        if (p->page == PAGE_MAIN && p->sel == R_RECORD) return PA_RECORD;
        if (p->page == PAGE_KEYS) p->keys_page = !p->keys_page;
        if (p->page == PAGE_REMAP) p->map_src = (p->map_src + (key == PK_LEFT ? PM_COUNT - 1 : 1)) % PM_COUNT;
        if (p->page == PAGE_VIDEO) {
            switch (p->sel) {
            case V_SIZE:    return key == PK_LEFT ? PA_SIZE_PREV : PA_SIZE_NEXT;
            case V_FULL:    return PA_FULL;
            case V_SCALING: return key == PK_LEFT ? PA_SCALING_PREV : PA_SCALING_NEXT;
            case V_SHAPE:   return PA_SHAPE;
            case V_FILTER:  return key == PK_LEFT ? PA_FILTER_PREV : PA_FILTER_NEXT;
            case V_POLYGONS: return key == PK_LEFT ? PA_POLYGONS_PREV : PA_POLYGONS_NEXT;
            }
        }
        return PA_NONE;
    case PK_OK:
        if (p->page == PAGE_KEYS) { p->page = PAGE_MAIN; p->sel = R_KEYS; return PA_NONE; }
        if (p->page == PAGE_PAIR) { p->page = PAGE_PADS; p->sel = P_PAIR; return PA_NONE; }
        if (p->page == PAGE_PADS) {
            if (p->sel == P_SWAP) return PA_SWAP;
            if (p->sel == P_REMAP) { p->page = PAGE_REMAP; p->sel = 0; p->note[0] = 0; return PA_NONE; }
            if (p->sel == P_PAIR) { p->page = PAGE_PAIR; p->sel = 0; return PA_NONE; }
            p->page = PAGE_MAIN;
            p->sel = R_PADS;
            return PA_NONE;
        }
        if (p->page == PAGE_VIDEO) {
            switch (p->sel) {
            case V_SIZE:    return PA_SIZE_NEXT;
            case V_FULL:    return PA_FULL;
            case V_SCALING: return PA_SCALING_NEXT;
            case V_SHAPE:   return PA_SHAPE;
            case V_FILTER:  return PA_FILTER_NEXT;
            case V_POLYGONS: return PA_POLYGONS_NEXT;
            }
            p->page = PAGE_MAIN;
            p->sel = R_VIDEO;
            return PA_NONE;
        }
        if (p->page == PAGE_REMAP) {
            p->note[0] = 0;
            if (p->sel == M_WHO) { p->map_src = (p->map_src + 1) % PM_COUNT; return PA_NONE; }
            if (p->sel == M_ALL) return PA_MAP_ALL_GAMES;
            if (p->sel == M_RESET) return PA_MAP_RESET;
            if (p->sel == M_BACK) { p->page = PAGE_PADS; p->sel = P_REMAP; return PA_NONE; }
            if (!PM_IS_KEYS(p->map_src) && !in->pad[PM_PLAYER(p->map_src)].present) {
                snprintf(p->note, sizeof p->note, "PLAYER %d HAS NO PAD", PM_PLAYER(p->map_src) + 1);
                return PA_NONE;
            }
            p->wait = 1;
            p->wait_btn = p->sel - M_FIRST;
            return PA_NONE;
        }
        switch (p->sel) {
        case R_RESUME: p->open = 0; return PA_RESUME;
        case R_SAVE:   p->open = 0; return PA_SAVE;
        case R_LOAD:   if (!in->slot_used) return PA_NONE; p->open = 0; return PA_LOAD;
        case R_SLOT:   return PA_SLOT_NEXT;
        case R_REWIND: return PA_REWIND;
        case R_SOUND:  return PA_MUTE;
        case R_WINDOW: return PA_FULL;
        case R_VIDEO:  p->page = PAGE_VIDEO; p->sel = 0; return PA_NONE;
        case R_FPS:    return PA_FPS;
        case R_RECORD: return PA_RECORD;
        case R_PICTURE: return PA_PICTURE;
        case R_PADS:   p->page = PAGE_PADS; p->sel = 0; return PA_NONE;
        case R_KEYS:   p->page = PAGE_KEYS; p->sel = 0; p->keys_page = 0; return PA_NONE;
        case R_RESET:  p->open = 0; return PA_RESET;
        case R_QUIT:   return PA_QUIT;
        }
        return PA_NONE;
    default:
        return PA_NONE;
    }
}

/* the Saturn pad's buttons for the button test, in pad order */
static const struct { uint16_t bit; const char *name; } BUTTONS[] = {
    { PAD_UP, "U" }, { PAD_DOWN, "D" }, { PAD_LEFT, "L" }, { PAD_RIGHT, "R" },
    { PAD_A, "A" }, { PAD_B, "B" }, { PAD_C, "C" }, { PAD_X, "X" }, { PAD_Y, "Y" }, { PAD_Z, "Z" },
    { PAD_L, "LT" }, { PAD_R, "RT" }, { PAD_START, "ST" },
};

static void button_test(Ov *o, int x, int y, uint16_t held)
{
    for (unsigned i = 0; i < sizeof BUTTONS / sizeof BUTTONS[0]; i++) {
        int on = (held & BUTTONS[i].bit) != 0;
        ov_text(o, x, y, BUTTONS[i].name, on ? OV_YELLOW : 0x4A4270u);
        x += font_width(BUTTONS[i].name) + 4;
    }
}

void pause_draw(const Pause *p, const PauseInfo *in, Ov *o)
{
    if (!p->open) return;
    ov_dim(o, PAUSE_DIM);
    char buf[96];
    if (p->page == PAGE_MAIN) {
        int n = rows(p, in), w = 132, h = 26 + n * 12, x = (o->uw - w) / 2, y = (o->uh - h) / 2;
        ov_box(o, x, y, w, h);
        ov_text_center(o, y + 7, "PAUSED", OV_YELLOW);
        for (int i = 0; i < n; i++) {
            int ry = y + 22 + i * 12;
            uint32_t c = p->sel == i ? OV_WHITE : OV_GREY;
            if (i == R_LOAD && !in->slot_used) c = p->sel == i ? OV_GREY : 0x5A5280u;
            if (p->sel == i) {
                ov_rect(o, x + 4, ry - 2, w - 8, 11, 0x3E3478u);
                ov_text(o, x + 8, ry, ">", OV_YELLOW);
            }
            ov_text(o, x + 18, ry, pause_row(p, in, i, buf, sizeof buf), c);
        }
        return;
    }
    if (p->page == PAGE_PADS) {
        int w = o->uw - 24 < 296 ? o->uw - 24 : 296, h = 180, x = (o->uw - w) / 2, y = (o->uh - h) / 2;
        ov_box(o, x, y, w, h);
        ov_text_center(o, y + 7, "CONTROLLERS", OV_YELLOW);
        for (int pl = 0; pl < 2; pl++) {
            int ry = y + 24 + pl * 40;
            snprintf(buf, sizeof buf, "PLAYER %d", pl + 1);
            ov_text(o, x + 8, ry, buf, OV_BLUE);
            if (in->pad[pl].present) {
                char nm[40];
                snprintf(nm, sizeof nm, "%.34s", in->pad[pl].name);
                ov_text(o, x + 64, ry, nm, OV_WHITE);
                if (in->pad[pl].link) {
                    if (in->pad[pl].battery >= 0) snprintf(buf, sizeof buf, "%s  BATTERY %d%%", in->pad[pl].link, in->pad[pl].battery);
                    else snprintf(buf, sizeof buf, "%s", in->pad[pl].link);
                    ov_text(o, x + 64, ry + 10, buf, OV_GREY);
                }
            } else {
                ov_text(o, x + 64, ry, pl == 0 ? "KEYBOARD" : "NO CONTROLLER", pl == 0 ? OV_WHITE : OV_GREY);
            }
            button_test(o, x + 64, ry + 21, (uint16_t)(in->pad[pl].buttons | in->keyboard[pl]));
        }
        for (int i = 0; i < P_COUNT; i++) {
            int ry = y + 110 + i * 12;
            if (p->sel == i) {
                ov_rect(o, x + 4, ry - 2, w - 8, 11, 0x3E3478u);
                ov_text(o, x + 8, ry, ">", OV_YELLOW);
            }
            ov_text(o, x + 18, ry, pause_row(p, in, i, buf, sizeof buf), p->sel == i ? OV_WHITE : OV_GREY);
        }
        ov_text(o, x + 8, y + h - 14, "PRESS BUTTONS TO TEST THEM", 0x6A62A0u);
        return;
    }
    if (p->page == PAGE_VIDEO) {
        int w = 196, h = 46 + V_COUNT * 13, x = (o->uw - w) / 2, y = (o->uh - h) / 2;
        ov_box(o, x, y, w, h);
        ov_text_center(o, y + 7, "VIDEO", OV_YELLOW);
        for (int i = 0; i < V_COUNT; i++) {
            int ry = y + 24 + i * 13;
            if (p->sel == i) {
                ov_rect(o, x + 4, ry - 2, w - 8, 11, 0x3E3478u);
                ov_text(o, x + 8, ry, ">", OV_YELLOW);
            }
            ov_text(o, x + 18, ry, pause_row(p, in, i, buf, sizeof buf), p->sel == i ? OV_WHITE : OV_GREY);
        }
        ov_text(o, x + 8, y + h - 14, "MOVIES AND PICTURES STAY CLEAN", 0x6A62A0u);
        return;
    }
    if (p->page == PAGE_REMAP) {
        int w = 224, h = 212, x = (o->uw - w) / 2, y = (o->uh - h) / 2;
        ov_box(o, x, y, w, h);
        ov_text_center(o, y + 6, "REMAP BUTTONS", OV_YELLOW);
        for (int i = 0; i < M_COUNT; i++) {
            int ry = y + 20 + i * 10 + (i >= M_FIRST ? 2 : 0) + (i >= M_ALL ? 2 : 0);
            if (p->sel == i) {
                ov_rect(o, x + 4, ry - 1, w - 8, 10, 0x3E3478u);
                ov_text(o, x + 8, ry, ">", OV_YELLOW);
            }
            uint32_t c = i == M_WHO ? OV_BLUE : p->sel == i ? OV_WHITE : OV_GREY;
            if (p->wait && p->wait_btn == i - M_FIRST) c = OV_YELLOW;
            ov_text(o, x + 18, ry, pause_row(p, in, i, buf, sizeof buf), c);
        }
        ov_text(o, x + 8, y + h - 12, p->note[0] ? p->note : p->wait ? "ESC: CANCEL" : "RETURN: CHANGE   < > WHOSE",
                p->note[0] ? OV_YELLOW : 0x6A62A0u);
        return;
    }
    if (p->page == PAGE_KEYS) {
        int w = o->uw - 16 < 296 ? o->uw - 16 : 296, h = 206, x = (o->uw - w) / 2, y = (o->uh - h) / 2;
        ov_box(o, x, y, w, h);
        ov_text_center(o, y + 7, p->keys_page ? "ALL KEYS 2/2: THE WINDOW" : "ALL KEYS 1/2: THE GAME", OV_YELLOW);
        if (!p->keys_page) {
            for (int i = 0; i < NKEYS_GAME; i++) {
                int ry = y + 24 + i * 14 + (i ? 4 : 0);
                uint32_t c = i == 0 ? OV_BLUE : OV_WHITE;
                ov_text(o, x + 10, ry, KEYS_GAME[i][0], i == 0 ? OV_BLUE : OV_YELLOW);
                ov_text(o, x + 72, ry, pause_keys_text(in, 0, i, 1, buf, sizeof buf), c);
                ov_text(o, x + 150, ry, pause_keys_text(in, 0, i, 2, buf, sizeof buf), i == 0 ? OV_BLUE : OV_GREY);
            }
        } else {
            for (int i = 0; i < NKEYS_WINDOW; i++) {
                int ry = y + 22 + i * 11;
                ov_text(o, x + 10, ry, KEYS_WINDOW[i][0], OV_WHITE);
                ov_text(o, x + 112, ry, KEYS_WINDOW[i][1], OV_GREY);
            }
        }
        ov_text(o, x + 10, y + h - 14, "< > THE OTHER PAGE    RETURN: BACK", 0x6A62A0u);
        return;
    }
    /* how to pair a Bluetooth pad with a Mac */
    static const char *lines[] = {
        "1. PUT THE PAD IN PAIRING MODE:",
        "   XBOX: HOLD THE PAIR BUTTON ON TOP",
        "   PS4: HOLD SHARE + PS",
        "   PS5: HOLD CREATE + PS",
        "   SWITCH PRO: HOLD SYNC ON TOP",
        "   OTHERS: SEE THE PAD'S MANUAL",
        "2. ON THE MAC: SYSTEM SETTINGS >",
        "   BLUETOOTH, THEN CONNECT NEXT",
        "   TO THE PAD'S NAME",
        "3. IT JOINS AS THE NEXT FREE PLAYER",
    };
    int n = (int)(sizeof lines / sizeof lines[0]);
    int w = o->uw - 16 < 232 ? o->uw - 16 : 232, h = 40 + n * 10, x = (o->uw - w) / 2, y = (o->uh - h) / 2;
    ov_box(o, x, y, w, h);
    ov_text_center(o, y + 7, "PAIRING A PAD", OV_YELLOW);
    for (int i = 0; i < n; i++) ov_text(o, x + 8, y + 20 + i * 10, lines[i], i == 0 || i == 6 || i == 9 ? OV_WHITE : OV_GREY);
    ov_rect(o, x + 4, y + h - 14, w - 8, 11, 0x3E3478u);
    ov_text(o, x + 8, y + h - 12, ">", OV_YELLOW);
    ov_text(o, x + 18, y + h - 12, "BACK", OV_WHITE);
}
