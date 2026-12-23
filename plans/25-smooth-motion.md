# Step 25: smooth motion

Status: dropped by Serge 2026-12-20, nothing built. Kept for its measurements.

## Goal

Many Saturn games show 30 or 20 new pictures a second on a 60 Hz screen,
each one two or three times. An option, SMOOTH MOTION, off by default,
shows made-up in-between pictures instead of the repeats, so movement runs
at 60. Later, 120 on screens that can show it.

The games themselves do not run faster. They move things by a fixed amount
per picture, so running the machine at 120 would double the game's speed.

## Rules for this step

- **The machine never notices.** As in step 24: the in-between pictures are
  extra, live outside `SaturnState`, and nothing in the machine reads them.
  State, timing, sound and save states are the same with it on or off.
- No per-game settings or hacks. One set of rules for matching, chosen by
  measuring many games, not tuned to the two in the trial.
- When in doubt, do not guess: a shape that cannot be matched is not moved,
  and a picture with too many of them is shown as the Saturn made it.

## What the two games do (measured 2026-12-20)

With `saturn-tools/motion.c` (outside the repo), which reads every VDP1
list and looks for each shape in the list of the picture before: same kind,
texture, colour and mode, the nearest one whose corners all moved at most
48 or 120 dots. "Area" counts big shapes for more. "Other look" needs only
the same kind and texture size.

| Scene | New pictures a second | Shapes found | Area, 48 dots | Area, 120 dots | 120, other look |
|---|---|---|---|---|---|
| Sega Rally, standing at the start | 30 | 100% | 96% | 99% | 0% |
| Sega Rally, driving (10 stretches) | 30 | 91-97% | 28-71% | 48-86% | 1-13% |
| NiGHTS, walking in the first level (8 stretches) | 30 | 94-98% | 33-94% | 46-96% | 1-36% |

- Both games show every play picture for exactly two fields, so one
  in-between picture each brings them to 60.
- Small and distant shapes are easy. The hard part is the large shapes near
  the camera: Rally's road at speed. They move the furthest and many share
  one texture, so the nearest one with the same look may be the wrong one.
  **"Found" is not the same as "right"**; this tool cannot tell.
- NiGHTS changes the VDP2 registers about once per new picture, so its
  background moves at 30 too and must be smoothed with the shapes, or the
  two will pull apart. Rally hardly changed them while driving; how
  its sky is moved (tables in VRAM, probably) is the first thing to look at.

NiGHTS was only measured on foot. Flying, the main part of the game, is
still to be measured.

## How it works

1. A new picture B is ready. The one before it, A, is on the screen.
2. Match the shapes of list B with those of list A.
3. Draw list B into a buffer of our own with every matched corner halfway
   between its place in A and in B (a third and two thirds at 20 a second).
4. Show that picture first, then B itself.

**Delay.** B comes later than on the Saturn: by one field (1/60 second) in a
30-a-second game, two (1/30) in a 20-a-second one. This is the price of
in-between pictures; guessing ahead instead would have no delay but would
overshoot at every turn.

**Already there from step 24:** copies of a list and its framebuffer, drawing
on other threads, and drawing at 2x to 4x. Corners at 4x can also move in
quarter dots, so smooth motion should look best together with POLYGONS.

## Part A: the trial (Sega Rally and NiGHTS)

Nothing in the menu or the launcher yet. A tool outside the repo plays the
two games with scripted buttons and writes movies at 60 a second.

1. **Better matching.** Use more than the nearest shape:
   - the order of the lists: a game mostly draws its shapes in the same
     order each time;
   - shared corners: neighbours in a road or a hill move together, so one
     sure match helps the next, and corners that met still meet (no gaps);
   - a shape no one can match takes its neighbours' movement if it shares
     corners with them, otherwise it stays where B has it.
2. **A test that knows the truth.** Our own test program draws a moving
   road and a turning object at 60 and at 30. The in-between pictures made
   from the 30 version are compared with the real ones from the 60 version.
   This gives a score, which the commercial games cannot.
