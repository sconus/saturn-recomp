# Writes the accuracy measuring programs of step 18 (plans/18-accuracy.md).
#
#   python3 -I tests/accuracy/gen.py NAME OUT.s
#   python3 -I tests/accuracy/gen.py --list
#
# Each program measures one area of the machine with a stopwatch: the
# SH-2's free-running timer (FRT), started and read around the thing being
# measured. Measurement k leaves its raw number in mem32[RES + 4k]: FRT
# ticks for a time, the value itself for a counter or a flag. A header line
# per measurement says what it is and what real hardware gives:
#
#   ; MEASURE k|name|kind|div|n|k|rel|lo|hi|source|what
#
#   kind  loop:  ticks * div - (the empty loop) / (n * k) = cycles per body
#         event: ticks * div = cycles for the whole thing
#         value: the number read back
#   rel   another measurement's name: the result is shown as extra cycles
#         over that one (for example a slow memory read over a cached one)
#   lo-hi what real hardware gives; the source is named
#         (plans/18-sources.md has the numbers and where they come from)
#
# tests/harness/acctest.c runs a program and prints the table. Every
# program is original and written for this project.
import os, sys, importlib.util

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("waitgen", os.path.join(HERE, "..", "waits", "gen.py"))
wg = importlib.util.module_from_spec(spec)
spec.loader.exec_module(wg)
Asm, T = wg.Asm, wg.T


def jpool(a):
    """A literal pool in the middle of code, jumped over (now, at any size)."""
    if not a.lits:
        return
    sk = a.lab("over")
    a("bra     %s\nnop" % sk)
    a.pool()
    a.label(sk)

RES = 0x06080000
VAR = 0x06080800
BUF = 0x06090000            # 64 KB data buffer, cached addresses
FRT = 0xFFFFFE10
TVMD, EXTEN, TVSTAT, HCNT, VCNT = 0x25F80000, 0x25F80002, 0x25F80004, 0x25F80008, 0x25F8000A
SCU = 0x25FE0000
IMS, IST = SCU + 0xA0, SCU + 0xA4
VDP1R, VDP1V = 0x25D00000, 0x25C00000
N = 256                     # loop passes
K = 8                       # copies of the body in one pass

# the SH-2 clock in the 320-dot NTSC mode: 1708 cycles a line, 263 lines,
# 59.826 frames a second (VDP2 manual; Mednafen's master clock / 65)
SH2_HZ = 26874126
SMPC_CLK = SH2_HZ / 4000000.0


def smpc_cycles(clocks):
    return int(round(clocks * SMPC_CLK))


