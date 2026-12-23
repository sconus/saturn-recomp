# Step 6: VDP2 (backgrounds and display), SDL window and pad input

Status: started 2026-12-03 (Serge said "Yes, do step 6"); done 2026-12-03, not yet committed.

## Goal

Put pictures on screen. VDP2 is the chip that turns VRAM, colour RAM and
its registers into the TV picture: the back screen, four normal scroll
screens (NBG0-NBG3), two rotation screens (RBG0/RBG1, part 2 of this
step), priority between them, colour calculation and windows. Its display
timing replaces the blanking stand-in of step 4 as the source of the
V-blank and H-blank interrupts. A small SDL3 front end opens a window,
shows the frames, and feeds the keyboard and game controllers into the
SMPC pad ports (promised in step 4).

The renderer is plain C with no SDL in it, so every picture can be
checked without a window. As in every step, each test program must give
exactly the same result interpreted and recompiled, and that now
includes the picture.

## Sources used

Sega's public VDP2 User's Manual (Rel. 2, read on infochunk.com) for the
registers, the data formats and the rules for scroll, priority, colour
calculation and windows. The line length and frame length (dots per line,
lines per frame) are not in that manual; we use the commonly published
values (NTSC: 263 lines; 427 dots per line in the 320/640 modes and 455
in the 352/704 modes, one dot every 4 CPU cycles) and list them under
"Simplifications". No code from emulators is used.

## What gets built

### Part 1 (6a): timing, registers, normal scroll screens, SDL

1. **Display timing** (`runtime/saturn/vdp2.[ch]`, driven by the machine
   in `saturn.c` like the SMPC):
   - Lines per frame 263 (NTSC; PAL 313 when the machine is set to PAL),
     cycles per line 1708 (HRESO 320/640) or 1820 (352/704), active lines
     224/240/256 from VRESO, active dots 320/352 (x2 in the hi-res modes).
   - Events: H-blank IN at the end of each line's active dots, V-blank IN
     on entering the first blank line, V-blank OUT on entering line 0.
     These raise the SCU sources the blanking stand-in raised.
   - TVSTAT (VBLANK, HBLANK, ODD = 1 when not interlaced, PAL), HCNT and
     VCNT latched when EXTEN is read (EXLTEN = 0), VRSIZE version 0.
     VBLANK reads 1 while DISP = 0, as the manual says.
   - The step 4 test option `blank=PERIOD,LINES,VBLANK_LINE` stays, as a
     test-only override of the timing (H-blank IN at the start of each
     line, as before), so the step 4 and 5 programs keep their results.
   - At V-blank IN the machine renders the finished frame into a
     framebuffer kept outside the compared state (it is derived from
     state) and bumps a frame counter that is in the compared state.
2. **Registers**: the 0x05F80000 window becomes a VDP2 device (16-bit
   rules unchanged): writes are stored, reads of TVSTAT/HCNT/VCNT give
   the live values, read-only bits read as the manual says.
