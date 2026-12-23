#!/usr/bin/env bash
# Rewrites every VDP1 picture test (tests/vdp1/*.s) from gen_vdp1.py.
# After a change, look at the pictures and the PIXEL lines before checking in.
set -eu
cd "$(dirname "$0")"
python3 -I gen_vdp1.py
