#!/usr/bin/env bash
# Speed of recompiled apps (plans/14-speed-black-screens.md): builds an app
# per disc with mkapp.sh and times 1200 frames headless with no frame
# pacing, so the FPS shown is how fast it can go, not the Saturn's 60.
#
#   scripts/bench.sh OUTDIR [--build] NAME=DISC...
#
# With no NAME=DISC the free homebrew of step 12 in
# ~/Desktop/CLAUDE/saturn-homebrew is used (plans/12-homebrew.md). Apps
# already in OUTDIR are reused unless --build is given. No discs are in
# the repository.
set -u
cd "$(dirname "$0")/.."
OUT=${1:?usage: scripts/bench.sh OUTDIR [--build] NAME=DISC...}; shift
BUILD=0
[ "${1:-}" = --build ] && { BUILD=1; shift; }
mkdir -p "$OUT"
H=~/Desktop/CLAUDE/saturn-homebrew
discs=("$@")
[ ${#discs[@]} = 0 ] && discs=( "Sweeper=$H/sweeper-squad/data.cue" "Disasteroids=$H/disasteroids/data.cue"
    "SaveCopier=$H/save-game-copier/game.cue" "Pong=$H/Pong/pong.iso" "Snakes=$H/Twelve-Snakes/game.cue"
    "Flicky=$H/Flickys-Flock/game.cue" "P480=$H/480P-Mode-Demo/game.cue" )
for d in "${discs[@]}"; do
    n=${d%%=*}; f=${d#*=}
    if [ $BUILD = 1 ] || [ ! -d "$OUT/$n.app" ]; then
        scripts/mkapp.sh --out "$OUT" "$f" "$n" > "$OUT/$n.build.log" 2>&1 || { echo "$n BUILD-FAIL (see $OUT/$n.build.log)"; continue; }
    fi
    s=$(python3 -c 'import time;print(time.time())')
    "$OUT/$n.app/Contents/MacOS/$n" --headless --mute --frames 1200 --stats "$f" > "$OUT/$n.run.log" 2>&1
    e=$(python3 -c 'import time;print(time.time())')
    python3 -c "print('%-13s %6.2f s  %6.1f fps' % ('$n', $e-$s, 1200/($e-$s)))"
done