3. **Renderer** (`runtime/saturn/vdp2_render.c`):
   `vdp2_render(const SaturnState *, Vdp2Frame *)` gives a width, height
   and 24-bit RGB pixels. Covered in part 1:
   - TVMD: DISP, BDCLMD (black or back screen border), VRESO 224/240/256,
     HRESO 320/352 and 640/704 (in the hi-res modes the picture is 640/704
     dots wide and each normal-screen dot is one hi-res dot; window
     coordinates are in hi-res dots there).
   - Back screen: one colour or one per line (BKTA).
   - NBG0-NBG3 in cell mode: 1x1 or 2x2 cell characters, 1-word and
     2-word pattern names (with the supplement bits of PNCN), flips,
     plane sizes 1x1/2x1/2x2, maps A-D with the map offset bits, 16 and
     256 colours for all four, 2048, 32768 (RGB555) and 16M (RGB888)
     colours on NBG0/NBG1 where allowed; per-character palette numbers.
   - NBG0/NBG1 in bitmap mode: 512x256, 512x512, 1024x256, 1024x512, all
     colour counts, bitmap palette number (BMPNA).
   - Colour RAM modes 0 (RGB555, 1024 colours), 1 (RGB555, 2048) and 2
     (RGB888, 1024), colour RAM address offsets (CRAOFA).
   - Transparency (code 0, TPON to show it), BGON enables.
   - Scroll: NBG0/NBG1 with 11.8 fixed point, NBG2/NBG3 integer.
     Reduction (ZMCTL, coordinate increments 1 to 1/4) on NBG0/NBG1.
   - Line scroll (horizontal, vertical, increment, every 1/2/4/8 lines)
     and vertical cell scroll for NBG0/NBG1 (SCRCTL, LSTA, VCSTA).
   - Mosaic (MZCTL) on NBG0-NBG3.
   - Priority numbers (PRINA/PRINB) 0-7, 0 = not shown; equal numbers
     ordered NBG0 over NBG1 over NBG2 over NBG3 as in the manual.
   - Colour calculation (CCCTL, CCRNA/B, CCRLB): ratio mode (top layer
     against the one below it, 31 steps) and add mode, per-layer enables,
     colour calculation for the back screen as the bottom layer.
   - Colour offset A/B (CLOFEN, CLOFSL, COAR..COBB), signed 9-bit.
   - Windows W0 and W1 (WPSX0..WPEY1) with line window tables (LWTA),
     inside/outside per layer, AND/OR logic (WCTLA/B), used to make a
     layer transparent, and the colour calculation window (WCTLD).
   - The sprite layer is an empty input until step 7 (VDP1).
4. **Reference pictures**: PNG files (written and read by our own small
   PNG code with the system zlib), so they open in Preview and on GitHub.
5. **Picture test harness** (the step 4 `tests/harness/saturntest.c`,
   which now understands `; VDP2` and `; PIXEL`): test programs
   `tests/vdp2/*.s` set up VRAM, colour RAM and registers and end; the
   harness runs each interpreted and recompiled at Q = 1, 16, 200 and
   checks, in this order:
   - the interpreted and recompiled machines are identical (step 4
     comparison) and so are their pictures;
   - `; PIXEL x,y=RRGGBB` lines: colours worked out by hand from the
     manual, written in the test before the reference existed. They are
     the independent check that the renderer reads the manual right;
   - the whole picture against `tests/vdp2/ref/NAME.png`, pixel for
     pixel. A failing test writes its picture and a difference picture
     to `build/` so a person can see what changed.
   `scripts/vdp2-ref.sh NAME` (the built test with `--write-ref`) makes a
   new reference; check.sh never does. Long test programs are generated
   by `tests/vdp2/gen/make.sh` from small Python scripts.
   Every new reference is looked at by eye before it is checked in.
   Some tests let a V-blank handler run for a few frames (scroll that
   moves, a frame counter) and check the picture after the last one.
6. **Tests**:
   - `tests/harness/vdp2_unit.c`: timing (cycles per line and frame for
     each mode, event order, TVSTAT/HCNT/VCNT at chosen times, VBLANK
     while DISP = 0), colour RAM modes, colour maths (ratio, add,
     offset, saturation), window edges, pattern name decoding.
   - `tests/vdp2/*.s` picture programs, about one per feature above:
     back screen (single and per line), cell modes at each colour count,
     2x2 characters and flips, plane and map layout with scrolling across
     plane edges, 2-word names, bitmaps, CRAM modes, transparency,
     priorities, colour calculation (ratio and add), colour offset,
     windows (rectangles, line windows, AND/OR, outside), line scroll,
     vertical cell scroll, reduction, mosaic, 352-wide and 240-line
     screens, and a V-blank handler moving a layer.
   - The step 4 `scu_blank.s` program also runs once with the real
     timing (no `blank=` option) and counts V-blanks and H-blanks.
