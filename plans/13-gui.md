# Step 13: the launcher, save states, rewind and Bluetooth controllers

Status: started 2026-12-05 (Serge approved step 13).

## Goal

A Mac app, **Saturn Recomp**, that anyone can use without Terminal: a
cozy pixel-art room at night with a CRT TV on a stand. Drop a Saturn disc
image on the TV and it is recompiled (the step 11 pipeline) into a game
app of its own; every game built so far stands on the shelf under the TV
as a jewel case showing the game's own title screen. Click a case (or
pick it with a controller) to play.

Like the NES recompiler's launcher (Serge's screenshot), but for the
Saturn: a grey console with two pads on the TV stand, and Saturn-style
jewel cases instead of cartridges. The room is Serge's own picture
(2026-12-06, `tools/art/source/room.jpg`), with the TV screen cut out and
the mock-up cases taken off the shelf. On 2026-12-23 the SEGA lettering on
the console and pads, the mark on its lid and the mock-up cases were
painted out of the picture itself. Everything drawn here (the cases, lights, font) is
original, with no logo or name: each case is a generic Saturn-style
jewel case with the game's own title-screen picture on it.

In the games themselves (every app made by `mkapp.sh`):

- **Save states**: four slots per game, saved to disk.
- **Rewind**: hold a key or a controller button to run time backwards.
- **Fast forward**: hold a key or button to run without frame pacing.
- **Bluetooth controllers**: Xbox, PlayStation (DualShock 4, DualSense),
  Switch Pro and 8BitDo pads paired with the Mac work like USB ones,
  joining and leaving while a game runs, with a message saying which
  player each one is.
- **A pause menu** in the window (Esc, or a controller's Back/Select or
  Home button), drawn in the same pixel style, so everything (save,
  load, slot, rewind, controllers, reset, quit) works from the couch.

Rules, as in every step: the recompiler stays generic; only our own test
programs and the free homebrew of step 12, never commercial discs, never
Sega's BIOS; every new check is proven by a deliberate break in a scratch
copy (`scripts/breaks.sh`), and only lines starting with FAIL count.

## Decisions

- **Same toolchain as step 11.** The launcher is C with SDL3 plus a
  small Objective-C file for the menu bar, built by a shell script
  (`scripts/mklauncher.sh`), no CMake.
