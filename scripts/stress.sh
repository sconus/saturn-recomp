#!/usr/bin/env bash
# The speed table of the stress programs (plans/15-stress-tests.md).
#
#   scripts/stress.sh OUTDIR [NAME:LEVEL ...]
#
# Makes each program's disc, builds it as an app with mkapp.sh (two passes,
# as a game would be) and runs 1200 frames headless with no frame pacing.
# Prints one line a program: the unpaced FPS, the share of CPU cycles run
# interpreted, and the three biggest parts of --profile. Without NAME:LEVEL
# every program at levels 1 to 4. Needs build/sh2asm, sh2test, mkdisc and
# m68kasm (scripts/check.sh builds them). Long: run it detached.
set -u
cd "$(dirname "$0")/.."
OUT=${1:?usage: scripts/stress.sh OUTDIR [NAME:LEVEL ...]}; shift
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
for t in sh2asm sh2test mkdisc m68kasm; do
    [ -x "build/$t" ] || { echo "stress: build/$t is missing; run scripts/check.sh once" >&2; exit 1; }
done
list=("$@")
if [ ${#list[@]} = 0 ]; then
    for n in sprites polygons backgrounds twocpu interrupts latecode sound scu cdstream everything; do
        for l in 1 2 3 4; do list+=("$n:$l"); done
    done
fi
printf '%-13s %-5s %8s %5s  %s\n' program level fps int "biggest parts"
for item in "${list[@]}"; do
    n=${item%%:*}; l=${item#*:}; id=$n$l; d=$OUT/disc/$id
    mkdir -p "$d"
    if ! { python3 -I tests/stress/gen.py "$n" "$l" "$d/$id.s" &&
           build/sh2asm "$d/$id.s" -o "$d/prog.bin" &&
           args=$(build/sh2test --disc-args "$d/$id.s" "$d/prog.bin") &&
           build/mkdisc -o "$d/$id.iso" $args; } > "$d/make.log" 2>&1; then
        echo "$n $l MAKE-FAIL (see $d/make.log)"; continue
    fi
    if ! scripts/mkapp.sh --out "$OUT/apps" "$d/$id.iso" "$id" > "$d/build.log" 2>&1; then
        echo "$n $l BUILD-FAIL (see $d/build.log)"; continue
    fi
    "$OUT/apps/$id.app/Contents/MacOS/$id" --headless --mute --frames 1200 --stats --profile \
        --prefs "$d/prefs" "$d/$id.iso" > "$d/run.log" 2>&1 || { echo "$n $l RUN-FAIL (see $d/run.log)"; continue; }
    python3 -I - "$n" "$l" "$d/run.log" <<'EOF'
import sys, re
n, l, log = sys.argv[1:]
text = open(log).read()
parts = [(float(m.group(3)), m.group(1)) for m in re.finditer(r"^PROFILE (\S+)\s+([\d.]+) s\s+([\d.]+)%", text, re.M)]
total = float(re.search(r"^PROFILE total\s+([\d.]+) s", text, re.M).group(1))
i = sum(map(int, re.findall(r"interp_cycles=(\d+)", text)))
r = sum(map(int, re.findall(r"run_cycles=(\d+)", text)))
top = ", ".join("%s %d%%" % (p, round(v)) for v, p in sorted(parts, reverse=True)[:3])
print("%-13s %-5s %8.1f %4d%%  %s" % (n, l, 1200 / total, round(100 * i / r) if r else 0, top))
EOF
done