class Prog:
    def __init__(p, title, disc="", entries=(), extra=None):
        p.title, p.ms = title, []
        p.disc, p.entries, p.extra = disc, list(entries), extra

    def add(p, name, kind, code, lo, hi, source, what, div=8, k=K, rel="", setup=None, n=N, alias=0):
        p.ms.append(dict(name=name, kind=kind, code=code, setup=setup, lo=lo, hi=hi, source=source,
                         what=what, div=div, k=k, rel=rel, n=n, alias=alias))

    def loop(p, name, body, lo, hi, source, what, setup=None, rel="", k=K, n=N, alias=0):
        """alias: run the measurement's code at its address + alias (0x20000000: cache-through)"""
        p.add(name, "loop", body, lo, hi, source, what, setup=setup, rel=rel, k=k, n=n, alias=alias)

    def event(p, name, fn, lo, hi, source, what, div=8, setup=None):
        p.add(name, "event", fn, lo, hi, source, what, div=div, setup=setup, k=1)

    def value(p, name, fn, lo, hi, source, what):
        p.add(name, "value", fn, lo, hi, source, what, k=1)

    def text(p):
        a = Asm()
        ms = [dict(name="empty", kind="loop", code="", setup=None, lo=0, hi=0, source="-",
                   what="the loop alone (taken off the others)", div=8, k=K, rel="", n=N, alias=0)] + p.ms
        head = ["; TEST accuracy: %s (plans/18-accuracy.md), written by tests/accuracy/gen.py" % p.title,
                "; DISC " + p.disc,
                "; ENTRY h_rte", "; ENTRY sub_rts"] + ["; ENTRY " + e for e in p.entries] + [
                # every measurement finished (acctest compares the numbers)
                "; EXPECT mem32[0x%08X]=%d" % (VAR, len(ms))]
        # code run through a cache-through mirror (alias) has no recompiled
        # code at that address: the interpreter runs it, with its own fetch
        # timing (each such measurement's loop: 3 addresses)
        na = sum(1 for m in ms if m["alias"])
        if na:
            head.append("; RECOMP fallback=%d" % (3 * na))
        for i, m in enumerate(ms):
            head.append("; MEASURE %d|%s|%s|%d|%d|%d|%s|%s|%s|%s|%s" % (
                i, m["name"], m["kind"], m["div"], m["n"], m["k"], m["rel"], m["lo"], m["hi"],
                m["source"], m["what"]))
        a.out = head
        a("        .base   0x06004000")
        a.label("start")
        a.li("r0", "vectors")
        a("ldc     r0,vbr")
        a("mov     #-16,r0\nldc     r0,sr")          # every interrupt masked
        a.li("r1", IMS)
        a.li("r0", 0xBFFF)
        a("mov.l   r0,@r1")
        a.li("r1", 0xFFFFFE92)
        a("mov     #0x11,r0\nmov.b   r0,@r1")         # CCR: purge, cache on (4-way)
        a.li("r1", TVMD)
        a.li("r0", 0x8000)
        a("mov.w   r0,@r1")                           # display on, 320 x 224 NTSC
        a.li("r1", FRT + 7)
        a("mov     #0,r0\nmov.b   r0,@r1")            # TOCR
        for i, m in enumerate(ms):
            a.li("r0", "m%d" % i)
            if m["alias"]:
                a.li("r1", m["alias"])
                a("or      r1,r0")
            a("jsr     @r0\nnop")
            a.li("r1", RES + 4 * i)
            a("mov.l   r0,@r1")
            jpool(a) if a.since > 100 else None
        a.li("r1", VAR)
        a.li("r0", len(ms))
        a("mov.l   r0,@r1")
        a("mov     #-16,r0\nldc     r0,sr\nsleep")
        a.pool()

        for i, m in enumerate(ms):
            a.label("m%d" % i)
            a("sts.l   pr,@-r15")
            a("; %s" % m["name"])
            t = T(a, "m%d_x" % i)
            if m["setup"]:
                m["setup"](t)
                a.flush()
            if m["kind"] == "value":
                m["code"](t)                          # leaves the value in r0
                a.flush()
            else:
                cks = {8: 0, 32: 1, 128: 2}[m["div"]]
                if m["kind"] == "loop":
                    a.li("r13", m["n"])
                a.li("r14", FRT)
                a("mov     #%d,r0\nmov.b   r0,@(6,r14)" % cks)       # TCR: clock / div
                jpool(a)
                a("mov     #0,r0\nmov.b   r0,@(2,r14)\nmov.b   r0,@(3,r14)")   # FRC = 0
                big = m["kind"] == "loop" and m["code"].count("\n") * m["k"] > 100
                if big:
                    a.li("r11", "m%d_lp" % i)                 # too far for BF: jump back through r11
                    jpool(a)
                if m["kind"] == "loop":
                    lp = "m%d_lp" % i if big else a.lab("lp")
                    a.label(lp)
                    for _ in range(m["k"]):
                        if m["code"]:
                            nl = a.lab("n")       # "1f" / "1:" = the next instruction
                            a(m["code"].replace("1f", nl).replace("1:", nl + ":"))
                    if big:
                        out = a.lab("out")
                        a("dt      r13\nbt      %s\njmp     @r11\nnop" % out)
                        a.label(out)
                    else:
                        a("dt      r13\nbf      %s" % lp)
                else:
                    m["code"](t)
                    a.li("r14", FRT)
                a("mov.b   @(2,r14),r0\nextu.b  r0,r12\nmov.b   @(3,r14),r0\nextu.b  r0,r0\n"
                  "shll8   r12\nor      r12,r0")
            a.label("m%d_x" % i)
            a("lds.l   @r15+,pr\nrts\nnop")
            a.pool()

        a.label("h_rte")
        a("rte\nnop")
        a.label("sub_rts")
        a("rts\nnop")
        a("        .align  4")
        a.label("vectors")
        for v in range(128):
            a("        .long   h_rte")
        if p.extra:
            p.extra(a)
            a.pool()
        return "\n".join(a.out) + "\n"


SH = "SH7604"
MED = "Mednafen"

# ---------------------------------------------------------------- A1, A4

