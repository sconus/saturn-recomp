# Step 24: sharper polygons, up to 4K

Status: parts A and B built 2026-12-20, 2x to 4x. Part C decided: 9x does
not hold 60 FPS on the processor, so it needs the graphics chip and a plan
of its own. Serge tried it on 2026-12-20 and likes it. See "Results" at the end.

## Goal

An option that draws the VDP1's polygons at 2, 3, 4 ... 9 times the
Saturn's size, so their edges are sharp on a big screen. Off by default.

4K is 2160 rows. A 240-line picture fills that at exactly 9x; a 224-line
one is 2016 rows at 9x, and the window scaling does the rest.

What stays as it is: texture detail, 2D sprites, backgrounds, text and
movies. Polygons still wobble a little, because games give corners in
whole Saturn dots. No smoothing of textures in this step.

## Rules for this step

- **The machine never notices.** The normal framebuffer is still drawn,
  with the same dots and the same drawing time. The large picture is extra
  and nothing in the machine reads it. Every existing check must pass
  with the option on as well as off.
- The large buffers live outside `SaturnState`, so save states and rewind
  keep their format and size.
- No per-game settings or hacks. Where a mode is not supported, that
  picture falls back to the normal size.

## Part A: look before building

1. With the survey tool of step 23, count for each of the 28 discs: the
   VDP1 mode used in play (8 or 16 bits a dot, rotated framebuffer, double
   interlace), whether the CPU or DMA writes or reads the framebuffer, and
   how many dots a list draws.
2. This settles which modes part B must support. 16 bits a dot, not
   rotated, not interlaced is certain; the others by how many games use
   them. The table (names and numbers only) goes into this file.

### What the 28 discs use (3920 fields each, menus and play)

| Disc | Lists | Dots | Distorted sprites | Polygons, lines | Screen widths seen |
|---|---|---|---|---|---|
| Albert Odyssey | 3486 | 16-bit | 7836191 | 4246 | 320 |
| Burning Rangers | 908 | 16-bit | 130245 | 37482 | 320 + 640 interlaced |
| Crimewave | 2754 | 16-bit | 0 | 0 | 320 |
| Die Hard Arcade | 1672 | 8-bit | 447931 | 1483 | 640 |
| Gale Racer | 1279 | 16-bit | 103204 | 2601 | 320 |
| Magic Knight Rayearth | 1772 | 16-bit | 10035 | 1284 | 320 |
| Mega Man 8 | 2402 | 16-bit | 0 | 2969 | 320 |
| Nights Into Dreams | 2047 | 16-bit | 147748 | 79143 | 320 + 640 |
| Off World Interceptor Extreme | 2375 | 16-bit | 0 | 30852 | 320 |
| Radiant Silvergun | 3408 | 16-bit | 126962 | 3293 | 320 + 640 interlaced |
| Real Bout Garou Densetsu | 2463 | 16-bit | 0 | 2446 | 320 |
| Real Bout Garou Densetsu Special | 1871 | 16-bit | 0 | 5542 | 320 |
| Samurai Spirits Amakusa Kourin | 2019 | 16-bit | 0 | 2004 | 320 |
| Samurai Spirits Zankurou Musouken | 2402 | 16-bit | 0 | 2400 | 320 |
| Sega Ages Out Run | 2504 | 16-bit | 0 | 0 | 320 |
| Sega Rally Championship | 1337 | 16-bit | 513172 | 48482 | 320 |
| Sega Screams Volume 1 | 2564 | 16-bit | 34986 | 448 | 320 + 640 interlaced |
| Shinobi Legions | 3115 | 16-bit | 31077 | 3108 | 320 |
| Sonic Xtreme | 3667 | 16-bit | 1097377 | 98752 | 320 |
| Taito Chase HQ SCI | 2534 | 16-bit | 0 | 2502 | 320 |
| Victory Goal Worldwide Edition | 3294 | 16-bit | 9331 | 5490 | 320 |
| Virtua Cop | 1358 | 16-bit | 342223 | 65510 | 320 |
| Virtua Fighter | 1265 | 8-bit | 57818 | 405795 | 640 |
| Virtua Fighter 2 | 3674 | 8 and 16-bit, interlaced | 933955 | 44711 | 320 + 640 interlaced |
| Virtua Racing | 2055 | 16-bit | 120 | 320614 | 320 |
| Virtual On Cyber Troopers | 2005 | 16-bit | 153008 | 1841 | 320 + 640 interlaced |
| Wipeout | 2303 | 16-bit | 23845 | 30518 | 320 |
| World Heroes Perfect | 3909 | 16-bit | 38110 | 0 | 320 |

