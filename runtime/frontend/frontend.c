/* The front end: run a Saturn disc image in a window. See frontend.h,
 * plans/06-vdp2-display.md and plans/11-macos-app.md.
 *
 *   PROGRAM [options] [DISC]
 *
 * Boots DISC (.iso, .bin or .cue) through the HLE BIOS and shows each
 * finished frame scaled up (aspect kept, integer scale) at the Saturn's
 * frame rate. Keyboard and game controllers drive the pads (padmap.h):
 * keyboard and the first controller on port 1, a second controller on
 * port 2; controllers can be plugged in and out while it runs. With no
 * DISC the app boots the disc in its bundle; otherwise (or with none
 * there) the open dialog is shown. Cmd-O opens another disc, and a disc
 * file dropped on the window or the app icon does too.
 *
 * Options, for checks without a person:
 *   --frames N         stop after N frames (no frame pacing, as fast as it goes)
 *   --headless         SDL's offscreen video driver: no window on screen
 *   --screenshot F     write the last frame to F (PNG) when it stops
 *   --keys LIST        press and release keys: FRAME:+NAME or FRAME:-NAME,
 *                      comma separated, NAME as SDL names keys (Z, Return,
 *                      Right), optionally after cmd+, ctrl+, shift+ (cmd+2).
 *                      The events go through SDL's own queue.
 *   --vpad LIST        attach a virtual SDL game controller and press its
 *                      buttons: FRAME:+NAME or FRAME:-NAME, NAME as in SDL
 *                      mapping strings by position: a (south), b (east),
 *                      x (west), y (north), start, dpup, leftshoulder, ...
 *   --menu LIST        perform menu items as if clicked: FRAME:Title
 *   --menu-dump        print the menu items and stop
 *   --drop LIST        drop disc files on the window: FRAME:PATH
 *   --prefs DIR        settings and backup RAM go in DIR (satview saves
 *                      nothing without it; the app uses its prefs folder)
 *   --scale N          window size: N times the picture (default 3, or
 *                      the saved setting)
 *   --wav F            write the sound to F (16-bit stereo, 44100 Hz)
 *   --mute             no audio device (with --headless SDL's dummy audio
 *                      driver is used, so nothing is heard either way)
 *
 *   --vpad LIST also: FRAME:+P.NAME / FRAME:-P.NAME for virtual pad P (1 or
 *                      2), FRAME:unplug.P and FRAME:plug.P to take it out
 *                      and put it back (plans/13-gui.md)
 *   --pad-log          print a PAD line when a controller joins or leaves
 *   --ui-shot F        write the picture as shown (menu and messages on
 *                      top) to F when it stops
 *   --state-sum        print "STATE <adler32>" of the machine when it stops
 *                      (save states and rewind are checked with it)
 *   --fps-log          print "FPS n" each time the frame rate is measured
 *                      (twice a second; plans/13b-extras.md)
 *   --paced            keep real frame pacing with --frames (the FPS is then
 *                      measured on the real clock; without it a check's
 *                      clock moves one Saturn frame per frame shown)
 *   --report F         write the black-screen report to F when it stops
 *                      (plans/14-speed-black-screens.md)
 *   --profile          print where the real time went when it stops
 *                      ("PROFILE part seconds percent"; plans/15)
 *   --record F         record a movie of the whole run to F (plans/16)
 *   --record-dir D     movies and pictures (V, P) go in D, not
 *                      ~/Movies/SATURN RECOMP
 *   --record-time T    name them with the time T ("2026-12-07 at
 *                      09.30.12"), not the clock's
 *   --pal              PAL timing (50 Hz, 313 lines)
 *   --cart none|1m|4m  the RAM cartridge in the slot (4m unless told otherwise)
 *   --polygons N       draw polygons at N times the Saturn's size, 1..9
 *                      (plans/24)
 *   --vram-timing      screens read only the VRAM banks the program gave them
 *                      time for, as on the real VDP2 (off; plans/20)
 *   --shared DIR       the buttons for all games are kept in DIR (default:
 *                      the folder the app's prefs folder is in, or the
 *                      --prefs folder itself; plans/19-polish.md)
 *   --window WxH       open the window this size, for checks
 *   --win-shot F       write the window as it is drawn (scaling, filter,
 *                      menu and all) to F when it stops
 *   --keys LIST also: FRAME:record (start or stop a movie, as V) and
 *                      FRAME:snap (save a picture, as P)
 *
 * Movies and pictures (plans/16-record-screenshots.md): V starts and stops
 * a movie, P saves a picture of the game; the pause menu, the Capture menu
 * and a pad's Share button (tap: picture, hold 1 s: movie) do the same.
 * They go to ~/Movies/SATURN RECOMP as "<disc title> <date> at
 * <time>.mov/.png". The movie gets every frame the machine makes (fast
 * forward too) with its sound; rewinding is recorded as shown, silent; the
 * pause menu stops it; a blinking REC is shown in the window only.
 *
 * No picture (display off, or one flat colour) for 10 seconds: a "NO
 * PICTURE" note with the most likely reason stays on screen while it
 * lasts, and report.txt in the prefs folder says more (report.h).
 *
 * In the app (plans/13-gui.md): Esc or a controller's Back/Home button
 * opens the pause menu; Cmd-S / Cmd-L save and load a state in the slot
 * (Ctrl-1..4); holding Backspace or L3 rewinds, Tab or R3 fast forwards.
 * F shows or hides the FPS box (plans/13b-extras.md).
 *
 * Buttons (plans/19-polish.md): the pause menu's REMAP BUTTONS changes which
 * key or pad button each Saturn button is on. A game's layout is in
 * states/<product>_<version>.buttons.txt, beside its save states; a game
 * without one uses buttons.txt of all games (USE FOR ALL GAMES), or the
 * built-in layout. The menus themselves always use the built-in one.
 *
 * Picture (plans/19-polish.md): video.h says where it goes (SHARP, FILL,
 * STRETCH; square pixels or 4:3) and makes the filters' overlay. With a
 * filter on, the menu and messages are drawn over it, not under. Movies and
 * pictures are made from the machine's own frame (or the one with larger
 * polygons, plans/24), so they never have it.
 *
 * Sound (plans/09-scsp-68k.md): the samples the SCSP makes during a frame
 * go to an SDL audio stream after the frame. The machine is paced by the
 * picture; if the stream builds up more than a quarter of a second the
 * extra is dropped, so the sound never lags far behind. The volume
 * setting is the stream's gain, so --wav records the machine's output.
 */
#include "frontend.h"
#include "padmap.h"
#include "settings.h"
#include "pads.h"
#include "pause.h"
#include "overlay.h"
#include "rewind.h"
#include "record.h"
#include "video.h"
#include "../saturn/state.h"
#include "../saturn/report.h"
#include "../saturn/smpc.h"
#include "../saturn/vdp1_hi.h"
#include "../hle/hle_bios.h"
#include "../sh2/sh2_isa.h"
#include "../disc/disc.h"
#include "../util/png.h"
#include "../util/wav.h"
#include "../util/prof.h"
#include <SDL3/SDL.h>
#include <zlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>
#include <time.h>

#define CHUNK_CYCLES 4096u
#define MAX_SCRIPT 64
#define BACKUP_SAVE_NS 5000000000ull      /* save changed backup RAM every 5 s */
#define REWIND_EVERY   2                  /* frames between rewind states */
#define REWIND_STATES  900                /* 30 s at 60 frames a second */
#define REWIND_BYTES   ((size_t)256 << 20)
#define FAST_FRAMES    4                  /* frames run per frame shown in fast forward */
#define TOAST_FRAMES   150
#define FPS_EVERY_NS   500000000ull       /* the FPS box is updated twice a second */
#define SHARE_HOLD     60                 /* frames the Share button is held for a movie (1 s) */

const FeMenuItem fe_menu_items[] = {
    { "Disc",  "Open Disc...", "O",    FE_MOD_CMD,                FE_CMD_OPEN },
    { "Disc",  "Reset",        "R",    FE_MOD_CMD,                FE_CMD_RESET },
    { "View",  "Scale 1x",     "1",    FE_MOD_CMD,                FE_CMD_SCALE1 },
    { "View",  "Scale 2x",     "2",    FE_MOD_CMD,                FE_CMD_SCALE2 },
    { "View",  "Scale 3x",     "3",    FE_MOD_CMD,                FE_CMD_SCALE3 },
    { "View",  "Scale 4x",     "4",    FE_MOD_CMD,                FE_CMD_SCALE4 },
    { "View",  "Scale 5x",     "5",    FE_MOD_CMD,                FE_CMD_SCALE5 },
    { "View",  "Scale 6x",     "6",    FE_MOD_CMD,                FE_CMD_SCALE6 },
    { "View",  "Full Screen",  "Return", FE_MOD_CMD,              FE_CMD_FULLSCREEN },
    { "View",  "Show FPS",     "",     0,                         FE_CMD_FPS },
    { "View",  "Scaling: Sharp",       "", 0,                     FE_CMD_SHARP },
    { "View",  "Scaling: Fill",        "", 0,                     FE_CMD_FILL },
    { "View",  "Scaling: Stretch",     "", 0,                     FE_CMD_STRETCH },
    { "View",  "Shape: Square Pixels", "", 0,                     FE_CMD_SQUARE },
    { "View",  "Shape: 4:3",           "", 0,                     FE_CMD_43 },
    { "View",  "Filter: Off",          "", 0,                     FE_CMD_NO_FILTER },
    { "View",  "Filter: Scanlines",    "", 0,                     FE_CMD_SCANLINES },
    { "View",  "Filter: CRT",          "", 0,                     FE_CMD_CRT },
    { "View",  "Polygons: Original",   "", 0,                     FE_CMD_POLY1 },
    { "View",  "Polygons: 2x",         "", 0,                     FE_CMD_POLY2 },
    { "View",  "Polygons: 3x",         "", 0,                     FE_CMD_POLY3 },
    { "View",  "Polygons: 4x",         "", 0,                     FE_CMD_POLY4 },
    { "Sound", "Volume Up",    "Up",   FE_MOD_CMD,                FE_CMD_VOL_UP },
    { "Sound", "Volume Down",  "Down", FE_MOD_CMD,                FE_CMD_VOL_DOWN },
    { "Sound", "Mute",         "M",    FE_MOD_CMD | FE_MOD_SHIFT, FE_CMD_MUTE },
    { "State", "Save State",   "S",    FE_MOD_CMD,                FE_CMD_SAVE_STATE },
    { "State", "Load State",   "L",    FE_MOD_CMD,                FE_CMD_LOAD_STATE },
    { "State", "Slot 1",       "1",    FE_MOD_CTRL,               FE_CMD_SLOT1 },
    { "State", "Slot 2",       "2",    FE_MOD_CTRL,               FE_CMD_SLOT2 },
    { "State", "Slot 3",       "3",    FE_MOD_CTRL,               FE_CMD_SLOT3 },
    { "State", "Slot 4",       "4",    FE_MOD_CTRL,               FE_CMD_SLOT4 },
    { "State", "Rewind",       "",     0,                         FE_CMD_REWIND },
    { "State", "Pause Menu",   "P",    FE_MOD_CMD,                FE_CMD_PAUSE },
    /* plans/16: V and P are the keys (handled by the front end itself, so
     * no key equivalent here: a key would reach both) */
    { "Capture", "Record Movie",           "", 0,             FE_CMD_RECORD },
    { "Capture", "Save Picture",           "", 0,             FE_CMD_SNAP },
    { "Capture", "Show Recordings Folder", "", 0,             FE_CMD_REVEAL },
};
const int fe_menu_count = (int)(sizeof fe_menu_items / sizeof fe_menu_items[0]);

