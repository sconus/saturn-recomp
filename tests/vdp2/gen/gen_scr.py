import sys; import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vgen import *
which=sys.argv[1]
t=T()
R,G,B,W,K="F80000","00F800","0000F8","F8F8F8","000000"
if which=="352":
    t.head("""; TEST a 352 x 240 screen (HRESO 1, VRESO 1). NBG0 map: cell (cx, cy) shows colour
; ((cx + cy) mod 4): red, green, blue, white.
; VDP2""", [(0,0,R),(351,239,R),(344,232,R),(343,239,W),(351,231,W),(320,224,R)])
    tvmd="0x8011"; extra=""
else:
    t.head("""; TEST a 640 x 224 hi-res screen (HRESO 2): NBG0 shows one of its dots per hi-res dot, and
; window positions are in hi-res dots (W0 x 100-199, the whole height, hides NBG0 inside).
; NBG0 map: cell (cx, cy) shows colour ((cx + cy) mod 4): red, green, blue, white.
; VDP2""", [(0,0,R),(99,0,R),(100,0,K),(199,223,K),(200,0,G),(639,0,W),(639,223,B),(320,0,R),(327,0,R),(328,0,G)])
    tvmd="0x8002"; extra="""
        .long   0x25F800C0, 4           ; W0: x 100-199 (hi-res dots, no halving), y 0-223
        .word   100, 0, 199, 223
        .long   0x25F800D0, 1           ; WCTLA: NBG0 hidden inside W0
        .word   0x0002
        .align  4"""
t.raw(open(S+"/solid.txt").read())
m=[1+((cx+cy)%4) for cy in range(64) for cx in range(64)]
t.words(0x25E04000, m, "NBG0 page (1-word names) at 0x4000")
t.words(0x25F00000, [0x0000,0x001F,0x03E0,0x7C00,0x7FFF], "colour RAM: 0 black, 1 red, 2 green, 3 blue, 4 white")
t.raw("""        .long   0x25F80020, 1           ; BGON: NBG0
        .word   0x0001
        .align  4
        .long   0x25F80030, 1           ; PNCN0: 1-word names
        .word   0x8000
        .align  4
        .long   0x25F80040, 2           ; maps: NBG0 page 2
        .word   0x0202, 0x0202
        .long   0x25F80078, 4           ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F800F8, 1           ; PRINA: NBG0 1
        .word   0x0001
        .align  4""" + extra + """
        .long   0x25F80000, 1           ; TVMD
        .word   %s
        .align  4""" % tvmd)
t.end()
