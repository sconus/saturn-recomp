# Step 21: what the BIOS leaves behind, and when the sprite picture changes

Done 2026-12-19, from a report by Serge: Gale Racer showed "NO PICTURE,
DISPLAY OFF, CPU BUSY". Serge changed the testing rule that day:
his own commercial discs may be run and debugged (CLAUDE.md). Nothing
from the game is in the repository; each fault has a test of our own.

## What was wrong

1. **Interrupts at the start.** Our BIOS started the program with SR =
   0xF0 (every interrupt blocked), a guess from step 5. A program that
   never sets SR then waits for its first interrupt for ever. Now SR = 0,
   as in Yabause (`YabauseSpeedySetup`). Test `disc/boot_irq`.
2. **The VDP1 frame change came too early.** Step 18 moved it, with the
   V-blank OUT interrupt, to the start of the last line. The interrupt is
   right, but the change comes at that line's H-blank (Mednafen,
   `VDP1_SetHBVB`), so a handler that writes FBCR still gets its change in
   the same field. Ours missed it, and a V-blank IN handler that wrote
   FBCR again cancelled it: no sprites at all. Test `disc/fbchange`.
3. **The cache at the start.** Our BIOS left the master's cache off. The
   game never touches CCR, nor does the starter program on its disc, so
   its code ran uncached: four fields a picture instead of two, with the
   sprites erased half of the time (flicker). Now CCR = 1. This is
   concluded from the game, no document says it; with it the picture is
   there in all of 40 fields. An outside test agrees: YabauseUT's "DSP
   Timing", which wants one exact count and which step 20 left as
   unexplained, passes now (93 of 105; it never sets CCR either). The slave's cache is left as it was (off).
   Test `disc-unit/boot`.
4. **Stale BIOS variables.** Found by our own checks once the cache was
   on: our BIOS wrote the SCU mask (0x06000348) and its tables past the
   cache, so a program that had read them before kept the old value. They
   are written through the caller's cache now. Tests `disc/uint`,
   `disc/wait_bios`.

## Changed tests

- `disc/boot`: SR is 0. `disc/uint` blocks the interrupts itself now.
- `stress/everything`: new reference picture. The program starts sooner
  with the cache on, so its last picture is a step further; with the cache
  off it still gives the old one dot for dot.

Breaks: `boot-irqs-masked`, `boot-cache-off`, `vdp1-change-at-vbout`,
`bios-mask-stale`.
