# Step 22: sprites far outside the picture

Done 2026-12-19, from a report by Serge: in Gale Racer's race the
score display came and went, and huge blocks of scenery covered the road.
Nothing from the game is in the repository.

## What was wrong

1. **Corners cut to 11 bits.** We read corner positions as -1024..1023,
   the range the manual promises. The chip keeps 13 bits (-4096..4095;
   Mednafen, `vdp1_sprite.c`). Scenery beyond x = 1023 came back on the
   left and was stretched over the whole picture. Local coordinates and
   the dot counters do have 11 bits.
2. **Dots outside the picture cost full time.** With pre-clipping on the
   chip skips a line that lies wholly to one side of the clipping window,
   and draws a level line that starts outside it from its other end. In
   every case a line ends where it leaves the window (Mednafen,
   `VDP1_SetupDrawLine`, `VDP1_PBODY`). The window is the system clipping
   area, or the user area when drawing inside it.
3. **The list was cut at 1,000,000 cycles** (2.2 fields), our guard
   against endless lists. The score is drawn last, so it was lost. The
   guard is 4,000,000 now (9 fields).

In the race a list now takes 0.3 to 0.9 million cycles; the game allows
two fields, 0.9 million.

Tests: `vdp1-unit/clip-time`. Breaks: `v1-no-line-skip`,
`v1-no-line-cut`, `v1-no-backwards`, `v1-window-system-only`,
`v1-corners-11-bit`, `v1-short-list-limit`.