7. **SDL3 front end** (`runtime/frontend/`):
   - `satview DISC`: boots a disc through the HLE BIOS (interpreter;
     a recompiled program links its own code in), opens a window that
     shows each frame scaled up (aspect kept, integer scale by default),
     paces itself to the Saturn's frame rate, and quits on Escape or
     closing the window.
   - Pads: keyboard on port 1 (arrows; Z X C = A B C; A S D = X Y Z;
     Q W = L R; Return = Start), and SDL game controllers on ports 1-2
     (south A, east B, right shoulder C, west X, north Y, left shoulder
     Z, triggers L/R, d-pad and left stick, Start), plugged in or out
     while running. The mapping is a plain function with its own unit
     test.
   - A headless mode for checks: `satview --frames N --screenshot F.png
     --keys FRAME:KEYS,...` runs with SDL's offscreen video driver, feeds
     scripted key presses through SDL's own event queue, and saves the
     last frame. check.sh boots a test disc that paints the screen from
     the pad bits it reads with INTBACK, presses keys, and compares the
     screenshot with a reference. That proves window path, frame pacing
     code and pad path end to end without a person.
8. **Build**: SDL3 3.4.20 is already installed by Homebrew
   (`/opt/homebrew`), so nothing new has to be installed. check.sh keeps
   building with `cc` directly (`-I/opt/homebrew/include -lSDL3`, with
   an rpath) and prints a clear FAIL if SDL3 cannot be found. CMake is
   not needed for this step; it moves to step 11 with the app bundle.

### Part 2 (6b): rotation screens

Done after part 1 passed, in the same step: RBG0/RBG1 with rotation
parameter tables A/B (RPTA), the coordinate formulas of the manual's
section 6.1, coefficient tables (KTCTL/KTAOF, scale and line colour
modes), parameter A/B switching by window or coefficient, screen-over
modes (OVPNR), 16-plane maps (MPABRA..MPOPRB), RAMCTL rules for where
coefficient tables may live, RBG0 bitmaps. Tests the same way: hand
PIXEL lines plus references (a plain rotation, a zoom, a per-line
coefficient table, screen-over each mode).

## Result (2026-12-03)

Done, not yet committed. `scripts/check.sh`: 404 PASS, 0 FAIL, no
warnings (step 5 ended at 308).
`scripts/breaks.sh`: all 192 breaks caught (133 from steps 1-5, 59 new).
The first run of the new breaks missed 6, which led to the map offset,
1024-wide bitmap and display-off tests, exact-half stick checks, and two
sharper breaks (Mx sign, RBG0 priority register).

- Timing and registers: `runtime/saturn/vdp2.[ch]`; the machine renders
  each frame at V-blank IN. `tests/harness/vdp2_unit.c` checks timing,
  TVSTAT/HCNT/VCNT, colour RAM rules and the colour maths.
- Renderer: `runtime/saturn/vdp2_render.c`, NBG0-3, RBG0/RBG1 and the
  back screen with everything listed in parts 1 and 2.
- 31 picture tests in `tests/vdp2/` (each with hand-worked PIXEL lines
  and a reference picture that was looked at): back screen (one colour,
  per line), 16/256-colour cells, 2x2 characters, 16M-colour cells,
  bitmaps (512 and 1024 wide), planes and scroll, the map offset
  register, display off with and without the back screen border, priority, colour calculation (ratio, add,
  second-screen ratio), windows (rectangle, outside, line window, AND,
  lines past the end), line scroll on a bitmap (the manual's chapter 15
  example) and on cells, vertical cell scroll, reduction and mosaic,
  colour RAM modes 1 and 2, 352x240 and 640x224 screens, a V-blank
  handler moving a layer with the real timing; rotation: a quarter turn,
  a per-line coefficient table with transparent lines, parameter
  switching by window with screen-over modes 1 and 2, switching by
  coefficient data, RBG1 next to RBG0, and a 512x512 RBG0 bitmap with
  screen-over modes 0 and 3.
- Front end: `runtime/frontend/satview.c` and `padmap.[ch]`;
  `tests/harness/padmap_unit.c`; the headless check boots
  `tests/frontend/padpaint.s` from a disc, presses keys and a virtual
  controller's buttons, and compares the screenshot at frame 21 (the
  first frame that shows the last key let go) with
  `tests/frontend/ref/padpaint.png` and 15 hand-worked dots.
- `satview` opens a real window on the Mac (checked by running it for
  90 frames); Serge still has to look at it once.

