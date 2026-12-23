import sys; import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vgen import *
t=T()
R,G,B,W="F80000","00F800","0000F8","F8F8F8"
t.head("""; TEST line scroll on a cell screen, read every 8 lines: X, Y and the X increment from the table
; NBG0 map: cell (cx, cy) shows colour ((cx + cy) mod 4): red, green, blue, white.
; Table for block b (lines 8b..8b+7): X = 4b, Y = 8b + 3, X increment 1.0 (even b) or 0.5 (odd b).
; Within a block Y goes up by the vertical increment (1.0) each line from the value read.
; VDP2""", [(0,0,R),(4,0,R),(7,0,R),(8,0,G),(0,4,R),(0,5,G),
          (0,8,G),(4,8,G),(7,8,G),(8,8,B),(8,12,B),(8,13,W),
          (0,16,W),(0,21,R),(8,16,R),(0,216,R),(8,216,G),(319,223,G)])
t.raw(open(S+"/solid.txt").read())
m=[]
for cy in range(64):
    for cx in range(64): m.append(1+((cx+cy)%4))
t.words(0x25E04000, m, "NBG0 page (1-word names) at 0x4000")
t.words(0x25F00000, [0x0000,0x001F,0x03E0,0x7C00,0x7FFF], "colour RAM: 0 black, 1 red, 2 green, 3 blue, 4 white")
ls=[]
for b in range(28):
    ls += v32(4*b) + v32(8*b+3) + v32(1.0 if b%2==0 else 0.5)
t.words(0x25E20000, ls, "line scroll table at 0x20000: X, Y, X increment for each 8-line block")
t.raw("""        .long   0x25F80020, 1           ; BGON: NBG0
        .word   0x0001
        .align  4
        .long   0x25F80030, 1           ; PNCN0: 1-word names
        .word   0x8000
        .align  4
        .long   0x25F80040, 2           ; maps: NBG0 page 2 (0x4000)
        .word   0x0202, 0x0202
        .long   0x25F80078, 4           ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F8009A, 1           ; SCRCTL: NBG0 line scroll X, Y, X increment, every 8 lines
        .word   0x003E
        .align  4
        .long   0x25F800A0, 2           ; LSTA0: 0x20000
        .word   0x0001, 0x0000
        .long   0x25F800F8, 1           ; PRINA: NBG0 1
        .word   0x0001
        .align  4
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4""")
t.end()
