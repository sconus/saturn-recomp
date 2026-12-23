#!/usr/bin/env bash
# Writes the reference picture of VDP2 picture tests from the last
# scripts/check.sh build. Look at each new picture before checking it in.
#
#   scripts/vdp2-ref.sh NAME...      (NAME = tests/vdp2/NAME.s)
set -u
cd "$(dirname "$0")/.."
for n in "$@"; do
    exe=build/rc/vdp2_$n.sat
    [ -x "$exe" ] || { echo "no $exe: run scripts/check.sh first"; exit 1; }
    "$exe" --write-ref "tests/vdp2/$n.s" | grep -E '^WROTE|^FAIL'
done