No disc writes the framebuffer itself, and none rotates it, in these runs.
Part B supports 16-bit and 8-bit dots, double interlace, every screen size
and the two rotation framebuffers (our own test only, as no disc uses them).

## Part B: the large drawing (2x to 4x, on the processor)

1. **Large framebuffers.** Two, as on the chip, each N x N times the size.
   They swap and are erased together with the normal ones (`vdp1.c`),
   including an erase that runs out of time.
2. **Drawing** (`vdp1_draw.c`). Each command is drawn at the normal size
   as now, then again at the large size, with the same clipping, colours,
   end codes, shadow, half-transparency and gouraud.
   - Normal and scaled sprites: every Saturn dot becomes an N x N block,
     so 2D looks exactly as before.
   - Distorted sprites and polygons: filled as a true shape, not as a row
     of lines, so there are no gaps. A Saturn shape includes its edge
     dots, so it is grown by half a dot; neighbours must still meet.
   - Lines: N dots thick.
   - Mesh: the checkerboard keeps its Saturn-size squares.
   *As built:* shapes are drawn the chip's way after all, as rows of lines,
   only finer, with the corners moved out by half a Saturn dot. That keeps
   crossed and folded shapes right, and at 1x gives the chip's own dots.
3. **Framebuffer changed by the program.** We keep a copy of the normal
   picture as the drawing left it. Where a dot no longer matches, the
   program has written it, and the normal dot is shown as a block. This
   also covers the first picture after loading a state.
4. **Putting the layers together** (`vdp2_render.c`). Backgrounds are
   worked out once per Saturn dot, as now. Only priority, colour
   calculation, shadow and the sprite window are repeated per large dot,
   and only in blocks whose large dots differ. Most of the picture then
   costs about what it does today.
5. **Front end.** A POLYGONS row in the VIDEO menu: ORIGINAL, 2X, 3X, 4X,
   remembered like the other settings, and a `--polygons N` option.
   Scanline and CRT filters keep the Saturn's line count.
   Pictures (P) save what is shown; movies (V) stay at the normal size
   (changed 2026-12-23: see "Movies" at the end).

**Serge's look:** he tries his own games at 2x to 4x. Part C starts only
if he likes the result.

## Part C: on to 9x (4K)

Measure first, then choose:

1. **Processor, several threads.** The large picture is cut into bands,
   each drawn by its own thread. If 9x holds 60 FPS this way, we stop
   here: the least new code and the same result everywhere.
2. **Graphics chip.** If not, the large drawing moves to the GPU. This is
   the big job: the Saturn's transparency and shadow depend on drawing
   order and on reading back the dot below, and the layering of B4 has to
   move too. It would get its own plan before any code.

## Possible later, not in this step

Sharper VDP2 rotation floors (the flat 3D ground in many games), and
corrected corner wobble or smoothed textures.

## Checks

| Check | Proves |
|-------|--------|
| All existing checks with the option on | machine, timing and states unchanged |
| 1x through the new path = today's picture, dot for dot | the layering is the same |
| Sprite-only scene at 3x = normal picture with every dot made 3 x 3 | 2D is untouched |
| Two polygons sharing an edge at 2x, 3x, 4x | no gap between them |
| Slanted polygon against a reference worked out by hand | the edge is really sharper |
| Clipping, mesh, shadow, half-transparency, gouraud at 3x | each effect kept |
| CPU and DMA writes over a drawn picture; state loaded mid-game | no stale dots |
| Erase cut short by time; manual framebuffer change | buffers stay in step |
| Same picture with 1 and with several threads | no thread faults |

Each gets a deliberate break in `scripts/breaks.sh`. Then the 28 discs and
the homebrew are run at 1x (must be identical to before) and at 3x (looked
at for gaps, missing pieces and wrong layering).

Speed: `scripts/bench.sh` and `scripts/stress.sh` at each size, table in
this file. Target: at least 60 FPS unpaced at 4x on the Mac Studio in
every game that holds it today. ORIGINAL must not get slower.

## Risks

- **Seams and overlaps.** Growing shapes by half a dot can cover a
  neighbour's edge or show twice in half-transparent shapes. Most of the
  work in part B is expected here.
- **Faked 3D.** Some games draw scenery from many thin sprites or lines;
  sharp polygons beside blocky strips may look uneven.
- **Unusual shapes.** Crossed or folded quadrangles look the way they do
  because the chip draws lines. These may need to keep that method.
- **Speed at 9x.** 81 times the dots; part C exists because we don't know
  yet.

## Done when

- The VIDEO menu offers ORIGINAL to 4X, all checks and breaks pass, and
  the 28 discs show no new faults at ORIGINAL.