def sh2():
    p = Prog("SH-2 instructions, pipeline and the division unit (A1, A4)")
    hit = lambda t: t.a.li("r1", BUF)
    p.loop("nop", "nop", 1, 1, SH, "NOP")
    p.loop("add", "add     r1,r2", 1, 1, SH, "ADD Rm,Rn")
    p.loop("load", "mov.l   @r1,r2\nnop", 2, 2, SH, "a load from the cache, not used next", setup=hit)
    p.loop("load-use", "mov.l   @r1,r2\nadd     r2,r3", 3, 3, SH,
           "a load used by the next instruction (1 cycle stall)", setup=hit)
    p.loop("bt-taken", "sett\nbt      1f\n1:", 4, 4, SH, "SETT + BT taken (1 + 3)")
    p.loop("bt-not", "clrt\nbt      1f\n1:", 2, 2, SH, "CLRT + BT not taken (1 + 1)")
    p.loop("bts-taken", "sett\nbt/s    1f\nnop\n1:", 4, 4, SH, "SETT + BT/S taken + slot (1 + 2 + 1)")
    p.loop("bra", "bra     1f\nnop\n1:", 3, 3, SH, "BRA + slot (2 + 1)")
    p.loop("jsr-rts", "jsr     @r5\nnop", 6, 6, SH, "JSR + slot, RTS + slot (2+1+2+1)",
           setup=lambda t: t.a.li("r5", "sub_rts"))
    p.loop("trapa-rte", "trapa   #40", 13, 17, SH + " / " + MED,
           "TRAPA, then RTE + slot (8 + 4 + 1, plus the two stack writes' bus time)")
    p.loop("ldc-sr", "ldc     r2,sr", 1, 1, SH, "LDC Rm,SR", setup=lambda t: t.a("stc     sr,r2"))
    p.loop("ldcl-sr", "mov     r2,r1\nldc.l   @r1+,sr", 4, 4, SH, "MOV + LDC.L @Rm+,SR (1 + 3)",
           setup=lambda t: (t.w("l", VAR + 0x200, 0xF0), t.a.li("r2", VAR + 0x200)))
    p.loop("stcl-sr", "stc.l   sr,@-r1\nadd     #4,r1", 3, 5, SH + " / " + MED,
           "STC.L SR,@-Rn + ADD (2 + 1, plus the write)", setup=lambda t: t.a.li("r1", VAR + 0x300))
    p.loop("tas", "tas.b   @r1", 11, 15, SH + " / " + MED,
           "TAS.B @Rn on work RAM, always on the bus (4 + read 7 + write 2)",
           setup=lambda t: t.a.li("r1", 0x26080900))
    p.loop("tst-gbr", "tst.b   #1,@(r0,gbr)", 3, 3, SH, "TST.B #imm,@(R0,GBR), cached",
           setup=lambda t: (t.a.li("r0", VAR), t.a("ldc     r0,gbr\nmov     #0,r0")))
    p.loop("and-gbr", "and.b   #255,@(r0,gbr)", 3, 7, SH + " / " + MED,
           "AND.B #imm,@(R0,GBR) (3, plus the write going through)",
           setup=lambda t: (t.a.li("r0", VAR), t.a("ldc     r0,gbr\nmov     #0,r0")))
    p.loop("mull-spaced", "mul.l   r1,r2\nnop\nnop\nnop", 5, 5, SH, "MUL.L then 3 NOPs (2 + 3)")
    p.loop("mull-sts", "mul.l   r1,r2\nsts     macl,r3", 3, 5, SH,
           "MUL.L then STS MACL at once (2 + 1, up to 4 + 1)")
    p.loop("mull-mull", "mul.l   r1,r2\nmul.l   r1,r2", 4, 8, SH + " / " + MED,
           "two MUL.L back to back (each waits for the multiplier)")
    p.loop("mulsw-sts", "muls.w  r1,r2\nsts     macl,r3", 2, 4, SH, "MULS.W then STS MACL (1 + 1, up to 3 + 1)")
    p.loop("dmuls-sts", "dmuls.l r1,r2\nsts     mach,r3", 3, 5, SH, "DMULS.L then STS MACH (2 + 1, up to 4 + 1)")
    p.loop("macl", "mov     r3,r1\nmov     r3,r2\nmac.l   @r1+,@r2+", 4, 6, SH,
           "2 MOVs + MAC.L from the cache (1 + 1 + 2..4)", setup=lambda t: t.a.li("r3", BUF))
    p.loop("macw", "mov     r3,r1\nmov     r3,r2\nmac.w   @r1+,@r2+", 4, 5, SH,
           "2 MOVs + MAC.W from the cache (1 + 1 + 2..3)", setup=lambda t: t.a.li("r3", BUF))
    p.loop("div1", "div1    r1,r2", 1, 1, SH, "DIV1")

    def divsetup(dvsr):
        def f(t):
            t.a.li("r1", 0xFFFFFF00)
            t.a.li("r2", dvsr)
            t.a("mov.l   r2,@r1")
            t.a.li("r3", 1000000)
            t.a("mov     #0,r4")
        return f
    p.loop("divu32", "mov.l   r3,@(4,r1)\nmov.l   @(4,r1),r0", 40, 44, SH + " / " + MED,
           "DIVU 32/32: start, then read the result at once (waits 39)", setup=divsetup(7), k=4)
    p.loop("divu64", "mov.l   r4,@(16,r1)\nmov.l   r3,@(20,r1)\nmov.l   @(20,r1),r0", 41, 45, SH + " / " + MED,
           "DIVU 64/32: start, then read the result at once (waits 39)", setup=divsetup(7), k=4)
    p.loop("divu-zero", "mov.l   r3,@(4,r1)\nmov.l   @(4,r1),r0", 7, 10, SH + " / " + MED,
           "DIVU divide by zero: ends after 6", setup=divsetup(0), k=4)

    def ovf(t):
        a = t.a
        a.li("r1", 0xFFFFFF00)
        a("mov     #0,r0\nmov.l   r0,@(8,r1)\nmov.l   r0,@r1")   # DVCR = 0, DVSR = 0
        a.li("r0", 1234)
        a("mov.l   r0,@(4,r1)\nmov.l   @(8,r1),r0\nmov     #1,r2\nand     r2,r0")
    p.value("divu-ovf-flag", ovf, 1, 1, SH, "DVCR overflow flag after dividing by zero")
    return p

# ---------------------------------------------------------------- A2, A3