## Test program format additions

```
; VDP2    [frames=N] [blank=...]    picture test (assembled at .base 0x06004000)
; PIXEL   x,y=RRGGBB ...            expected colours, worked out by hand
```

## Simplifications (each noted so later steps can revisit)

- The whole frame is drawn at V-blank IN from the registers and memory
  as they are then. Register changes in the middle of a frame (raster
  effects done by H-blank handlers) are not shown line by line yet; line
  scroll, line windows and per-line back screens, which use tables in
  VRAM, are.
- VRAM access cycle patterns (CYCA0..CYCB1) and bank splits are not
  checked: a program whose patterns would make the real chip show
  garbage still gets a correct picture. (Since step 20 a switch,
  `--vram-timing`, checks them; off by default.)
- Not in this step: interlace (single and double density), the
  31 kHz/HDTV monitor modes, special priority, special colour
  calculation, extended colour calculation, gradation, shadow (needs
  sprites), the line colour screen, external signals and HV latch by
  light gun, sprite window. Each is listed again in the result section.
- Rotation screens: the rotation parameter tables and coefficient
  tables are read once a frame (RPRCTL's per-line reread bits are not
  looked at; the result is the same unless a program changes a table
  in the middle of a frame). The line colour screen and coefficient
  mode 3's line colour data are not drawn. Mosaic is not applied to
  rotation screens. Coefficient tables in colour RAM (CRKTE) are read
  from the second half of colour RAM without checking the colour RAM
  mode rules.
- Screen-over mode 1 on a bitmap behaves like mode 0 (repeat).
- Timing numbers (263/313 lines, 427/455 dots, 4 cycles a dot) are the
  commonly published ones, not from the manual; the slave CPU gets no
  blanking signals of its own.

## How the checks are proven

New entries in `scripts/breaks.sh` (59 of them), each in a scratch
copy: cycles per line off by one, H-blank IN one dot late, PAL line count
ignored, HCNT latched although EXLTEN is set, status registers writable,
DISP = 0 showing the back screen, V-blank IN raised one line late, VBLANK flag not forced
by DISP = 0, HCNT not latched, palette index without the palette number,
16-colour nibbles swapped, 2x2 character cell order wrong, horizontal
flip ignored, plane size ignored, map offset bits dropped, NBG2 scroll
ignored, bitmap width wrong, CRAM mode 1 read as mode 0, RGB555 channels
swapped, transparency always on, priority ties broken the wrong way,
colour ratio inverted, add mode not saturating, colour offset unsigned,
window end point exclusive instead of inclusive, window logic AND/OR
swapped, line scroll table stride wrong, vertical cell scroll ignored,
reduction ignored, mosaic ignored, a reference picture changed by one
pixel (a small `scripts/png-poke.py` changes one dot), a PIXEL line
changed, the key map sending Z as B, the stick threshold off by one, the
front end dropping controller events, the screenshot taken one frame
early. Rotation: parameter table B at the wrong offset, matrix element B
dropped, Mx ignored or read without its sign, kx ignored, the
coefficient line step ignored, the coefficient table offset ignored, the
coefficient top bit ignored, the 1-word coefficient fraction wrong, RPMD
window and coefficient switching ignored, each screen-over mode ignored,
parameter B reading parameter A's maps, the rotation bitmap address
wrong, RBG0's priority register misread, RBG1 using parameter A, and NBG
screens left on with RBG1.

Dropped from the first list: "the harness not comparing pictures between
the interpreted and recompiled runs". The two runs give identical
pictures, so turning that comparison off makes nothing fail; the
machine state comparison of step 4, which covers VRAM, colour RAM and
the registers the picture is made from, already has its own break.

## Exit criteria

- All step 1-5 checks still pass.
- Every picture test matches its hand-worked PIXEL lines and its
  reference picture, identically interpreted and recompiled at every Q.
- The front end boots a test disc headless and its screenshot and pad
  test pass; `satview` opens a window on the Mac and shows a test disc
  (checked once by Serge).
- Every deliberate break is caught; the real tree passes; no warnings.
- Nothing committed until Serge says "Commit step 6".
