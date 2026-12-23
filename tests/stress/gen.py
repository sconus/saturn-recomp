# Writes the stress programs of step 15 (plans/15-stress-tests.md).
#
#   python3 -I tests/stress/gen.py NAME LEVEL OUT.s [--frames N] [--tools DIR]
#
# NAME is one of sprites polygons backgrounds twocpu interrupts latecode
# sound scu cdstream everything; LEVEL 1-4. Without --frames the program
# runs for ever (for the speed runs); with --frames N it stops after N
# frames with every interrupt masked, so the disc harness can run it and
# compare the interpreter with the recompiled code. --tools is the folder
# with sh2asm and m68kasm (the late-code modules and the 68000 driver are
# assembled here and put in the program as data).
#
# Every program is original and written for this project. Memory used
# besides the program: 0x06090000 up (variables, work lists).
import math, os, random, subprocess, sys, tempfile

VAR = 0x060A0000          # variables
VBL = VAR + 0             # V-blank count
FRAME = VAR + 4           # frames done by the main loop
VARS = VAR + 0x10         # each part's own variables from here
CMDBUF = 0x060B0000       # work area
SINIT = 0x21800000
MINIT = 0x21000000


class Asm:
    def __init__(a):
        a.out, a.lits, a.n = [], [], 0

    def __call__(a, text):
        for line in text.split("\n"):
            if line.strip():
                a.out.append(line if line.endswith(":") and " " not in line else
                             (line if line[0] not in " \t" else "        " + line.strip()))

    def label(a, name):
        a.out.append(name + ":")

    def li(a, reg, val):
        a.n += 1
        name = "lit%d" % a.n
        a.out.append("        mov.l   %s,%s" % (name, reg))
        a.lits.append((name, val))

    def pool(a):
        if not a.lits:
            return
        a.out.append("        .align  4")
        for name, val in a.lits:
            a.out.append("%s: .long   %s" % (name, val if isinstance(val, str) else "0x%08X" % (val & 0xFFFFFFFF)))
        a.lits = []

    def call(a, name):
        a.li("r0", name)
        a("""
        jsr     @r0
        nop""")

    def lab(a, base):
        a.n += 1
        return "%s_%d" % (base, a.n)


def words(a, ws):
    for i in range(0, len(ws), 8):
        a.out.append("        .word   " + ", ".join("0x%04X" % (w & 0xFFFF) for w in ws[i:i + 8]))


def longs(a, ls):
    for i in range(0, len(ls), 6):
        a.out.append("        .long   " + ", ".join("0x%08X" % (v & 0xFFFFFFFF) for v in ls[i:i + 6]))


def w32(v):
    return [(v >> 16) & 0xFFFF, v & 0xFFFF]


def fix(v):
    return w32(int(round(v * 65536)) & 0xFFFFFFFF)


# ---- common pieces ----

def copy_words(a, src, dest, n):
    """copy n 16-bit words from label src to dest"""
    lp = a.lab("cw")
    a.li("r1", src)
    a.li("r2", dest)
    a.li("r3", n)
    a.label(lp)
    a("""
        mov.w   @r1+,r0
        mov.w   r0,@r2
        dt      r3
        bf/s    %s
        add     #2,r2""" % lp)


def fill_words(a, dest, n, v):
    lp = a.lab("fw")
    a.li("r2", dest)
    a.li("r3", n)
    a.li("r0", v)
    a.label(lp)
    a("""
        mov.w   r0,@r2
        dt      r3
        bf/s    %s
        add     #2,r2""" % lp)


def poke16(a, addr, v):
    a.li("r1", addr)
    a.li("r0", v)
    a("        mov.w   r0,@r1")


def poke32(a, addr, v):
    a.li("r1", addr)
    a.li("r0", v)
    a("        mov.l   r0,@r1")


class Part:
    def __init__(p, level, check):
        p.level, p.check = level, check
        p.tvmd = None
        p.ims = 0            # extra SCU interrupts to unmask (bit numbers)
        p.vectors = {}       # vector number -> handler label
        p.disc = []          # DISC line options

    def init(p, a): pass       # one routine, run once

    def frame(p, a): pass      # one routine, run every frame

    def code(p, a): pass       # further routines and handlers

    def data(p, a): pass


# ---- S1: sprites ----
class Sprites(Part):
    COUNT = [64, 160, 320, 600]
    VRAM = 0x25C00000
    TEX = 0x25C40000

    def init(p, a):
        sprite_vdp2(a)
        # a 16x16 RGB texture with a see-through corner, and a gouraud table
        copy_words(a, "tex16", p.TEX, 256)
        vdp1_start(a, p.VRAM)

    def frame(p, a):
        n = p.COUNT[p.level - 1]
        lp, mode = a.lab("spr"), a.lab("sprm")
        a.li("r8", p.VRAM + 0x40)      # after clip and local coordinates
        a.li("r9", FRAME)
        a("        mov.l   @r9,r9")
        a.li("r10", n)
        a("""
        mov     #0,r11""")
        a.label(lp)
        # x = (i*37 + f*3) & 255 + 20, y = (i*13 + f) & 127 + 20
        a("""
        mov     r11,r0
        mov     #37,r1
        mul.l   r1,r0
        sts     macl,r4
        mov     r9,r0
        shll    r0
        add     r9,r0
        add     r0,r4
        extu.b  r4,r4
        add     #20,r4
        mov     r11,r0
        mov     #13,r1
        mul.l   r1,r0
        sts     macl,r5
        add     r9,r5
        mov     #127,r0
        and     r0,r5
        add     #20,r5""")
        # command: every 4th scaled, every 8th half-transparent, every 16th shadow
        a("""
        mov     #0,r6
        mov     r11,r0
        and     #3,r0
        cmp/eq  #3,r0
        bf      %s
        mov     #1,r6""" % (mode,))
        a.label(mode)
        a("""
        mov.w   r6,@r8""")
        a.li("r0", 0x00A8)             # RGB, ECD, transparent pixel code enabled
        a("""
        mov     r11,r1
        mov     #7,r2
        and     r2,r1
        cmp/eq  r2,r1""")
        sk = a.lab("sk")
        a("""
        bf      %s
        mov     #3,r1
        or      r1,r0""" % sk)
        a.label(sk)
        a("""
        mov     r0,r1
        mov     r8,r0
        mov     r1,r2
        mov     r0,r3
        add     #4,r3
        mov.w   r2,@r3""")
        poke_cmd = p.TEX - p.VRAM
        a.li("r0", poke_cmd >> 3)
        a("""
        add     #4,r3
        mov.w   r0,@r3          ; CMDSRCA
        add     #2,r3""")
        a.li("r0", 0x0210)
        a("""
        mov.w   r0,@r3          ; CMDSIZE 16x16
        add     #2,r3
        mov.w   r4,@r3          ; XA
        add     #2,r3
        mov.w   r5,@r3          ; YA
        add     #2,r3
        mov     r4,r0
        add     #23,r0
        mov.w   r0,@r3          ; XB (scaled: right)
        add     #2,r3
        mov     r5,r0
        add     #23,r0
        mov.w   r0,@r3          ; YB
        add     #2,r3
        mov     r4,r0
        add     #23,r0
        mov.w   r0,@r3          ; XC
        add     #2,r3
        mov     r5,r0
        add     #23,r0
        mov.w   r0,@r3          ; YC""")
        a("""
        add     #32,r8
        add     #1,r11
        dt      r10""")
        done = a.lab("sd")
        a("""
        bt      %s
        bra     %s
        nop""" % (done, lp))
        a.label(done)
        a.li("r0", 0x8000)
        a("""
        mov.w   r0,@r8          ; the end""")

    def data(p, a):
        a.label("tex16")
        words(a, [0x0000 if (x < 3 and y < 3) else 0x8000 | ((x * 2) & 31) | (((y * 2) & 31) << 5) | (((x + y) & 31) << 10)
                  for y in range(16) for x in range(16)])