def memory():
    p = Prog("memory speed and the cache (A2, A3)")
    hitc = lambda t: t.a.li("r1", BUF)
    p.loop("cached-rd-w", "mov.w   @r1,r2\nnop", 2, 2, SH, "word read, cache hit", setup=hitc)
    p.loop("cached-rd-l", "mov.l   @r1,r2\nnop", 2, 2, SH, "long read, cache hit", setup=hitc)
    p.loop("cached-wr-l", "mov.l   r0,@r1\nnop", 2, 5, MED, "long write to cached high work RAM (goes through)",
           setup=hitc)
    reads = [  # name, address, size, lo, hi (extra over a cached read)
        ("hwram", 0x26090000, "l", 7, 8),
        ("lwram", 0x20280000, "w", 7, 8),
        ("lwram", 0x20280000, "l", 14, 15),
        ("bios", 0x20000100, "w", 8, 9),
        ("bios", 0x20000100, "l", 16, 17),
        ("backup", 0x20180001, "b", 8, 9),
        ("smpc", 0x20100063, "b", 0, 1),
        ("cdblock", 0x25890008, "w", 16, 17),
        ("sound", 0x25A70000, "w", 48, 49),
        ("vdp1-vram", 0x25C70000, "w", 28, 29),
        ("vdp2-vram", 0x25E70000, "w", 40, 41),
        ("vdp2-vram", 0x25E70000, "l", 40, 41),
        ("vdp2-reg", TVSTAT, "w", 40, 41),
        ("scu-reg", IST, "l", 8, 9),
    ]
    for nm, addr, sz, lo, hi in reads:
        rel = "cached-rd-l" if sz == "l" else "cached-rd-w"
        p.loop("rd-%s-%s" % (nm, sz), "mov.%s   @r1,r2\nnop" % sz, lo, hi, MED,
               "%s read, %s" % ({"b": "byte", "w": "word", "l": "long"}[sz], nm),
               setup=(lambda ad: lambda t: t.a.li("r1", ad))(addr), rel=rel)
    writes = [  # name, address, size, lo, hi (extra over a cached write)
        ("hwram", 0x26090000, "l", 0, 3),
        ("lwram", 0x20280000, "w", 6, 8),
        ("lwram", 0x20280000, "l", 13, 15),
        ("sound", 0x25A70000, "w", 16, 19),
        ("vdp1-vram", 0x25C70000, "w", 8, 11),
        ("vdp2-vram", 0x25E70000, "w", 2, 5),
        ("vdp2-vram", 0x25E70000, "l", 3, 6),
        ("scu-ims", IMS, "l", 2, 5),
    ]
    for nm, addr, sz, lo, hi in writes:
        def st(ad, nm=nm):
            def f(t):
                t.a.li("r1", ad)
                t.a.li("r0", 0xBFFF if nm == "scu-ims" else 0)
            return f
        p.loop("wr-%s-%s" % (nm, sz), "mov.%s   r0,@r1\nnop" % sz, lo, hi, MED,
               "%s writes one after another, %s" % ({"w": "word", "l": "long"}[sz], nm),
               setup=st(addr), rel="cached-wr-l")
    # instruction fetches (plans/18): the SH-2 fetches 32 bits at a time;
    # past the cache each fetch costs the area's read wait, and code
    # through the cache fills a line on a miss (Mednafen)
    p.loop("fetch-through", "nop\n" * 64, 64 * 4.3, 64 * 4.8, MED,
           "64 NOPs run from cache-through high work RAM (1 + 7 per two)", k=1, n=32, alias=0x20000000)
    p.loop("fetch-miss", "nop\n" * 4096, 4096 * 2.1, 4096 * 2.4, MED,
           "4096 NOPs (8 KB) through the cache: every line misses (1 + about 10 per eight)", k=2, n=2)
    p.loop("fetch-hit", "nop\n" * 512, 512 * 0.95, 512 * 1.1, SH, "512 NOPs (1 KB), in the cache after the first pass",
           k=1, n=16)
    # the cache
    p.loop("line-hit", "mov.l   @r1,r2\nadd     r3,r1", 2, 2, SH, "read + ADD, the same line every time",
           setup=lambda t: (t.a.li("r1", BUF), t.a("mov     #0,r3")))
    p.loop("line-miss", "mov.l   @r1,r2\nadd     r3,r1", 7, 10, MED,
           "read + ADD, a new 16-byte line every time: the line fill", rel="line-hit",
           setup=lambda t: (t.a("mov     #-16,r0\nldc     r0,sr"),
                            t.a.li("r1", 0xFFFFFE92), t.a("mov     #0x11,r0\nmov.b   r0,@r1"),
                            t.a.li("r1", BUF), t.a("mov     #16,r3")))

    def stale(purge):
        def f(t):
            a = t.a
            t.w("l", 0x26088000, 0x1111)                  # through: memory = 0x1111
            a.li("r1", 0xFFFFFE92)
            a("mov     #0x11,r0\nmov.b   r0,@r1")
            t.r("l", 0x06088000, "r2")                    # cached read fills the line
            t.w("l", 0x26088000, 0x2222)                  # through: the cache keeps 0x1111
            if purge:
                a.li("r1", 0xFFFFFE92)
                a("mov     #0x11,r0\nmov.b   r0,@r1")
            t.r("l", 0x06088000, "r0")
        return f
    p.value("cache-stale", stale(False), 0x1111, 0x1111, SH,
            "cached read after a write to the cache-through address (stale)")
    p.value("cache-purged", stale(True), 0x2222, 0x2222, SH, "the same after a purge (new value)")

    def twoway(t):
        a = t.a
        a.li("r1", 0xFFFFFE92)
        a("mov     #0x19,r0\nmov.b   r0,@r1")             # purge, two-way, cache on
        t.w("l", 0xC0000C00, 0x5A5A1234)                  # ways 2-3 as RAM
        t.r("l", 0xC0000C00, "r3")
        a.li("r1", 0xFFFFFE92)
        a("mov     #0x11,r0\nmov.b   r0,@r1")
        a("mov     r3,r0")
    p.value("twoway-ram", twoway, 0x5A5A1234, 0x5A5A1234, SH, "two-way mode: the cache RAM keeps a value")
    return p

