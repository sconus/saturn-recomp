#!/usr/bin/env bash
# Rewrites the generated VDP2 picture tests (the ones with long tables)
# from these Python scripts. The hand-written tests are not touched.
# After a change, look at the picture and the PIXEL lines before checking in.
set -eu
cd "$(dirname "$0")"
D=..
python3 -I gen_ls.py         > $D/linescroll_bitmap.s
python3 -I gen_lsc.py        > $D/linescroll_cells.s
python3 -I gen_vcs.py        > $D/vcell_scroll.s
python3 -I gen_zm.py         > $D/zoom_mosaic.s
python3 -I gen_cram.py mode1 > $D/cram_mode1.s
python3 -I gen_cram.py mode2 > $D/cram_mode2.s
python3 -I gen_cram.py rgb   > $D/cells_16m.s
python3 -I gen_scr.py 352    > $D/screen_352x240.s
python3 -I gen_scr.py hi     > $D/screen_640.s
python3 -I gen_vbl.py        > $D/vblank_scroll.s
python3 -I gen_rot.py rot_rotate > $D/rot_rotate.s
python3 -I gen_rot.py rot_coef_lines > $D/rot_coef_lines.s
python3 -I gen_rot.py rot_over_window > $D/rot_over_window.s
python3 -I gen_rot.py rot_rbg1 > $D/rot_rbg1.s
python3 -I gen_rot.py rot_coef_switch > $D/rot_coef_switch.s
python3 -I gen_rot.py rot_bitmap > $D/rot_bitmap.s
