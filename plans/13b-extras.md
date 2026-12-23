# Step 13b: FPS display and pause-menu extras

Part of step 13 (plans/13-gui.md), asked for after Serge tried the
launcher: an FPS display like the one he remembered from the NES recomp
(it turned out the NES recomp had none, so this one is new), and the
menu extras the NES recomp has that we lacked. All of it is front end
(runtime/frontend); the machine and the recompiler do not change.

## 1. FPS display

- A small box in the top-right corner (overlay + the 5x7 font) with the
  number of Saturn frames the game ran in the last real second, such as
  "60 FPS". It is measured from the frames actually run (fast forward
  runs 4 a frame) against the real clock, over the last second, and
  updated twice a second.
- Target: 60 (NTSC) or 50 (PAL, the VDP2's PAL bit). White at 90% of
  the target or more, yellow below 90%, red below 75%.
- Fast forward shows the real rate with ">>" ("240 FPS >>"); rewinding
  shows "<< REWIND". Hidden while the pause menu is open; the count
  starts again when it closes.
- Toggle: the F key in the game (F is not a pad key), a pause-menu row
  "FPS  ON/OFF", and View > Show FPS in the Mac menu bar (a check mark).
  Saved in settings.txt as fps=0/1 (default 0).
- `--fps-log` prints "FPS n" at each update, and `--paced` keeps real
  frame pacing with --frames, so a check can measure a real rate.
- The text and colour come from a plain function (ov_fps_text) checked
  on its own.

## 2. Keyboard in the button test

On the CONTROLLERS page the keyboard's game keys (arrows, Z X C, A S D,
Q W, Return) light up player 1's buttons. Keys pressed while the menu is
open are kept apart from the game's, so the game never sees them;
arrows, Return, Z and X still move through the menu.

## 3. ALL KEYS

A main-page row opening two pages: THE GAME (the Saturn pad on the
keyboard and on a controller, with Back/Home for the menu, L3 rewind,
R3 fast forward) and THE WINDOW (Esc / Cmd-P menu, Cmd-S / Cmd-L,
Ctrl-1..4 slots, Backspace rewind, Tab fast forward, F FPS, Cmd-1..4
size, Cmd-Return full screen, Cmd-Up / Down volume, Shift-Cmd-M mute,
Cmd-R reset, Cmd-O open, Cmd-Q quit). Left / right flip the pages;
Return or back goes back to the main page. The bindings are taken from
padmap.c, pads.c and fe_menu_items.

## 4. SOUND and WINDOW rows

- SOUND  < 80% > (or < OFF > when muted): left / right change the volume
  by 10 (and unmute), Return mutes or unmutes.
- WINDOW  < 3X > (1X..4X, then FULL): left / right step through them,
  Return turns full screen on or off.
Both use the existing settings and commands, so they are saved the same
way.

The main page becomes: RESUME, SAVE STATE, LOAD STATE, SLOT, REWIND,
SOUND, WINDOW, FPS, CONTROLLERS, ALL KEYS, RESET, QUIT.

## Tests

- launcher_unit (pause group): the new rows and what they ask for, the
  ALL KEYS pages and flipping, the FPS text and colour thresholds
  (NTSC and PAL), fast forward and rewind texts, the keyboard in the
  button test.
- settings_unit: fps read, written, out of range refused.
- App checks: --fps-log about 60 for the demo when paced, more than 200
  with Tab held; F and the menu row turn it on and off and it is saved;
  View > Show FPS in tests/app/menu.txt and fps=1 in
  tests/app/settings.txt; reference pictures of the FPS box, the new
  main page and both ALL KEYS pages (each looked at before checking in).
- Breaks: FPS never updates, a wrong colour threshold, the setting not
  saved, the keyboard missing from the button test, the ALL KEYS row
  missing.

## Result

Done on the Mac, 2026-12-06 (not committed).

- check.sh: 648 PASS, 0 FAIL.
- Breaks (scripts/breaks.sh), all caught: fps-never-updates (3 FAIL
  lines), fps-colour-threshold (1), fps-setting-not-saved (4),
  fps-key-ignored (2), button-test-no-keyboard (2), all-keys-row-missing
  (2), window-row-swapped (2). Three older breaks were re-pointed at the
  new set_window / set_volume code and still catch: fe-mute-not-saved
  (1), fe-scale-off1 (1), fe-volume-step (1). fe-mute-not-saved first
  slipped through because Show FPS, chosen after Mute in app/settings,
  saved the settings again; Show FPS now comes before Mute.
- --fps-log: 60-61 paced for the demo and for Disasteroids; 231-240 with
  Tab held.
- Reference pictures, each looked at: fps.png (white "60 FPS" box,
  top right), pause-menu.png (the 12-row main page), pause-keyboard.png
  (CONTROLLERS page, X and LT lit for player 1 by keys A and Q),
  all-keys-1.png and all-keys-2.png (the two ALL KEYS pages).
- One fix on the way: with --frames the virtual clock was read before the
  frame's own tick, which showed 61; the tick now comes first.

### Old breaks brought up to date (2026-12-06)

Eleven older breaks no longer matched the code. Each now changes today's code in the
same spirit as before, and all are caught. One check was added: the cd-unit cue
test opens a cue with a PREGAP line. breaks.sh prints "STALE name" for a break
whose text is gone, and it ends with a failure when any break is stale.
check.sh: 648 PASS, 0 FAIL.
