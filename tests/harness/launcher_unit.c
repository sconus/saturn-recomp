/* Checks the launcher's library, its layout against the art, and the
 * pause menu and overlay of the game apps. See plans/13-gui.md and
 * plans/13b-extras.md.
 *
 *   launcher_unit ART_DIR DIR       (DIR: an empty scratch folder)
 */
#include "../../launcher/library.h"
#include "../../launcher/layout.h"
#include "../../runtime/frontend/font.h"
#include "../../runtime/frontend/pause.h"
#include "../../runtime/frontend/overlay.h"
#include "../../runtime/frontend/video.h"
#include "../../runtime/util/png.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int fails;
static void group(const char *name, int bad, const char *first)
{
    if (bad) { printf("FAIL launcher/%s: %s\n", name, first); fails++; }
    else printf("PASS launcher/%s\n", name);
}

#define CHECK(c, ...) do { if (!(c) && !bad++) snprintf(first, sizeof first, __VA_ARGS__); } while (0)

static void make_game(const char *root, const char *name, const char *disc, long long built, long long played, int app)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/Games/%s", root, name);
    mkdir(p, 0755);
    Game g;
    memset(&g, 0, sizeof g);
    snprintf(g.name, sizeof g.name, "%s", name);
    snprintf(g.title, sizeof g.title, "TITLE OF %s", name);
    snprintf(g.product, sizeof g.product, "T-1");
    snprintf(g.version, sizeof g.version, "V1.000");
    snprintf(g.disc, sizeof g.disc, "%s", disc);
    g.built = built;
    g.played = played;
    char info[1300];
    snprintf(info, sizeof info, "%s/game.txt", p);
    lib_write_info(info, &g);
    if (app) {
        snprintf(info, sizeof info, "%s/%s.app", p, name);
        mkdir(info, 0755);
    }
}

