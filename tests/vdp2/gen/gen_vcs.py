import sys; import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vgen import *
t=T()
R,G,B,W="F80000","00F800","0000F8","F8F8F8"
C,M,Y="00F8F8","F800F8","F8F800"
t.head("""; TEST vertical cell scroll on NBG0 and NBG1 together: the table holds NBG0's and NBG1's value
; for each 8-dot screen column in turn (8 bytes a column). NBG0 is shown on even screen columns
; (its odd map columns are transparent) and NBG1 on odd ones.
; Both maps: row cy shows colour (cy mod 4): NBG0 red/green/blue/white, NBG1 (palette 1)
; cyan/magenta/yellow/grey. Column w: NBG0 scrolled down 8w lines, NBG1 2w lines.
; VDP2""", [(0,0,R),(8,0,C),(16,0,B),(8,5,C),(8,6,M),(24,0,C),(24,2,M),(48,0,B),(40,0,M),(40,5,M),(40,6,Y),(312,223,M)])
t.raw(open(S+"/solid.txt").read())
m0=[];m1=[]
for cy in range(64):
    for cx in range(64):
        m0.append(0 if cx%2 else 1+cy%4)
        m1.append(0x1000 | (1+cy%4))
t.words(0x25E04000, m0, "NBG0 page at 0x4000: odd columns character 0 (transparent)")
t.words(0x25E06000, m1, "NBG1 page at 0x6000: palette 1")
t.words(0x25F00000, [0x0000,0x001F,0x03E0,0x7C00,0x7FFF], "colour RAM: 0 black, 1 red, 2 green, 3 blue, 4 white")
t.words(0x25F00022, [0x7FE0,0x7C1F,0x03FF,0x4210], "colour RAM 17-20: cyan, magenta, yellow, grey")
vc=[]
for w in range(64): vc += v32(8*w) + v32(2*w)
t.words(0x25E20000, vc, "vertical cell scroll table at 0x20000: NBG0, NBG1 for each column")
t.raw("""        .long   0x25F80020, 1           ; BGON: NBG0, NBG1
        .word   0x0003
        .align  4
        .long   0x25F80030, 2           ; PNCN0, PNCN1: 1-word names
        .word   0x8000, 0x8000
        .long   0x25F80040, 4           ; maps: NBG0 page 2, NBG1 page 3
        .word   0x0202, 0x0202, 0x0303, 0x0303
        .long   0x25F80078, 4           ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F80088, 4           ; NBG1 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F8009A, 3           ; SCRCTL: NBG0 and NBG1 vertical cell scroll; VCSTA 0x20000
        .word   0x0101, 0x0001, 0x0000
        .align  4
        .long   0x25F800F8, 1           ; PRINA: NBG0 2, NBG1 1
        .word   0x0102
        .align  4
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4""")
t.end()
