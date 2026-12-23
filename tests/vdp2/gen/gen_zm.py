import sys; import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vgen import *
t=T()
R,G,B,W="F80000","00F800","0000F8","F8F8F8"
t.head("""; TEST reduction and mosaic. Both screens use one map: cell (cx, cy) shows colour ((cx + cy) mod 4),
; red, green, blue, white. Window W0 (lines 0-111) shows NBG0 above and NBG1 below.
; NBG0: X and Y increments 2.0 (half size): screen (x, y) shows map dot (2x, 2y).
; NBG1: scrolled 3 dots right, mosaic 4 dots by 3 lines: every dot shows the first dot of its
; block, blocks counted from the top-left of the screen.
; VDP2""", [(0,0,R),(3,0,R),(4,0,G),(0,4,G),(4,4,B),(12,0,W),(319,111,B),
          (0,112,G),(4,112,G),(5,112,G),(7,112,G),(8,112,B),(0,126,W),(0,128,W),(0,129,R),(319,223,B)])
t.raw(open(S+"/solid.txt").read())
m=[1+((cx+cy)%4) for cy in range(64) for cx in range(64)]
t.words(0x25E04000, m, "map page (1-word names) at 0x4000, for NBG0 and NBG1")
t.words(0x25F00000, [0x0000,0x001F,0x03E0,0x7C00,0x7FFF], "colour RAM: 0 black, 1 red, 2 green, 3 blue, 4 white")
t.raw("""        .long   0x25F80020, 2           ; BGON: NBG0, NBG1; MZCTL: 4x3 mosaic on NBG1
        .word   0x0003, 0x2302
        .long   0x25F80030, 2           ; PNCN0, PNCN1: 1-word names
        .word   0x8000, 0x8000
        .long   0x25F80040, 4           ; maps: both page 2
        .word   0x0202, 0x0202, 0x0202, 0x0202
        .long   0x25F80078, 4           ; NBG0 increments 2.0
        .word   0x0002, 0x0000, 0x0002, 0x0000
        .long   0x25F80080, 8           ; NBG1 scroll X 3, Y 0; increments 1.0
        .word   0x0003, 0x0000, 0x0000, 0x0000, 0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F80098, 1           ; ZMCTL: NBG0 may reduce to 1/2
        .word   0x0001
        .align  4
        .long   0x25F800C0, 4           ; W0: x 0-319 (x2), y 0-111
        .word   0, 0, 638, 111
        .long   0x25F800D0, 1           ; WCTLA: NBG0 hidden outside W0, NBG1 hidden inside
        .word   0x0203
        .align  4
        .long   0x25F800F8, 1           ; PRINA: NBG0 1, NBG1 1
        .word   0x0101
        .align  4
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4""")
t.end()
