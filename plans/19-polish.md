# Step 19: polish: button remapping, a video menu and a CRT filter

Status: done 2026-12-18. Serge tried REMAP BUTTONS and the CRT look on 2026-12-20: good.

## 1. Remapping buttons, per game

- In the pause menu, **CONTROLLERS** gets a new **REMAP BUTTONS** screen.
  It lists the Saturn buttons (d-pad, A B C, X Y Z, L R, Start) for
  player 1 or 2, for the keyboard or for the pad. Pick a button, press
  the key or pad button you want; Esc cancels.
- If the new key is already used by another Saturn button, the two swap,
  so nothing is ever left with no key or with two buttons on one key.
  The app's own keys (Esc, Tab, Backspace, F, V, P, Cmd keys) can't be
  taken; the screen says so.
- **Per game**: saved in that game's settings file beside its save
  states. A **USE FOR ALL GAMES** row makes it the default for every game
  that has not got its own, and **RESET TO DEFAULT** goes back to today's
  layout.
- The ALL KEYS screen shows the layout in use, not the built-in one.
- Pad buttons are remembered by position (south, east, shoulder and so
  on), so one layout works for any pad.

## 2. Video menu (window size, full screen, scaling)

A new **VIDEO** row in the pause menu opens:

| Row | Choices |
|-----|---------|
| WINDOW SIZE | 1x to 6x (as Cmd+1-4 today, now up to 6x) |
| FULL SCREEN | ON / OFF (as Cmd+Return) |
| SCALING | **SHARP** (whole-pixel steps, black borders, as today), **FILL** (as large as the screen allows, still 4:3, smoothed only at pixel edges so it stays crisp), **STRETCH** (fill the whole screen) |
| SHAPE | **4:3** (as a TV showed it) or **SQUARE PIXELS** |
| FILTER | OFF / SCANLINES / CRT (part 3) |

Saved in the same settings file as today (global, not per game). The
Mac's View menu gets the same items. Hi-res and interlaced pictures
(704 wide, 480 lines) keep their right shape in every mode.

## 3. CRT-style filter

- **SCANLINES**: dark gaps between the lines, as on a TV.
- **CRT**: scanlines plus a fine red-green-blue mask, a slight glow, and
  a little extra brightness so the picture doesn't look dim.
- Made with SDL's own renderer (an overlay image blended over the
  picture), so it needs no special graphics code and works in a window
  and full screen. It adjusts to the window size and to 240 and 480-line
  modes.
- **Movies and pictures (V and P) stay clean**: the filter is only on the
  screen, never in the files. The pause menu and FPS box are drawn
  without it.
- Cost checked with the FPS box: the filter must not drop a game below
  60 FPS on the Mac Studio.

## Tests and breaks

- Remapping: unit checks for saving and loading per game and default,
  the swap rule, refused app keys, and a scripted run (`--keys`) that
  presses the new key and checks the game sees the button.
- Video: a check that SHARP draws exactly today's pixels, FILL and
  STRETCH have the right size and borders for each resolution, and
  settings survive a restart.
- Filter: OFF gives exactly today's picture; the filter never reaches a
  movie or picture; a screenshot of each mode for Serge to look at.
- Deliberate breaks, each caught by a real FAIL: save remap to the wrong
  game, allow two buttons on one key, let Esc be taken, stretch in
  SHARP mode, filter in a saved picture, lose the video setting on
  restart.

## What Serge does at the end

Rebuild his apps from the launcher, try remapping and the video menu,
and say whether the CRT look is right or needs to be stronger or softer.

## Not in this step

Shader-based filters (could be a later step), the analog 3D pad, the
light gun, turbo buttons.

## Result (2026-12-18)

Built as planned. `scripts/check.sh`: 861 PASS, 0 FAIL (830 before).
24 deliberate breaks, all caught, 0 missed, 0 stale: 21 new ones and 3 older
ones brought up to date (`saturn-breaks/breaks19-*.log`).

### Choices made while building

- **SHAPE starts on SQUARE PIXELS** and SCALING on SHARP, so the picture is
  the same as before until something is changed.
- **4:3 is a TV's whole 240 lines** (PAL 288). A 320x224 game looks the same
  in both shapes (its pixels are square on a TV too); a 352-wide one gets
  about 9% narrower.
- The **WINDOW** row stays in the pause menu beside the new VIDEO row, and
  now goes up to 6X before FULL.
- **Player 2 can use the keyboard**: no keys until some are picked. A key of
  player 1 cannot be taken when player 2 has none to swap for it.
- The left stick always does what the d-pad does. Menus always use the
  pad's and keyboard's built-in buttons, so they cannot be remapped away.
- **USE FOR ALL GAMES** is kept in `SaturnRecomp/buttons.txt`, beside every
  app's own folder. The video settings are in each app's `settings.txt`, as
  the window size and volume were: remembered per app, not shared.
- RESET TO DEFAULT is the built-in layout for this game, also when there is
  a layout for all games.

### Fixed on the way

Interlaced pictures (448-512 lines) were shown half as wide as they should
be; now 704x480 has the shape of 352x240, as in movies.

### Speed (Sweeper Squad, 1200 frames, unpaced)

| | step 18 | off | scanlines | CRT |
|--|--|--|--|--|
| 3x window | 136 | 138-140 | 138-139 | 134-138 |
| 6x window | 112 | 112 | - | 110-112 (one run 98) |
| 2560x1440, FILL | - | 112 | - | 111 |

In the 2560x1440 window some unpaced runs fell to about 60, with the
filter on and off alike (4 of 12 runs; likely the display's refresh, not
looked into). Paced, it holds 60 with the CRT filter. Full screen itself
was not measured.

### References changed, and why

`pause-menu`, `pause-pads`, `pause-keyboard` (new VIDEO and REMAP rows),
`all-keys-2` (Cmd+1-6), `menu.txt`, `settings.txt` (new items). The SHARP
references `window-320` and `window-352` come from the step 18 build.

### For checks

`--win-shot F` (the window as drawn), `--window WxH`, `--shared DIR`.
