# helper for writing VDP2 picture tests
import sys
import os
S = os.path.dirname(os.path.abspath(__file__))
class T:
    def __init__(s): s.out=[]
    def p(s, t): s.out.append(t)
    def head(s, text, pixels):
        s.p(text.rstrip("\n"))
        px=["%d,%d=%s" % t for t in pixels]
        for i in range(0,len(px),6): s.p("; PIXEL " + " ".join(px[i:i+6]))
        hdr=open(S+"/hdr.txt").read()
        s.p(hdr.rstrip("\n"))
        s.p(open(S+"/loader.txt").read().rstrip("\n"))
    def words(s, dest, ws, comment):
        s.p("        .long   0x%08X, %d          ; %s" % (dest, len(ws), comment))
        for i in range(0,len(ws),8):
            s.p("        .word   " + ", ".join("0x%04X"%(w & 0xFFFF) for w in ws[i:i+8]))
        s.p("        .align  4")
    def fill(s, dest, n, v, comment):
        s.p("        .long   0x%08X, %d, 0x%04X     ; %s" % (dest|1, n, v, comment))
    def raw(s, text): s.p(text.rstrip("\n"))
    def end(s):
        s.p("        .long   0")
        print("\n".join(s.out))
def v32(x):          # 32-bit table value from a number of dots (11.8 or 3.8)
    v=int(round(x*256)) << 8
    return [(v>>16)&0xFFFF, v&0xFFFF]
