# Step 16: recording movies and saving pictures

Status: built (Serge said "Yes, do step 16" on 2026-12-06). Notes from building it are at the end.

## What the NES recomp did (NES RECOMP 2.1)

- **V** started and stopped a movie, **P** saved a picture. Both were in the ALL KEYS list.
- Movies were `.mov` files made with Apple's AVFoundation (`record_mac.m`): H.264 picture at 4x with sharp pixels, sound in the same file (48 kHz, uncompressed).
- The movie ran on **game time**, not the Mac's clock: frame N sat at N / 60.0988 seconds, and the sound by its sample count. Picture and sound stayed together even if the Mac stuttered, and no frame was dropped.
- Files went to `~/Movies/NES RECOMP`, named `GAME 2026-11-15 at 09.30.12.mov` (or `.png`), with " 2", " 3" added if the name was taken.
- A blinking red dot and "REC" showed in the window only, never in the movie.
- The movie was finished on quit, window close or Ctrl+C, so it could always be opened.
- Test options: `--record FILE`, `--record-dir DIR`, and "record" / "snap" steps in the scripted-input file.

The Saturn version keeps all of that, with the changes below.

## What changes for the Saturn

- **Picture size changes.** A Saturn game can switch between 320x224, 352x240, 704x480 and more, even mid-game. The movie has one fixed size, **1280x960 (4:3)**. Each frame is scaled up with sharp pixels to fit, with black bars when the shape differs.
- **Frame rate** comes from the machine's own timing (NTSC about 59.9, PAL 50), not a fixed 60.
- **Sound** is the SCSP's own output: 44.1 kHz **stereo**, 16-bit, uncompressed, in the same file. It is the game's full sound, not the volume or mute set for the speakers.
- **Crash safety:** the movie is written in small pieces (a "fragmented" .mov), so if the app crashes the file still plays up to the last few seconds. The NES version lost the whole file in a crash.

## Keys, menu and pad

| How | Does |
|---|---|
| **V** | Start / stop a movie (the same as the NES). V isn't a Saturn button key. |
| **P** | Save a picture (the same as the NES). P isn't a Saturn button key (Cmd+P stays the pause menu). |
| Mac menu bar, new **Capture** menu | Record Movie, Save Picture, Show Recordings Folder |
| Pause menu, two new rows | `RECORD  OFF/ON` and `SAVE PICTURE` (the picture is the game, never the menu) |
| Pad Share/Capture button, if the pad has one | Save a picture; hold it for 1 second to start or stop a movie |

ALL KEYS gets the new lines too. A short "RECORDING" / "SAVED A PICTURE" toast shows in the window, never in the file.

## Where files go

- `~/Movies/SATURN RECOMP/`, named by the game's title from the disc and the time, for example `Pong 2026-12-07 at 09.30.12.mov` and `... .png`.
- Pictures are PNGs at the game's real size (320x224 and so on), exactly the pixels the machine made.
- `--record-dir DIR` changes the folder (the tests use a scratch folder).

## With save states, rewind, fast forward and the menu

- **Pause menu open:** recording pauses. The menu is never in the movie.
- **Fast forward (Tab / R3):** every game frame is still recorded, with its sound, so the movie plays the fast part at normal speed. Nothing is dropped.
- **Rewind (Backspace / L3):** the movie keeps going and shows the rewind as you saw it (picture going backwards, no sound). When you let go, play continues in the movie from that point.
- **Load state:** the movie keeps going and simply cuts to the loaded moment.
- **Save states don't contain the recording.** Loading a state never starts or stops a movie.
- **Reset or opening another disc:** reset keeps recording; a new disc stops the movie and finishes the file first.
- **Quit (Cmd+Q, close, Ctrl+C):** the movie is finished properly before the app exits.

## How it is built (short)

- `runtime/frontend/record.h` + `record_mac.m`: the AVFoundation writer, adapted from the NES one (stereo, fixed 1280x960, fragments).
- `frontend.c`: hand each finished frame and its samples to the recorder, the V/P keys, the toasts and the REC dot, plus `--record`, `--record-dir`, and "record"/"snap" steps in `--keys` scripts.
- `pause.c`: the two new rows and the ALL KEYS lines. `menu_mac.m`: the Capture menu.
- A small checker, `tools/movcheck`, that opens a finished movie with AVFoundation and prints its size, frame count, length, sound sample count and the colours of chosen frames, for the tests.
- Screenshots reuse the existing `png_write`.

## Checks (added to check.sh)

Tests use only the project's own test programs and the free homebrew in `saturn-homebrew` (e.g. Pong, Flicky's Flock, 480P Mode Demo). No commercial discs.

1. Record 300 frames headless: the movie has exactly 300 frames, the right length for NTSC and for PAL, and exactly as many sound samples as the `--wav` file of the same run.
2. A frame of the movie matches `--screenshot` of the same frame (close, since H.264 isn't exact): right colours, not red and blue swapped.
3. A run that changes resolution mid-way (one of our own test programs, plus 480P Mode Demo) still gives a 1280x960 movie with the picture in the right place.
4. Rewind, fast forward, pause menu and load state during a recording: frame counts and sound counts come out as described above, and no menu or REC dot appears in the movie.
5. P from the pause menu saves the game's picture, not the menu.
6. Two pictures in the same second get " 2" instead of overwriting.
7. Quit while recording (and kill the app hard) still leaves a movie that opens.
8. Save states from step 15 still load (the recording adds nothing to them).

**Deliberate breaks** (in scratch copies, as before; each must be caught by a real FAIL line): drop one frame; stamp frames on the Mac's clock; drop one block of sound; swap red and blue; draw the REC dot into the movie; take the picture after the menu is drawn; overwrite a file of the same name; don't finish the movie on quit; record nothing during fast forward; reset the movie on load state.

## Not in this step

- Windows (.mp4): not needed, the project targets macOS.
- Choosing the movie size or a compressed sound track in settings: can be added later if wanted.

## Notes from building it

- **Frame rate.** "Game time" is the machine's own clock: a frame lasts its
  lines times the cycles of a line, at the master clock the SCSP's sound
  runs on (`sound_master_hz`). That is 59.826 frames a second for NTSC and
  49.920 for PAL (the real Saturn's rates, not 59.94 / 50), and it keeps the
  picture and the sound exactly together: 300 frames of NTSC are 5.0145 s.
  A game that switches to 352 dots without telling the SMPC gets slightly
  longer frames, as its sound does.
- **Sizes.** A picture is placed in the shape the window shows it (640/704
  dots half as wide, 448+ lines half as tall), scaled to fit 1280x960 with
  sharp pixels: 320x224 becomes 1280x896 with bars 32 high, 352x240
  1280x873, 320x256 (PAL) 1200x960 with bars at the sides.
- **Capture menu** items have no key shown: V and P are handled by the
  front end itself (a menu key would also reach the window, twice).
- **Test-only options:** `--pal` (PAL timing, so the PAL movie can be
  checked) and `--record-time T` (a fixed time in the names, so the " 2"
  check does not depend on the clock).
- **New test program** `tests/frontend/recmodes.s` changes size twice
  (320x224, 352x240, 704x480); the 480P Mode Demo is also run through 12
  modes when `~/Desktop/CLAUDE/saturn-homebrew` is there.
- **tools/movcheck** reads a movie back with AVFoundation (size, frames,
  timing, sound, dots, a frame against a screenshot, the sound against a
  .wav).
- A step 15 save state of the demo disc is kept in
  `tests/app/ref/step15-demo.slot1.state` and loaded while recording.
