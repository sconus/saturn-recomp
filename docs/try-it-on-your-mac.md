# Try Saturn Recomp on your Mac

<img src="../tools/art/source/logo.jpg" width="320" alt="Saturn Recomp">

A test version. It turns a Sega Saturn game disc image into a Mac app.
It comes with no games: you need disc images of games you own.

## What you need

- A Mac with an Apple chip (M1 or newer). Intel Macs do not work.
- macOS 15 (Sequoia) or newer.

## Set it up (once)

1. Download `Saturn-Recomp-mac.zip` from the
   [release page](https://github.com/sconus/saturn-recomp/releases) and double-click
   it. Move **Saturn Recomp** to your Applications folder.
2. Open it. macOS says it cannot check the app, because it is not signed
   with a paid Apple developer account. Click **Done**.
3. Open **System Settings > Privacy & Security**, scroll down, and click
   **Open Anyway** next to Saturn Recomp. Confirm with your password or
   Touch ID. You do this once per version.
4. If the TV says **NEEDS APPLE'S C COMPILER**, click it and install
   Apple's free tools. When that is done, quit Saturn Recomp and open it
   again.

## Play a game

1. Drag the game's `.cue` file onto the TV. Keep its `.bin` files in the
   same folder. (`.iso` works too; `.chd` does not.)
2. Wait until it is built. The game then stands on the shelf; click it to
   play.

| Saturn | Keyboard |
|---|---|
| Directions | arrow keys |
| A, B, C | Z, X, C |
| X, Y, Z | A, S, D |
| L, R | Q, W |
| Start | Return |

Game controllers work too. **Esc** opens the menu (save, load, buttons,
video), **P** saves a picture and **V** starts and stops a movie. Both go
to `Movies/SATURN RECOMP`.

## Good to know

- Some games run slower than full speed in busy scenes. If one does, set
  VIDEO > POLYGONS to ORIGINAL and FILTER to OFF.
- After a new version, drop your discs on the TV again: each game keeps
  the version it was built with. Your saves stay.
- Do not pass on the game apps it builds: each one has the game's disc
  inside it.

## Tell us what you find

Open an [issue](https://github.com/sconus/saturn-recomp/issues), or send
the game's name, what you did, what went wrong, and a picture (P) or
a movie (V). Say which Mac you have (Apple menu > About This Mac). If the game
showed NO PICTURE, send its `report.txt` too: in Finder choose Go > Go to
Folder, type `~/Library/Application Support/SaturnRecomp` and open the
game's folder.
