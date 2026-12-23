# Step 11: macOS app

Status: started 2026-12-04 (Serge approved step 11).

## Goal

Turn a disc image into a Mac app you can double-click: the program on the
disc is recompiled to C (two passes, as in step 5), linked with the
runtime and the SDL3 front end, and packed with the disc into a `.app`
bundle that runs on a Mac without Homebrew. The app has a menu bar, an
open-disc dialog, game controller support, backup RAM saved to disk, and
basic settings (window scale, full screen, volume) that are remembered.
As in every step, the checks are proven with deliberate breaks.

Test material: our own test programs only (a small demo disc made here,
`tests/app/demo.s`). Freely released homebrew comes in step 12.

## Decisions

- **No CMake.** The overall plan named CMake, but every step so far
  builds with `cc` from shell scripts, and nothing here needs more. The
  app is built by `scripts/mkapp.sh`; nothing gets installed. (CMake can
  still be added later if someone wants an IDE project.)
- **Apple Silicon only for now.** The SDL3 that Homebrew installed is
  arm64 only, so the app is arm64. A universal build needs an SDL3 built
  for both, noted for later.
- **Ad-hoc signed.** The bundle is signed with `codesign -s -` so macOS
  runs it on this Mac. Sharing it with other Macs would need a Developer
  ID and notarization (not part of this step).

## What gets built

### 1. The front end becomes a library (`runtime/frontend/frontend.[ch]`)

satview's main loop moves into `fe_main(argc, argv, hooks)`. satview
becomes a two-line program calling it with no hooks (interpreter only);
the app calls it with hooks that attach the recompiled code. Every
satview option keeps working, so the step 6, 9 and 10 front-end checks
run unchanged.

### 2. Recompiled code in the front end (`app/satapp.c`)

The app's main: links the generated C and `rc_runtime.c`, and on every
boot (first disc, reset, another disc) sets the CPUs to run recompiled
code with run-time code checks, exactly as the disc harness does. Code
the recompiler did not find, or a different disc, simply runs in the
interpreter (the hash checks already guarantee that). Extra options:
`--log F` writes the addresses it had to interpret (for the second
pass), `--stats` prints how many recompiled functions ran and how many
instructions were interpreted.

### 3. Building an app (`scripts/mkapp.sh`)

```
scripts/mkapp.sh [--frames N] [--keys LIST] DISC "Name"   ->  build/app/Name.app
```

1. compile the runtime (its own object folder, `build/app/obj`);
2. extract the first-read file (`satdisc`), recompile it (pass 1);
3. build, run it headless for N frames (default 600) with `--log`;
4. recompile again with `-E log` (pass 2) and build the final program;
5. make the bundle:
   - `Contents/MacOS/Name` the program, `Contents/Info.plist`
     (bundle id, version, the disc types it opens, minimum macOS),
   - `Contents/Resources/disc/` the disc (a .cue and every file it
     names, or the .iso), `Contents/Resources/AppIcon.icns`
     (drawn by `tools/mkicon`, made with `iconutil`),
   - `Contents/Frameworks/libSDL3.0.dylib` copied from Homebrew, its id
     and the program's link changed to `@rpath`, so nothing points at
     `/opt/homebrew`;
   - signed ad hoc (`codesign --force --deep -s -`).

### 4. Opening discs