- **The launcher builds games with the step 11 script.** It carries a
  copy of everything `mkapp.sh` needs (the runtime, recompiler and tools
  sources, `app/`, `scripts/mkapp.sh`) in its bundle, so it works without
  the repository. Building needs Apple's Command Line Tools (`cc`) and
  SDL3 from Homebrew, as step 11 does; when either is missing the TV says
  so, and clicking the TV starts Apple's installer (`xcode-select
  --install`) or shows the `brew install sdl3` line.
- **Art as PNG files made by a script.** `tools/art/draw_art.py` (Python
  3 with Pillow and numpy) brings Serge's room down to 480x270 and draws
  the cases, lights and font (needed only to change the art) into `launcher/art/*.png`, which are kept
  in the repository and read with our own `png_read`. Logical size
  480x270, shown at a whole-number scale (3x on a 1440x810 window).
- **Saturn pads have every face and shoulder button in use**, so the
  extra controls go on the buttons a Saturn pad does not have: Back
  (Select / Share / View / Minus) or Home opens the pause menu, holding
  the left stick in (L3) rewinds, holding the right stick in (R3) fast
  forwards. Keyboard: Esc pause menu, Backspace (Delete) rewind, Tab fast
  forward, Cmd-S / Cmd-L save / load, Ctrl-1..4 slot. Esc no longer
  leaves full screen (Cmd-Return does, as before).
- **Save state = the machine struct.** All machine state lives in one
  `Saturn` struct; `SaturnState` (memory, devices) is already plain data.
  A state is the whole struct; loading copies it back but keeps this
  run's host fields (bus functions, page table, the disc, the audio
  callback, the code-watch marks) and bumps `code_gen`, so recompiled
  code is checked again. The file holds a header (magic, format version,
  struct size, the disc's product number and version) and the struct
  compressed with zlib. A state from another build of the runtime or
  another disc is refused with a message, never half-loaded.
- **Rewind keeps deltas.** Every 2 frames the state is XORed with the
  previous one and the result (mostly zero) is packed with a run-length
  code of zero 64-bit words. Going back one step XORs the newest delta
  into the current state. Default: 30 seconds or 256 MB, whichever comes
  first; oldest steps are dropped. Sound is silent while rewinding.
- **Backup RAM follows the state** (as other emulators do): loading a
  state also loads its backup RAM, and that is saved as usual.
- **Controllers**: SDL3 already sees Bluetooth pads through Apple's Game
  Controller framework and its own HIDAPI drivers; the step makes sure the
  hints that allow them are on, assigns pads to players 1 and 2 in the
  order they join (a pad that comes back gets its old player), and shows
  a message ("PLAYER 1: DUALSENSE (BLUETOOTH)"). The pause menu's
  CONTROLLERS page has a button test and how to pair a pad with the Mac.

## What gets built

1. `runtime/saturn/state.[ch]`: `saturn_state_save` / `saturn_state_load`
   (to memory and to a file), with the header check.
2. `runtime/frontend/rewind.[ch]`: the delta ring (push, step back, how
   many seconds are kept, memory cap).
3. `runtime/frontend/font.[ch]`, `overlay.[ch]`: an original 5x7 pixel
   font and drawing on top of the game picture (messages, pause menu).
4. Front end: save/load/slot commands (also a **State** menu in the menu
   bar), rewind and fast forward, the pause menu, controller hints,
   player assignment and messages. Options for checks: `--state-dir`,
   scripted save/load through `--keys` and `--menu`, `--pad-log`.
5. `launcher/`: `launcher.c` (window, room, TV, shelf, input),
   `library.[ch]` (the games folder, last played first, per-game
   `game.txt`), `build.[ch]` (runs `mkapp.sh` as a child process and reads
   its progress), `layout.h` (where things are in the room). Keys rather
   than a menu bar: Cmd-O opens a disc, Cmd-Q quits.
6. `scripts/mklauncher.sh`: builds `build/launcher-app/Saturn Recomp.app`
   with the art, the kit and SDL3 inside, signed ad hoc.
7. `mkapp.sh` prints `STEP n/6 what` lines for the launcher's progress,
   and `--cover F.png` writes the game's picture after pass 1 (frame N)
   for its case.

## The launcher in use

- Drop a `.cue`, `.iso` or `.bin` anywhere on the window (the TV lights
  up while a file is held over it), or click the TV for the open dialog.
- The TV shows the steps (READING DISC, RECOMPILING PASS 1, RUNNING,
  RECOMPILING PASS 2, BUILDING APP, DONE) with a progress bar; a new case
  slides onto the shelf and the game starts.
- The shelf: 2 rows of 16 cases (8 each side of the post, as in the art), last played first; more pages with
  Page Up / Page Down (or the shoulder buttons). Mouse, arrow keys or a
  controller's d-pad pick a case (the TV then shows its picture and
  name); click, Return or the controller's south button plays it.
  Delete (or a right click, or the controller's north button) takes a game
  off the shelf after asking (the disc file is never touched). The disc is
  copied into each game's app, so a game keeps working if its disc file
  is moved; a case whose app is missing is shown dim.
- Games live in `~/Library/Application Support/SaturnRecomp/Games/NAME/`
  (`NAME.app`, `cover.png`, `game.txt`, the build log).
- The console's light is on while a game is running; the pads on the
  stand light up when real controllers are connected.

## Test material

Our own test programs (the step 11 demo disc, `tests/app/demo.s`) and
the free homebrew discs of step 12 in `~/Desktop/CLAUDE/saturn-homebrew/`.

## Checks (in `scripts/check.sh`)

- `state_unit`: save, run N frames, load, run N frames again: the
  machine is byte-identical to the first run (interpreter and recompiled
  code); the file round trip in a fresh process gives the same picture;
  a state of another disc, another format version, a cut-short or
  damaged file is refused and the machine is untouched.
- `rewind_unit`: push 200 states, step back to each one in turn and
  compare; the memory cap drops the oldest; an empty ring does nothing.
- `font_unit`: every character the menus use exists; text width.
- `app/state`: the demo app saves (Cmd-S) at one frame, loads (Cmd-L)
  later: its picture equals the picture at the save. Slot keys, the State
  menu, and the state file's name.
- `app/rewind`: hold Backspace for N frames: the picture equals the one
  from 2N frames before (rewind runs at twice the speed it was made);
  fast forward runs frames without pacing.
- `app/pads`: virtual controllers join and leave; the second joins as
  player 2; one that leaves and comes back keeps its player; the
  messages say so; Back opens the pause menu, L3 rewinds.
- `app/pause`: the pause menu by keys: save, load, slot, reset, resume;
  nothing runs while it is open (frame counter stays).
- `launcher_unit`: the library (scan, last played order, game.txt
  read/write, names made from a disc's title), shelf layout and hit
  testing, page count.
- `launcher/render`: a headless launcher picture of the empty room, of
  the TV while a file is held over it, and of a shelf with cases, each
  compared with the picture checked by eye and kept in `tests/launcher/`.
- `launcher/build`: headless, a scripted drop of the demo disc builds the
  game into a scratch library: the case is on the shelf, `game.txt` and
  `cover.png` are there and the app runs.
- `launcher/bundle`: `mklauncher.sh` makes the app; Info.plist lints,
  SDL3 is inside and nothing links to Homebrew, the art and kit are in
  Resources, `codesign --verify` passes.

## Exit criteria

- Saturn Recomp.app opens from Finder, shows the room, builds the demo
  disc and a step 12 homebrew disc by drag and drop, and plays them from
  the shelf.
- In a game: save and load in four slots, rewind, fast forward, pause
  menu, and a Bluetooth controller (tried by Serge, since pairing needs a
  person) working as player 1 or 2.
- `scripts/check.sh` all PASS; every new check caught by a deliberate
  break in `scripts/breaks.sh`.

## A launcher for other people's Macs (2026-12-23, asked for by Serge)

For a Mac release on GitHub, so other people can test.

- The kit carries SDL3 (`kit/sdl3`: headers, library, licence), so building a
  game needs only Apple's Command Line Tools. `mkapp.sh` uses it from a copy
  without the download's quarantine mark.
- `mkapp.sh` compiles the runtime afresh when the kit's files differ from
  the last ones (`obj/kit.sum`): a newer download can carry older dates.
- Tried as a download: zipped, unzipped, marked as quarantined and
  approved, with Homebrew's folders unreadable; it built and ran a homebrew
  game. Without the approval macOS stops it (no Developer ID). Not tried on
  another Mac or through the real "Open Anyway" button.
- Apple Silicon and macOS 15 only. The guide is `docs/try-it-on-your-mac.md`.

Checks: `launcher/build` (now without Homebrew), `launcher/newer-kit`;
breaks `launcher-no-icon`, `launcher-kit-no-sdl`, `mkapp-old-objs`.
- The launcher's icon is Serge's own logo (`tools/art/source/logo.jpg`, made
  with Gemini, no SEGA marks), turned into `launcher/AppIcon.icns` by
  `tools/art/logo_icon.m`: the whole logo from 128 points up, the dragon's
  head below that. Built games keep their own icon.