3. **Backgrounds.** Scroll values and rotation tables halfway too, for the
   pictures in between. First only what the two games use.
4. **Scene cuts.** Too little of the area matched: show the repeat as today.
5. **The movies.** For each game, the same stretch three ways: as today,
   smooth, and both side by side. Rally: a straight, a corner, a crash.
   NiGHTS: on foot and flying. They stay outside the repo.

**Serge's look:** he watches the movies and says yes or no. The movies
cannot show the delay, only the look; the delay is judged in part B.

**Stop here if** the road in Rally tears or swims at speed and steps 1 to 3
cannot cure it. A smooth picture with visible faults is worse than 30.

## Part B: the option (to 60)

1. The trial's code goes into the runtime, beside `vdp1_hi.c`, with the
   in-between picture made by the same layering code as the normal one.
2. How long to wait: the program watches how many fields each picture is
   shown and needs no setting. A game that changes pace (30 to 20 in a busy
   scene) must not judder at the change. Games already at 60 are left alone
   and get no delay.
3. Picture by picture, anything unsupported (a program drawing into the
   framebuffer itself, interlaced modes, movies) falls back to the repeat.
4. Front end: SMOOTH MOTION in the VIDEO menu (OFF, ON), the View menu and
   `--smooth`. Off by default, remembered. The FPS box keeps counting the
   machine's frames.
5. Rewind, loading a state and the pause menu forget the old picture first.

**Serge's look:** he plays Rally and NiGHTS with it, and judges the delay.

## Part C: 120, for screens that have it

The Studio Display shows 60 a second, so this cannot be judged on it. It
needs the frame loop to show two pictures for each Saturn field, where today
it shows one, and three in-between pictures at 30 a second instead of one.
Games already at 60 would then gain too, with a delay of half a field.
Built only when there is a 120 Hz screen to try it on.

## Checks

| Check | Proves |
|-------|--------|
| All existing checks with the option on | machine, timing, sound and states unchanged |
| Nothing moves: the in-between picture = B, dot for dot | no harm to still scenes |
| One shape moved by 10 dots is drawn moved by 5 | the basic sum |
| The 60 against 30 test program scores above a set mark | the matching is right, not just busy |
| Two shapes sharing an edge, both moving | no gap between them |
| Many shapes with one texture, sliding past | the right neighbour is picked |
| A shape appears, one disappears, a scene cut | nothing flies across the screen |
| Background and shapes moving together | they stay together |
| 60, 30 and 20 a second, and changes between them | right order, no judder |
| State loaded, rewind, menu opened in the middle | no old picture is used |

Each gets a deliberate break in `scripts/breaks.sh`. Then the 28 discs and
the homebrew: the same state sums with it off and on, and pictures looked at.

Speed: each in-between picture is one more list and one more layering. Table
in this file at ORIGINAL and 4X. Target: every game that holds 60 today holds
it with SMOOTH MOTION at ORIGINAL; where 4X and smooth together are too much
(Virtual On is at its limit already), it is listed here.

## Risks

- **Wrong matches** on repeated textures: shapes that jump or stretch. The
  biggest risk, and the reason for the trial.
- **Cut shapes.** Games cut large shapes at the edge of the view and swap
  far models for near ones; the shapes change number and form.
- **Animated textures** change the look every picture. These need the
  second rule (same kind and size, in order), which is easier to fool.
- **Half-smooth scenes.** 2D animation and effects drawn picture by picture
  stay at 30 beside smooth 3D, and may look odd.
- **Delay.** Small, but a racing game is where it is felt most.

## Done when

- Part A: the movies are made, the test program's score is in this file, and
  Serge has decided.
- Part B: the menu has SMOOTH MOTION, all checks and breaks pass, the 28
  discs show no new faults with it OFF, and the faults left with it ON are
  listed here by kind.
- Part C: built, or left for a 120 Hz screen.