# ---------------------------------------------------------------- A5

def vdp1():
    p = Prog("VDP1 drawing time (A5)")

    def cmd(t, i, ctrl, pmod=0, colr=0, srca=0, size=0, pts=()):
        base = VDP1V + 32 * i
        t.w("w", base + 0, ctrl)
        t.w("w", base + 2, 0)
        t.w("w", base + 4, pmod)
        t.w("w", base + 6, colr)
        t.w("w", base + 8, srca)
        t.w("w", base + 10, size)
        for j, v in enumerate(pts):
            t.w("w", base + 12 + 2 * j, v & 0xFFFF)

    def draw(ctrl, pmod=0, colr=0, srca=0, size=0, pts=()):
        def setup(t):
            t.w("w", VDP1R + 4, 0)               # PTMR: idle
            t.w("w", VDP1R + 0, 0)               # TVMR: 16-bit
            t.w("w", VDP1R + 2, 0)               # FBCR
            cmd(t, 0, 0x0009, pts=(0, 0, 0, 0, 319, 223))     # system clip
            cmd(t, 1, 0x000A, pts=(0, 0))                     # local coordinates
            cmd(t, 2, ctrl, pmod, colr, srca, size, pts)
            cmd(t, 3, 0x8000)                                 # end
            t.r("w", VDP1R + 0x10, "r2")                      # EDSR read (clears nothing)

        def run(t):
            t.w("w", VDP1R + 4, 1)               # PTMR: draw now
            t.poll("w", VDP1R + 0x10, 2, "set", 1, limit=2000000)
        return setup, run

    def est(lines, dots, per_dot=1.0, line_cost=12, extra=0):
        return 4 * 16 + extra + lines * (line_cost + dots * per_dot * 1.1875)

    tex = dict(srca=0x2000, size=(8 << 8) | 64)
    sets = [
        ("sprite-64", draw(0x0000, 0x00E8, pts=(16, 16), **tex), est(64, 64), "normal sprite 64x64, 16-bit colour"),
        ("sprite-64-pcd", draw(0x0000, 0x08E8, pts=(16, 16), **tex), est(64, 64, line_cost=8),
         "the same with pre-clipping off"),
        ("scaled-128", draw(0x0001, 0x00E8, pts=(16, 16, 0, 0, 143, 143), **tex), est(128, 128),
         "64x64 sprite scaled to 128x128"),
        ("polygon-64", draw(0x0004, 0x00C0, colr=0x801F, pts=(16, 16, 79, 16, 79, 79, 16, 79)), est(64, 64),
         "polygon 64x64"),
        ("polygon-half", draw(0x0004, 0x00C3, colr=0x801F, pts=(16, 16, 79, 16, 79, 79, 16, 79)),
         est(64, 64, per_dot=6), "polygon 64x64, half-transparent"),
        ("polygon-msb", draw(0x0004, 0x80C0, colr=0x801F, pts=(16, 16, 79, 16, 79, 79, 16, 79)),
         est(64, 64, per_dot=6), "polygon 64x64, MSB on"),
        ("line-100", draw(0x0006, 0x00C0, colr=0x801F, pts=(0, 100, 99, 100)), 4 * 16 + 1 + 12 + 100 * 1.1875,
         "line, 100 dots"),
    ]
    for nm, (setup, run), e, what in sets:
        p.event(nm, run, int(e * 0.9), int(e * 1.1 + 40), MED + " (approximate)", what, setup=setup)
    return p

# ---------------------------------------------------------------- A7, A9, A10