- Faults left at larger sizes are listed here by kind.
- Part C is decided with measured numbers: built, or planned separately.

## Results (2026-12-20)

**How it works.** `vdp1_hi.c` replays each finished list at the large size
on several threads, from copies, while the machine runs on. Each Saturn dot
has a block of finer dots and a flag saying whether it has detail; a dot
without detail is shown as the normal picture has it. So 2D, text and
backgrounds cannot change.

**Proof.** The machine's state and the normal picture are the same with the
option off and on as before this step: 28 discs (448 sums each way, at
ORIGINAL and 4x) and the 7 homebrew discs (ORIGINAL and 3x). Ten groups of
tests in `tests/harness/vdp1_hi_unit.c`, two front end checks, and their
breaks in `scripts/breaks.sh`.

**Speed** on the Mac Studio, unpaced, 3900 fields of menus and play:
average FPS and, in brackets, the slowest second.

| Game | 1x | 2x | 3x | 4x | 6x | 9x |
|---|---|---|---|---|---|---|
| Albert Odyssey | 128 (74) | 133 (67) | 137 (66) | 129 (61) | 115 (52) | 92 (37) |
| Burning Rangers | 134 (123) | 142 (114) | 135 (103) | 134 (101) | 125 (88) | 106 (66) |
| Die Hard | 169 (134) | 170 (128) | 159 (118) | 155 (113) | 138 (99) | 116 (81) |
| Nights | 111 (91) | 120 (91) | 116 (91) | 113 (90) | 106 (88) | 92 (69) |
| Radiant Silvergun | 133 (123) | 138 (121) | 133 (116) | 131 (113) | 124 (103) | 111 (85) |
| Sega Rally | 160 (128) | 156 (121) | 147 (111) | 139 (106) | 120 (85) | 90 (59) |
| Sonic Xtreme | 135 (123) | 124 (111) | 113 (101) | 105 (93) | 90 (79) | 66 (56) |
| Virtua Cop | 172 (129) | 169 (125) | 158 (115) | 151 (108) | 134 (92) | 113 (70) |
| Virtua Fighter | 143 (98) | 144 (73) | 139 (69) | 136 (69) | 128 (64) | 116 (57) |
| Virtua Fighter 2 | 147 (113) | 149 (108) | 143 (99) | 142 (98) | 136 (88) | 123 (74) |
| Virtua Racing | 146 (109) | 145 (100) | 152 (108) | 144 (101) | 136 (92) | 122 (79) |
| Virtual On | 79 (59) | 80 (58) | 79 (56) | 78 (56) | 75 (53) | 71 (45) |
| Wipeout | 172 (157) | 161 (138) | 175 (153) | 163 (140) | 151 (124) | 133 (106) |

1x here is ORIGINAL. Every game that holds 60 at ORIGINAL holds it at 4x;
Virtual On dips to 59 without the option already. ORIGINAL takes the same
time as before this step, within 1% (three games timed).

Two things made 4x fast enough in Albert Odyssey, the heaviest: showing one
buffer no longer waits for the drawing into the other, and level lines that
only replace dots have a short way of their own (`level()`).

**Part C.** Not built. At 9x Albert Odyssey (37), Sonic X-treme, Virtua Fighter and Sega Rally
fall below 60 on the processor.
The menu stops at 4X; `--polygons N` takes up to 9 for trying it out.

**Left as it is**
- Polygons still wobble and textures stay blocky, as planned.
- Distorted sprites show finer texture steps; scenery made of many small
  sprites stays in Saturn dots beside it.
- Pictures were looked at by eye in samples from 19 of the 28 discs, not whole games.
- Albert Odyssey shows a patch of noise at the bottom of one picture, at
  ORIGINAL too: not from this step, not looked into.
- `mkapp.sh` cannot pack a disc whose cue names a Windows path (Albert
  Odyssey's); the player itself opens it.

## Movies (2026-12-23, asked for by Serge)

A movie now shows the polygons as the window does, and follows a switch
while it records. The movie stays 1280x960: a 320-dot picture at 4x fits it
dot for dot. Where the dots do not fit a whole number of times (3x, 352-dot
games, more than 4x) each new dot is the average of what it covers
(`record_frame_large`, `record_mac.m`). At ORIGINAL nothing changes. While
rewinding the movie shows normal polygons, as the window does.

H.264 keeps brightness at full size but colour at half, so at 4x a one-dot
colour edge is a little softer in a movie than in a picture (P).

Checks: `record/polygons`, `record/polygons-dots`, more in
`frontend/polygons`; breaks `hi-movie-*`.
