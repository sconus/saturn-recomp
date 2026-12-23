import sys; import os; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vgen import *
which=sys.argv[1]
t=T()
def common_regs(extra):
    return extra + """
        .long   0x25F80030, 4           ; PNCN0-3: 1-word names
        .word   0x8000, 0x8000, 0x8000, 0x8000
        .long   0x25F80040, 8           ; maps: NBG0 page 2, NBG1 3, NBG2 4, NBG3 5
        .word   0x0202, 0x0202, 0x0303, 0x0303, 0x0404, 0x0404, 0x0505, 0x0505
        .long   0x25F80078, 4           ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F80088, 4           ; NBG1 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F800F8, 2           ; PRINA, PRINB: all 1
        .word   0x0101, 0x0101
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4"""
if which=="mode1":
    t.head("""; TEST colour RAM mode 1 (2048 RGB555 colours, no mirroring) and colour RAM address offsets
; NBG0, 2048-colour cells, lines 0-31: every dot colour 0x500 = colour 1280 (red)
; NBG1, 16 colours, offset 5 (x 256 colours), lines 32-63: dot 1 = colour 1281 (blue)
; NBG2, 16 colours, lines 64-95: not shown, because NBG0 uses 2048 colours
; NBG3, 16 colours, offset 1, lines 96-127: dot 1 = colour 257 (green); colour 1 is white
; VDP2""", [(0,0,"F80000"),(319,31,"F80000"),(0,32,"0000F8"),(319,63,"0000F8"),(0,64,"000000"),(0,96,"00F800"),(319,127,"00F800"),(0,128,"000000")])
    t.raw("""        .long   0x25F8000E, 1           ; RAMCTL: colour RAM mode 1 (written first: it decides how colour RAM writes land)
        .word   0x1000
        .align  4""")
    t.raw(open(S+"/solid.txt").read())
    t.fill(0x25E00400, 64, 0x0500, "character 0x20: 2048 colours, every dot 0x500")
    t.fill(0x25E04000, 4096, 0x0040, "NBG0 page: character 0x40 (all dots 0) everywhere: 2048-colour character 0 would\n        ; overlap the 16-colour characters 1-3")
    t.fill(0x25E04000, 256, 0x0020, "NBG0 cell rows 0-3: character 0x20")
    t.fill(0x25E06200, 256, 0x0001, "NBG1 rows 4-7")
    t.fill(0x25E08400, 256, 0x0001, "NBG2 rows 8-11")
    t.fill(0x25E0A600, 256, 0x0001, "NBG3 rows 12-15")
    t.words(0x25F00002, [0x7FFF], "colour 1: white")
    t.words(0x25F00202, [0x03E0], "colour 257: green")
    t.words(0x25F00A00, [0x001F, 0x7C00], "colours 1280, 1281: red, blue")
    t.raw(common_regs("""        .long   0x25F80020, 1           ; BGON: all four
        .word   0x000F
        .align  4
        .long   0x25F80028, 1           ; CHCTLA: NBG0 2048 colours
        .word   0x0020
        .align  4
        .long   0x25F800E4, 1           ; CRAOFA: NBG1 5, NBG3 1
        .word   0x1050
        .align  4"""))
elif which=="mode2":
    t.head("""; TEST colour RAM mode 2 (1024 RGB888 colours, 4 bytes each: B in bits 23-16, G 15-8, R 7-0),
; offsets in units of 256 colours with the top bit of the address dropped, and NBG1 RGB555 cells
; NBG0, 16 colours, offset 1, lines 0-31: dot 1 = colour 257 = 0x00123456
; NBG1, 32768-colour cells, lines 32-63: every dot 0xFC1F (blue 31, green 0, red 31)
; NBG2, 16 colours, offset 5, lines 64-95: colour 1281, top bit dropped: also colour 257
; NBG3, 16 colours, palette 2, lines 96-127: not shown, because NBG1 uses 32768 colours
; VDP2""", [(0,0,"563412"),(319,31,"563412"),(0,32,"F800F8"),(319,63,"F800F8"),(0,64,"563412"),(319,95,"563412"),(0,96,"000000"),(0,128,"000000")])
    t.raw("""        .long   0x25F8000E, 1           ; RAMCTL: colour RAM mode 2
        .word   0x2000
        .align  4""")
    t.raw(open(S+"/solid.txt").read())
    t.fill(0x25E00400, 64, 0xFC1F, "character 0x20: 32768 colours, every dot 0xFC1F")
    t.fill(0x25E04000, 256, 0x0001, "NBG0 cell rows 0-3")
    t.fill(0x25E06200, 256, 0x0020, "NBG1 rows 4-7: character 0x20")
    t.fill(0x25E08400, 256, 0x0001, "NBG2 rows 8-11")
    t.fill(0x25E0A600, 256, 0x2001, "NBG3 rows 12-15, palette 2")
    t.words(0x25F00404, [0x0012, 0x3456], "colour 257: 0x00123456")
    t.words(0x25F00084, [0x00AB, 0xCDEF], "colour 33: 0x00ABCDEF")
    t.raw(common_regs("""        .long   0x25F80020, 1           ; BGON: all four
        .word   0x000F
        .align  4
        .long   0x25F80028, 1           ; CHCTLA: NBG1 32768 colours
        .word   0x3000
        .align  4
        .long   0x25F800E4, 1           ; CRAOFA: NBG0 1, NBG2 5
        .word   0x0501
        .align  4"""))
else:
    t.head("""; TEST NBG0 cells in 16M colours (32-bit dots: bit 31 = shown, B 23-16, G 15-8, R 7-0).
; Character 0x20: left 4 dots of each row 0x80FF8040, right 4 dots 0x80102030, every row;
; cell rows 0-3. NBG1 is turned on but not shown: 16M colours on NBG0 leaves no room for it.
; VDP2""", [(0,0,"4080FF"),(3,0,"4080FF"),(4,0,"302010"),(7,31,"302010"),(8,0,"4080FF"),(319,31,"302010"),(0,32,"000000"),(0,40,"000000")])
    t.raw(open(S+"/solid.txt").read())
    ch=[]
    for r in range(8): ch += [0x80FF,0x8040]*4 + [0x8010,0x2030]*4
    t.words(0x25E00400, ch, "character 0x20: 16M colours")
    t.fill(0x25E04000, 256, 0x0020, "NBG0 cell rows 0-3: character 0x20")
    t.fill(0x25E06200, 256, 0x0004, "NBG1 rows 4-7: white")
    t.words(0x25F00000, [0x0000,0x001F,0x03E0,0x7C00,0x7FFF], "colour RAM: 0 black, 1 red, 2 green, 3 blue, 4 white")
    t.raw(common_regs("""        .long   0x25F80020, 1           ; BGON: NBG0, NBG1
        .word   0x0003
        .align  4
        .long   0x25F80028, 1           ; CHCTLA: NBG0 16M colours
        .word   0x0040
        .align  4"""))
t.end()