def video_scu_smpc():
    p = Prog("VDP2 timing, SCU and SMPC (A7, A9, A10)")

    def sync(t, bit, state):
        t.poll("w", TVSTAT, bit, state, 1, limit=2000000)

    def frame(t):
        sync(t, 8, "clear")
        sync(t, 8, "set")
    p.event("frame-320", frame, 449204 - 64, 449204 + 64, "VDP2 manual", "cycles in a frame, 320 x 224 NTSC (263 x 1708)",
            div=32, setup=lambda t: (sync(t, 8, "clear"), sync(t, 8, "set")))

    def lines100(t):
        a = t.a
        a.li("r9", 100)
        lp, out = a.lab("ln"), a.lab("lnx")
        a.label(lp)
        sync(t, 4, "clear")
        sync(t, 4, "set")
        a("dt      r9\nbt      %s\nbra     %s\nnop" % (out, lp))
        a.label(out)
    # An edge is seen up to a poll turn late (VDP2 read 40 + about 8), and
    # the code from the edge to the timer runs with a cold cache at the
    # start and a warm one at the end: about +/- 100 cycles in all, so 100
    # lines are timed (one dot more or less per line is 400).
    SLACK = 100
    p.event("lines-320", lines100, 170800 - SLACK, 170800 + SLACK, "VDP2 manual", "100 lines, 320 mode (1708 each)",
            setup=lambda t: (sync(t, 8, "clear"), sync(t, 4, "clear"), sync(t, 4, "set")))

    def mode352(t):
        t.w("w", TVMD, 0x8001)
        sync(t, 8, "clear")
        sync(t, 8, "set")
        sync(t, 8, "clear")
        sync(t, 4, "clear")
        sync(t, 4, "set")
    def back320(t):
        t.w("w", TVMD, 0x8000)
        sync(t, 8, "clear")
        sync(t, 8, "set")
        sync(t, 8, "clear")
    p.event("lines-352", lines100, 182000 - SLACK, 182000 + SLACK, "VDP2 manual", "100 lines, 352 mode (1820 each)",
            setup=mode352)
    p.value("tvmd-back", lambda t: (back320(t), t.r("w", TVMD, "r0")), 0x8000, 0x8000, "-", "320 mode again")

    def latch_read(reg):
        def f(t):
            t.r("w", EXTEN, "r2")              # reading EXTEN latches H and V
            t.r("w", reg, "r0")
        return f

    def vb_start(t):
        sync(t, 8, "clear")
        sync(t, 8, "set")
        latch_read(VCNT)(t)
    p.value("vcnt-vblank-in", vb_start, 224, 224, "VDP2 manual / " + MED, "VCNT when V-blank starts")

    def vb_end(t):
        sync(t, 8, "set")
        sync(t, 8, "clear")
        latch_read(VCNT)(t)
    p.value("vcnt-vblank-out", vb_end, 0, 0, MED, "VCNT when the TVSTAT V-blank bit clears (the new frame, line 0)")

    def vbout_irq(t):
        sync(t, 8, "set")
        t.w("l", IST, 0)
        t.poll("l", IST, 2, "set", 1, limit=2000000)     # the SCU's V-blank OUT
        latch_read(VCNT)(t)
    p.value("vcnt-at-vbout", vbout_irq, 0x1FF, 0x1FF, MED,
            "VCNT when the SCU sees V-blank OUT (line 262, read as 0x1FF after the jump)")

    def hb_start(t):
        sync(t, 8, "clear")
        sync(t, 4, "clear")
        sync(t, 4, "set")
        latch_read(HCNT)(t)
    # dot 320 x 2, plus the time between H-blank starting and the latch:
    # the polling read that sees it (up to one pass, a VDP2 read costs 40)
    # and the read of EXTEN, about 46-90 cycles = 11-23 dots
    p.value("hcnt-hblank-in", hb_start, 662, 686, "VDP2 manual / " + MED,
            "HCNT when H-blank is seen (dot 320 x 2, plus 11-23 dots of polling)")

    # SCU timer 0: compare 100, counted per line from V-blank OUT
    def t0(t):
        t.w("l", SCU + 0x90, 100)              # T0C
        t.w("l", SCU + 0x98, 1)                # T1MD: timers on
        sync(t, 8, "set")
        sync(t, 8, "clear")
        t.w("l", IST, 0)
        t.poll("l", IST, 8, "set", 1, limit=2000000)
        latch_read(VCNT)(t)
        t.a("mov     r0,r9")
        t.w("l", SCU + 0x98, 0)
        t.a("mov     r9,r0")
    p.value("timer0-line", t0, 98, 98, MED, "VCNT when timer 0 (compare 100) fires")

    # SCU DSP: 200 NOPs and END
    def dsp_setup(t):
        a = t.a
        t.w("l", SCU + 0x80, 0x8000)          # PPAF: LE, PC 0
        a.li("r1", SCU + 0x84)
        a("mov     #0,r0")
        a.li("r2", 200)
        lp = a.lab("dl")
        a.label(lp)
        a("mov.l   r0,@r1\ndt      r2\nbf      %s" % lp)
        a.li("r0", 0xF0000000)
        a("mov.l   r0,@r1")
        t.w("l", SCU + 0x80, 0x8000)

    def dsp_run(t):
        t.w("l", SCU + 0x80, 0x10000)         # EX
        t.poll("l", SCU + 0x80, 0x10000, "clear", 1)
    p.event("dsp-201", dsp_run, 402, 402 + 60, MED, "DSP: 200 NOPs + END (2 cycles each)", setup=dsp_setup)

    # SCU DMA level 0 from work RAM to the B-bus
    def dma(dst, count):
        def setup(t):
            t.w("l", SCU + 0x00, BUF)
            t.w("l", SCU + 0x04, dst)
            t.w("l", SCU + 0x08, count)
            t.w("l", SCU + 0x0C, 0x0101)
            t.w("l", SCU + 0x14, 7)
            t.w("l", IST, 0)

        def run(t):
            t.w("l", SCU + 0x10, 0x0101)
            t.poll("l", IST, 0x800, "set", 1, limit=2000000)
        return setup, run
    s, r = dma(0x05E60000, 8192)
    p.event("dma-vdp2-8k", r, 4096, 8192 + 100, MED + " (approximate)",
            "SCU DMA, 8 KB work RAM to VDP2 VRAM (about 1 per 16-bit word written)", setup=s)
    s, r = dma(0x05A70000, 1024)
    p.event("dma-sound-1k", r, 512 * 13, 512 * 13 + 1000, MED + " (approximate)",
            "SCU DMA, 1 KB work RAM to sound RAM (13 per 16-bit word)", setup=s)

    # SMPC command times, from the command write to SF going back to 0
    def smpc(cmd, iregs):
        def setup(t):
            sync(t, 8, "set")
            sync(t, 8, "clear")
            t.poll("b", 0x20100063, 1, "clear", 1)
            t.w("b", 0x20100063, 1)
            for i, v in sorted(iregs.items()):
                t.w("b", 0x20100001 + 2 * i, v)

        def run(t):
            t.w("b", 0x2010001F, cmd)
            t.poll("b", 0x20100063, 1, "clear", 1, limit=2000000)
        return setup, run
    for nm, cmd, ir, clocks in (("resenab", 0x19, {}, 92), ("setsmem", 0x17, {0: 0, 1: 0, 2: 0, 3: 0}, 326),
                                ("intback-status", 0x10, {0: 1, 1: 0, 2: 0xF0}, 1044)):
        s, r = smpc(cmd, ir)
        c = smpc_cycles(clocks)
        p.event("smpc-" + nm, r, int(c * 0.95), int(c * 1.05) + 100, MED,
                "SMPC %s: %d SMPC clocks at 4 MHz" % (nm.upper(), clocks), setup=s, div=8)
    return p