typedef struct { unsigned frame; int down; int code; int mods; const char *text; int pad; int plug; } ScriptStep;

/* the samples of the frame being run */
typedef struct {
    int16_t buf[2 * 8192];
    uint32_t n;
    WavOut  wav;
    int     wav_on;
} Audio;

static void on_audio(void *ctx, int16_t l, int16_t r)
{
    Audio *a = ctx;
    if (a->wav_on) wav_add(&a->wav, l, r);
    if (a->n < 8192) { a->buf[2 * a->n] = l; a->buf[2 * a->n + 1] = r; a->n++; }
}

/* ---- the whole front end's state ---- */
typedef struct {
    const FeHooks *h;
    const char *prog;
    Saturn *S;
    Disc    disc[2];
    int     cur;                  /* disc[cur] is in the drive, -1 none */
    char    disc_path[1024];
    int     booted, finished;
    char    prefs[1024];          /* "" = nothing saved */
    char    bup_path[1100];
    uint8_t bup_saved[FE_BACKUP_SIZE];
    uint64_t bup_next_ns;
    FeSettings set;
    int     scale_arg;
    SDL_Window *win;
    SDL_AudioStream *astream;
    unsigned ev_cmd, ev_open;     /* our SDL event types */
    int     menu_on;
    int     last_cmd;
    uint64_t last_cmd_ns;
    int     headless;
    unsigned lw, lh;              /* the picture's shape, for the window size */
    Audio   au;
    /* plans/13-gui.md */
    IpInfo  ip;                   /* the disc booted */
    Pads    pads;
    Pause   pause;
    int     quit;
    Rewind *rw;
    uint8_t *snap;                /* a state's room */
    unsigned run_frames;          /* frames run since boot */
    int     rewinding, fast;
    char    toast[96];
    int     toast_left;           /* frames the message stays */
    uint32_t *ui;                 /* the picture with the menu on top */
    /* plans/13b-extras.md: the frame rate */
    unsigned long long frames_total;  /* frames run, never reset */
    uint64_t fps_t[2];            /* the clock one second and half a second ago */
    unsigned long long fps_f[2];  /* frames_total then */
    uint64_t fps_next;            /* the next measurement */
    int     fps_value;            /* frames in the last second, -1 not yet known */
    int     fps_log;
    int     int_pct;              /* interpreted share at the last measurement, -1 not known */
    /* plans/14-speed-black-screens.md: why the screen is black */
    Report  rep;
    char    rep_short[64];
    int     rep_written;          /* report.txt written for this boot */
    /* plans/16-record-screenshots.md: movies and pictures */
    char    rec_dir[1024];        /* "" = ~/Movies/SATURN RECOMP */
    const char *rec_time;         /* a fixed time for the names (checks) */
    char    rec_path[1200];       /* the movie being made */
    int     pal;                  /* --pal */
    unsigned cart;                /* --cart: MB of the RAM cartridge, 0 none */
    unsigned share_held;          /* frames the pad's Share button is held */
    /* plans/19-polish.md: buttons and the picture */
    PadLayout map;                /* the layout in use */
    char    shared[1024];         /* the folder of buttons.txt for all games, "" none */
    SDL_Renderer *ren;
    SDL_Texture *tex;             /* the frame */
    SDL_Texture *step;            /* the frame drawn larger in whole steps (FILL, STRETCH) */
    SDL_Texture *hitex;          /* the picture with large polygons (plans/24) */
    SDL_Texture *filt;            /* the filter's overlay, for filt_rect, filt_h and filt_kind */
    VidRect filt_rect;
    int     filt_h, filt_kind;
    SDL_Texture *uitex;           /* the menu and messages, over a filter */
    uint32_t *layer;
} Fe;

static void toast(Fe *f, const char *msg)
{
    snprintf(f->toast, sizeof f->toast, "%s", msg);
    f->toast_left = TOAST_FRAMES;
}

static void say(Fe *f, const char *msg)
{
    fprintf(stderr, "%s: %s\n", f->prog, msg);
    if (!f->headless && f->win) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, f->h->name, msg, f->win);
}

static int parse_script(const char *list, ScriptStep *steps, int *n, int kind)
{
    char buf[4096];
    snprintf(buf, sizeof buf, "%s", list);
    for (char *tok = strtok(buf, ","); tok; tok = strtok(NULL, ",")) {
        char *colon = strchr(tok, ':');
        if (!colon || *n >= MAX_SCRIPT) return -1;
        *colon = 0;
        ScriptStep *s = &steps[(*n)++];
        memset(s, 0, sizeof *s);
        s->frame = (unsigned)strtoul(tok, NULL, 10);
        char *name = colon + 1;
        if (kind >= 2) {                       /* --menu, --drop: text */
            s->text = strdup(name);
            continue;
        }
        s->pad = 0;
        if (kind == 1 && (!strcmp(name, "record") || !strcmp(name, "snap"))) {   /* plans/16 */
            s->code = name[0] == 'r' ? -1 : -2;
            continue;
        }
        if (kind == 0 && (!strncmp(name, "unplug.", 7) || !strncmp(name, "plug.", 5))) {
            s->plug = name[0] == 'p' ? 1 : -1;
            s->pad = atoi(strchr(name, '.') + 1) - 1;
            if (s->pad < 0 || s->pad > 1) return -1;
            continue;
        }
        if (*name != '+' && *name != '-') return -1;
        s->down = *name++ == '+';
        if (kind == 1) {
            for (;;) {
                if (!strncasecmp(name, "cmd+", 4))        { s->mods |= SDL_KMOD_GUI;   name += 4; }
                else if (!strncasecmp(name, "ctrl+", 5))  { s->mods |= SDL_KMOD_CTRL;  name += 5; }
                else if (!strncasecmp(name, "shift+", 6)) { s->mods |= SDL_KMOD_SHIFT; name += 6; }
                else break;
            }
            SDL_Scancode sc = SDL_GetScancodeFromName(name);
            if (sc == SDL_SCANCODE_UNKNOWN) { fprintf(stderr, "unknown key '%s'\n", name); return -1; }
            s->code = (int)sc;
        } else {
            if ((name[0] == '1' || name[0] == '2') && name[1] == '.') { s->pad = name[0] - '1'; name += 2; }
            SDL_GamepadButton b = SDL_GetGamepadButtonFromString(name);
            if (b == SDL_GAMEPAD_BUTTON_INVALID) { fprintf(stderr, "unknown button '%s'\n", name); return -1; }
            s->code = (int)b;
        }
    }
    return 0;
}

/* ---- settings and backup RAM ---- */

static void settings_path(const Fe *f, char *out, size_t len) { snprintf(out, len, "%ssettings.txt", f->prefs); }

static void save_settings(Fe *f)
{
    if (f->menu_on) fe_menu_state(&f->set);
    if (!f->prefs[0]) return;
    char p[1100];
    settings_path(f, p, sizeof p);
    if (fe_settings_save(&f->set, p)) say(f, "cannot save the settings");
}

static void save_backup(Fe *f, int force)
{
    if (!f->booted || !f->bup_path[0]) return;
    if (!force && !memcmp(f->bup_saved, f->S->st.backup, FE_BACKUP_SIZE)) return;
    if (fe_backup_save(f->S->st.backup, f->bup_path)) { say(f, "cannot save backup RAM"); return; }
    memcpy(f->bup_saved, f->S->st.backup, FE_BACKUP_SIZE);
}

static void apply_volume(Fe *f)
{
    if (f->astream) SDL_SetAudioStreamGain(f->astream, f->set.mute ? 0.0f : (float)f->set.volume / 100.0f);
}

/* ---- buttons (plans/19-polish.md) ---- */

static int game_file(const Fe *f, const char *what, char *out, size_t len);

static void load_buttons(Fe *f)
{
    char p[1200];
    padlayout_default(&f->map);
    if (f->shared[0]) {
        snprintf(p, sizeof p, "%sbuttons.txt", f->shared);
        if (padlayout_load(&f->map, p) < 0) fprintf(stderr, "%s: cannot read %s\n", f->prog, p);
    }
    if (!game_file(f, "buttons.txt", p, sizeof p) && padlayout_load(&f->map, p) < 0)
        fprintf(stderr, "%s: cannot read %s\n", f->prog, p);
}

/* 0, or -1: not saved (it still holds until the program stops) */
static int write_buttons(Fe *f, const char *path)
{
    char buf[2048];
    int n = padlayout_text(&f->map, buf, sizeof buf);
    if (!fe_write_file(path, buf, (size_t)n)) return 0;
    fprintf(stderr, "%s: cannot write %s\n", f->prog, path);
    return -1;
}

static int save_game_buttons(Fe *f)
{
    char p[1200];
    return game_file(f, "buttons.txt", p, sizeof p) ? 0 : write_buttons(f, p);
}