/* the built-in buttons' names, as the front end gives them */
static void default_map(PauseInfo *in)
{
    static const char *const k[PB_COUNT] = { "UP", "DOWN", "LEFT", "RIGHT", "Z", "X", "C", "A", "S", "D", "Q", "W", "RETURN" };
    static const char *const g[PB_COUNT] = { "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "RB", "X", "Y", "LB", "LT", "RT", "START" };
    for (int b = 0; b < PB_COUNT; b++) {
        snprintf(in->map[PM_KEYS1][b], sizeof in->map[0][0], "%s", k[b]);
        snprintf(in->map[PM_PAD1][b], sizeof in->map[0][0], "%s", g[b]);
        snprintf(in->map[PM_PAD2][b], sizeof in->map[0][0], "%s", g[b]);
        snprintf(in->map[PM_KEYS2][b], sizeof in->map[0][0], "-");
    }
}

int main(int argc, char **argv)
{
    if (argc != 3) { fprintf(stderr, "usage: launcher_unit ART_DIR DIR\n"); return 2; }
    const char *art = argv[1], *dir = argv[2];
    char first[512], p[1200], err[256];
    int bad;

    /* names from disc titles */
    bad = 0;
    {
        struct { const char *in, *out; } t[] = {
            { "SATURN-RECOMP TEST DISC", "Saturn-recomp Test Disc" },
            { "  twelve   SNAKES!! ", "Twelve Snakes" },
            { "PONG (12 PLAYERS)", "Pong 12 Players" },
            { "...--HIDDEN", "Hidden" },
            { "///***", "Saturn Game" },
            { "", "Saturn Game" },
            { "A VERY LONG TITLE THAT GOES ON AND ON AND ON FOREVER", "A Very Long Title That Goes On And On" },
            { "DISC/../../ETC", "Disc Etc" },
        };
        for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) {
            char out[64];
            lib_name_from_title(t[i].in, out, sizeof out);
            CHECK(!strcmp(out, t[i].out), "'%s' gave '%s', not '%s'", t[i].in, out, t[i].out);
        }
    }
    group("names", bad, first);

    /* the library: order, game.txt, unique names, played, remove, pages */
    bad = 0;
    {
        char root[1100];
        snprintf(root, sizeof root, "%s/lib", dir);
        static Library l;
        CHECK(lib_scan(&l, root) == 0 && l.count == 0, "an empty library");
        make_game(root, "Alpha", "/discs/a.cue", 100, 0, 1);
        make_game(root, "Beta", "/discs/b.cue", 200, 0, 1);
        make_game(root, "Gamma", "/discs/c.cue", 50, 300, 0);
        snprintf(p, sizeof p, "%s/Games/not-a-game", root);
        mkdir(p, 0755);                                     /* no game.txt: left out */
        CHECK(lib_scan(&l, root) == 0 && l.count == 3, "3 games, not %d", l.count);
        CHECK(l.count == 3 && !strcmp(l.games[0].name, "Gamma") && !strcmp(l.games[1].name, "Beta") &&
              !strcmp(l.games[2].name, "Alpha"), "not last played/built first");
        CHECK(l.count == 3 && !l.games[0].app_ok && l.games[1].app_ok, "app_ok wrong");
        CHECK(l.count == 3 && !strcmp(l.games[1].disc, "/discs/b.cue") && l.games[1].built == 200 &&
              !strcmp(l.games[1].title, "TITLE OF Beta"), "game.txt read back wrong");
        char nm[80];
        lib_unique_name(&l, "Beta", "/discs/other.cue", nm, sizeof nm);
        CHECK(!strcmp(nm, "Beta 2"), "another disc called Beta got '%s'", nm);
        lib_unique_name(&l, "Beta", "/discs/b.cue", nm, sizeof nm);
        CHECK(!strcmp(nm, "Beta"), "the same disc again got '%s' (should be rebuilt as Beta)", nm);
        lib_unique_name(&l, "Delta", "/discs/d.cue", nm, sizeof nm);
        CHECK(!strcmp(nm, "Delta"), "a new name got '%s'", nm);
        if (l.count == 3) {
            CHECK(lib_played(&l.games[2], 1000) == 0, "lib_played");
            lib_scan(&l, root);
            CHECK(!strcmp(l.games[0].name, "Alpha"), "a game just played is not first");
            CHECK(lib_remove(&l.games[1]) == 0, "lib_remove");
            lib_scan(&l, root);
            CHECK(l.count == 2 && !strcmp(l.games[0].name, "Alpha") && !strcmp(l.games[1].name, "Beta"),
                  "Gamma was not taken off the shelf");
            Game evil = l.games[0];
            snprintf(evil.dir, sizeof evil.dir, "%s", dir);              /* not in Games/: refused */
            CHECK(lib_remove(&evil) != 0, "removing a folder outside Games/ was not refused");
        }
        CHECK(lib_pages(&l) == 1, "pages of 2 games");
        l.count = SHELF_PER_PAGE;
        CHECK(lib_pages(&l) == 1, "pages of a full page");
        l.count = SHELF_PER_PAGE + 1;
        CHECK(lib_pages(&l) == 2, "pages of one more");
    }
    group("library", bad, first);

    /* layout against the art */
    bad = 0;
    {
        uint32_t *px;
        unsigned w, h;
        snprintf(p, sizeof p, "%s/room.png", art);
        if (png_read(p, &px, &w, &h, err, sizeof err)) { CHECK(0, "%s", err); }
        else {
            CHECK(w == ROOM_W && h == ROOM_H, "room.png is %ux%u", w, h);
            /* the TV's picture is black in the room (the launcher draws it) */
            CHECK(px[(TV_Y + TV_H / 2) * w + TV_X + TV_W / 2] == 0 && px[(TV_Y + 8) * w + TV_X + 8] == 0 &&
                  px[(TV_Y + TV_H - 9) * w + TV_X + TV_W - 9] == 0, "the TV's picture is not where layout.h says");
            CHECK(px[(TV_Y + TV_H / 2) * w + TV_X - 3] != 0, "the TV's picture is wider than layout.h says");
            /* empty case places where the shelf is */
            for (int k = 0; k < SHELF_COLS * SHELF_ROWS; k++) {
                int x = shelf_x(k % SHELF_COLS), y = shelf_y(k / SHELF_COLS);
                /* empty (dark) where a case goes, the shelf's light board just below */
                for (int dy = 2; dy < CASE_H - 2; dy += 8)
                    for (int dx = 2; dx < CASE_W - 2; dx += 6) {
                        uint32_t c = px[(y + dy) * w + x + dx];
                        CHECK((c >> 16 & 255) < 0x50 && (c >> 8 & 255) < 0x50 && (c & 255) < 0x50, "no empty case place at %d,%d", x, y);
                    }
                uint32_t b = px[(y + CASE_H + 2) * w + x + CASE_W / 2];
                CHECK((b >> 16 & 255) > 0x50, "no shelf board under the case place at %d,%d", x, y);
            }
            /* the console's light (off) and the pads' lights */
            CHECK(px[CONSOLE_LED_Y * w + CONSOLE_LED_X] == 0x3A2020, "the console's light is not at %d,%d", CONSOLE_LED_X, CONSOLE_LED_Y);
            /* the pads' lights sit on their red start buttons */
            for (int k = 0; k < 2; k++) {
                uint32_t c = px[(k ? PAD2_LED_Y : PAD1_LED_Y) * w + (k ? PAD2_LED_X : PAD1_LED_X)];
                CHECK((c >> 16 & 255) > 0x80 && (c >> 8 & 255) < 0x40, "a pad's light is not where layout.h says");
            }
            free(px);
        }
        snprintf(p, sizeof p, "%s/case.png", art);
        if (png_read_rgba(p, &px, &w, &h, err, sizeof err)) { CHECK(0, "%s", err); }
        else {
            CHECK(w == CASE_W && h == CASE_H, "case.png is %ux%u", w, h);
            int holes = 0;
            for (unsigned y = 0; y < h; y++)
                for (unsigned x = 0; x < w; x++) {
                    int in = (int)x >= COVER_X && (int)x < COVER_X + COVER_W && (int)y >= COVER_Y && (int)y < COVER_Y + COVER_H;
                    if ((px[y * w + x] >> 24) == 0) { holes++; CHECK(in, "case.png is see-through at %u,%u, outside the cover", x, y); }
                }
            CHECK(holes == COVER_W * COVER_H, "the cover window has %d see-through dots, not %d", holes, COVER_W * COVER_H);
            free(px);
        }
        const char *need[] = { "glass.png", "case_glare.png", "case_empty.png", "case_hi.png", "console_led.png", "pad_led.png" };
        for (unsigned i = 0; i < sizeof need / sizeof need[0]; i++) {
            snprintf(p, sizeof p, "%s/%s", art, need[i]);
            CHECK(!png_read_rgba(p, &px, &w, &h, err, sizeof err), "%s", err);
            if (!strcmp(need[i], "glass.png")) CHECK(w == TV_W && h == TV_H, "glass.png is %ux%u", w, h);
            free(px);
        }
    }
    group("layout", bad, first);

    /* the font: every character the menus and the launcher use */
    bad = 0;
    {
        const char *used = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 :<>/.,'%!?-()+";
        for (const char *c = used; *c; c++) {
            const uint8_t *g = font_glyph(*c);
            int dots = 0;
            for (int r = 0; r < FONT_H; r++) dots += g[r] != 0;
            CHECK(font_has(*c) && (dots || *c == ' '), "no glyph for '%c'", *c);
        }
        CHECK(font_width("") == 0 && font_width("A") == 5 && font_width("AB") == 11, "font_width");
        CHECK(font_glyph('a') == font_glyph('A'), "lower case is not drawn as upper case");
    }
    group("font", bad, first);

    /* the pause menu: moving, wrapping, pages, what it asks for */
    bad = 0;
    {
        Pause pm;
        PauseInfo in;
        memset(&in, 0, sizeof in);
        in.slot = 1;
        in.rewind = 1;
        in.can_quit = 1;
        char row[64];
        pause_open(&pm);
        CHECK(pm.open && pm.page == PAGE_MAIN && pm.sel == 0, "opens on RESUME");
        CHECK(!strcmp(pause_row(&pm, &in, 0, row, sizeof row), "RESUME"), "row 0 is '%s'", row);
        CHECK(!strcmp(pause_row(&pm, &in, 2, row, sizeof row), "LOAD STATE (EMPTY)"), "an empty slot: '%s'", row);
        CHECK(!strcmp(pause_row(&pm, &in, 14, row, sizeof row), "QUIT"), "row 14 is '%s'", row);
        in.can_quit = 0;
        CHECK(!pause_row(&pm, &in, 14, row, sizeof row)[0], "QUIT shown though the program cannot quit");
        in.can_quit = 1;
        CHECK(pause_key(&pm, PK_UP, &in) == PA_NONE && pm.sel == 14, "up from the top does not wrap to the bottom");
        CHECK(pause_key(&pm, PK_DOWN, &in) == PA_NONE && pm.sel == 0, "down from the bottom does not wrap");
        pause_key(&pm, PK_DOWN, &in);                          /* SAVE */
        CHECK(pause_key(&pm, PK_OK, &in) == PA_SAVE && !pm.open, "SAVE STATE");
        pause_open(&pm);
        pm.sel = 2;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_NONE && pm.open, "LOAD STATE of an empty slot did something");
        in.slot_used = 1;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_LOAD && !pm.open, "LOAD STATE");
        pause_open(&pm);
        pm.sel = 3;
        CHECK(pause_key(&pm, PK_RIGHT, &in) == PA_SLOT_NEXT && pause_key(&pm, PK_LEFT, &in) == PA_SLOT_PREV, "slot left/right");
        pm.sel = 4;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_REWIND, "REWIND");
        pm.sel = 9;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_NONE && pm.page == PAGE_PADS && pm.sel == 0, "CONTROLLERS page");
        CHECK(pause_key(&pm, PK_OK, &in) == PA_SWAP, "SWAP PLAYERS");
        pause_key(&pm, PK_DOWN, &in);
        pause_key(&pm, PK_DOWN, &in);
        CHECK(pause_key(&pm, PK_OK, &in) == PA_NONE && pm.page == PAGE_PAIR, "pairing page");
        CHECK(pause_key(&pm, PK_BACK, &in) == PA_NONE && pm.page == PAGE_PADS, "back from pairing");
        CHECK(pause_key(&pm, PK_BACK, &in) == PA_NONE && pm.page == PAGE_MAIN && pm.sel == 9, "back from controllers");
        CHECK(pause_key(&pm, PK_BACK, &in) == PA_RESUME && !pm.open, "back from the main page resumes");
        pause_open(&pm);
        pm.sel = 13;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_RESET && !pm.open, "RESET");
        pause_open(&pm);
        pm.sel = 14;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_QUIT, "QUIT");
        CHECK(pause_key(&pm, PK_CLOSE, &in) == PA_RESUME && !pm.open, "Esc closes it");
        CHECK(pause_key(&pm, PK_OK, &in) == PA_NONE, "a closed menu took a key");
        /* drawn on every picture size without writing outside it */
        int sizes[][2] = { { 320, 224 }, { 352, 240 }, { 704, 480 }, { 640, 512 }, { 320, 448 } };
        for (unsigned s = 0; s < 5; s++) {
            int w = sizes[s][0], h = sizes[s][1];
            uint32_t *buf = calloc((size_t)(w * h + 64), 4);
            for (int k = 0; k < 64; k++) buf[w * h + k] = 0xDEADBEEF;
            Ov o;
            ov_init(&o, buf, w, h, w);
            default_map(&in);
            pm.map_src = 0;
            for (int page = 0; page <= PAGE_COUNT; page++) {
                pause_open(&pm);
                pm.page = page < PAGE_COUNT ? page : PAGE_KEYS;
                pm.keys_page = page == PAGE_COUNT;
                pause_draw(&pm, &in, &o);
            }
            ov_fps(&o, "240 FPS >>", OV_WHITE);
            ov_toast(&o, "A RATHER LONG MESSAGE ABOUT A CONTROLLER THAT JOINED AS PLAYER 2", 100);
            int ok = 1;
            for (int k = 0; k < 64; k++) ok &= buf[w * h + k] == 0xDEADBEEF;
            CHECK(ok, "drawing the menu on %dx%d wrote past the picture", w, h);
            CHECK(o.uw == (w >= 640 ? w / 2 : w) && o.uh == (h >= 400 ? h / 2 : h), "UI scale on %dx%d", w, h);
            free(buf);
        }
    }
    group("pause", bad, first);

    /* plans/13b-extras.md: SOUND, WINDOW, FPS and ALL KEYS rows, the
     * ALL KEYS pages, the FPS box's text and colours */
    bad = 0;
    {
        Pause pm;
        PauseInfo in;
        memset(&in, 0, sizeof in);
        in.slot = 1;
        in.can_quit = 1;
        in.volume = 80;
        in.scale = 3;
        char row[64];
        pause_open(&pm);
        static const char *want[] = { "RESUME", "SAVE STATE", "LOAD STATE (EMPTY)", "SLOT  < 1 >", "REWIND  OFF",
                                      "SOUND  < 80% >", "WINDOW  < 3X >", "VIDEO", "FPS  OFF", "CONTROLLERS", "RECORD  OFF",
                                      "SAVE PICTURE", "ALL KEYS", "RESET", "QUIT", "" };
        for (int i = 0; i < 16; i++)
            CHECK(!strcmp(pause_row(&pm, &in, i, row, sizeof row), want[i]), "row %d is '%s', not '%s'", i, row, want[i]);
        in.mute = 1; in.fullscreen = 1; in.fps = 1;
        CHECK(!strcmp(pause_row(&pm, &in, 5, row, sizeof row), "SOUND  < OFF >"), "muted: '%s'", row);
        CHECK(!strcmp(pause_row(&pm, &in, 6, row, sizeof row), "WINDOW  < FULL >"), "full screen: '%s'", row);
        CHECK(!strcmp(pause_row(&pm, &in, 8, row, sizeof row), "FPS  ON"), "FPS on: '%s'", row);
        pm.sel = 5;
        CHECK(pause_key(&pm, PK_LEFT, &in) == PA_VOL_DOWN && pause_key(&pm, PK_RIGHT, &in) == PA_VOL_UP &&
              pause_key(&pm, PK_OK, &in) == PA_MUTE && pm.open, "SOUND: left, right, Return");
        pm.sel = 6;
        CHECK(pause_key(&pm, PK_LEFT, &in) == PA_WIN_PREV && pause_key(&pm, PK_RIGHT, &in) == PA_WIN_NEXT &&
              pause_key(&pm, PK_OK, &in) == PA_FULL && pm.open, "WINDOW: left, right, Return");
        pm.sel = 8;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_FPS && pause_key(&pm, PK_RIGHT, &in) == PA_FPS && pm.open, "FPS: Return, right");
        /* plans/16: RECORD (Return or left/right) and SAVE PICTURE stay in the menu */
        in.recording = 1;
        CHECK(!strcmp(pause_row(&pm, &in, 10, row, sizeof row), "RECORD  ON"), "recording: '%s'", row);
        pm.sel = 10;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_RECORD && pause_key(&pm, PK_LEFT, &in) == PA_RECORD && pm.open, "RECORD: Return, left");
        pm.sel = 11;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_PICTURE && pm.open, "SAVE PICTURE");
        pm.sel = 12;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_NONE && pm.page == PAGE_KEYS && pm.keys_page == 0, "ALL KEYS opens on THE GAME");
        CHECK(pause_key(&pm, PK_RIGHT, &in) == PA_NONE && pm.keys_page == 1, "right: THE WINDOW");
        CHECK(pause_key(&pm, PK_LEFT, &in) == PA_NONE && pm.keys_page == 0, "left: THE GAME");
        CHECK(pause_key(&pm, PK_BACK, &in) == PA_NONE && pm.page == PAGE_MAIN && pm.sel == 12, "back from ALL KEYS");
        pause_key(&pm, PK_OK, &in);
        CHECK(pause_key(&pm, PK_OK, &in) == PA_NONE && pm.page == PAGE_MAIN && pm.open, "Return on ALL KEYS goes back");
        char kt[64];
        default_map(&in);
        /* the pages name the real keys (padmap.c, pads.c, fe_menu_items) */
        CHECK(!strcmp(pause_keys_text(&in, 0, 2, 1, kt, sizeof kt), "Z X C") && !strcmp(pause_keys_text(&in, 0, 3, 1, kt, sizeof kt), "A S D") &&
              !strcmp(pause_keys_text(&in, 0, 4, 1, kt, sizeof kt), "Q W") && !strcmp(pause_keys_text(&in, 0, 5, 1, kt, sizeof kt), "RETURN"), "THE GAME's keyboard keys");
        CHECK(!strcmp(pause_keys_text(&in, 0, 6, 2, kt, sizeof kt), "BACK, HOME") && !strcmp(pause_keys_text(&in, 0, 7, 2, kt, sizeof kt), "L3 (HELD)") &&
              !strcmp(pause_keys_text(&in, 0, 8, 2, kt, sizeof kt), "R3 (HELD)"), "THE GAME's controller extras");
        int fkey = 0, vkey = 0, pkey = 0, n1 = 0;
        for (int i = 0; pause_keys_text(&in, 1, i, 0, kt, sizeof kt); i++, n1++) {
            if (!strcmp(pause_keys_text(&in, 1, i, 0, kt, sizeof kt), "F") && !strcmp(pause_keys_text(&in, 1, i, 1, kt, sizeof kt), "SHOW FPS")) fkey = 1;
            if (!strcmp(pause_keys_text(&in, 1, i, 0, kt, sizeof kt), "V") && !strcmp(pause_keys_text(&in, 1, i, 1, kt, sizeof kt), "MOVIE START / STOP")) vkey = 1;
            if (!strcmp(pause_keys_text(&in, 1, i, 0, kt, sizeof kt), "P") && !strcmp(pause_keys_text(&in, 1, i, 1, kt, sizeof kt), "SAVE A PICTURE")) pkey = 1;
        }
        CHECK(fkey && vkey && pkey && n1 == 15 && !pause_keys_text(&in, 1, 15, 0, kt, sizeof kt) && !pause_keys_text(&in, 0, 11, 0, kt, sizeof kt) && !pause_keys_text(&in, 1, 0, 2, kt, sizeof kt),
              "THE WINDOW: F, V, P and 15 lines (%d)", n1);
        CHECK(!strcmp(pause_keys_text(&in, 0, 9, 1, kt, sizeof kt), "P") && !strcmp(pause_keys_text(&in, 0, 9, 2, kt, sizeof kt), "SHARE") &&
              !strcmp(pause_keys_text(&in, 0, 10, 1, kt, sizeof kt), "V") && !strcmp(pause_keys_text(&in, 0, 10, 2, kt, sizeof kt), "SHARE (HELD 1 S)"),
              "THE GAME: P and V, Share on a controller");

        /* the FPS box: text, and white / yellow (below 90%) / red (below 75%) */
        char t[32];
        CHECK(ov_fps_text(60, 60, 0, 0, -1, t, sizeof t) == OV_WHITE && !strcmp(t, "60 FPS"), "60 of 60: %s", t);
        CHECK(ov_fps_text(54, 60, 0, 0, -1, t, sizeof t) == OV_WHITE, "54 of 60 is 90%%: white");
        CHECK(ov_fps_text(53, 60, 0, 0, -1, t, sizeof t) == OV_YELLOW, "53 of 60: yellow");
        CHECK(ov_fps_text(45, 60, 0, 0, -1, t, sizeof t) == OV_YELLOW, "45 of 60 is 75%%: yellow");
        CHECK(ov_fps_text(44, 60, 0, 0, -1, t, sizeof t) == OV_RED && !strcmp(t, "44 FPS"), "44 of 60: red");
        CHECK(ov_fps_text(45, 50, 0, 0, -1, t, sizeof t) == OV_WHITE && ov_fps_text(44, 50, 0, 0, -1, t, sizeof t) == OV_YELLOW &&
              ov_fps_text(37, 50, 0, 0, -1, t, sizeof t) == OV_RED, "PAL: 45 white, 44 yellow, 37 red");
        CHECK(ov_fps_text(240, 60, 1, 0, -1, t, sizeof t) == OV_WHITE && !strcmp(t, "240 FPS >>"), "fast forward: %s", t);
        CHECK(ov_fps_text(0, 60, 0, 1, -1, t, sizeof t) == OV_YELLOW && !strcmp(t, "<< REWIND"), "rewinding: %s", t);
        /* plans/15: the interpreted share, only when known */
        CHECK(ov_fps_text(9, 60, 0, 0, 80, t, sizeof t) == OV_RED && !strcmp(t, "9 FPS  INT 80%"), "INT share: %s", t);
        CHECK(ov_fps_text(60, 60, 0, 0, 0, t, sizeof t) == OV_WHITE && !strcmp(t, "60 FPS  INT 0%"), "INT 0: %s", t);
        CHECK(ov_fps_text(0, 60, 0, 1, 50, t, sizeof t) == OV_YELLOW && !strcmp(t, "<< REWIND"), "rewinding hides INT: %s", t);
    }
    group("extras", bad, first);

    /* plans/19-polish.md: the VIDEO and REMAP BUTTONS pages, ALL KEYS
     * showing the layout in use */
    bad = 0;
    {
        Pause pm;
        PauseInfo in;
        char row[64], kt[64];
        memset(&in, 0, sizeof in);
        memset(&pm, 0, sizeof pm);
        in.slot = 1;
        in.scale = 5;
        in.scaling = 1; in.shape = 1; in.filter = 2;
        in.polygons = 3;
        default_map(&in);
        pause_open(&pm);
        pm.sel = 7;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_NONE && pm.page == PAGE_VIDEO && pm.sel == 0, "VIDEO opens its page");
        static const char *vid[] = { "WINDOW SIZE  < 5X >", "FULL SCREEN  OFF", "SCALING  < FILL >", "SHAPE  < 4:3 >", "FILTER  < CRT >", "POLYGONS  < 3X >", "BACK", "" };
        for (int i = 0; i < 8; i++) CHECK(!strcmp(pause_row(&pm, &in, i, row, sizeof row), vid[i]), "VIDEO row %d is '%s', not '%s'", i, row, vid[i]);
        static const int want[6][3] = { { PA_SIZE_PREV, PA_SIZE_NEXT, PA_SIZE_NEXT }, { PA_FULL, PA_FULL, PA_FULL },
                                        { PA_SCALING_PREV, PA_SCALING_NEXT, PA_SCALING_NEXT }, { PA_SHAPE, PA_SHAPE, PA_SHAPE },
                                        { PA_FILTER_PREV, PA_FILTER_NEXT, PA_FILTER_NEXT },
                                        { PA_POLYGONS_PREV, PA_POLYGONS_NEXT, PA_POLYGONS_NEXT } };
        for (int i = 0; i < 6; i++) {
            pm.sel = i;
            CHECK(pause_key(&pm, PK_LEFT, &in) == want[i][0] && pause_key(&pm, PK_RIGHT, &in) == want[i][1] &&
                  pause_key(&pm, PK_OK, &in) == want[i][2] && pm.page == PAGE_VIDEO, "VIDEO row %d: left, right, Return", i);
        }
        in.polygons = 1;
        CHECK(!strcmp(pause_row(&pm, &in, 5, row, sizeof row), "POLYGONS  < ORIGINAL >"), "POLYGONS at 1 is '%s'", row);
        CHECK(vid_polygons_step(1, 1) == 2 && vid_polygons_step(4, 1) == 1 && vid_polygons_step(1, -1) == 4 && vid_polygons_step(3, -1) == 2 &&
              vid_polygons_step(9, -1) == 3, "the sizes POLYGONS goes through");
        CHECK(pause_key(&pm, PK_BACK, &in) == PA_NONE && pm.page == PAGE_MAIN && pm.sel == 7, "back from VIDEO");
        pm.sel = 9;
        pause_key(&pm, PK_OK, &in);
        pause_key(&pm, PK_DOWN, &in);
        CHECK(pause_key(&pm, PK_OK, &in) == PA_NONE && pm.page == PAGE_REMAP && pm.map_src == PM_KEYS1, "REMAP BUTTONS opens on player 1's keyboard");
        CHECK(!strcmp(pause_row(&pm, &in, 5, row, sizeof row), "A      Z"), "REMAP row 5 is '%s'", row);
        pm.sel = 5;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_NONE && pm.wait && pm.wait_btn == PB_A, "Return on A does not wait for a key");
        CHECK(!strcmp(pause_row(&pm, &in, 5, row, sizeof row), "A      PRESS A KEY..."), "waiting: '%s'", row);
        CHECK(pause_key(&pm, PK_DOWN, &in) == PA_NONE && pm.sel == 5 && pm.wait, "the menu moved while waiting for a key");
        pm.wait = 0;
        pause_key(&pm, PK_RIGHT, &in);
        CHECK(pm.map_src == PM_PAD1 && !strcmp(pause_row(&pm, &in, 7, row, sizeof row), "C      RB"), "player 1's pad: '%s'", row);
        CHECK(pause_key(&pm, PK_OK, &in) == PA_NONE && !pm.wait && pm.note[0], "waits for a pad that is not there");
        in.pad[0].present = 1;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_NONE && pm.wait, "does not wait for a pad button");
        pm.wait = 0;
        pause_key(&pm, PK_LEFT, &in);
        pause_key(&pm, PK_LEFT, &in);
        CHECK(pm.map_src == PM_PAD2, "left from player 1's keyboard does not wrap");
        pm.sel = 14;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_MAP_ALL_GAMES, "USE FOR ALL GAMES");
        pm.sel = 15;
        CHECK(pause_key(&pm, PK_OK, &in) == PA_MAP_RESET, "RESET TO DEFAULT");
        CHECK(pause_key(&pm, PK_BACK, &in) == PA_NONE && pm.page == PAGE_PADS && pm.sel == 1, "back from REMAP BUTTONS");
        /* ALL KEYS: the layout in use, cut to fit its columns (13 and 22 letters) */
        CHECK(!strcmp(pause_keys_text(&in, 0, 1, 1, kt, sizeof kt), "ARROWS"), "arrows");
        snprintf(in.map[PM_KEYS1][PB_A], 12, "K");
        CHECK(!strcmp(pause_keys_text(&in, 0, 2, 1, kt, sizeof kt), "K X C"), "A on K: '%s'", kt);
        for (int b = 0; b < PB_COUNT; b++) {
            snprintf(in.map[PM_KEYS1][b], 12, "R.SHIFTLONG");
            snprintf(in.map[PM_PAD1][b], 12, "PADDLE 1234");
        }
        for (int i = 1; i < 6; i++)
            CHECK(strlen(pause_keys_text(&in, 0, i, 1, kt, sizeof kt)) <= 13 && strlen(pause_keys_text(&in, 0, i, 2, kt, sizeof kt)) <= 22, "line %d does not fit", i);
    }
    group("video-remap", bad, first);
    return fails ? 1 : 0;
}