# ---------------------------------------------------------------- A3, A4, A10

SRAM = 0x25A00000
SCSP = 0x25B00000
M68K_HZ = 11289600          # 256 clocks a sample at 44100 Hz (SCSP manual)
SAMPLE = SH2_HZ / 44100.0   # SH-2 cycles a sample
SBOX = 0x26080900           # cache-through: the slave's mailbox
SX = 0x06090400             # the value both CPUs cache (BUF + 0x400)

# The 68000 waits for a token at 0x1004, counts DBRA 10000 times, then
# writes the token to 0x1008 (68000 manual: DBRA 10 taken, 14 at the end).
M68K = """        .base   0
        .long   $7fff0
        .long   start
        .org    $400
start:  move.w  #$5a5a,$1000.w
wait:   move.w  $1004.w,d1
        beq.s   wait
        move.w  #9999,d0
lp:     dbra    d0,lp
        move.w  d1,$1008.w
done:   bra.s   done
"""

# the slave: cache on, then jobs from the mailbox: 1 = read SX (cached),
# 2 = purge the cache and read SX; the value goes to +8, the job back to +4
def slave_code(a):
    a.label("slave_main")
    a.li("r1", 0xFFFFFE92)
    a("mov     #0x11,r0\nmov.b   r0,@r1          ; CCR: purge, cache on")
    a.li("r10", SBOX)
    a.li("r11", SX)
    a.li("r12", 0xFFFFFE92)
    a("mov     #1,r0\nmov.l   r0,@(12,r10)    ; alive")
    a.label("s_loop")
    a("mov.l   @r10,r0\nmov.l   @(4,r10),r1\ncmp/eq  r0,r1\nbt      s_loop")
    a("cmp/eq  #2,r0\nbf      s_read\nmov     #0x11,r2\nmov.b   r2,@r12         ; purge")
    a.label("s_read")
    a("mov.l   @r11,r2\nmov.l   r2,@(8,r10)\nbra     s_loop\nmov.l   r0,@(4,r10)")