static void key_name(int sc, char *out, size_t len)
{
    const char *n = sc > 0 ? SDL_GetScancodeName((SDL_Scancode)sc) : "-";
    if (!*n) { snprintf(out, len, "KEY %d", sc); return; }
    if (!strncmp(n, "Left ", 5) && n[5]) snprintf(out, len, "L.%s", n + 5);
    else if (!strncmp(n, "Right ", 6)) snprintf(out, len, "R.%s", n + 6);
    else if (!strncmp(n, "Keypad ", 7)) snprintf(out, len, "KP %s", n + 7);
    else snprintf(out, len, "%s", n);
    for (char *c = out; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
}

static void code_name(int src, int code, char *out, size_t len)
{
    if (code < 0) snprintf(out, len, "-");
    else if (PM_IS_KEYS(src)) key_name(code, out, len);
    else snprintf(out, len, "%s", padmap_pad_name(code));
}

static void map_names(const Fe *f, PauseInfo *in)
{
    for (int s = 0; s < PM_COUNT; s++)
        for (int b = 0; b < PB_COUNT; b++) code_name(s, f->map.code[s][b], in->map[s][b], sizeof in->map[s][b]);
}

/* REMAP BUTTONS has waited for this key or pad button */
static void remap(Fe *f, int code)
{
    Pause *p = &f->pause;
    char nm[16];
    code_name(p->map_src, code, nm, sizeof nm);
    switch (padlayout_set(&f->map, p->map_src, p->wait_btn, code)) {
    case PL_APP:                              /* still waiting */
        snprintf(p->note, sizeof p->note, "%s IS THE APP'S OWN: TRY ANOTHER", nm);
        return;
    case PL_TAKEN:
        snprintf(p->note, sizeof p->note, "%s IS IN USE: TRY ANOTHER", nm);
        return;
    case PL_SWAPPED:
        snprintf(p->note, sizeof p->note, "%s WAS IN USE: SWAPPED", nm);
        break;
    default:
        p->note[0] = 0;
        break;
    }
    p->wait = 0;
    if (save_game_buttons(f)) snprintf(p->note, sizeof p->note, "CANNOT SAVE THE BUTTONS");
}

static void map_all_games(Fe *f)
{
    char p[1200];
    if (!f->shared[0]) { snprintf(f->pause.note, sizeof f->pause.note, "NO FOLDER TO SAVE IT IN"); return; }
    snprintf(p, sizeof p, "%sbuttons.txt", f->shared);
    snprintf(f->pause.note, sizeof f->pause.note, "%s", write_buttons(f, p) ? "CANNOT SAVE THE BUTTONS" : "NOW THE DEFAULT FOR ALL GAMES");
}

static void map_reset(Fe *f)
{
    padlayout_default(&f->map);
    snprintf(f->pause.note, sizeof f->pause.note, "%s", save_game_buttons(f) ? "CANNOT SAVE THE BUTTONS" : "BACK TO THE BUILT-IN BUTTONS");
}

/* ---- booting ---- */

/* Boot disc[which] (already open). The old disc's backup RAM is saved by
 * the caller. */
static int boot(Fe *f, int which)
{
    Saturn *S = f->S;
    char err[256];
    IpInfo ip;
    saturn_init(S, 16);
    saturn_set_cart(S, f->cart);
    f->booted = 0;
    f->finished = 0;
    if (hle_boot(S, &f->disc[which], &ip, NULL, err, sizeof err)) { say(f, err); f->finished = 1; return -1; }
    f->ip = ip;
    if (f->pal) saturn_set_pal(S, 1);
    f->run_frames = 0;
    report_reset(&f->rep);
    f->rep_written = 0;
    if (f->rw) rewind_clear(f->rw);
    smpc_set_pad(&S->st.smpc, 0, 1, 0);
    smpc_set_pad(&S->st.smpc, 1, 0, 0);
    S->audio = on_audio;
    S->audio_ctx = &f->au;
    f->bup_path[0] = 0;
    if (f->prefs[0]) {
        char name[160];
        fe_backup_name(ip.product, ip.version, name, sizeof name);
        snprintf(f->bup_path, sizeof f->bup_path, "%sbackup/%s", f->prefs, name);
        if (fe_backup_load(S->st.backup, f->bup_path) < 0) say(f, "the backup RAM file has the wrong size: starting with an empty one");
    } else {
        fe_backup_format(S->st.backup);
    }
    memcpy(f->bup_saved, S->st.backup, FE_BACKUP_SIZE);
    if (f->h->boot) f->h->boot(S, f->h->ctx);
    f->booted = 1;
    load_buttons(f);
    return 0;
}

static void rec_stop(Fe *f, int say_it);

/* Open a disc and boot it; on failure the old disc keeps running. */
static int open_disc(Fe *f, const char *path)
{
    char err[256];
    int nx = f->cur == 0 ? 1 : 0;
    if (disc_open(&f->disc[nx], path, err, sizeof err)) {
        char msg[1400];
        snprintf(msg, sizeof msg, "cannot open the disc: %s", err);
        say(f, msg);
        return -1;
    }
    save_backup(f, 0);
    rec_stop(f, 1);                          /* a movie is of one disc: finish it */
    if (f->cur >= 0) disc_close(&f->disc[f->cur]);
    f->cur = nx;
    snprintf(f->disc_path, sizeof f->disc_path, "%s", path);
    return boot(f, nx);
}

static void SDLCALL dialog_done(void *ctx, const char *const *list, int filter)
{
    (void)filter;
    Fe *f = ctx;
    if (!list || !list[0]) return;           /* error or cancelled */
    SDL_Event e;
    SDL_zero(e);
    e.type = f->ev_open;
    e.user.data1 = strdup(list[0]);
    SDL_PushEvent(&e);
}

static void show_open_dialog(Fe *f)
{
    static const SDL_DialogFileFilter filt[] = { { "Saturn disc images", "cue;iso;bin" } };
    SDL_ShowOpenFileDialog(dialog_done, f, f->win, filt, 1, NULL, false);
}

/* The disc in the app bundle: Resources/disc/ (a .cue first, then .iso). */
static int bundled_disc(char *out, size_t len)
{
    const char *base = SDL_GetBasePath();
    if (!base) return 0;
    char dir[1024];
    snprintf(dir, sizeof dir, "%sdisc", base);
    DIR *d = opendir(dir);
    if (!d) return 0;
    char best[1024] = "";
    int rank = 9;
    struct dirent *e;
    while ((e = readdir(d))) {
        const char *dot = strrchr(e->d_name, '.');
        if (!dot) continue;
        int r = !strcasecmp(dot, ".cue") ? 0 : !strcasecmp(dot, ".iso") ? 1 : 9;
        if (r < rank) { rank = r; snprintf(best, sizeof best, "%s/%s", dir, e->d_name); }
    }
    closedir(d);
    if (rank == 9) return 0;
    snprintf(out, len, "%s", best);
    return 1;
}

/* ---- save states (plans/13-gui.md) ---- */

/* <prefs>states/<product>_<version>.WHAT: the game's own files */
static int game_file(const Fe *f, const char *what, char *out, size_t len)
{
    if (!f->prefs[0] || !f->booted) return -1;
    char name[160];
    fe_backup_name(f->ip.product, f->ip.version, name, sizeof name);
    char *dot = strrchr(name, '.');
    if (dot) *dot = 0;
    snprintf(out, len, "%sstates/%s.%s", f->prefs, name, what);
    return 0;
}

/* <prefs>states/<product>_<version>.slotN.state */
static int state_path(const Fe *f, int slot, char *out, size_t len)
{
    char what[32];
    snprintf(what, sizeof what, "slot%d.state", slot);
    return game_file(f, what, out, len);
}

static int slot_used(const Fe *f)
{
    char p[1200];
    struct stat st;
    return !state_path(f, f->set.slot, p, sizeof p) && stat(p, &st) == 0;
}

static void save_state(Fe *f)
{
    char p[1200], err[256], msg[300];
    if (!f->booted) return;
    if (state_path(f, f->set.slot, p, sizeof p)) { toast(f, "NO FOLDER FOR STATES"); return; }
    if (state_save_file(f->S, p, f->ip.product, f->ip.version, err, sizeof err)) {
        snprintf(msg, sizeof msg, "CANNOT SAVE: %s", err);
        fprintf(stderr, "%s: %s\n", f->prog, msg);
        toast(f, msg);
        return;
    }
    snprintf(msg, sizeof msg, "SAVED IN SLOT %d", f->set.slot);
    toast(f, msg);
}

static void load_state(Fe *f)
{
    char p[1200], err[256], msg[300];
    if (!f->booted) return;
    if (state_path(f, f->set.slot, p, sizeof p)) { toast(f, "NO FOLDER FOR STATES"); return; }
    if (state_load_file(f->S, p, f->ip.product, f->ip.version, err, sizeof err)) {
        snprintf(msg, sizeof msg, "SLOT %d: %s", f->set.slot, err);
        for (char *c = msg; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
        fprintf(stderr, "%s: %s\n", f->prog, msg);
        toast(f, msg);
        return;
    }
    hle_upgrade_state(f->S);
    f->finished = 0;
    if (f->rw) rewind_clear(f->rw);
    snprintf(msg, sizeof msg, "LOADED SLOT %d", f->set.slot);
    toast(f, msg);
}

/* ---- movies and pictures (plans/16-record-screenshots.md) ---- */

/* The folder they go in: --record-dir, or ~/Movies/SATURN RECOMP. */
static void media_dir(const Fe *f, char *out, size_t len)
{
    if (f->rec_dir[0]) snprintf(out, len, "%s", f->rec_dir);
    else {
        const char *home = getenv("HOME");
        snprintf(out, len, "%s/Movies/SATURN RECOMP", home && *home ? home : ".");
    }
}

static int make_dir(const char *p);

/* "DIR/<disc title> 2026-12-07 at 09.30.12.EXT", the folder made if need
 * be; " 2", " 3"... if that name is taken (never overwrite). 0, or -1. */
static int media_path(const Fe *f, const char *ext, char *out, size_t len)
{
    char dir[1024], name[128] = "", when[64];
    media_dir(f, dir, sizeof dir);
    if (make_dir(dir)) return -1;
    /* the title from the disc, without spaces at the ends or / and : */
    const char *t = f->ip.title;
    while (*t == ' ') t++;
    snprintf(name, sizeof name, "%.100s", t);
    for (char *c = name; *c; c++) if (*c == '/' || *c == ':' || (unsigned char)*c < 32) *c = '-';
    size_t n = strlen(name);
    while (n && name[n - 1] == ' ') name[--n] = 0;
    if (!n) {                                   /* no title: the disc file's name */
        const char *b = strrchr(f->disc_path, '/');
        snprintf(name, sizeof name, "%.100s", b ? b + 1 : f->disc_path);
        char *dot = strrchr(name, '.');
        if (dot && dot != name) *dot = 0;
        if (!name[0]) snprintf(name, sizeof name, "SATURN");
    }
    if (f->rec_time) snprintf(when, sizeof when, "%s", f->rec_time);
    else {
        time_t now = time(NULL);
        strftime(when, sizeof when, "%Y-%m-%d at %H.%M.%S", localtime(&now));
    }
    for (int k = 1; k < 1000; k++) {
        if (k == 1) snprintf(out, len, "%s/%s %s.%s", dir, name, when, ext);
        else snprintf(out, len, "%s/%s %s %d.%s", dir, name, when, k, ext);
        struct stat st;
        if (stat(out, &st) != 0) return 0;
    }
    return -1;
}

static void rec_menu(const Fe *f)
{
    if (f->menu_on) fe_menu_rec(record_active());
}

static void rec_start(Fe *f, const char *path)
{
    if (!f->booted || record_active()) return;
    snprintf(f->rec_path, sizeof f->rec_path, "%s", path);
    toast(f, record_start(path) ? "CANNOT RECORD" : "RECORDING");
    rec_menu(f);
}

static void rec_stop(Fe *f, int say_it)
{
    if (!record_active()) return;
    record_stop();
    if (say_it) toast(f, "MOVIE SAVED");
    rec_menu(f);
}

/* V, the Capture menu, the pause menu, Share held: start or stop a movie */
static void rec_toggle(Fe *f)
{
    if (record_active()) { rec_stop(f, 1); return; }
    if (!f->booted) return;
    char p[1200];
    if (media_path(f, "mov", p, sizeof p)) { toast(f, "CANNOT RECORD: NO FOLDER"); fprintf(stderr, "%s: cannot record: no folder or no free name\n", f->prog); return; }
    rec_start(f, p);
}

/* P, the Capture menu, the pause menu, Share tapped: the game's picture at
 * its own size (or with its polygons larger, as shown), as the machine made it (never the menu or the
 * messages on top) */
static void snap(Fe *f)
{
    char p[1200];
    if (!f->booted || !f->S->frame.w || !f->S->frame.h) return;
    const Vdp1HiPicture *hp = &vdp1_hi_picture;
    if (media_path(f, "png", p, sizeof p) || (hp->on ? png_write(p, hp->px, hp->w, hp->h)
                                                     : png_write(p, f->S->frame.px, f->S->frame.w, f->S->frame.h))) {
        toast(f, "CANNOT SAVE THE PICTURE");
        fprintf(stderr, "%s: cannot save a picture\n", f->prog);
        return;
    }
    fprintf(stderr, "saved a picture to %s\n", p);
    toast(f, "SAVED A PICTURE");
}

/* Show Recordings Folder: in Finder (headless: say it, open nothing) */
static void reveal(Fe *f)
{
    char dir[1024];
    media_dir(f, dir, sizeof dir);
    make_dir(dir);
    if (f->headless) printf("REVEAL %s\n", dir), fflush(stdout);
    else fe_reveal(dir);
}

/* how long the frame just made lasts, in seconds of game time: its lines
 * at the master clock the sound runs on (so picture and sound agree) */
static double frame_seconds(const Saturn *S)
{
    const Vdp2Timing *v = &S->st.vdp2;
    return (double)v->lines * v->line_cycles / sound_master_hz(v->pal, S->st.smpc.dotsel);
}

/* the REC sign: a blinking red dot and "REC", in the window only */
static void draw_rec(Ov *o, int y, unsigned frame)
{
    if ((frame / 30) % 2 == 0) ov_rect(o, 6, y + 1, 5, 5, OV_RED);
    ov_text(o, 14, y, "REC", OV_RED);
}

/* a frame the machine made, with its sound, to the movie */
static void rec_game_frame(Fe *f, uint32_t from)
{
    if (!record_active()) return;
    record_audio(f->au.buf + 2 * from, (int)(f->au.n - from));
    const Vdp1HiPicture *hp = &vdp1_hi_picture;
    if (hp->on) {                                /* with its polygons larger, as shown (plans/24) */
        record_frame_large(hp->px, hp->w, hp->h, f->S->frame.w, f->S->frame.h, frame_seconds(f->S));
        return;
    }
    record_frame(f->S->frame.px, f->S->frame.w, f->S->frame.h, frame_seconds(f->S));
}

/* ---- commands ---- */

static void set_window_size(Fe *f)
{
    int vw = vid_width((int)f->lw, f->set.shape, f->S->st.vdp2.pal);
    if (!f->set.fullscreen) SDL_SetWindowSize(f->win, vw * f->set.scale, (int)f->lh * f->set.scale);
}

/* window size 1..8 or full screen, volume, the FPS box: from the menu
 * bar, keys and the pause menu (plans/13b-extras.md) */
static void set_window(Fe *f, int scale, int full)
{
    if (scale < 1) scale = 1;
    if (scale > 8) scale = 8;
    f->set.scale = scale;
    if (full != f->set.fullscreen) {
        f->set.fullscreen = full;
        SDL_SetWindowFullscreen(f->win, full != 0);
    }
    set_window_size(f);
    save_settings(f);
}

static void set_volume(Fe *f, int volume, int mute)
{
    if (volume > 100) volume = 100;
    if (volume < 0) volume = 0;
    f->set.volume = volume;
    f->set.mute = mute;
    apply_volume(f);
    save_settings(f);
}

/* the VIDEO page and the View menu (plans/19-polish.md) */
static void set_video(Fe *f, int scaling, int shape, int filter)
{
    int reshaped = shape != f->set.shape;
    f->set.scaling = (scaling + VID_SCALINGS) % VID_SCALINGS;
    f->set.shape = shape % VID_SHAPES;
    f->set.filter = (filter + VID_FILTERS) % VID_FILTERS;
    if (reshaped) set_window_size(f);        /* the window keeps fitting the picture */
    save_settings(f);
}

/* POLYGONS (plans/24): n times the Saturn's size, 1 = its own */
static void apply_polygons(Fe *f)
{
    if (vdp1_hi_set(&f->S->st, f->set.polygons > 1 ? f->set.polygons : 0)) {
        f->set.polygons = 1;
        toast(f, "POLYGONS: OUT OF MEMORY");
    }
}

static void set_polygons(Fe *f, int n)
{
    f->set.polygons = n;
    apply_polygons(f);
    save_settings(f);
}

static void fps_restart(Fe *f, uint64_t now)
{
    f->fps_t[0] = f->fps_t[1] = now;
    f->fps_f[0] = f->fps_f[1] = f->frames_total;
    f->fps_next = now + FPS_EVERY_NS;
    f->fps_value = -1;
    f->int_pct = -1;
}

static void set_fps(Fe *f, int on)
{
    f->set.fps = on;
    save_settings(f);
}

static void command(Fe *f, int cmd);
static void set_slot(Fe *f, int slot)
{
    f->set.slot = slot;
    save_settings(f);
    char msg[64];
    snprintf(msg, sizeof msg, "SLOT %d%s", slot, slot_used(f) ? "" : " (EMPTY)");
    toast(f, msg);
}

static void command(Fe *f, int cmd)
{
    /* the same command from the menu and from its key within 250 ms is
     * one press (Cocoa may hand a key to both) */
    uint64_t now = SDL_GetTicksNS();
    if (cmd == f->last_cmd && now - f->last_cmd_ns < 250000000ull) return;
    f->last_cmd = cmd;
    f->last_cmd_ns = now;
    switch (cmd) {
    case FE_CMD_OPEN:
        show_open_dialog(f);
        break;
    case FE_CMD_RESET:
        if (f->cur >= 0) { save_backup(f, 0); boot(f, f->cur); }
        break;
    case FE_CMD_SCALE1: case FE_CMD_SCALE2: case FE_CMD_SCALE3: case FE_CMD_SCALE4:
        set_window(f, cmd - FE_CMD_SCALE1 + 1, f->set.fullscreen);
        break;
    case FE_CMD_SCALE5: case FE_CMD_SCALE6:
        set_window(f, cmd - FE_CMD_SCALE5 + 5, f->set.fullscreen);
        break;
    case FE_CMD_SHARP: case FE_CMD_FILL: case FE_CMD_STRETCH:
        set_video(f, cmd - FE_CMD_SHARP, f->set.shape, f->set.filter);
        break;
    case FE_CMD_SQUARE: case FE_CMD_43:
        set_video(f, f->set.scaling, cmd - FE_CMD_SQUARE, f->set.filter);
        break;
    case FE_CMD_NO_FILTER: case FE_CMD_SCANLINES: case FE_CMD_CRT:
        set_video(f, f->set.scaling, f->set.shape, cmd - FE_CMD_NO_FILTER);
        break;
    case FE_CMD_POLY1: case FE_CMD_POLY2: case FE_CMD_POLY3: case FE_CMD_POLY4:
        set_polygons(f, cmd - FE_CMD_POLY1 + 1);
        break;
    case FE_CMD_FULLSCREEN:
        set_window(f, f->set.scale, !f->set.fullscreen);
        break;
    case FE_CMD_VOL_UP:
    case FE_CMD_VOL_DOWN:
        set_volume(f, f->set.volume + (cmd == FE_CMD_VOL_UP ? 10 : -10), f->set.mute);
        break;
    case FE_CMD_MUTE:
        set_volume(f, f->set.volume, !f->set.mute);
        break;
    case FE_CMD_FPS:
        set_fps(f, !f->set.fps);
        break;
    case FE_CMD_SAVE_STATE:
        save_state(f);
        break;
    case FE_CMD_LOAD_STATE:
        load_state(f);
        break;
    case FE_CMD_SLOT1: case FE_CMD_SLOT2: case FE_CMD_SLOT3: case FE_CMD_SLOT4:
        set_slot(f, cmd - FE_CMD_SLOT1 + 1);
        break;
    case FE_CMD_REWIND:
        f->set.rewind = !f->set.rewind;
        if (f->rw) rewind_clear(f->rw);
        save_settings(f);
        toast(f, f->set.rewind ? "REWIND ON" : "REWIND OFF");
        break;
    case FE_CMD_PAUSE:
        if (f->pause.open) pause_close(&f->pause);
        else if (f->booted) pause_open(&f->pause);
        break;
    case FE_CMD_RECORD:
        rec_toggle(f);
        break;
    case FE_CMD_SNAP:
        snap(f);
        break;
    case FE_CMD_REVEAL:
        reveal(f);
        break;
    default:
        break;
    }
}

/* A key with Cmd held: its command, or FE_CMD_NONE. */
static int key_command(SDL_Scancode sc, SDL_Keymod mod)
{
    if (sc == SDL_SCANCODE_UNKNOWN) return FE_CMD_NONE;
    int mods = ((mod & SDL_KMOD_GUI) ? FE_MOD_CMD : 0) | ((mod & SDL_KMOD_CTRL) ? FE_MOD_CTRL : 0) |
               ((mod & SDL_KMOD_SHIFT) ? FE_MOD_SHIFT : 0);
    for (int i = 0; i < fe_menu_count; i++)
        if (fe_menu_items[i].key[0] && fe_menu_items[i].mods == mods && SDL_GetScancodeFromName(fe_menu_items[i].key) == sc)
            return fe_menu_items[i].cmd;
    return FE_CMD_NONE;
}

static int make_dir(const char *p)
{
    char buf[1100];
    snprintf(buf, sizeof buf, "%s", p);
    for (char *q = buf + 1; *q; q++)
        if (*q == '/') { *q = 0; mkdir(buf, 0755); *q = '/'; }
    mkdir(buf, 0755);
    struct stat st;
    return stat(buf, &st) == 0 && S_ISDIR(st.st_mode) ? 0 : -1;
}

static int vpad_attach(Fe *f, SDL_Joystick **vjoy, int v)
{
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.name = v ? "virtual pad 2" : "virtual pad";
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    if (!id || !(vjoy[v] = SDL_OpenJoystick(id))) {
        fprintf(stderr, "%s: virtual pad: %s\n", f->prog, SDL_GetError());
        return -1;
    }
    return 0;
}

/* The black-screen report (plans/14): to path, or report.txt in the
 * prefs folder when path is NULL. 0 written. */
static int write_report(Fe *f, const char *path)
{
    char p[1200], extra[2048] = "";
    if (!path) {
        if (!f->prefs[0]) return -1;
        snprintf(p, sizeof p, "%sreport.txt", f->prefs);
        path = p;
    }
    FILE *o = fopen(path, "w");
    if (!o) return -1;
    if (f->h->report) f->h->report(f->S, f->h->ctx, extra, sizeof extra);
    report_write(&f->rep, f->S, o, extra);
    return fclose(o) ? -1 : 0;
}

/* ---- the picture in the window (plans/19-polish.md) ---- */

/* A texture of the renderer's of at least this size, kept in *t. */
static SDL_Texture *need_texture(Fe *f, SDL_Texture **t, SDL_PixelFormat fmt, SDL_TextureAccess acc, int w, int h)
{
    if (*t && (*t)->w >= w && (*t)->h >= h) return *t;
    if (*t) SDL_DestroyTexture(*t);
    *t = SDL_CreateTexture(f->ren, fmt, acc, w, h);
    if (!*t) fprintf(stderr, "%s: SDL_CreateTexture %dx%d: %s\n", f->prog, w, h, SDL_GetError());
    return *t;
}

/* The filter over the picture pic (its part psrc) at dst. */
static void filter(Fe *f, SDL_Texture *pic, SDL_FRect psrc, SDL_FRect dst, VidRect r, int w, int h)
{
    /* the overlay, made again when the picture's place or lines change */
    if (!f->filt || f->filt_rect.w != r.w || f->filt_rect.h != r.h || f->filt_h != h || f->filt_kind != f->set.filter) {
        uint32_t *px = malloc((size_t)r.w * (size_t)r.h * 4);
        if (f->filt) { SDL_DestroyTexture(f->filt); f->filt = NULL; }
        if (px && need_texture(f, &f->filt, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, r.w, r.h)) {
            vid_overlay(px, r, h, f->set.filter);
            SDL_UpdateTexture(f->filt, NULL, px, r.w * 4);
            SDL_SetTextureScaleMode(f->filt, SDL_SCALEMODE_NEAREST);
            SDL_SetTextureBlendMode(f->filt, SDL_BLENDMODE_MOD);
            f->filt_rect = r;
            f->filt_h = h;
            f->filt_kind = f->set.filter;
        }
        free(px);
    }
    int crt = f->set.filter == VID_CRT;
    if (crt) {                                           /* brighter, for what the mask takes away */
        SDL_SetTextureBlendMode(pic, SDL_BLENDMODE_ADD);
        SDL_SetTextureColorMod(pic, VID_CRT_BOOST, VID_CRT_BOOST, VID_CRT_BOOST);
        SDL_RenderTexture(f->ren, pic, &psrc, &dst);
        SDL_SetTextureBlendMode(pic, SDL_BLENDMODE_NONE);
        SDL_SetTextureColorMod(pic, 255, 255, 255);
    }
    if (f->filt) SDL_RenderTexture(f->ren, f->filt, NULL, &dst);
    if (crt) {                                           /* a soft glow into the gaps */
        SDL_SetTextureScaleMode(f->tex, SDL_SCALEMODE_LINEAR);
        SDL_SetTextureBlendMode(f->tex, SDL_BLENDMODE_ADD);
        SDL_SetTextureColorMod(f->tex, VID_CRT_GLOW, VID_CRT_GLOW, VID_CRT_GLOW);
        SDL_FRect in = { 0.5f, 0.5f, (float)w - 1, (float)h - 1 };   /* nothing from past the picture's edge */
        SDL_RenderTexture(f->ren, f->tex, &in, &dst);
        SDL_SetTextureScaleMode(f->tex, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(f->tex, SDL_BLENDMODE_NONE);
        SDL_SetTextureColorMod(f->tex, 255, 255, 255);
    }
}

/* Draw the w x h frame in f->tex, f->ui's menu and messages (ui != 0; the
 * picture under them dimmed when dim != 0) and the filter. With no filter
 * the menu is in f->tex already, unless the picture is the large one
 * (plans/24), which takes f->tex's place. */
static void present(Fe *f, int w, int h, int ui, int dim)
{
    int ow = 0, oh = 0;
    SDL_GetCurrentRenderOutputSize(f->ren, &ow, &oh);
    if (ow < 1 || oh < 1) return;
    VidRect r = vid_rect(w, h, ow, oh, f->set.scaling, f->set.shape, f->S->st.vdp2.pal);
    SDL_FRect src = { 0, 0, (float)w, (float)h }, dst = { (float)r.x, (float)r.y, (float)r.w, (float)r.h };
    SDL_Texture *pic = f->tex;
    SDL_FRect psrc = src;
    SDL_SetTextureScaleMode(f->tex, SDL_SCALEMODE_NEAREST);
    const Vdp1HiPicture *hp = &vdp1_hi_picture;
    int pw = w, ph = h, large = 0;             /* the picture's own dots */
    if (hp->on && need_texture(f, &f->hitex, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, (int)hp->w, (int)hp->h)) {
        SDL_Rect hr = { 0, 0, (int)hp->w, (int)hp->h };
        SDL_UpdateTexture(f->hitex, &hr, hp->px, hr.w * 4);
        SDL_SetTextureBlendMode(f->hitex, SDL_BLENDMODE_NONE);
        SDL_SetTextureScaleMode(f->hitex, SDL_SCALEMODE_NEAREST);
        large = 1;
        pw = hr.w;
        ph = hr.h;
        pic = f->hitex;
        psrc.w = (float)pw;
        psrc.h = (float)ph;
    }
    if (f->set.scaling != VID_SHARP || large) {
        /* smooth only where dots meet: whole steps first, then the rest */
        int kx = vid_presteps(pw, r.w), ky = vid_presteps(ph, r.h);
        if ((kx > 1 || ky > 1 || r.w < pw || r.h < ph) &&
            need_texture(f, &f->step, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_TARGET, pw * kx, ph * ky)) {
            SDL_FRect big = { 0, 0, (float)(pw * kx), (float)(ph * ky) };
            SDL_SetRenderTarget(f->ren, f->step);
            SDL_RenderTexture(f->ren, pic, &psrc, &big);
            SDL_SetRenderTarget(f->ren, NULL);
            SDL_SetTextureScaleMode(f->step, SDL_SCALEMODE_LINEAR);
            pic = f->step;
            psrc = big;
        }
    }
    SDL_RenderTexture(f->ren, pic, &psrc, &dst);
    if (f->set.filter != VID_NO_FILTER) filter(f, pic, psrc, dst, r, w, h);
    if (ui && (large || f->set.filter != VID_NO_FILTER) &&
        need_texture(f, &f->uitex, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, VDP2_MAX_W, VDP2_MAX_H)) {
        Ov o;
        ov_init(&o, f->ui, w, h, w);
        ov_layer(&o, dim ? PAUSE_DIM : 256, f->layer);
        SDL_Rect ur = { 0, 0, w, h };
        SDL_UpdateTexture(f->uitex, &ur, f->layer, w * 4);
        SDL_SetTextureScaleMode(f->uitex, SDL_SCALEMODE_NEAREST);
        SDL_SetTextureBlendMode(f->uitex, SDL_BLENDMODE_BLEND);
        SDL_RenderTexture(f->ren, f->uitex, &src, &dst);
    }
}

/* --win-shot: what has been drawn in the window */
static int win_shot(Fe *f, const char *path)
{
    SDL_Surface *a = SDL_RenderReadPixels(f->ren, NULL), *b = a ? SDL_ConvertSurface(a, SDL_PIXELFORMAT_XRGB8888) : NULL;
    uint32_t *px = b ? malloc((size_t)b->w * (size_t)b->h * 4) : NULL;
    int bad = !px;
    if (px) {
        for (int y = 0; y < b->h; y++) memcpy(px + y * b->w, (const char *)b->pixels + y * b->pitch, (size_t)b->w * 4);
        bad = png_write(path, px, (unsigned)b->w, (unsigned)b->h);
    }
    free(px);
    SDL_DestroySurface(b);
    SDL_DestroySurface(a);
    if (bad) fprintf(stderr, "%s: cannot write %s\n", f->prog, path);
    return bad ? -1 : 0;
}

static void usage(const Fe *f)
{
    fprintf(stderr, "usage: %s [--frames N] [--headless] [--screenshot F.png] [--keys LIST] [--vpad LIST] "
            "[--menu LIST] [--menu-dump] [--drop LIST] [--prefs DIR] [--report F] [--scale N] [--wav F.wav] [--mute] [--pad-log] [--ui-shot F.png] "
            "[--state-sum] [--fps-log] [--paced] [--profile] [--record F.mov] [--record-dir D] [--record-time T] [--pal] [--cart none|1m|4m] [--vram-timing] [--polygons N] [--shared DIR] [--window WxH] [--win-shot F.png]%s%s %s\n",
            f->prog, f->h->usage ? " " : "", f->h->usage ? f->h->usage : "", f->h->app ? "[DISC]" : "DISC");
    exit(2);
}

int fe_main(int argc, char **argv, const FeHooks *hooks)
{
    static Fe fe;
    Fe *f = &fe;
    f->h = hooks;
    f->prog = hooks->name;
    f->cur = -1;
    unsigned frames = 0;
    const char *shot = NULL, *disc_arg = NULL, *prefs_arg = NULL;
    static ScriptStep keys[MAX_SCRIPT], vpad[MAX_SCRIPT], menu[MAX_SCRIPT], drop[MAX_SCRIPT];
    int nkeys = 0, nvpad = 0, nmenu = 0, ndrop = 0, want_vpad = 0, menu_dump = 0;
    const char *keys_arg = NULL, *vpad_arg = NULL, *menu_arg = NULL, *drop_arg = NULL;
    const char *wav_path = NULL, *ui_shot = NULL, *report_path = NULL, *record_arg = NULL;
    const char *shared_arg = NULL, *winshot = NULL;
    f->cart = 4;
    int win_w = 0, win_h = 0, win_bad = 0;
    int mute = 0, state_sum = 0, paced = 0, profile = 0, polygons_arg = 0;
    for (int a = 1; a < argc; a++) {
        int used;
        if (!strcmp(argv[a], "--frames") && a + 1 < argc) frames = (unsigned)strtoul(argv[++a], NULL, 10);
        else if (!strcmp(argv[a], "--headless")) f->headless = 1;
        else if (!strcmp(argv[a], "--screenshot") && a + 1 < argc) shot = argv[++a];
        else if (!strcmp(argv[a], "--keys") && a + 1 < argc) keys_arg = argv[++a];
        else if (!strcmp(argv[a], "--vpad") && a + 1 < argc) { vpad_arg = argv[++a]; want_vpad = 1; }
        else if (!strcmp(argv[a], "--menu") && a + 1 < argc) menu_arg = argv[++a];
        else if (!strcmp(argv[a], "--menu-dump")) menu_dump = 1;
        else if (!strcmp(argv[a], "--drop") && a + 1 < argc) drop_arg = argv[++a];
        else if (!strcmp(argv[a], "--prefs") && a + 1 < argc) prefs_arg = argv[++a];
        else if (!strcmp(argv[a], "--scale") && a + 1 < argc) f->scale_arg = (int)strtol(argv[++a], NULL, 10);
        else if (!strcmp(argv[a], "--wav") && a + 1 < argc) wav_path = argv[++a];
        else if (!strcmp(argv[a], "--mute")) mute = 1;
        else if (!strcmp(argv[a], "--pad-log")) f->pads.log = 1;
        else if (!strcmp(argv[a], "--state-sum")) state_sum = 1;
        else if (!strcmp(argv[a], "--fps-log")) f->fps_log = 1;
        else if (!strcmp(argv[a], "--paced")) paced = 1;
        else if (!strcmp(argv[a], "--profile")) profile = 1;
        else if (!strcmp(argv[a], "--ui-shot") && a + 1 < argc) ui_shot = argv[++a];
        else if (!strcmp(argv[a], "--report") && a + 1 < argc) report_path = argv[++a];
        else if (!strcmp(argv[a], "--record") && a + 1 < argc) record_arg = argv[++a];
        else if (!strcmp(argv[a], "--record-dir") && a + 1 < argc) snprintf(f->rec_dir, sizeof f->rec_dir, "%s", argv[++a]);
        else if (!strcmp(argv[a], "--record-time") && a + 1 < argc) f->rec_time = argv[++a];
        else if (!strcmp(argv[a], "--pal")) f->pal = 1;
        else if (!strcmp(argv[a], "--vram-timing")) vdp2_vram_access = 1;
        else if (!strcmp(argv[a], "--polygons") && a + 1 < argc) {
            polygons_arg = (int)strtol(argv[++a], NULL, 10);
            if (polygons_arg < 1 || polygons_arg > VID_POLYGONS_MAX) usage(f);
        }
        else if (!strcmp(argv[a], "--cart") && a + 1 < argc &&
                 (!strcmp(argv[a + 1], "none") || !strcmp(argv[a + 1], "1m") || !strcmp(argv[a + 1], "4m"))) {
            a++;
            f->cart = argv[a][0] == 'n' ? 0 : (unsigned)(argv[a][0] - '0');
        }
        else if (!strcmp(argv[a], "--shared") && a + 1 < argc) shared_arg = argv[++a];
        else if (!strcmp(argv[a], "--win-shot") && a + 1 < argc) winshot = argv[++a];
        else if (!strcmp(argv[a], "--window") && a + 1 < argc) {
            if (sscanf(argv[++a], "%dx%d", &win_w, &win_h) != 2 || win_w < 1 || win_h < 1 || win_w > 8192 || win_h > 8192) usage(f);
        }
        else if (!strncmp(argv[a], "-psn_", 5)) continue;          /* old macOS launch argument */
        else if (hooks->option && (used = hooks->option(argc, argv, a, hooks->ctx)) > 0) a += used - 1;
        else if (argv[a][0] == '-' || disc_arg) usage(f);
        else disc_arg = argv[a];
    }
    if ((!disc_arg && !hooks->app && !menu_dump) || f->scale_arg < 0 || f->scale_arg > 8) usage(f);

    sh2_isa_init();
    f->S = calloc(1, sizeof *f->S);
    f->snap = malloc(state_size());
    f->ui = malloc(sizeof f->S->frame.px);
    f->layer = malloc(sizeof f->S->frame.px);
    padlayout_default(&f->map);
    if (!f->S || !f->snap || !f->ui || !f->layer) { fprintf(stderr, "%s: out of memory\n", f->prog); return 1; }
    f->rw = rewind_new(state_size(), REWIND_STATES, REWIND_BYTES);   /* NULL: no rewind, the rest works */
    if (wav_path) {
        if (wav_open(&f->au.wav, wav_path, SCSP_RATE)) { fprintf(stderr, "%s: cannot write %s\n", f->prog, wav_path); return 1; }
        f->au.wav_on = 1;
    }

    /* SDL */
    if (f->headless) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");   /* no GPU behind the offscreen driver */
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    }
    pads_hints();
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | (mute ? 0u : SDL_INIT_AUDIO))) {
        fprintf(stderr, "%s: SDL_Init: %s\n", f->prog, SDL_GetError());
        return 1;
    }
    f->ev_cmd = SDL_RegisterEvents(2);
    f->ev_open = f->ev_cmd + 1;
    if (menu_dump) {
        fe_menu_install(f->ev_cmd);
        int n = fe_menu_dump();
        SDL_Quit();
        return n == fe_menu_count ? 0 : 1;
    }

    /* the prefs folder: settings, backup RAM, extra controller mappings */
    if (prefs_arg) snprintf(f->prefs, sizeof f->prefs, "%s/", prefs_arg);
    else if (hooks->app) {
        char *p = SDL_GetPrefPath("SaturnRecomp", hooks->name);
        if (p) { snprintf(f->prefs, sizeof f->prefs, "%s", p); SDL_free(p); }
    }
    /* the buttons for all games: beside every app's own prefs folder */
    if (shared_arg) snprintf(f->shared, sizeof f->shared, "%s/", shared_arg);
    else if (f->prefs[0]) {
        snprintf(f->shared, sizeof f->shared, "%s", f->prefs);
        size_t n = strlen(f->shared);
        if (!prefs_arg && n > 1) {
            f->shared[n - 1] = 0;                        /* .../SaturnRecomp/<name>/ */
            char *up = strrchr(f->shared, '/');
            if (up) up[1] = 0;
        }
    }
    if (f->prefs[0]) {
        char sub[1100];
        snprintf(sub, sizeof sub, "%sbackup", f->prefs);
        if (make_dir(f->prefs) || make_dir(sub)) { fprintf(stderr, "%s: cannot make %s\n", f->prog, sub); return 1; }
        snprintf(sub, sizeof sub, "%sstates", f->prefs);
        if (make_dir(sub)) { fprintf(stderr, "%s: cannot make %s\n", f->prog, sub); return 1; }
        settings_path(f, sub, sizeof sub);
        if (fe_settings_load(&f->set, sub)) fprintf(stderr, "%s: cannot read %s\n", f->prog, sub);
        snprintf(sub, sizeof sub, "%sgamecontrollerdb.txt", f->prefs);
        struct stat st;
        if (stat(sub, &st) == 0 && SDL_AddGamepadMappingsFromFile(sub) < 0)
            fprintf(stderr, "%s: %s: %s\n", f->prog, sub, SDL_GetError());
    } else {
        fe_settings_default(&f->set);
    }
    if (f->scale_arg) f->set.scale = f->scale_arg;
    if (polygons_arg) f->set.polygons = polygons_arg;
    apply_polygons(f);
    f->lw = 320;
    f->lh = 224;

    if (!mute) {
        SDL_AudioSpec spec = { SDL_AUDIO_S16, 2, (int)SCSP_RATE };
        f->astream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, NULL, NULL);
        if (f->astream) SDL_ResumeAudioStreamDevice(f->astream);
        else fprintf(stderr, "%s: no sound: %s\n", f->prog, SDL_GetError());
        apply_volume(f);
    }
    if ((keys_arg && parse_script(keys_arg, keys, &nkeys, 1)) || (vpad_arg && parse_script(vpad_arg, vpad, &nvpad, 0)) ||
        (menu_arg && parse_script(menu_arg, menu, &nmenu, 2)) || (drop_arg && parse_script(drop_arg, drop, &ndrop, 3)))
        usage(f);
    SDL_PropertiesID wp = SDL_CreateProperties();
    SDL_SetStringProperty(wp, SDL_PROP_WINDOW_CREATE_TITLE_STRING, hooks->name);
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, win_w ? win_w : 320 * f->set.scale);
    SDL_SetNumberProperty(wp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, win_h ? win_h : 224 * f->set.scale);
    SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_RESIZABLE_BOOLEAN, !f->headless);
    /* Headless: SDL on macOS would ask the offscreen driver for an OpenGL
     * window (EGL, not there); the software renderer needs none. */
    if (f->headless) SDL_SetBooleanProperty(wp, SDL_PROP_WINDOW_CREATE_EXTERNAL_GRAPHICS_CONTEXT_BOOLEAN, true);
    f->win = SDL_CreateWindowWithProperties(wp);
    SDL_DestroyProperties(wp);
    if (!f->win) { fprintf(stderr, "%s: cannot open a window: %s\n", f->prog, SDL_GetError()); return 1; }
    SDL_Renderer *ren = SDL_CreateRenderer(f->win, f->headless ? "software" : NULL);
    if (!ren) { fprintf(stderr, "%s: SDL_CreateRenderer: %s\n", f->prog, SDL_GetError()); return 1; }
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, VDP2_MAX_W, VDP2_MAX_H);
    if (!tex) { fprintf(stderr, "%s: SDL_CreateTexture: %s\n", f->prog, SDL_GetError()); return 1; }
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE);
    f->ren = ren;
    f->tex = tex;
    if (f->set.fullscreen) SDL_SetWindowFullscreen(f->win, true);
    /* the menu bar: always with a window on screen; headless only for checks */
    if (!f->headless || nmenu) { fe_menu_install(f->ev_cmd); f->menu_on = 1; fe_menu_state(&f->set); }

    /* virtual pads for checks: pad 1 always, pad 2 when the script names it */
    SDL_Joystick *vjoy[2] = { NULL, NULL };
    int want_vpad2 = 0;
    for (int i = 0; i < nvpad; i++) if (vpad[i].pad == 1) want_vpad2 = 1;
    for (int v = 0; v < 1 + want_vpad2 && want_vpad; v++) {
        if (vpad_attach(f, vjoy, v)) return 1;
    }

    /* the first disc */
    char bpath[1024];
    if (disc_arg) {
        if (open_disc(f, disc_arg) && frames) return 1;          /* a check: no disc is a failure */
    } else if (bundled_disc(bpath, sizeof bpath)) {
        if (open_disc(f, bpath) && frames) return 1;
    } else if (!frames) {
        show_open_dialog(f);
    }
    if (record_arg) {                                            /* --record: the whole run */
        rec_start(f, record_arg);
        if (!record_active() && frames) return 1;
    }

    static int key_down[SDL_SCANCODE_COUNT];
    static int menu_held[SDL_SCANCODE_COUNT];    /* keys held while the menu is open: its button test */
    int quit = 0;
    unsigned frame = 0;
    const uint64_t frame_ns_ntsc = 1000000000ull * 1001 / 60000, frame_ns_pal = 20000000ull;
    uint64_t next_ns = SDL_GetTicksNS();
    f->bup_next_ns = next_ns + BACKUP_SAVE_NS;
    Saturn *S = f->S;
    unsigned extra_prev = 0;
    uint16_t padbits_prev = 0;
    uint32_t held_prev[2] = { 0, 0 };
    /* the FPS box's clock: real time, or in a check without --paced one
     * Saturn frame for each frame shown, so its pictures do not depend on
     * how fast the Mac is */
    const int real_clock = !frames || paced;
    uint64_t vclock = 0;
    fps_restart(f, real_clock ? SDL_GetTicksNS() : 0);
    if (profile) prof_begin();

    while (!quit && !f->quit && (!frames || frame < frames)) {
        /* scripted input for this frame goes through SDL's queue */
        for (int i = 0; i < nkeys; i++) {
            if (keys[i].frame != frame) continue;
            if (keys[i].code < 0) {                              /* record / snap (plans/16) */
                if (keys[i].code == -1) rec_toggle(f); else snap(f);
                continue;
            }
            SDL_Event e;
            SDL_zero(e);
            e.type = keys[i].down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
            e.key.timestamp = SDL_GetTicksNS();
            e.key.windowID = SDL_GetWindowID(f->win);
            e.key.scancode = (SDL_Scancode)keys[i].code;
            e.key.mod = (SDL_Keymod)keys[i].mods;
            e.key.down = keys[i].down != 0;
            SDL_PushEvent(&e);
        }
        for (int i = 0; i < nvpad; i++) {
            if (vpad[i].frame != frame) continue;
            int v = vpad[i].pad;
            if (vpad[i].plug < 0 && vjoy[v]) {
                SDL_JoystickID id = SDL_GetJoystickID(vjoy[v]);
                SDL_CloseJoystick(vjoy[v]);
                vjoy[v] = NULL;
                SDL_DetachVirtualJoystick(id);
            } else if (vpad[i].plug > 0 && !vjoy[v]) {
                if (vpad_attach(f, vjoy, v)) return 1;
            } else if (!vpad[i].plug && vjoy[v]) {
                SDL_SetJoystickVirtualButton(vjoy[v], vpad[i].code, vpad[i].down != 0);
            }
        }
        for (int i = 0; i < nmenu; i++)
            if (menu[i].frame == frame && fe_menu_perform(menu[i].text)) {
                fprintf(stderr, "%s: no menu item '%s'\n", f->prog, menu[i].text);
                return 1;
            }
        for (int i = 0; i < ndrop; i++) {
            if (drop[i].frame != frame) continue;
            SDL_Event e;
            SDL_zero(e);
            e.type = SDL_EVENT_DROP_FILE;
            e.drop.windowID = SDL_GetWindowID(f->win);
            e.drop.data = drop[i].text;
            SDL_PushEvent(&e);
        }

        /* what the menu is told, gathered as it is needed */
        PauseInfo pin;
        memset(&pin, 0, sizeof pin);
        pin.slot = f->set.slot;
        pin.rewind = f->set.rewind;
        pin.can_quit = hooks->app;
        pin.volume = f->set.volume;
        pin.mute = f->set.mute;
        pin.scale = f->set.scale;
        pin.fullscreen = f->set.fullscreen;
        pin.fps = f->set.fps;
        pin.recording = record_active();
        pin.scaling = f->set.scaling;
        pin.shape = f->set.shape;
        pin.filter = f->set.filter;
        pin.polygons = f->set.polygons;
        if (f->pause.open) map_names(f, &pin);
        for (int p = 0; p < 2; p++) pin.pad[p].present = f->pads.slot[p].g != NULL;
        int remapping = f->pause.wait;       /* this frame's new key goes to REMAP BUTTONS, not the menu */
        int menu_keys[32], nmk = 0;

        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == f->ev_cmd) { command(f, e.user.code); continue; }
            if (e.type == f->ev_open) { open_disc(f, e.user.data1); free(e.user.data1); continue; }
            switch (e.type) {
            case SDL_EVENT_QUIT:
                quit = 1;
                break;
            case SDL_EVENT_DROP_FILE:
                if (e.drop.data) { char p[1024]; snprintf(p, sizeof p, "%s", e.drop.data); pause_close(&f->pause); open_disc(f, p); }
                break;
            case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
            case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN: {
                int fs = e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN;
                if (fs != f->set.fullscreen) { f->set.fullscreen = fs; save_settings(f); }
                break;
            }
            case SDL_EVENT_KEY_DOWN:
            case SDL_EVENT_KEY_UP:
                if (f->pause.wait && e.key.down && !e.key.repeat) {      /* REMAP BUTTONS waits (plans/19) */
                    int combo = e.key.mod & (SDL_KMOD_GUI | SDL_KMOD_CTRL) && !padmap_app_key(e.key.scancode);
                    if (e.key.scancode == SDL_SCANCODE_ESCAPE) { f->pause.wait = 0; f->pause.note[0] = 0; break; }
                    if (!combo) {
                        if (PM_IS_KEYS(f->pause.map_src)) remap(f, (int)e.key.scancode);
                        break;
                    }
                }
                if (e.key.down && (e.key.mod & (SDL_KMOD_GUI | SDL_KMOD_CTRL))) {
                    int c = key_command(e.key.scancode, e.key.mod);
                    if (c) command(f, c);
                    break;                       /* keys with Cmd or Ctrl held do not reach the pads */
                }
                if (f->pause.open) {             /* the menu has the keyboard */
                    if (e.key.down && nmk < 32) {
                        switch (e.key.scancode) {
                        case SDL_SCANCODE_UP:        menu_keys[nmk++] = PK_UP; break;
                        case SDL_SCANCODE_DOWN:      menu_keys[nmk++] = PK_DOWN; break;
                        case SDL_SCANCODE_LEFT:      menu_keys[nmk++] = PK_LEFT; break;
                        case SDL_SCANCODE_RIGHT:     menu_keys[nmk++] = PK_RIGHT; break;
                        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE: case SDL_SCANCODE_Z:
                                                     menu_keys[nmk++] = PK_OK; break;
                        case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_X:
                                                     menu_keys[nmk++] = PK_BACK; break;
                        case SDL_SCANCODE_ESCAPE:    menu_keys[nmk++] = PK_CLOSE; break;
                        default: break;
                        }
                    }
                    if (!e.key.down && (unsigned)e.key.scancode < SDL_SCANCODE_COUNT) key_down[e.key.scancode] = 0;
                    if ((unsigned)e.key.scancode < SDL_SCANCODE_COUNT) menu_held[e.key.scancode] = e.key.down;
                    break;
                }
                if (e.key.scancode == SDL_SCANCODE_F && e.key.down && !e.key.repeat) {
                    set_fps(f, !f->set.fps);           /* F: the FPS box (plans/13b-extras.md) */
                    break;
                }
                if ((e.key.scancode == SDL_SCANCODE_V || e.key.scancode == SDL_SCANCODE_P) && e.key.down && !e.key.repeat) {
                    if (e.key.scancode == SDL_SCANCODE_V) rec_toggle(f);   /* V: a movie, P: a picture (plans/16) */
                    else snap(f);
                    break;
                }
                if (e.key.scancode == SDL_SCANCODE_ESCAPE && e.key.down) {
                    if (!hooks->app) quit = 1;
                    else command(f, FE_CMD_PAUSE);
                    break;
                }
                if ((unsigned)e.key.scancode < SDL_SCANCODE_COUNT) key_down[e.key.scancode] = e.key.down;
                break;
            case SDL_EVENT_GAMEPAD_ADDED:
                pads_added(&f->pads, e.gdevice.which);
                if (f->pads.msg[0]) { toast(f, f->pads.msg); f->pads.msg[0] = 0; }
                break;
            case SDL_EVENT_GAMEPAD_REMOVED:
                pads_removed(&f->pads, e.gdevice.which);
                if (f->pads.msg[0]) { toast(f, f->pads.msg); f->pads.msg[0] = 0; }
                break;
            default:
                break;
            }
        }
        uint16_t kb[2] = { padmap_keys(&f->map, PM_KEYS1, key_down), padmap_keys(&f->map, PM_KEYS2, key_down) };
        uint32_t held[2] = { pads_held(&f->pads, 0), pads_held(&f->pads, 1) };
        uint16_t pb[2] = { padmap_pad(&f->map, PM_PAD1, held[0]), padmap_pad(&f->map, PM_PAD2, held[1]) };
        int has_keys2 = 0;                       /* player 2 plays on the keyboard */
        for (int b = 0; b < PB_COUNT; b++) has_keys2 |= f->map.code[PM_KEYS2][b] >= 0;
        unsigned extra = pads_extra(&f->pads, 0) | pads_extra(&f->pads, 1);
        uint16_t pall = (uint16_t)(pads_bits(&f->pads, 0) | pads_bits(&f->pads, 1));   /* for the menu: the built-in layout */

        /* controllers: Back/Home opens and closes the menu; in it, the
         * d-pad, south (choose) and east (back) */
        if (remapping) {
            /* REMAP BUTTONS: a button newly pressed on that player's pad; Back cancels */
            int pl = PM_PLAYER(f->pause.map_src);
            uint32_t fresh = held[pl] & ~held_prev[pl];
            if (extra & ~extra_prev & PX_MENU) { f->pause.wait = 0; f->pause.note[0] = 0; }
            else if (f->pause.wait && !PM_IS_KEYS(f->pause.map_src))
                for (int c = 0; c < 32; c++) if (fresh >> c & 1u) { remap(f, c); break; }
        } else if ((extra & ~extra_prev & PX_MENU) && f->booted && hooks->app) {
            if (f->pause.open) menu_keys[nmk < 32 ? nmk++ : 31] = PK_CLOSE;
            else pause_open(&f->pause);
        } else if (f->pause.open) {
            uint16_t press = (uint16_t)(pall & ~padbits_prev);
            unsigned xp = extra & ~extra_prev;
            if ((press & PAD_UP) && nmk < 32) menu_keys[nmk++] = PK_UP;
            if ((press & PAD_DOWN) && nmk < 32) menu_keys[nmk++] = PK_DOWN;
            if ((press & PAD_LEFT) && nmk < 32) menu_keys[nmk++] = PK_LEFT;
            if ((press & PAD_RIGHT) && nmk < 32) menu_keys[nmk++] = PK_RIGHT;
            if (((xp & PX_OK) || (press & PAD_START)) && nmk < 32) menu_keys[nmk++] = PK_OK;
            if ((xp & PX_BACK) && nmk < 32) menu_keys[nmk++] = PK_BACK;
        }
        /* Share (plans/16): tapped, a picture; held 1 second, a movie */
        if ((extra & PX_SHARE) && !remapping) {
            if (++f->share_held == SHARE_HOLD) rec_toggle(f);
        } else {
            if (f->share_held && f->share_held < SHARE_HOLD) snap(f);
            f->share_held = 0;
        }
        extra_prev = extra;
        padbits_prev = pall;
        held_prev[0] = held[0];
        held_prev[1] = held[1];

        /* the menu's keys and what they ask for */
        if (f->pause.open || nmk) {
            pin.slot_used = slot_used(f);
            for (int i = 0; i < nmk; i++) {
                int act = pause_key(&f->pause, menu_keys[i], &pin);
                switch (act) {
                case PA_SAVE:      save_state(f); break;
                case PA_LOAD:      load_state(f); break;
                case PA_SLOT_PREV: set_slot(f, f->set.slot == 1 ? 4 : f->set.slot - 1); break;
                case PA_SLOT_NEXT: set_slot(f, f->set.slot == 4 ? 1 : f->set.slot + 1); break;
                case PA_REWIND:    command(f, FE_CMD_REWIND); break;
                case PA_SWAP:      pads_swap(&f->pads); toast(f, f->pads.msg); f->pads.msg[0] = 0; break;
                case PA_VOL_DOWN:  set_volume(f, f->set.volume - 10, 0); break;
                case PA_VOL_UP:    set_volume(f, f->set.volume + 10, 0); break;
                case PA_MUTE:      set_volume(f, f->set.volume, !f->set.mute); break;
                case PA_WIN_PREV:
                case PA_WIN_NEXT: {
                    /* 1X to 6X, FULL */
                    int at = f->set.fullscreen ? 6 : (f->set.scale > 6 ? 6 : f->set.scale) - 1;
                    at += act == PA_WIN_NEXT ? 1 : -1;
                    if (at < 0) at = 0;
                    if (at > 6) at = 6;
                    set_window(f, at == 6 ? f->set.scale : at + 1, at == 6);
                    break;
                }
                case PA_SIZE_PREV:    set_window(f, f->set.scale - 1, f->set.fullscreen); break;
                case PA_SIZE_NEXT:    set_window(f, f->set.scale < 6 ? f->set.scale + 1 : 6, f->set.fullscreen); break;
                case PA_SCALING_PREV: set_video(f, f->set.scaling - 1, f->set.shape, f->set.filter); break;
                case PA_SCALING_NEXT: set_video(f, f->set.scaling + 1, f->set.shape, f->set.filter); break;
                case PA_SHAPE:        set_video(f, f->set.scaling, f->set.shape + 1, f->set.filter); break;
                case PA_FILTER_PREV:  set_video(f, f->set.scaling, f->set.shape, f->set.filter - 1); break;
                case PA_FILTER_NEXT:  set_video(f, f->set.scaling, f->set.shape, f->set.filter + 1); break;
                case PA_POLYGONS_PREV: set_polygons(f, vid_polygons_step(f->set.polygons, -1)); break;
                case PA_POLYGONS_NEXT: set_polygons(f, vid_polygons_step(f->set.polygons, 1)); break;
                case PA_MAP_ALL_GAMES: map_all_games(f); break;
                case PA_MAP_RESET:    map_reset(f); break;
                case PA_FULL:      set_window(f, f->set.scale, !f->set.fullscreen); break;
                case PA_FPS:       set_fps(f, !f->set.fps); break;
                case PA_RESET:     command(f, FE_CMD_RESET); break;
                case PA_QUIT:      quit = 1; break;
                case PA_RECORD:    rec_toggle(f); break;
                case PA_PICTURE:   snap(f); break;
                default: break;
                }
                pin.slot = f->set.slot;
                pin.rewind = f->set.rewind;
                pin.slot_used = slot_used(f);
                pin.volume = f->set.volume;
                pin.mute = f->set.mute;
                pin.scale = f->set.scale;
                pin.fullscreen = f->set.fullscreen;
                pin.fps = f->set.fps;
                pin.recording = record_active();
                pin.scaling = f->set.scaling;
                pin.shape = f->set.shape;
                pin.filter = f->set.filter;
        pin.polygons = f->set.polygons;
            }
        }
        if (f->pause.open) {
            /* the menu's button test: the game does not see them */
            smpc_set_pad(&S->st.smpc, 0, 1, 0);
            smpc_set_pad(&S->st.smpc, 1, f->pads.slot[1].g != NULL || has_keys2, 0);
        } else {
            smpc_set_pad(&S->st.smpc, 0, 1, (uint16_t)(kb[0] | pb[0]));
            smpc_set_pad(&S->st.smpc, 1, f->pads.slot[1].g != NULL || has_keys2, (uint16_t)(kb[1] | pb[1]));
        }

        /* run: one frame, several in fast forward, or a step back in time */
        f->rewinding = f->fast = 0;
        if (f->booted && !f->pause.open) {
            int want_rw = key_down[SDL_SCANCODE_BACKSPACE] || (extra & PX_REWIND);
            f->fast = key_down[SDL_SCANCODE_TAB] || (extra & PX_FAST);
            if (want_rw && f->set.rewind && f->rw) {
                f->rewinding = 1;
                if (rewind_back(f->rw, f->snap)) { state_restore(S, f->snap); f->finished = 0; }
                if (record_active()) {                   /* the movie shows the rewind, silent */
                    record_frame(S->frame.px, S->frame.w, S->frame.h, frame_seconds(S));
                    record_fill_silence();
                }
            } else if (!f->finished) {
                int n = f->fast ? FAST_FRAMES : 1;
                for (int k = 0; k < n && !f->finished; k++) {
                    uint32_t f0 = S->st.vdp2.frames, au0 = f->au.n;
                    while (S->st.vdp2.frames == f0) {
                        int done = saturn_run(S, S->d.chip[0].cpu.cycles + CHUNK_CYCLES);
                        report_sample(&f->rep, S);
                        if (done) {
                            f->finished = 1;                     /* the program stopped: show its last picture */
                            vdp2_render(&S->st, &S->frame);
                            break;
                        }
                    }
                    /* every frame made goes to the movie, fast forward too */
                    if (S->st.vdp2.frames != f0) rec_game_frame(f, au0);
                    /* no picture for 10 seconds: say why (plans/14) */
                    if (report_frame(&f->rep, S, &S->frame)) {
                        report_reason(&f->rep, S, f->rep_short, sizeof f->rep_short, NULL, 0);
                        if (!f->rep_written && !write_report(f, NULL)) f->rep_written = 1;
                    }
                    f->run_frames++;
                    f->frames_total++;
                    if (f->set.rewind && f->rw && f->run_frames % REWIND_EVERY == 0) {
                        state_capture(S, f->snap);
                        if (rewind_push(f->rw, f->snap)) toast(f, "REWIND: OUT OF MEMORY");
                    }
                }
            }
        }

        /* its sound (none while paused, rewinding or in fast forward) */
        if (f->astream && f->au.n && !f->pause.open && !f->rewinding && !f->fast) {
            if (SDL_GetAudioStreamQueued(f->astream) < (int)(SCSP_RATE / 4 * 4))
                SDL_PutAudioStreamData(f->astream, f->au.buf, (int)(f->au.n * 4));
        }
        f->au.n = 0;

        /* the frame rate: frames run in the last second, measured twice a
         * second; it starts again after the menu or a rewind */
        {
            vclock += S->st.vdp2.pal ? frame_ns_pal : frame_ns_ntsc;     /* the end of this frame */
            uint64_t t = real_clock ? SDL_GetTicksNS() : vclock;
            if (f->pause.open || f->rewinding || !f->booted) fps_restart(f, t);
            else if (t >= f->fps_next) {
                uint64_t dt = t - f->fps_t[0];
                unsigned long long df = f->frames_total - f->fps_f[0];
                f->fps_value = dt ? (int)((df * 1000000000ull + dt / 2) / dt) : 0;
                f->fps_t[0] = f->fps_t[1];
                f->fps_f[0] = f->fps_f[1];
                f->fps_t[1] = t;
                f->fps_f[1] = f->frames_total;
                f->fps_next = t + FPS_EVERY_NS;
                f->int_pct = hooks->int_share ? hooks->int_share(hooks->ctx) : -1;
                if (f->fps_log) {
                    if (f->int_pct >= 0) printf("FPS %d INT %d%%\n", f->fps_value, f->int_pct);
                    else printf("FPS %d\n", f->fps_value);
                    fflush(stdout);
                }
            }
        }
        int show_fps = f->set.fps && !f->pause.open && (f->fps_value >= 0 || f->rewinding);
        int show_dark = f->booted && f->rep.noted && report_dark_now(&f->rep, S) && !f->pause.open;
        if (!f->pause.open) memset(menu_held, 0, sizeof menu_held);

        /* show it, with the menu and messages on top */
        unsigned w = S->frame.w, h = S->frame.h;
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        if (f->booted && w && h) {
            SDL_Rect r = { 0, 0, (int)w, (int)h };
            const uint32_t *shown = S->frame.px;
            int ui = 0;
            if (f->pause.open || f->toast_left > 0 || f->rewinding || f->fast || ui_shot || show_fps || show_dark || record_active()) {
                memcpy(f->ui, S->frame.px, (size_t)w * h * 4);
                Ov o;
                ov_init(&o, f->ui, (int)w, (int)h, (int)w);
                if (f->rewinding) ov_text(&o, 6, 6, (frame / 15) % 2 ? "<< REWIND" : "<<", OV_YELLOW);
                else if (f->fast) ov_text(&o, 6, 6, ">> FAST", OV_YELLOW);
                if (record_active() && !f->pause.open) draw_rec(&o, f->rewinding || f->fast ? 18 : 6, frame);
                if (show_dark) {
                    int y = o.uh / 2 - 16;
                    ov_text_center(&o, y, "NO PICTURE", OV_YELLOW);
                    ov_text_center(&o, y + 12, f->rep_short, OV_WHITE);
                    if (f->rep_written) ov_text_center(&o, y + 24, "DETAILS IN REPORT.TXT", OV_GREY);
                }
                if (show_fps) {
                    char ft[32];
                    uint32_t fc = ov_fps_text(f->fps_value, S->st.vdp2.pal ? 50 : 60, f->fast, f->rewinding,
                                              f->int_pct, ft, sizeof ft);
                    ov_fps(&o, ft, fc);
                }
                if (f->pause.open) {
                    pin.slot_used = slot_used(f);
                    for (int p = 0; p < 2; p++) {
                        pin.pad[p].present = f->pads.slot[p].g != NULL;
                        pin.keyboard[p] = padmap_keys(&f->map, p ? PM_KEYS2 : PM_KEYS1, menu_held);   /* its button test */
                        snprintf(pin.pad[p].name, sizeof pin.pad[p].name, "%s", f->pads.slot[p].name);
                        pin.pad[p].link = pads_link(&f->pads, p);
                        pin.pad[p].battery = pads_battery(&f->pads, p);
                        pin.pad[p].buttons = pb[p];
                    }
                    pin.keyboard[0] |= kb[0];
                    pin.keyboard[1] |= kb[1];
                    map_names(f, &pin);              /* a button may have moved this frame */
                    pause_draw(&f->pause, &pin, &o);
                }
                ov_toast(&o, f->toast, f->toast_left);
                ui = 1;
                if (f->set.filter == VID_NO_FILTER && !vdp1_hi_picture.on) shown = f->ui;     /* else over the filter, in present() */
            }
            if (f->toast_left > 0) f->toast_left--;
            SDL_UpdateTexture(tex, &r, shown, (int)w * 4);      /* rows are w dots apart */
            int lw, lh;
            vid_lines((int)w, (int)h, &lw, &lh);
            f->lw = (unsigned)lw;
            f->lh = (unsigned)lh;
            present(f, (int)w, (int)h, ui, f->pause.open);
        }
        if (winshot && frames && frame + 1 == frames) win_bad = win_shot(f, winshot);
        SDL_RenderPresent(ren);
        frame++;

        /* backup RAM to disk now and then, if it changed */
        uint64_t now = SDL_GetTicksNS();
        if (now >= f->bup_next_ns) { save_backup(f, 0); f->bup_next_ns = now + BACKUP_SAVE_NS; }

        /* pace to the Saturn's frame rate (not when counting frames for a check) */
        if (real_clock) {
            next_ns += S->st.vdp2.pal ? frame_ns_pal : frame_ns_ntsc;
            now = SDL_GetTicksNS();
            if (next_ns > now) SDL_DelayNS(next_ns - now);
            else if (now - next_ns > 100000000ull) next_ns = now;   /* far behind: do not race to catch up */
        }
    }

    int status = win_bad ? 1 : 0;
    rec_stop(f, 0);                  /* the movie is finished on every way out: Esc, quit, close, Ctrl+C */
    save_backup(f, 0);
    if (shot) {
        if (!f->booted || png_write(shot, S->frame.px, S->frame.w, S->frame.h)) {
            fprintf(stderr, "%s: cannot write %s\n", f->prog, shot);
            status = 1;
        }
    }
    if (state_sum && f->booted) {
        state_capture(S, f->snap);
        printf("STATE %08lx\n", (unsigned long)adler32(adler32(0, NULL, 0), f->snap, (uInt)state_size()));
        fflush(stdout);
    }
    if (report_path && f->booted && write_report(f, report_path)) {
        fprintf(stderr, "%s: cannot write %s\n", f->prog, report_path);
        status = 1;
    }
    if (ui_shot) {
        if (!f->booted || png_write(ui_shot, f->ui, S->frame.w, S->frame.h)) {
            fprintf(stderr, "%s: cannot write %s\n", f->prog, ui_shot);
            status = 1;
        }
    }
    if (f->au.wav_on && wav_close(&f->au.wav)) {
        fprintf(stderr, "%s: cannot write %s\n", f->prog, wav_path);
        status = 1;
    }
    if (hooks->finish && f->booted && hooks->finish(S, hooks->ctx)) status = 1;
    if (profile) prof_print(stdout);
    if (f->astream) SDL_DestroyAudioStream(f->astream);
    pads_close(&f->pads);
    for (int v = 0; v < 2; v++) if (vjoy[v]) SDL_CloseJoystick(vjoy[v]);
    rewind_free(f->rw);
    SDL_DestroyTexture(f->step);
    SDL_DestroyTexture(f->hitex);
    SDL_DestroyTexture(f->filt);
    SDL_DestroyTexture(f->uitex);
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(f->win);
    SDL_Quit();
    if (f->cur >= 0) disc_close(&f->disc[f->cur]);
    free(S);
    return status;
}