- Started with no disc on the command line, the app boots the disc in
  its bundle. If there is none (satview with no disc), it shows the
  macOS open dialog (SDL's file dialog, filtered to .cue, .iso, .bin).
- Disc > Open Disc... (Cmd-O) opens another disc at any time; dropping
  a disc file on the window or on the app icon (Info.plist document
  types; SDL delivers both as a drop event) does the same.
- Opening a disc saves the old disc's backup RAM, powers the machine
  off and boots the new one. A disc that does not open shows a message
  box and the old disc keeps running.

### 5. Backup RAM saved to disk

- One file per disc: `<prefs>/backup/<product>_<version>.bup`, the
  32 KB of backup RAM as the program sees it (the odd bytes), where
  `<prefs>` is SDL's per-user folder
  (`~/Library/Application Support/SaturnRecomp/<app>/`; `--prefs DIR`
  for checks). Names are cut to letters, digits, `-` and `_`.
- No file yet: backup RAM starts formatted, as the real BIOS leaves a
  new console's: "BackUpRam Format" four times, the rest zero.
- Saved when the app quits, before another disc is opened or the
  machine reset, and every 5 seconds if it changed. Saving writes a
  temporary file and renames it, so a crash never leaves half a file.

### 6. Settings (`runtime/frontend/settings.[ch]`)

`<prefs>/settings.txt`, one `key=value` per line: `scale` (1-8),
`fullscreen` (0/1), `volume` (0-100), `mute` (0/1). Unknown lines are
kept out; bad values fall back to the defaults (scale 3, windowed,
volume 100, sound on). Saved when a setting changes.

Commands (menu and keyboard, the same code path):

| Menu                    | Keys          | What it does                    |
|-------------------------|---------------|---------------------------------|
| Disc > Open Disc...     | Cmd-O         | open dialog                     |
| Disc > Reset            | Cmd-R         | power off and boot the disc again |
| View > Scale 1x..4x     | Cmd-1..Cmd-4  | window size                     |
| View > Full Screen      | Cmd-Return    | full screen on/off              |
| Sound > Volume Up/Down  | Cmd-Up/Down   | volume in steps of 10           |
| Sound > Mute            | Shift-Cmd-M   | sound on/off                    |

Volume uses the SDL stream gain, so `--wav` still records the machine's
own output. While Cmd is held, keys do not reach the pads. In the app,
Escape leaves full screen (it no longer quits; Cmd-Q quits). satview
keeps Escape = quit.

### 7. The menu bar (`runtime/frontend/menu_mac.m`)

A small Objective-C file adds Disc, View and Sound menus to the menu
bar SDL makes. Each item only pushes an SDL user event with its command
number, handled by the same function as the keys. Two check options:
`--menu-dump` prints every item (title, key, command) and
`--menu FRAME:Title` performs a menu item as if clicked.

### 8. Controllers

Already there since step 6 (two pads, plug in and out while running).
New: a `gamecontrollerdb.txt` in the prefs folder is loaded at start,
for controllers SDL does not know.

## Test material

- `tests/app/demo.s` (a disc program of our own): reads a boot counter
  from backup RAM, adds one and writes it back, then every frame shows
  pad 1 as 16 bands (as padpaint) in the top half and the boot counter
  as 8 bands in the bottom half.

## Checks (in `scripts/check.sh`)

- `settings_unit`: reading and writing settings, bad values, clamping;
  backup file names; the formatted backup RAM header.
- `app/build`: `mkapp.sh` makes `Demo.app` from the demo disc; its
  Info.plist passes `plutil -lint` and has the bundle id, executable and
  document types; `Frameworks/libSDL3.0.dylib` is there; no file in the
  bundle links to `/opt/homebrew`; `codesign --verify` passes; the disc
  is in Resources.
- `app/recompiled`: the bundle's program runs the demo headless with
  `--stats`: recompiled functions ran and nothing was left for a third
  pass (no missing addresses).
- `app/backup`: run twice with an empty prefs folder; the first run's
  picture shows boot count 1, the second 2; the .bup file holds the
  header and the count.
- `app/settings`: Cmd-2 and Cmd-Return by scripted keys, Volume Down
  and Mute by `--menu`; settings.txt afterwards says scale=2,
  fullscreen=1, volume=90, mute=1; `--menu-dump` lists every item.
- `app/open`: a dropped disc (scripted drop event) replaces the demo:
  the last picture is the other disc's.

## Exit criteria

- `Demo.app` opens by double-click from Finder and runs the recompiled
  demo with keyboard and controller, sound, menus and saved settings.
- `scripts/check.sh` all PASS; every new check caught by a deliberate
  break in `scripts/breaks.sh`.

## Result (2026-12-04)

- `scripts/mkapp.sh` makes `Demo.app` from the demo disc: recompiled in
  two passes (pass 1 leaves 4 addresses for the interpreter, the painter
  reached through an address kept in RAM; pass 2 has none), with the disc,
  the icon and SDL3 inside, and nothing linking to Homebrew. It is signed ad hoc.
- Opened with `open` (as Finder does), the app showed its window
  (960x700) with the Disc, View and Sound menus. It saved backup RAM to
  `~/Library/Application Support/SaturnRecomp/Demo/` when it quit. The
  app with no disc showed the open dialog. (No screen-recording permission
  on this Mac, so these were seen through the window list, not pictures.)
- `scripts/check.sh`: 597 PASS, 0 FAIL (18 new step 11 checks).
- `scripts/breaks.sh`: 44 new breaks, all 44 caught on the first run. The
  3 older front-end breaks now point at `frontend.c` and were caught again.
  466 breaks in all.
- Not covered by a check: the volume gain itself (headless audio is a dummy
  device), Escape leaving full screen, and the open dialog (it needs a
  person). The menu items and keys that lead to them are checked.