def sound_irq(tools="build"):
    prog = wg.assemble(tools, M68K, "s68", "m68kasm")

    def extra(a):
        a.label("h_div")                             # DIVU overflow: clear OVF, keep OVFIE
        a("mov.l   r9,@r8\nrte\nnop")
        slave_code(a)
        a.pool()                                     # its literals before the 68000 program
        a("        .align  4")
        a.label("m68k")
        wg.words(a, prog)

    p = Prog("68000, SCSP timer, interrupt entry, the two CPUs' caches (A3, A4, A10)",
             disc="stacks=0x06003000", entries=("h_div", "slave_main"), extra=extra)

    # A10: the 68000's clock and DBRA
    def m68k_setup(t):
        wg.snd_load(t, len(prog))
        t.poll("w", SRAM + 0x1000, 0xFFFF, "eq", 1, val=0x5A5A, limit=2000000)

    def m68k_run(t):
        t.w("w", SRAM + 0x1004, 1)
        t.poll("w", SRAM + 0x1008, 0xFFFF, "eq", 2, val=1, limit=2000000)
    r = SH2_HZ / M68K_HZ
    lo, hi = (8 + 9999 * 10 + 14 + 12) * r, (22 + 8 + 9999 * 10 + 14 + 12) * r
    p.event("m68k-dbra", m68k_run, int(lo) - 16, int(hi) + 120, "68000 manual, SCSP clock",
            "the 68000 runs DBRA 10000 times (100,034 68000 clocks at 11.29 MHz; no sound RAM waits)", setup=m68k_setup)

    # A10: SCSP timer B from the start value 0: its interrupt bit comes when
    # the count becomes 0xFF, 255 counts (SCSP manual, table 4.30); the
    # prescaler restarts at the write, the first sample boundary is up to
    # one sample away
    def timer(prescale):
        def setup(t):
            t.w("w", SCSP + 0x42E, 0x0080)            # MCIRE: clear timer B's pending bit
        def run(t):
            t.w("w", SCSP + 0x41A, prescale << 8)    # TIMB: prescale, start count 0
            t.poll("w", SCSP + 0x42C, 0x80, "set", 2, limit=2000000)
        return setup, run
    for pre in (0, 1):
        s_, r_ = timer(pre)
        n = 255 << pre
        p.event("scsp-timer-b-%d" % (1 << pre), r_, int((n - 1) * SAMPLE) - 16, int(n * SAMPLE) + 120,
                "SCSP manual", "SCSP timer B, prescale %d: 255 counts of %d sample(s), from a write between two samples"
                % (1 << pre, 1 << pre), setup=s_)

    # A4: interrupt entry, from a division by zero (overflow after 6 cycles)
    # to the handler, and back; the same loop without the interrupt is taken off
    def div_setup(ovfie):
        def f(t):
            a = t.a
            t.w("l", 0xFFFFFF00, 0)                   # DVSR = 0: every division overflows
            t.w("l", 0xFFFFFF0C, 0x60)                # VCRDIV: vector 0x60
            a.li("r1", "vectors")
            a.li("r0", "h_div")
            a("mov     r1,r2")
            a.li("r3", 0x60 * 4)
            a("add     r3,r2\nmov.l   r0,@r2")
            t.w("w", 0xFFFFFEE2, 0xF000)              # IPRA: division unit level 15
            t.w("l", 0xFFFFFF08, 2 if ovfie else 0)   # DVCR: OVFIE
            a.li("r8", 0xFFFFFF08)
            a.li("r9", 2)
            a.li("r1", 0xFFFFFF04)                    # DVDNT: a write starts a division
            a("mov     #0,r0\nldc     r0,sr")          # interrupts on
        return f
    body = "mov.l   r2,@r1\n" + "nop\n" * 9 + "nop"
    p.loop("div-no-irq", body, 11, 11, SH, "division start + 10 NOPs, no interrupt", setup=div_setup(False), k=1)
    p.loop("irq-entry", body, 19, 35, SH + " + " + MED, "the same with the division's interrupt: entry 13 + handler 6 (SH7604) + stack writes, vector read (Mednafen)",
           setup=div_setup(True), rel="div-no-irq", k=1)

    # A3: the CPUs' caches do not see each other
    def slave_up(t):
        a = t.a
        a("mov     #-16,r0\nldc     r0,sr")          # masked again (after the division)
        t.w("l", 0xFFFFFF08, 0)                       # DVCR: no interrupt
        for off in (0, 4, 8, 12):
            t.w("l", SBOX + off, 0)
        t.w("l", SX | 0x20000000, 0x1111)
        t.r("l", 0x06000310, "r8")                    # SYS_SETSINT
        a.li("r4", 0x94)
        a.li("r5", "slave_main")
        a("stc     vbr,r9")
        a.li("r0", 0x06000000)
        a("ldc     r0,vbr\njsr     @r8\nnop\nldc     r9,vbr")
        t.smpc(0x02, 2)                              # SSHON
        t.poll("l", SBOX + 12, 0xFFFF, "set", 3, limit=2000000)

    def job(n):
        def f(t):
            t.w("l", SBOX, n)
            t.poll("l", SBOX + 4, 0xFFFFFFFF, "eq", 4, val=n, limit=2000000)
            t.r("l", SBOX + 8)
        return f

    def first(t):
        slave_up(t)
        job(1)(t)

    def second(t):
        t.w("l", SX, 0x2222)                          # the master writes (through its cache)
        job(3)(t)

    p.value("slave-reads", first, 0x1111, 0x1111, SH, "the slave reads the value into its cache")
    p.value("slave-stale", second, 0x1111, 0x1111, SH, "the master writes a new value: the slave's cache still has the old one")
    def last(t):
        job(2)(t)
        t.a("mov     r0,r8")
        t.smpc(0x03, 5)                               # SSHOFF: the slave stops, the program can end
        t.a("mov     r8,r0")
    p.value("slave-purged", last, 0x2222, 0x2222, SH, "after the slave purges its cache it reads the new value")
    return p


PROGS = {"sh2": sh2, "memory": memory, "vdp1": vdp1, "video": video_scu_smpc, "sound": sound_irq}

if __name__ == "__main__":
    if sys.argv[1:] == ["--list"]:
        print(" ".join(PROGS))
        sys.exit(0)
    name, out = sys.argv[1], sys.argv[2]
    open(out, "w").write(PROGS[name]().text())