def zoom_one(a):
    for reg in (0x25F80078, 0x25F8007C, 0x25F80088, 0x25F8008C):
        poke16(a, reg, 1)


def sprite_vdp2(a):
    poke16(a, 0x25F800E0, 0x0020)           # SPCTL: RGB sprite data
    for r in range(4):
        poke16(a, 0x25F800F0 + 2 * r, 0x0606)
    poke16(a, 0x25F800AC, 0x0000)


def vdp1_start(a, vram):
    # command 0: system clip to the screen; command 1: local coordinates 0,0
    cmd = [0x0009, 0, 0, 0, 0, 0, 0, 0, 0, 0, 319, 223, 0, 0, 0, 0,
           0x000A, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
           0x8000, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
    for i, v in enumerate(cmd):
        poke16(a, vram + 2 * i, v)
        if i % 16 == 15:
            a.n += 1
            sk = "pp%d" % a.n
            a("""
        bra     %s
        nop""" % sk)
            a.pool()
            a.label(sk)
    poke16(a, 0x25D00000, 0)                # TVMR
    poke16(a, 0x25D00002, 0)                # FBCR: one-cycle mode
    poke16(a, 0x25D00006, 0)                # EWDR
    poke16(a, 0x25D00008, 0)                # EWLR
    poke16(a, 0x25D0000A, (40 << 9) | 223)  # EWRR
    poke16(a, 0x25D00004, 2)                # PTMR: draw at every frame change


# ---- S2: polygons (a road and scenery of quads) ----
class Polygons(Part):
    LAYERS = [1, 2, 3, 4]
    VRAM = 0x25C00000
    TEX = 0x25C42000
    GOUR = 0x25C41000

    def __init__(p, level, check, base=0x40, layers=None):
        super().__init__(level, check)
        p.base = base
        p.layers = layers or p.LAYERS[level - 1]

    def quads(p):
        return p.layers * 14

    def init(p, a):
        sprite_vdp2(a)
        copy_words(a, "tex64", p.TEX, 64 * 64)
        copy_words(a, "gour", p.GOUR, 4)
        vdp1_start(a, p.VRAM)

    def frame(p, a):
        lp = a.lab("pg")
        a.li("r8", p.VRAM + p.base)
        a.li("r9", FRAME)
        a("        mov.l   @r9,r9")
        a.li("r10", p.quads())
        a("        mov     #0,r11")
        a.label(lp)
        # row = i mod 14, y0 = row*16, sway = |((f + row*3) & 63) - 32|
        row = a.lab("row")
        a("""
        mov     r11,r0""")
        a.label(row)
        a("""
        cmp/hs  r12,r0""")
        a.out.pop()
        done_row = a.lab("rowok")
        a("""
        mov     #14,r1
        cmp/ge  r1,r0
        bf      %s
        add     #-14,r0
        bra     %s
        nop""" % (done_row, row))
        a.label(done_row)
        a("""
        mov     r0,r4
        shll2   r4
        shll2   r4              ; y0 = row * 16
        mov     r0,r1
        add     r0,r1
        add     r0,r1
        add     r9,r1
        mov     #63,r2
        and     r2,r1
        add     #-32,r1
        cmp/pz  r1""")
        pos = a.lab("pos")
        a("""
        bt      %s
        neg     r1,r1""" % pos)
        a.label(pos)
        # type: distorted (2) on even quads, polygon (4) on odd
        a("""
        mov     r11,r0
        and     #1,r0
        tst     r0,r0
        mov     #2,r6
        bt      %s_t
        mov     #4,r6""" % pos)
        a.label(pos + "_t")
        a("        mov.w   r6,@r8")
        # mode: RGB with gouraud, every 4th quad mesh
        a.li("r6", 0x00AC)
        a("""
        mov     r11,r0
        and     #3,r0
        cmp/eq  #3,r0
        bf      %s_m""" % pos)
        a.li("r0", 0x0100)
        a("""
        or      r0,r6""")
        a.label(pos + "_m")
        a("""
        mov     r8,r3
        add     #4,r3
        mov.w   r6,@r3""")
        a.li("r0", 0xA94A)
        a("""
        add     #2,r3
        mov.w   r0,@r3          ; CMDCOLR (polygon colour)""")
        a.li("r0", (p.TEX - p.VRAM) >> 3)
        a("""
        add     #2,r3
        mov.w   r0,@r3          ; CMDSRCA""")
        a.li("r0", 0x0840)
        a("""
        add     #2,r3
        mov.w   r0,@r3          ; CMDSIZE 64x64
        add     #2,r3
        mov     r1,r0
        add     #8,r0
        mov.w   r0,@r3          ; XA
        add     #2,r3
        mov.w   r4,@r3          ; YA
        add     #2,r3""")
        a.li("r0", 310)
        a("""
        sub     r1,r0
        mov.w   r0,@r3          ; XB
        add     #2,r3
        mov.w   r4,@r3          ; YB
        add     #2,r3""")
        a.li("r0", 319)
        a("""
        mov.w   r0,@r3          ; XC
        add     #2,r3
        mov     r4,r0
        add     #15,r0
        mov.w   r0,@r3          ; YC
        add     #2,r3
        mov     #0,r0
        mov.w   r0,@r3          ; XD
        add     #2,r3
        mov     r4,r0
        add     #15,r0
        mov.w   r0,@r3          ; YD
        add     #2,r3""")
        a.li("r0", (p.GOUR - p.VRAM) >> 3)
        a("""
        mov.w   r0,@r3          ; CMDGRDA
        add     #32,r8
        add     #1,r11
        dt      r10""")
        done = a.lab("pgd")
        a("""
        bt      %s
        bra     %s
        nop""" % (done, lp))
        a.label(done)
        a.li("r0", 0x8000)
        a("        mov.w   r0,@r8")

    def data(p, a):
        a.label("tex64")
        words(a, [0x8000 | (((x >> 3) & 1) * 31) | ((((y >> 3) & 1) * 31) << 5) | (((x ^ y) & 31) << 10)
                  for y in range(64) for x in range(64)])
        a.label("gour")
        words(a, [0x4210, 0x001F, 0x03E0, 0x7C00])


# ---- S3: backgrounds ----
class Backgrounds(Part):
    def __init__(p, level, check, screens=None):
        super().__init__(level, check)
        p.rot = level >= 3 if screens is None else screens
        if level == 4:
            p.tvmd = 0x80C2       # 640 x 448 double-density interlace

    def init(p, a):
        lv = p.level
        copy_words(a, "bgpal", 0x25F00000, 64)
        # cells: 4bpp, cell n of screen s = a diagonal pattern
        copy_words(a, "bgcells", 0x25E00000, 16 * 4)
        # one page of 1-word names for each of the screens, at 0x4000 + 0x2000 s
        for s in range(4):
            copy_words(a, "bgmap%d" % s, 0x25E04000 + 0x2000 * s, 0x1000)
            poke16(a, 0x25F80030 + 2 * s, 0x8000)                       # PNCN
            v = (2 + s) * 0x0101
            poke16(a, 0x25F80040 + 4 * s, v)                            # MPABNn
            poke16(a, 0x25F80042 + 4 * s, v)                            # MPCDNn
        a.n += 1
        sk = "bgp%d" % a.n
        a("""
        bra     %s
        nop""" % sk)
        a.pool()
        a.label(sk)
        zoom_one(a)
        poke16(a, 0x25F800F8, 0x0304)       # PRINA: NBG1 3, NBG0 4
        poke16(a, 0x25F800FA, 0x0102)       # PRINB: NBG3 1, NBG2 2
        bgon = 0x0003 if lv == 1 else 0x000F
        if lv >= 2:
            poke16(a, 0x25F8009A, 0x0706)       # SCRCTL: line scroll on NBG0 and NBG1, vertical cell scroll NBG1
            poke16(a, 0x25F8009C, 0x0002)       # VCSTA: 0x50000
            poke16(a, 0x25F8009E, 0x8000)
            poke16(a, 0x25F800A0, 0x0002)       # LSTA0: 0x48000
            poke16(a, 0x25F800A2, 0x4000)
            poke16(a, 0x25F800A4, 0x0002)       # LSTA1: 0x4C000
            poke16(a, 0x25F800A6, 0x6000)
        if p.rot:
            bgon = 0x001F if lv == 4 else 0x0013
            copy_words(a, "rottab", 0x25E60000, 0x30)
            copy_words(a, "coef", 0x25E70000, 224 * 2)
            copy_words(a, "bgmap0", 0x25E7C000, 0x1000)
            poke16(a, 0x25F80038, 0x8000)       # PNCR
            for r in range(16):
                poke16(a, 0x25F80050 + 2 * r, 0x1F1F)    # every plane on page 0x1F (0x7C000)
            a.n += 1
            sk = "bgq%d" % a.n
            a("""
        bra     %s
        nop""" % sk)
            a.pool()
            a.label(sk)
            poke16(a, 0x25F800BC, 0x0003)       # RPTA: 0x60000
            poke16(a, 0x25F800BE, 0x0000)
            poke16(a, 0x25F800FC, 0x0002)       # PRIR
            poke16(a, 0x25F800B4, 0x0001)       # KTCTL: coefficients for A
            poke16(a, 0x25F800B6, 0x0001)       # KTAOF: 0x40000 + ...
            copy_words(a, "coef", 0x25E40000, 224 * 2)
            poke16(a, 0x25F800EC, 0x0003)       # CCCTL: colour calculation NBG0, NBG1
            poke16(a, 0x25F80108, 0x0808)       # CCRNA
            poke16(a, 0x25F800C0, 40)           # window 0: x 20..300 (x in half dots), y 20..200
            poke16(a, 0x25F800C2, 20)
            poke16(a, 0x25F800C4, 600)
            poke16(a, 0x25F800C6, 200)
            poke16(a, 0x25F800D0, 0x0002)       # WCTLA: NBG0 window 0
        poke16(a, 0x25F80020, bgon)

    def frame(p, a):
        a.li("r9", FRAME)
        a("        mov.l   @r9,r9")
        # scroll each screen a different way
        for s in range(2):
            a.li("r1", 0x25F80070 + 0x10 * s)
            a("""
        mov     r9,r0
        mov.w   r0,@r1
        mov     r9,r0
        shlr    r0
        mov.w   r0,@(4,r1)""")
        for s in range(2, 4):
            a.li("r1", 0x25F80090 + 4 * (s - 2))
            a("""
        mov     r9,r0
        mov.w   r0,@r1
        shlr    r0
        mov.w   r0,@(2,r1)""")
        if p.level >= 2:
            # line scroll tables of NBG0 and NBG1: a wave, written every frame
            for s, base in ((0, 0x25E48000), (1, 0x25E4C000)):
                lp = a.lab("ls")
                a.li("r1", base)
                a.li("r2", 448 if p.level == 4 else 224)
                a("""
        mov     r9,r3""")
                a.label(lp)
                a("""
        mov     r3,r0
        and     #15,r0
        shll16  r0
        mov.l   r0,@r1
        add     #1,r3
        add     #4,r1
        dt      r2
        bf      %s""" % lp)
            lp = a.lab("vc")
            a.li("r1", 0x25E50000)
            a("""
        mov     #88,r2
        mov     r9,r3""")
            a.label(lp)
            a("""
        mov     r3,r0
        and     #7,r0
        shll16  r0
        mov.l   r0,@r1
        add     #1,r3
        add     #4,r1
        dt      r2
        bf      %s""" % lp)
        if p.rot:
            # move the rotation screen: Mx = frame
            a.li("r1", 0x25E60000 + 0x44)
            a("""
        mov     r9,r0
        shll16  r0
        mov.l   r0,@r1""")

    def data(p, a):
        a.label("bgpal")
        words(a, [((i * 2) & 31) | (((i * 5) & 31) << 5) | (((i * 3) & 31) << 10) for i in range(64)])
        a.label("bgcells")
        cells = []
        for c in range(4):
            for y in range(8):
                v = 0
                for x in range(8):
                    v = (v << 4) | (1 + ((x + y + c * 3) % 15) if (x + y) % 3 else 0)
                cells += w32(v)
        words(a, cells[:64])
        for s in range(4):
            a.label("bgmap%d" % s)
            words(a, [(s << 12) | ((x // 2 + y // 3 + s) % 4) for y in range(64) for x in range(64)])
        a.label("rottab")
        t = (fix(0) + fix(0) + fix(0) + fix(0) + fix(1) + fix(1) + fix(0))
        for m in (0.866, -0.5, 0, 0.5, 0.866, 0):
            t += fix(m)
        t += [0, 0, 0, 0, 0, 0, 0, 0]
        t += fix(0) + fix(0) + fix(1) + fix(1) + fix(0) + fix(1) + fix(0)
        words(a, t)
        a.label("coef")
        co = []
        for v in range(224):
            co += w32(int((1.0 + v / 112.0) * 65536))
        words(a, co)


# ---- S4: two CPUs doing 3D maths ----
class TwoCpu(Part):
    VERTS = [600, 1500, 3000, 4500]
    LIST = 0x060C0000                 # vertices (x, y, z, w longs)
    OUT = 0x060E0000
    BOX = 0x260A0100                  # mailbox, cache-through: go count, done count, quit

    def init(p, a):
        n = p.VERTS[p.level - 1]
        # vertices
        lp = a.lab("vi")
        a.li("r1", p.LIST)
        a.li("r2", n)
        a("""
        mov     #1,r3""")
        a.label(lp)
        a("""
        mov     r3,r0
        and     #127,r0
        mov.l   r0,@r1
        mov     r3,r0
        shlr2   r0
        and     #127,r0
        mov.l   r0,@(4,r1)
        mov     r3,r0
        and     #63,r0
        add     #96,r0
        mov.l   r0,@(8,r1)
        mov     #1,r0
        mov.l   r0,@(12,r1)
        add     #16,r1
        add     #13,r3
        dt      r2
        bf      %s""" % lp)
        a.li("r1", p.BOX)
        a("""
        mov     #0,r0
        mov.l   r0,@r1
        mov.l   r0,@(4,r1)
        mov.l   r0,@(8,r1)""")
        # the slave's entry, where the BIOS's slave start looks for it
        a.li("r1", 0x26000250)
        a.li("r0", "slave_main")
        a("        mov.l   r0,@r1")
        a.li("r1", 0x20100063)
        w = a.lab("sm")
        a.label(w)
        a("""
        mov.b   @r1,r0
        tst     #1,r0
        bf      %s
        mov     #1,r0
        mov.b   r0,@r1""" % w)
        a.li("r1", 0x2010001F)
        a("""
        mov     #2,r0
        mov.b   r0,@r1          ; SSHON""")
        a.li("r1", p.BOX)
        w2 = a.lab("sw")
        a.label(w2)
        a("""
        mov.l   @(12,r1),r0     ; the slave says it is ready
        tst     r0,r0
        bt      %s""" % w2)

    def frame(p, a):
        n = p.VERTS[p.level - 1]
        a.li("r1", p.BOX)
        a("""
        mov.l   @r1,r0
        add     #1,r0
        mov.l   r0,@r1          ; a new job for the slave""")
        a.li("r1", MINIT)
        a("        mov.w   r0,@r1          ; wake it (input capture)")
        a.li("r4", p.LIST)
        a.li("r5", p.OUT)
        a.li("r6", n // 2)
        a.call("xform")
        # wait for the slave, then purge the cache to see its results
        a.li("r1", p.BOX)
        w = a.lab("wf")
        a.label(w)
        a("""
        mov.l   @r1,r0
        mov.l   @(4,r1),r2
        cmp/eq  r2,r0
        bf      %s""" % w)
        a.li("r1", 0xFFFFFE92)
        a("""
        mov     #0x11,r0
        mov.b   r0,@r1          ; CCR: cache on, purge""")

    def code(p, a):
        n = p.VERTS[p.level - 1]
        # transform r6 vertices from r4 into r5: matrix rows with MAC.L, then perspective with the divide unit
        a.label("xform")
        a("""
        sts.l   pr,@-r15
        sts.l   mach,@-r15
        sts.l   macl,@-r15""")
        a.li("r8", 0xFFFFFF00)           # DVSR, DVDNT ...
        lp = a.lab("xl")
        a.label(lp)
        a("""
        mov     r4,r1""")
        for row in range(3):
            a.li("r2", "matrix%d" % row)
            a("""
        mov     r4,r1
        clrmac
        mac.l   @r2+,@r1+
        mac.l   @r2+,@r1+
        mac.l   @r2+,@r1+
        mac.l   @r2+,@r1+
        sts     macl,r%d""" % (9 + row))
        a("""
        bsr     clamp
        mov     r11,r3
        mov.l   r3,@r8          ; DVSR = z
        mov     r9,r0
        shll8   r0
        mov.l   r0,@(4,r8)      ; DVDNT = x << 8
        mov.l   @(4,r8),r0      ; the quotient
        mov.l   r0,@r5
        mov.l   r3,@r8
        mov     r10,r0
        shll8   r0
        mov.l   r0,@(4,r8)
        mov.l   @(4,r8),r0
        mov.l   r0,@(4,r5)
        add     #8,r5
        add     #16,r4
        dt      r6
        bf      %s
        lds.l   @r15+,macl
        lds.l   @r15+,mach
        lds.l   @r15+,pr
        rts
        nop
clamp:  mov     #64,r0
        cmp/ge  r0,r3
        bt      clamp1
        mov     #64,r3
clamp1: rts
        nop""" % lp)
        a.pool()
        # the slave: wait for the input capture flag, do its half, count it done
        a.label("slave_main")
        a.li("r1", 0xFFFFFE11)           # FTCSR
        a("""
        mov     #0,r0
        mov.b   r0,@r1""")
        a.li("r9", p.BOX)
        a("""
        mov     #1,r0
        mov.l   r0,@(12,r9)""")
        sl = a.lab("sloop")
        a.label(sl)
        a.li("r1", 0xFFFFFE11)
        w = a.lab("sicf")
        a.label(w)
        a("""
        mov.b   @r1,r0
        tst     #0x80,r0
        bt      %s
        mov     #0,r0
        mov.b   r0,@r1          ; clear ICF""" % w)
        a.li("r1", 0xFFFFFE92)
        a("""
        mov     #0x11,r0
        mov.b   r0,@r1""")
        a.li("r4", p.LIST + (n // 2) * 16)
        a.li("r5", p.OUT + (n // 2) * 8)
        a.li("r6", n - n // 2)
        a.call("xform")
        a.li("r9", p.BOX)
        a("""
        mov.l   @(4,r9),r0
        add     #1,r0
        mov.l   r0,@(4,r9)
        mov.l   @(8,r9),r0
        tst     r0,r0
        bf      %s_q
        bra     %s
        nop
%s_q:  mov     #-16,r0
        ldc     r0,sr
        sleep""" % (sl, sl, sl))
        a.pool()

    def stop(p, a):
        a.li("r1", p.BOX)
        a("""
        mov     #1,r0
        mov.l   r0,@(8,r1)      ; quit
        mov.l   @r1,r0
        add     #1,r0
        mov.l   r0,@r1""")
        a.li("r1", MINIT)
        a("        mov.w   r0,@r1")

    def data(p, a):
        for row, m in enumerate(((236, -98, 12, 3), (98, 236, -20, 5), (-5, 22, 255, 200))):
            a.label("matrix%d" % row)
            longs(a, list(m))


# ---- S5: interrupts on every line ----
class Interrupts(Part):
    def init(p, a):
        poke16(a, 0x25F800AC, 0)
        copy_words(a, "bgpal5", 0x25F00000, 16)
        copy_words(a, "cells5", 0x25E00000, 16)
        fill_words(a, 0x25E04000, 0x1000, 0)
        poke16(a, 0x25F80030, 0x8000)
        poke16(a, 0x25F80040, 0x0202)
        poke16(a, 0x25F80042, 0x0202)
        zoom_one(a)
        poke16(a, 0x25F800F8, 0x0001)
        poke16(a, 0x25F80020, 0x0001)
        a.li("r1", VARS)
        a("""
        mov     #0,r0
        mov.l   r0,@r1""")
        p.ims = [2]                          # H-blank IN
        if p.level >= 2:
            p.ims.append(3)
            poke32(a, 0x25FE0090, 100)       # timer 0 compare: line 100
        if p.level >= 3:
            p.ims.append(4)
            poke32(a, 0x25FE0094, 80)        # timer 1 reload
            poke32(a, 0x25FE0098, 0x0001)    # TENB

    def code(p, a):
        extra = [0, 4, 20, 60][p.level - 1]
        for name, bit in (("h_hbl", 2), ("h_t0", 3), ("h_t1", 4)):
            a.label(name)
            a("""
        mov.l   r0,@-r15
        mov.l   r1,@-r15
        mov.l   r2,@-r15""")
            a.li("r1", VARS)
            a("""
        mov.l   @r1,r0
        add     #1,r0
        mov.l   r0,@r1""")
            a.li("r1", 0x25F80070)       # SCXIN0: a raster effect
            a("""
        and     #63,r0
        mov.w   r0,@r1""")
            if extra:
                lp = a.lab("hx")
                a("""
        mov     #%d,r2""" % extra)
                a.label(lp)
                a("""
        dt      r2
        bf      %s""" % lp)
            a.li("r1", 0x25FE00A4)
            a.li("r0", 0xFFFFFFFF ^ (1 << bit))
            a("""
        mov.l   r0,@r1          ; IST: clear
        mov.l   @r15+,r2
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop""")
            a.pool()

    def data(p, a):
        a.label("bgpal5")
        words(a, [(i * 3 & 31) | ((i * 2 & 31) << 5) | ((i & 31) << 10) for i in range(16)])
        a.label("cells5")
        words(a, [0x1234, 0x5678, 0x9ABC, 0xDEF1] * 4)


for _n, _b in (("h_hbl", 2), ("h_t0", 3), ("h_t1", 4)):
    pass


# ---- S6: code that is not in the first-read file's own place ----
def assemble(tools, text, ext, tool):
    with tempfile.TemporaryDirectory() as d:
        s, b = os.path.join(d, "m." + ext), os.path.join(d, "m.bin")
        open(s, "w").write(text)
        subprocess.run([os.path.join(tools, tool), s, "-o", b], check=True)
        data = open(b, "rb").read()
    if len(data) % 2:
        data += b"\0"
    return [(data[i] << 8) | data[i + 1] for i in range(0, len(data), 2)]


def module(base, variant, iters, big, runs):
    k = [(3, 5, 7), (11, 13, 17), (19, 23, 29), (31, 37, 41)][variant]
    return """        .base   0x%08X
m0:     sts.l   pr,@-r15
        mov.l   m_iters,r2
        mov     #%d,r3
        mov     #%d,r4
        mov     #0,r5
m1:     add     r3,r5
        mov     r5,r6
        shll2   r6
        xor     r4,r6
        bsr     m2
        add     #%d,r3
        extu.w  r5,r5
        dt      r2
        bf      m1
        mov.l   m_runs,r2       ; a long stretch of code, like a game's
m3:     bsr     mbig
        nop
        dt      r2
        bf      m3
        mov.l   m_out,r1
        mov.l   r5,@r1
        lds.l   @r15+,pr
        rts
        nop
m2:     mov     r6,r0
        shlr    r0
        add     r0,r5
        and     #63,r0
        mov     r0,r7
        rts
        add     r7,r5
        .align  4
m_iters: .long  %d
m_out:  .long   0x060A0200
m_runs: .long   %d
mbig:
%s        rts
        nop
""" % (base, k[0], k[1], k[2], iters, runs,
       "".join("        add     #%d,r5\n        xor     r3,r6\n" % (1 + (i + variant) % 7) for i in range(big // 2)))


class LateCode(Part):
    ITERS = [500, 2000, 4000, 6000]
    BIG = [300, 1500, 4000, 6000]      # instructions in the long stretch
    RUNS = [4, 4, 6, 8]

    def __init__(p, level, check, tools):
        super().__init__(level, check)
        it = p.ITERS[level - 1]
        big, runs = p.BIG[level - 1], p.RUNS[level - 1]
        p.mods = [assemble(tools, module(0x06080000, v, it, big, runs), "s", "sh2asm") for v in range(3)]
        p.low = assemble(tools, module(0x00280000, 3, it // 4, 100, 1), "s", "sh2asm")
        p.swap = 4 if check else 120

    def init(p, a):
        copy_words(a, "mod0", 0x06080000, len(p.mods[0]))
        copy_words(a, "modlow", 0x00280000, len(p.low))
        a.li("r1", VARS)
        a("""
        mov     #0,r0
        mov.l   r0,@r1          ; frames on this module
        mov.l   r0,@(4,r1)      ; module number""")

    def frame(p, a):
        a.li("r1", VARS)
        a("""
        mov.l   @r1,r0
        add     #1,r0
        mov.l   r0,@r1""")
        a.li("r2", p.swap)
        keep = a.lab("keep")
        a("""
        cmp/ge  r2,r0
        bf      %s
        mov     #0,r0
        mov.l   r0,@r1
        mov.l   @(4,r1),r0
        add     #1,r0
        cmp/eq  #3,r0
        bf      %s_n
        mov     #0,r0
%s_n:  mov.l   r0,@(4,r1)
        shll2   r0""" % (keep, keep, keep))
        a.li("r1", "modtab")
        a("""
        mov.l   @(r0,r1),r1     ; the module's bytes""")
        a.li("r2", 0x06080000)
        a.li("r3", len(p.mods[0]))
        lp = a.lab("mc")
        a.label(lp)
        a("""
        mov.w   @r1+,r0
        mov.w   r0,@r2
        dt      r3
        bf/s    %s
        add     #2,r2""" % lp)
        a.li("r1", 0xFFFFFE92)
        a("""
        mov     #0x11,r0
        mov.b   r0,@r1          ; purge""")
        a.label(keep)
        a.call_ = None
        a.li("r0", 0x06080000)
        a("""
        jsr     @r0
        nop""")
        a.li("r0", 0x00280000)
        a("""
        jsr     @r0
        nop""")

    def data(p, a):
        a("        .align  4")
        a.label("modtab")
        a("        .long   mod0, mod1, mod2")
        for i, m in enumerate(p.mods):
            a.label("mod%d" % i)
            words(a, m)
            a("        .align  4")
        a.label("modlow")
        words(a, p.low)


# ---- S7: sound: a busy 68000 driver, 32 slots, the DSP ----
def driver(slots, busy):
    return """        .base   0
        .long   $7fff0
        .long   start
        .org    $400
start:  lea     $100000,a0
        moveq   #0,d6
loop:   move.w  $1000.w,d0
        cmp.w   d6,d0
        beq.s   idle
        move.w  d0,d6
        lea     $100000,a1
        moveq   #%d,d1
tune:   move.w  d0,d2
        add.w   d1,d2
        andi.w  #$3ff,d2
        move.w  d2,$10(a1)
        lea     $20(a1),a1
        dbra    d1,tune
idle:   moveq   #%d,d3
        lea     $2000.w,a2
sum:    add.w   (a2)+,d4
        eor.w   d4,d5
        dbra    d3,sum
        addq.w  #1,$1002.w
        bra.s   loop
""" % (slots - 1, busy)


class Sound(Part):
    SLOTS = [8, 16, 32, 32]
    STEPS = [0, 32, 128, 128]
    BUSY = [3, 7, 15, 63]

    def __init__(p, level, check, tools):
        super().__init__(level, check)
        p.drv = assemble(tools, driver(p.SLOTS[level - 1], p.BUSY[level - 1]), "s68", "m68kasm")

    def smpc(p, a, cmd):
        a.li("r1", 0x20100063)
        w = a.lab("smw")
        a.label(w)
        a("""
        mov.b   @r1,r0
        tst     #1,r0
        bf      %s
        mov     #1,r0
        mov.b   r0,@r1""" % w)
        a.li("r2", 0x2010001F)
        a("""
        mov     #%d,r0
        mov.b   r0,@r2""" % cmd)
        w2 = a.lab("smx")
        a.label(w2)
        a("""
        mov.b   @r1,r0
        tst     #1,r0
        bf      %s""" % w2)

    def init(p, a):
        p.smpc(a, 7)                        # SNDOFF
        copy_words(a, "drv", 0x25A00000, len(p.drv))
        copy_words(a, "wave", 0x25A02000, 256)
        n, steps = p.SLOTS[p.level - 1], p.STEPS[p.level - 1]
        regs = []
        for s in range(n):
            base = s * 0x20
            fm = 0x0A24 if (p.level == 4 and s % 4 == 3) else 0
            lfo = 0x0842 if p.level >= 3 else 0
            regs += [(base + 2, 0x2000), (base + 4, 0), (base + 6, 0x00FF), (base + 8, 0x001F),
                     (base + 0xA, 0x001F), (base + 0xC, 0x0020), (base + 0xE, fm), (base + 0x10, 0x0000 + s * 17),
                     (base + 0x12, lfo), (base + 0x14, 0x0007 if steps else 0), (base + 0x16, 0x6000 | (s & 31) << 8 | 0x60),
                     (base, 0x0820 if s < n - 1 else 0x1820)]
        regs += [(0x400, 0x020F), (0x402, 0x0080)]
        rng = random.Random(15)
        if steps:
            regs += [(0x700 + 2 * i, rng.randrange(0x2000) << 3) for i in range(64)]
            regs += [(0x780 + 2 * i, rng.randrange(0x400)) for i in range(32)]
            for i in range(steps):
                st = [rng.randrange(0x80) << 8 | rng.randrange(0x80), rng.randrange(0x10000) & 0xE7FF,
                      rng.randrange(0x10000), rng.randrange(0x100) << 1]
                regs += [(0x800 + 8 * i + 2 * j, st[j]) for j in range(4)]
        p.regs = regs
        lp = a.lab("sr")
        a.li("r1", "scspregs")
        a.li("r2", 0x25B00000)
        a.li("r3", len(regs))
        a.label(lp)
        a("""
        mov.w   @r1+,r4
        mov.w   @r1+,r0
        extu.w  r4,r4
        add     r2,r4
        mov.w   r0,@r4
        dt      r3
        bf      %s""" % lp)
        poke16(a, 0x25A01000, 0)
        p.smpc(a, 6)                        # SNDON

    def frame(p, a):
        # a command for the driver each frame: new pitches
        a.li("r1", 0x25A01000)
        a.li("r2", FRAME)
        a("""
        mov.l   @r2,r0
        mov.w   r0,@r1""")

    def stop(p, a):
        p.smpc(a, 7)                        # SNDOFF: the harness compares a settled machine

    def data(p, a):
        a.label("drv")
        words(a, p.drv)
        a.label("wave")
        words(a, [int(12000 * math.sin(i * math.pi / 32)) for i in range(256)])
        a.label("scspregs")
        words(a, [v for pair in p.regs for v in pair])


# ---- S8: SCU DMA and DSP ----
class Scu(Part):
    KB = [16, 64, 160, 320]
    DSPRUNS = [1, 4, 12, 24]
    SRC = 0x06010000

    def init(p, a):
        # DSP program: sum 64 words of RAM0, write the result to work RAM
        poke32(a, 0x25FE0080, 0x8000)
        lp = a.lab("dp")
        a.li("r1", "dspprog")
        a.li("r2", 0x25FE0084)
        a("        mov     #11,r3")
        a.label(lp)
        a("""
        mov.l   @r1+,r0
        mov.l   r0,@r2
        dt      r3
        bf      %s""" % lp)
        a.li("r1", 0x25FE0088)
        a("""
        mov     #0,r0
        mov.l   r0,@r1""")
        lp = a.lab("dd")
        a.li("r1", 0x25FE008C)
        a("        mov     #64,r3")
        a.label(lp)
        a("""
        mov.l   r3,@r1
        dt      r3
        bf      %s""" % lp)
        # an indirect table: 4 pieces
        a.li("r1", 0x260A0300)
        n = p.KB[p.level - 1] * 1024 // 8
        for i in range(4):
            end = 0x80000000 if i == 3 else 0
            for v in (n // 2, 0x25E20000 + i * (n // 2), (p.SRC + i * (n // 2)) | end):
                a.li("r0", v)
                a("""
        mov.l   r0,@r1
        add     #4,r1""")
        fill_words(a, p.SRC, 0x8000, 0x5A5A)

    def dma(p, a, level, r, w, c, mode, tag):
        base = 0x25FE0000 + 0x20 * level
        a.li("r8", base)
        a.li("r0", r)
        a("        mov.l   r0,@r8")
        a.li("r0", w)
        a("        mov.l   r0,@(4,r8)")
        a.li("r0", c)
        a("        mov.l   r0,@(8,r8)")
        a.li("r0", 0x101)
        a("        mov.l   r0,@(12,r8)")
        a.li("r0", mode)
        a("        mov.l   r0,@(20,r8)")
        a.li("r0", 0x101)
        a("        mov.l   r0,@(16,r8)     ; enable and GO")

    def frame(p, a):
        size = p.KB[p.level - 1] * 1024
        # level 0: direct to VDP2 VRAM, level 1: to VDP1 VRAM, level 2: indirect
        p.dma(a, 0, p.SRC, 0x25E00000, min(size // 2, 0x10000), 7, "a")
        p.dma(a, 1, p.SRC, 0x25C10000, min(size // 4, 0xFFC), 7, "b")
        p.dma(a, 2, 0, 0x060A0300, 0, 0x01000007, "c")
        for i in range(p.DSPRUNS[p.level - 1]):
            a.li("r1", 0x25FE0080)
            a.li("r0", 0x10000)
            a("""
        mov.l   r0,@r1          ; EX""")
            w = a.lab("dw")
            a.label(w)
            a.li("r0", 0x10000)
            a("""
        mov.l   @r1,r2
        tst     r0,r2
        bf      %s""" % w)
            if i % 4 == 3:
                a.n += 1
                sk = "dsk%d" % a.n
                a("""
        bra     %s
        nop""" % sk)
                a.pool()
                a.label(sk)

    def data(p, a):
        a("        .align  4")
        a.label("dspprog")
        longs(a, [0x9D8001C0, 0x00001A3F, 0x01C20000, 0xE8000000, 0x19C40000, 0x00003109,
                  0x00001D00, 0xC0009101, 0xD3400008, 0x00000000, 0xF0000000])


# ---- S9: CD streaming into a bitmap ----
class CdStream(Part):
    SECTORS = [1, 2, 3, 4]       # at most this many a frame (2x speed brings 2.5)
    FILE = 600                   # sectors

    def __init__(p, level, check):
        super().__init__(level, check)
        p.disc = ["fill=BIG.DAT:%d" % (p.FILE * 2048)]

    def cmd(p, a, c1, c2, c3, c4):
        a.li("r1", c1)
        a.li("r2", c2)
        a.li("r3", c3)
        a.li("r4", c4)
        a.call("cdcmd")

    def init(p, a):
        # NBG0 as a 512x256 16-bit bitmap at VRAM 0x00000
        zoom_one(a)
        poke16(a, 0x25F80028, 0x0032)
        poke16(a, 0x25F800F8, 0x0005)
        poke16(a, 0x25F80020, 0x0101)
        poke16(a, 0x25890008, 0)              # HIRQ clear
        p.cmd(a, 0x7000, 0, 0x00FF, 0xFFFF)   # change directory: root
        a.li("r6", 0x200)
        a.call("waith")
        p.cmd(a, 0x7400, 0, 0, 3)             # read file 3 (BIG.DAT; 2 is the program)
        a.li("r1", VARS + 32)
        a("""
        mov     #0,r0
        mov.l   r0,@r1          ; sectors taken
        mov.l   r0,@(4,r1)      ; place in the bitmap""")

    def frame(p, a):
        a("        mov     #%d,r10" % p.SECTORS[p.level - 1])
        lp, out = a.lab("cdl"), a.lab("cdo")
        a.label(lp)
        p.cmd(a, 0x5100, 0, 0, 0)             # sectors in partition 0
        a("""
        tst     r4,r4
        bf      %s_g
        bra     %s
        nop
%s_g:""" % (lp, out, lp))
        p.cmd(a, 0x6300, 0, 0, 1)             # get then delete one sector
        # 1024 words into the bitmap, 4 sectors a 512x4... wrapping in 0x40000 bytes
        a.li("r1", VARS + 36)
        a("        mov.l   @r1,r2")
        a.li("r3", 0x25E00000)
        a("""
        add     r2,r3""")
        a.li("r0", 2048)
        a("""
        add     r0,r2""")
        a.li("r0", 0x3FFFF)
        a("""
        and     r0,r2
        mov.l   r2,@r1""")
        a.li("r5", 0x25818000)
        a.li("r2", 1024)
        w = a.lab("cdw")
        a.label(w)
        a("""
        mov.w   @r5,r0
        mov.w   r0,@r3
        dt      r2
        bf/s    %s
        add     #2,r3""" % w)
        p.cmd(a, 0x0600, 0, 0, 0)             # end the transfer
        # the whole file taken: read it again
        a.li("r1", VARS + 32)
        a("""
        mov.l   @r1,r0
        add     #1,r0
        mov.l   r0,@r1""")
        a.li("r2", p.FILE)
        more = a.lab("cdm")
        a("""
        cmp/ge  r2,r0
        bf      %s
        mov     #0,r0
        mov.l   r0,@r1""" % more)
        p.cmd(a, 0x7400, 0, 0, 3)
        a.label(more)
        a("""
        dt      r10
        bt      %s
        bra     %s
        nop""" % (out, lp))
        a.label(out)

    def code(p, a):
        a.label("cdcmd")
        a.li("r5", 0x25890018)
        a("""
        mov.w   r1,@r5
        add     #4,r5
        mov.w   r2,@r5
        add     #4,r5
        mov.w   r3,@r5
        add     #4,r5
        mov.w   r4,@r5""")
        a.li("r5", 0x25890008)
        a("""
cdc1:   mov.w   @r5,r0
        tst     #1,r0
        bt      cdc1
        mov     #-2,r0
        mov.w   r0,@r5          ; clear CMOK""")
        a.li("r5", 0x25890018)
        a("""
        mov.w   @r5,r1
        add     #4,r5
        mov.w   @r5,r2
        add     #4,r5
        mov.w   @r5,r3
        add     #4,r5
        mov.w   @r5,r4
        rts
        extu.w  r4,r4
waith:""")
        a.li("r5", 0x25890008)
        a("""
cdh1:   mov.w   @r5,r0
        and     r6,r0
        tst     r0,r0
        bt      cdh1
        mov     r6,r0
        not     r0,r0
        rts
        mov.w   r0,@r5""")
        a.pool()


class Stripes(Part):
    def init(p, a):
        poke16(a, 0x25F800AC, 0x8003)       # BKTAU: a colour per line, table at 0x7F000
        poke16(a, 0x25F800AE, 0xF800)

    def frame(p, a):
        lp = a.lab("st")
        a.li("r1", 0x25E7F000)
        a.li("r2", 224)
        a.li("r3", FRAME)
        a("        mov.l   @r3,r3")
        a.label(lp)
        a("""
        mov     r3,r0
        and     #31,r0
        mov.w   r0,@r1
        add     #2,r1
        add     #1,r3
        dt      r2
        bf      %s""" % lp)


# ---- the programs ----
NAMES = ["sprites", "polygons", "backgrounds", "twocpu", "interrupts", "latecode", "sound", "scu",
         "cdstream", "everything"]


def parts_of(name, level, check, tools):
    if name == "sprites": return [Sprites(level, check)]
    if name == "polygons": return [Polygons(level, check)]
    if name == "backgrounds": return [Backgrounds(level, check)]
    if name == "twocpu": return [TwoCpu(level, check)]
    if name == "interrupts": return [Interrupts(level, check)]
    if name == "latecode": return [LateCode(level, check, tools)]
    if name == "sound": return [Sound(level, check, tools)]
    if name == "scu": return [Scu(level, check)]
    if name == "cdstream": return [CdStream(level, check)]
    if name == "everything":
        # a racing game's frame, each part at level 2 (the level picks how big)
        l = max(1, level - 1)
        return [Polygons(l, check), Backgrounds(l, check, screens=True), TwoCpu(l, check), Sound(l, check, tools),
                CdStream(l, check)]
    raise SystemExit("unknown program " + name)


def generate(name, level, frames, tools):
    check = frames > 0
    parts = parts_of(name, level, check, tools)
    if name in ("twocpu", "latecode", "sound", "scu"):
        parts.append(Stripes(level, check))
    a = Asm()
    disc = " ".join(o for p in parts for o in p.disc)
    entries = ["h_vbl"] + (["h_hbl", "h_t0", "h_t1"] if any(isinstance(p, Interrupts) for p in parts) else [])
    if any(isinstance(p, TwoCpu) for p in parts):
        entries.append("slave_main")
    head = ["; TEST stress program %s level %d (plans/15-stress-tests.md), written by tests/stress/gen.py" % (name, level),
            "; DISC " + disc, "; ENTRY " + "\n; ENTRY ".join(entries)]
    if check:
        head.append("; EXPECT mem32[0x%08X]=%d" % (FRAME, frames))
        if name == "latecode":
            head.append("; RECOMP fallback=64")      # its modules are meant to run interpreted
    a.out = head
    a("        .base   0x06004000")
    a.label("start")
    a.li("r0", "vectors")
    a("""
        ldc     r0,vbr""")
    a.li("r1", 0xFFFFFEE0)
    a("""
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU""")
    a.li("r1", VBL)
    a("""
        mov     #0,r0
        mov.l   r0,@r1
        mov.l   r0,@(4,r1)""")
    tvmd = 0x8000
    for i, p in enumerate(parts):
        a.call("init%d" % i)
        if p.tvmd:
            tvmd = p.tvmd
    ims = 0xBFFF & ~1                      # V-blank IN
    for p in parts:
        for bit in (p.ims or []):
            ims &= ~(1 << bit)
    poke16(a, 0x25F80000, tvmd)
    a.li("r1", 0x25FE00A0)
    a.li("r0", "ims_value")
    a("""
        mov.l   @r0,r0
        mov.l   r0,@r1
        mov     #0,r0
        ldc     r0,sr""")
    a.label("mainloop")
    a.li("r1", VBL)
    a("""
        mov.l   @r1,r2
mwait:  mov.l   @r1,r0
        cmp/eq  r0,r2
        bt      mwait""")
    for i, p in enumerate(parts):
        a.call("frame%d" % i)
    a.li("r1", FRAME)
    a("""
        mov.l   @r1,r0
        add     #1,r0
        mov.l   r0,@r1""")
    if check:
        a.li("r2", frames)
        a("""
        cmp/ge  r2,r0
        bt      stop""")
    a("""
        bra     mainloop
        nop""")
    if check:
        a.label("stop")
        a.li("r1", 0x25FE00A0)
        a.li("r0", 0xBFFF)
        a("""
        mov.l   r0,@r1
        mov     #-16,r0
        ldc     r0,sr""")
        for i, p in enumerate(parts):
            if hasattr(p, "stop"):
                p.stop(a)
        a("        sleep")
    a.pool()
    a.label("h_vbl")
    a("""
        mov.l   r0,@-r15
        mov.l   r1,@-r15""")
    a.li("r1", VBL)
    a("""
        mov.l   @r1,r0
        add     #1,r0
        mov.l   r0,@r1""")
    a.li("r1", 0x25FE00A4)
    a("""
        mov     #-2,r0
        mov.l   r0,@r1
        mov.l   @r15+,r1
        mov.l   @r15+,r0
        rte
        nop""")
    a.pool()
    a("        .align  4")
    a.label("ims_value")
    a("        .long   0x%08X" % ims)
    for i, p in enumerate(parts):
        for kind, fn in (("init", p.init), ("frame", p.frame)):
            a.label("%s%d" % (kind, i))
            a("        sts.l   pr,@-r15")
            fn(a)
            a("""
        lds.l   @r15+,pr
        rts
        nop""")
            a.pool()
        p.code(a)
        a.pool()
    # the vectors of the interrupts
    a("        .align  4")
    a.label("vectors")
    vec = {0x40: "h_vbl"}
    if any(isinstance(p, Interrupts) for p in parts):
        vec.update({0x42: "h_hbl", 0x43: "h_t0", 0x44: "h_t1"})
    last = -1
    for n in sorted(vec):
        a("        .space  %d" % ((n - last - 1) * 4))
        a("        .long   %s" % vec[n])
        last = n
    a("        .space  %d" % ((0x7F - last) * 4))
    for p in parts:
        a("        .align  4")
        p.data(a)
    return "\n".join(a.out) + "\n"


def main():
    args = sys.argv[1:]
    frames, tools = 0, "build"
    pos = []
    i = 0
    while i < len(args):
        if args[i] == "--frames": frames = int(args[i + 1]); i += 2
        elif args[i] == "--tools": tools = args[i + 1]; i += 2
        else: pos.append(args[i]); i += 1
    name, level, out = pos[0], int(pos[1]), pos[2]
    text = generate(name, level, frames, tools)
    open(out, "w").write(text)


if __name__ == "__main__":
    main()
