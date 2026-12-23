import sys
import os
S = os.path.dirname(os.path.abspath(__file__))
def I(n): return (0x80*320*n) & 0x01ff0000
def X(n): return (0x10000*320*n) & 0x01ff0000
def B(n): return 40*(n+1)
def m(n):
    A=64*((I(n)>>16)+1)
    return 64 if A>=B(n) else A-B(n-1)
def Y(n): return I(n)+0x400*(64-m(n))
def col(n): return "%02X80%02X" % (n, n)
out=[]
p=out.append
p("""; TEST line scroll (X and Y every line) with vertical cell scroll, following the worked example
; at the end of the VDP2 manual's chapter 15: a 320x224 16M-colour picture stored with no gaps
; (dot n*320+x at dot n*320+x of VRAM) shown through a 512x256 bitmap with the manual's register
; values. Every screen line must come out one colour: line n's dots are the 32-bit value 0x80nn80nn (nn = n),
; i.e. R = B = n, G = 0x80. A dot fetched from the wrong place shows a neighbouring line's colour.
; VDP2""")
pts=[(0,0),(319,0),(0,1),(191,1),(192,1),(319,1),(0,2),(319,2),(319,3),(0,100),(255,100),(256,100),(319,100),(0,223),(191,223),(319,223)]
px=["%d,%d=%s" % (x,n,col(n)) for x,n in pts]
for i in range(0,len(px),6): p("; PIXEL " + " ".join(px[i:i+6]))
p(""";
; Tables, from the manual's formulas (11.8 values in 32 bits, integer in bits 26-16):
;   horizontal line scroll of line n = (0x10000 * 320 * n) & 0x1FF0000
;   I(n) = (0x80 * 320 * n) & 0x1FF0000
;   A(n) = 64 * (I(n)/0x10000 + 1), B(n) = 40 * (n + 1)
;   m = 64 if A(n) >= B(n), else A(n) - B(n-1)
;   vertical line scroll of line n = I(n) + 0x400 * (64 - m)
;   vertical cell scroll of cell w = 0x400 * w""")
hdr=open(S+"/hdr.txt").read()
p(hdr.rstrip("\n").split("\n",1)[1] if hdr.startswith(";\n") else hdr.rstrip("\n"))
p(open(S+"/loader.txt").read().rstrip("\n"))
pass
p("        ; the picture: line n is 320 dots (640 words) of 0x8000|n")
for n in range(224):
    p("        .long   0x%08X, 640, 0x%04X" % (0x25E00001 + n*1280, 0x8000|n))
def words(dest, ws, comment):
    p("        .long   0x%08X, %d          ; %s" % (dest, len(ws), comment))
    for i in range(0,len(ws),8):
        p("        .word   " + ", ".join("0x%04X"%w for w in ws[i:i+8]))
    p("        .align  4")
ls=[]
for n in range(224):
    for v in (X(n), Y(n)): ls += [v>>16, v & 0xFFFF]
words(0x25E60000, ls, "line scroll table: X, Y for each line")
vc=[]
for w in range(64):
    v=0x400*w; vc += [v>>16, v & 0xFFFF]
words(0x25E70000, vc, "vertical cell scroll table")
p("""        .long   0x25F80020, 1           ; BGON: NBG0
        .word   0x0001
        .align  4
        .long   0x25F80028, 1           ; CHCTLA: NBG0 16M colours, bitmap 512x256
        .word   0x0042
        .align  4
        .long   0x25F80078, 4           ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F8009A, 3           ; SCRCTL: NBG0 vertical cell scroll, line scroll X and Y, every line; VCSTA 0x70000
        .word   0x0007, 0x0003, 0x8000
        .align  4
        .long   0x25F800A0, 2           ; LSTA0: 0x60000
        .word   0x0003, 0x0000
        .long   0x25F800F8, 1           ; PRINA: NBG0 7
        .word   0x0007
        .align  4
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4
        .long   0""")
print("\n".join(out))
