# Writes the hardware-wait programs of step 17 (plans/17-hardware-waits.md).
#
#   python3 -I tests/waits/gen.py NAME OUT.s [--tools DIR]
#   python3 -I tests/waits/gen.py --list
#
# Each program waits on one part of the machine in the ways games do
# (polling a flag, waiting for the interrupt, both CPUs waiting) and every
# wait has a time limit, so a wait that never ends gives a result instead
# of a hang. Test k leaves its result in mem32[RES + 4k]: 1 = passed,
# anything else = the number of the check that failed. The program then
# shows one band per test on the back screen (green passed, red failed)
# and sleeps with every interrupt masked; the EXPECT lines ask for 1 in
# every result word, so the disc harness checks it in the interpreter and
# in the recompiled code.
#
# What a test expects comes from Sega's hardware manuals; where they are
# silent, from Mednafen (Saturn) and Yabause, named at the test.
#
# --tools is the folder with m68kasm (the sound program's 68000 side).
# Every program is original and written for this project.
import os, subprocess, sys, tempfile

RES = 0x06080000          # result words
CNT = 0x06080400          # interrupt counts, one long per vector number
VAR = 0x06080800          # test variables
NMI_SR = VAR + 8          # SR inside the NMI handler
BUF = 0x06090000          # data buffers (64 KB)
BUF2 = 0x060A0000         # a second buffer (64 KB)

SCU = 0x25FE0000
IMS, IST = SCU + 0xA0, SCU + 0xA4
TVSTAT, TVMD = 0x25F80004, 0x25F80000
SMPC_SF, SMPC_COM, SMPC_SR = 0x20100063, 0x2010001F, 0x20100061
CD_HIRQ, CD_MASK, CD_CR = 0x25890008, 0x2589000C, 0x25890018

GREEN, RED, GREY = 0x03E0, 0x001F, 0x4210


class Asm:
    def __init__(a):
        a.out, a.lits, a.n, a.since = [], [], 0, 0

    def __call__(a, text):
        for line in text.split("\n"):
            s = line.strip()
            if not s:
                continue
            if s.endswith(":") and " " not in s:
                a.out.append(s)
            elif ":" in s.split(";")[0] and not s.startswith(";"):
                a.out.append(s)           # "label: instruction"
                a.since += 1
            else:
                a.out.append("        " + s)
                if not s.startswith(";") and not s.startswith("."):
                    a.since += 1

    def label(a, name):
        a.out.append(name + ":")

    def li(a, reg, val):
        if isinstance(val, int) and -128 <= val <= 127:
            a("mov     #%d,%s" % (val, reg))
            return
        a.n += 1
        name = "lit%d" % a.n
        a.out.append("        mov.l   %s,%s" % (name, reg))
        a.since += 1
        a.lits.append((name, val))

    def pool(a):
        a.since = 0
        if not a.lits:
            return
        a.out.append("        .align  4")
        for name, val in a.lits:
            a.out.append("%s: .long   %s" % (name, val if isinstance(val, str) else "0x%08X" % (val & 0xFFFFFFFF)))
        a.lits = []

    def flush(a):
        """A literal pool in the middle of code, jumped over."""
        if a.since < 150 or not a.lits:
            return
        sk = a.lab("over")
        a("bra     %s\nnop" % sk)
        a.pool()
        a.label(sk)

    def lab(a, base):
        a.n += 1
        return "%s_%d" % (base, a.n)


class T:
    """Helpers for one test; failures jump to the test's exit with a code."""

    def __init__(t, a, exit_label):
        t.a, t.exit = a, exit_label

    def fail(t, code):
        t.a("mov     #%d,r0\nbra     %s\nnop" % (code, t.exit))

    # ---- memory ----
    def w(t, size, addr, val):
        a = t.a
        a.flush()
        a.li("r1", addr)
        a.li("r0", val)
        a("mov.%s   r0,@r1" % size)

    def r(t, size, addr, reg="r0"):
        """reg = the value, zero-extended"""
        a = t.a
        a.flush()
        a.li("r1", addr)
        a("mov.%s   @r1,%s" % (size, reg))
        if size == "b":
            a("extu.b  %s,%s" % (reg, reg))
        elif size == "w":
            a("extu.w  %s,%s" % (reg, reg))

    def check(t, size, addr, val, code):
        t.r(size, addr, "r2")
        t.check_reg("r2", val, code)

    def check_reg(t, reg, val, code, mask=None):
        a = t.a
        if mask is not None:
            a.li("r3", mask)
            a("and     r3,%s" % reg)
        a.li("r3", val)
        ok = a.lab("ok")
        a("cmp/eq  r3,%s\nbt      %s" % (reg, ok))
        t.fail(code)
        a.label(ok)

    def poll(t, size, addr, mask, mode, code, limit=400000, val=0):
        """Wait until (mem & mask) is non-zero (mode "set"), zero ("clear")
        or equal to val ("eq"), at most limit passes."""
        a = t.a
        a.flush()
        a.li("r4", addr)
        a.li("r5", mask)
        a.li("r6", limit)
        if mode == "eq":
            a.li("r7", val)
        lp, ok = a.lab("poll"), a.lab("ok")
        a.label(lp)
        a("mov.%s   @r4,r0\nand     r5,r0" % size)
        if mode == "set":
            a("tst     r0,r0\nbf      %s" % ok)
        elif mode == "clear":
            a("tst     r0,r0\nbt      %s" % ok)
        else:
            a("cmp/eq  r7,r0\nbt      %s" % ok)
        a("dt      r6\nbf      %s" % lp)
        t.fail(code)
        a.label(ok)

    def wait_cnt(t, vec, n, code, limit=400000):
        a = t.a
        a.flush()
        a.li("r4", CNT + 4 * vec)
        a.li("r6", limit)
        a.li("r7", n)
        lp, ok = a.lab("wc"), a.lab("ok")
        a.label(lp)
        a("mov.l   @r4,r0\ncmp/ge  r7,r0\nbt      %s\ndt      r6\nbf      %s" % (ok, lp))
        t.fail(code)
        a.label(ok)

    def zero_cnt(t, *vecs):
        for v in vecs:
            t.w("l", CNT + 4 * v, 0)

    def check_cnt(t, vec, lo, hi, code):
        """lo <= count <= hi"""
        a = t.a
        t.r("l", CNT + 4 * vec, "r2")
        a.li("r3", lo)
        bad = a.lab("bad")
        ok = a.lab("ok")
        a("cmp/ge  r3,r2\nbf      %s" % bad)
        a.li("r3", hi)
        a("cmp/gt  r3,r2\nbf      %s" % ok)
        a.label(bad)
        t.fail(code)
        a.label(ok)

    # ---- the SH-2 ----
    def sr(t, v):
        t.a("mov     #%d,r0\nldc     r0,sr" % v)

    def ims(t, bits):
        """unmask the SCU sources in bits"""
        t.w("l", IMS, 0xBFFF & ~bits)

    def vblanks(t, n, code):
        for _ in range(n):
            t.poll("w", TVSTAT, 8, "clear", code)
            t.poll("w", TVSTAT, 8, "set", code)

    def call(t, label):
        a = t.a
        a.li("r0", label)
        a("jsr     @r0\nnop")

    # ---- SMPC ----
    def smpc(t, cmd, code, iregs=None, wait=True):
        t.poll("b", SMPC_SF, 1, "clear", code)
        t.w("b", SMPC_SF, 1)
        for i, v in sorted((iregs or {}).items()):
            t.w("b", 0x20100001 + 2 * i, v)
        t.w("b", SMPC_COM, cmd)
        if wait:
            t.poll("b", SMPC_SF, 1, "clear", code)

    # ---- CD block ----
    def cd(t, cr, code, flags=0, limit=400000):
        """Send a command (four words); wait for CMOK and for any of
        flags; leave CR1-CR4 in r8-r11."""
        a = t.a
        t.w("w", CD_HIRQ, 0xFFFF & ~(0x0001 | flags))
        for i, v in enumerate(cr):
            t.w("w", CD_CR + 4 * i, v)
        t.poll("w", CD_HIRQ, 1, "set", code, limit)
        for i, reg in enumerate(("r8", "r9", "r10", "r11")):
            t.r("w", CD_CR + 4 * i, reg)
        if flags:
            t.poll("w", CD_HIRQ, flags, "set", code, limit)


def assemble(tools, text, ext, tool):
    with tempfile.TemporaryDirectory() as d:
        s, b = os.path.join(d, "m." + ext), os.path.join(d, "m.bin")
        open(s, "w").write(text)
        subprocess.run([os.path.join(tools, tool), s, "-o", b], check=True)
        data = open(b, "rb").read()
    if len(data) % 2:
        data += b"\0"
    return [(data[i] << 8) | data[i + 1] for i in range(0, len(data), 2)]


def words(a, ws):
    for i in range(0, len(ws), 8):
        a("        .word   " + ", ".join("0x%04X" % (w & 0xFFFF) for w in ws[i:i + 8]))


def longs(a, ls):
    for i in range(0, len(ls), 6):
        a("        .long   " + ", ".join("0x%08X" % (v & 0xFFFFFFFF) for v in ls[i:i + 6]))


# The handlers: an SCU interrupt counts and clears its status bit; an
# on-chip one counts and clears its source flag (so it is not taken again).
SCU_VECS = list(range(0x40, 0x4E))
ONCHIP = {           # vector: (what, how to clear)
    0x70: "divu", 0x71: "dma0", 0x72: "wdt", 0x73: "frt_ici", 0x74: "frt_oci", 0x75: "frt_ovi",
}
NMI = 11


def handlers(a):
    for v in SCU_VECS + sorted(ONCHIP) + [NMI]:
        a.label("h_%02x" % v)
        a("mov.l   r0,@-r15\nmov.l   r1,@-r15")
        a.li("r1", CNT + 4 * v)
        a("mov.l   @r1,r0\nadd     #1,r0\nmov.l   r0,@r1")
        if v == NMI:
            a.li("r1", NMI_SR)                   # the SR the NMI handler runs with
            a("stc     sr,r0\nmov.l   r0,@r1")
        if v in SCU_VECS:
            a.li("r1", IST)
            a.li("r0", ~(1 << (v - 0x40)))
            a("mov.l   r0,@r1")
        elif v in ONCHIP:
            k = ONCHIP[v]
            if k == "divu":
                a.li("r1", 0xFFFFFF08)
                a("mov     #0,r0\nmov.l   r0,@r1")
            elif k == "dma0":
                a.li("r1", 0xFFFFFF8C)
                a("mov.l   @r1,r0\nmov     #0,r0\nmov.l   r0,@r1")
            elif k == "wdt":
                a.li("r1", 0xFFFFFE80)
                a("mov.b   @r1,r0")
                a.li("r0", 0xA500)
                a("mov.w   r0,@r1")
            else:
                a.li("r1", 0xFFFFFE10)
                a("mov     #0,r0\nmov.b   r0,@r1\nmov.b   @(1,r1),r0\nmov     #0,r0\nmov.b   r0,@(1,r1)")
        a("mov.l   @r15+,r1\nmov.l   @r15+,r0\nrte\nnop")
        a.pool()
    a.label("h_none")
    a("rte\nnop")


def program(title, tests, disc="", slave=None, data=None):
    """tests: list of (description, function(t))"""
    a = Asm()
    n = len(tests)
    head = ["; TEST hardware waits: %s (plans/17-hardware-waits.md), written by tests/waits/gen.py" % title,
            "; " + " | ".join("%d %s" % (k, d) for k, (d, _) in enumerate(tests)),
            "; DISC " + disc]
    entries = ["h_%02x" % v for v in SCU_VECS + sorted(ONCHIP) + [NMI]] + ["h_none"]
    if slave:
        entries.append("slave_main")
    head += ["; ENTRY " + e for e in entries]
    exp = ["mem32[0x%08X]=1" % (RES + 4 * k) for k in range(n)] + ["mem32[0x%08X]=%d" % (VAR, n)]
    for i in range(0, len(exp), 5):
        head.append("; EXPECT " + " ".join(exp[i:i + 5]))
    a.out = head
    a("        .base   0x06004000")
    a.label("start")
    a.li("r0", "vectors")
    a("ldc     r0,vbr")
    a.li("r1", 0xFFFFFEE0)
    a("mov     #1,r0\nmov.w   r0,@r1          ; ICR: vectors come from the SCU")
    # the on-chip vector numbers and levels
    for addr, size, val in ((0xFFFFFF0C, "l", 0x70), (0xFFFFFFA0, "l", 0x71), (0xFFFFFEE4, "w", 0x7200),
                            (0xFFFFFE66, "w", 0x7374), (0xFFFFFE68, "w", 0x7500),
                            (0xFFFFFEE2, "w", 0x8880), (0xFFFFFE60, "w", 0x0800)):
        a.li("r1", addr)
        a.li("r0", val)
        a("mov.%s   r0,@r1" % size)
    # display on (TVSTAT's V-blank bit reads 1 the whole time it is off:
    # VDP2 manual, and Mednafen's InternalVB)
    a.li("r1", TVMD)
    a.li("r0", 0x8000)
    a("mov.w   r0,@r1")
    a.li("r1", RES)
    a.li("r2", 0x300)
    a("mov     #0,r0")
    lp = a.lab("clr")
    a.label(lp)
    a("mov.l   r0,@r1\nadd     #4,r1\ndt      r2\nbf      %s" % lp)
    for k in range(n):
        a.li("r0", "t%d" % k)
        a("jsr     @r0\nnop")
        a.li("r1", RES + 4 * k)
        a("mov.l   r0,@r1")
        a.li("r0", "cleanup")
        a("jsr     @r0\nnop")
        a.pool() if a.since > 150 else None
    a.li("r1", VAR)
    a.li("r0", n)
    a("mov.l   r0,@r1")
    a.li("r0", "bands")
    a("jsr     @r0\nnop")
    a("mov     #-16,r0\nldc     r0,sr")
    a.li("r1", IMS)
    a.li("r0", 0xBFFF)
    a("mov.l   r0,@r1\nsleep")
    a.pool()

    # after each test: everything masked, the status bits cleared
    a.label("cleanup")
    a("mov     #-16,r0\nldc     r0,sr")
    a.li("r1", IMS)
    a.li("r0", 0xBFFF)
    a("mov.l   r0,@r1")
    a.li("r1", IST)
    a("mov     #0,r0\nmov.l   r0,@r1\nrts\nnop")
    a.pool()

    # one band of lines per test on the back screen
    h = 224 // n
    a.label("bands")
    a.li("r1", 0x25E40000)
    a.li("r2", RES)
    a.li("r3", n)
    a.li("r7", 1)
    b1, b2, b3 = a.lab("b"), a.lab("b"), a.lab("b")
    a.label(b1)
    a("mov.l   @r2+,r0\ncmp/eq  r7,r0")
    a.li("r4", GREEN)
    a("bt      %s" % b2)
    a.li("r4", RED)
    a.label(b2)
    a.li("r5", h)
    a.label(b3)
    a("mov.w   r4,@r1\nadd     #2,r1\ndt      r5\nbf      %s\ndt      r3\nbf      %s" % (b3, b1))
    a.li("r5", 224 - h * n + 16)
    a.li("r4", GREY)
    b4 = a.lab("b")
    a.label(b4)
    a("mov.w   r4,@r1\nadd     #2,r1\ndt      r5\nbf      %s" % b4)
    a.li("r1", 0x25F800AC)
    a.li("r0", 0x8002)
    a("mov.w   r0,@r1\nmov     #0,r0\nmov.w   r0,@(2,r1)")
    a.li("r1", TVMD)
    a.li("r0", 0x8000)
    a("mov.w   r0,@r1\nrts\nnop")
    a.pool()

    for k, (desc, fn) in enumerate(tests):
        a.label("t%d" % k)
        a("sts.l   pr,@-r15")
        a("; %s" % desc)
        ex = "t%d_x" % k
        fn(T(a, ex))
        a.flush()
        a("mov     #1,r0")
        a.label(ex)
        a("lds.l   @r15+,pr\nrts\nnop")
        a.pool()
    if slave:
        slave(a)
        a.pool()
    handlers(a)
    a("        .align  4")
    a.label("vectors")
    for v in range(128):
        if v in SCU_VECS or v in ONCHIP or v == NMI:
            a("        .long   h_%02x" % v)
        else:
            a("        .long   h_none")
    if data:
        data(a)
    return "\n".join(a.out) + "\n"


# ------------------------------------------------------------------ W1 VDP1

VDP1 = 0x25D00000
VRAM1 = 0x25C00000


def vdp1_list(t):
    """system clip, one polygon, end"""
    cmds = [(0x00, 0x0009), (0x14, 319), (0x16, 223),
            (0x20, 0x0004), (0x24, 0x0028), (0x26, 0x83E0), (0x2C, 10), (0x2E, 10), (0x30, 100), (0x32, 10),
            (0x34, 100), (0x36, 100), (0x38, 10), (0x3A, 100),
            (0x40, 0x8000)]
    for off, v in cmds:
        t.w("w", VRAM1 + off, v)
    t.w("w", VDP1 + 0x00, 0)          # TVMR: 16-bit, normal
    t.w("w", VDP1 + 0x02, 0)          # FBCR: one-cycle mode


def w1_plot(t):
    vdp1_list(t)
    t.w("w", VDP1 + 0x04, 1)          # PTMR: draw now
    t.poll("w", VDP1 + 0x10, 2, "set", 2)


def w1_irq(t):
    vdp1_list(t)
    t.zero_cnt(0x4D)
    t.ims(1 << 13)
    t.sr(0)
    t.w("w", VDP1 + 0x04, 1)
    t.wait_cnt(0x4D, 1, 2)


def w1_auto(t):
    vdp1_list(t)
    t.zero_cnt(0x4D)
    t.ims(1 << 13)
    t.sr(0)
    t.w("w", VDP1 + 0x04, 2)          # PTMR: draw at every frame change
    t.vblanks(2, 2)
    t.poll("w", VDP1 + 0x10, 2, "set", 3)
    t.vblanks(2, 4)
    t.check_cnt(0x4D, 2, 4, 5)        # one drawing per frame
    t.w("w", VDP1 + 0x04, 0)


def w1_manual(t):
    vdp1_list(t)
    t.w("w", VDP1 + 0x04, 2)
    t.w("w", VDP1 + 0x02, 2)          # FBCR: manual erase, no change
    t.vblanks(1, 2)
    t.zero_cnt(0x4D)
    t.ims(1 << 13)
    t.sr(0)
    t.vblanks(3, 3)
    t.check_cnt(0x4D, 0, 0, 4)        # no change, so no drawing
    t.w("w", VDP1 + 0x02, 3)          # FBCR: change at the next frame
    t.wait_cnt(0x4D, 1, 5)
    t.vblanks(3, 6)
    t.check_cnt(0x4D, 1, 1, 7)        # one change asked, one drawing
    t.w("w", VDP1 + 0x04, 0)
    t.w("w", VDP1 + 0x02, 0)


W1 = [("VDP1 plot, poll the draw end flag", w1_plot),
      ("VDP1 draw end interrupt", w1_irq),
      ("VDP1 automatic drawing each frame", w1_auto),
      ("VDP1 manual frame change", w1_manual)]

# ------------------------------------------------------------------ W2 VDP2


def w2_vblank(t):
    t.poll("w", TVSTAT, 8, "clear", 2)
    t.poll("w", TVSTAT, 8, "set", 3)
    t.poll("w", TVSTAT, 8, "clear", 4)
    t.poll("w", TVSTAT, 8, "set", 5)


def w2_hblank(t):
    t.poll("w", TVSTAT, 4, "clear", 2, 20000)
    t.poll("w", TVSTAT, 4, "set", 3, 20000)


def w2_line(t):
    a = t.a
    t.poll("w", TVSTAT, 8, "clear", 2)
    a.li("r4", 0x25F80002)
    a.li("r6", 400000)
    a.li("r7", 100)
    lp, ok = a.lab("vc"), a.lab("ok")
    a.label(lp)
    a("mov.w   @r4,r0          ; EXTEN: latches the counters\nmov.w   @(8,r4),r0      ; VCNT")
    a("extu.w  r0,r0\ncmp/eq  r7,r0\nbt      %s\ndt      r6\nbf      %s" % (ok, lp))
    t.fail(3)
    a.label(ok)


def w2_odd(t):
    a = t.a
    t.w("w", TVMD, 0x80C0)            # double-density interlace
    t.vblanks(1, 2)
    a("mov     #0,r8")
    for k in range(4):
        t.vblanks(1, 3)
        t.r("w", TVSTAT, "r2")
        e, d = a.lab("ev"), a.lab("od")
        a("mov     r2,r0\nand     #2,r0\ntst     r0,r0\nbt/s    %s\nmov     #1,r3\nmov     #2,r3" % e)
        a.label(e)
        a("or      r3,r8")
    t.w("w", TVMD, 0x8000)
    t.check_reg("r8", 3, 4)           # both fields seen


def w2_pal(t):
    t.r("w", TVSTAT, "r2")
    t.check_reg("r2", 0, 2, mask=1)   # NTSC machine


def w2_irqs(t):
    t.zero_cnt(0x41, 0x42)
    t.ims((1 << 1) | (1 << 2))
    t.sr(0)
    t.vblanks(2, 2)
    t.check_cnt(0x41, 1, 3, 3)
    t.check_cnt(0x42, 300, 800, 4)


def w2_timer0(t):
    t.w("l", SCU + 0x90, 100)         # T0C: line 100
    t.w("l", SCU + 0x98, 1)           # T1MD: timers on
    t.zero_cnt(0x43)
    t.ims(1 << 3)
    t.sr(0)
    t.wait_cnt(0x43, 1, 2)
    t.vblanks(2, 3)
    t.check_cnt(0x43, 2, 4, 4)
    t.w("l", SCU + 0x98, 0)


def w2_timer1(t):
    t.w("l", SCU + 0x94, 100)         # T1S
    t.w("l", SCU + 0x98, 1)           # every line
    t.zero_cnt(0x44)
    t.ims(1 << 4)
    t.sr(0)
    t.wait_cnt(0x44, 100, 2)
    t.w("l", SCU + 0x98, 0)


W2 = [("VDP2 V-blank status, two frames", w2_vblank),
      ("VDP2 H-blank status", w2_hblank),
      ("VDP2 wait for line 100 (V counter)", w2_line),
      ("VDP2 odd/even field in interlace", w2_odd),
      ("VDP2 PAL bit on an NTSC machine", w2_pal),
      ("V-blank OUT and H-blank IN interrupts", w2_irqs),
      ("SCU timer 0 on line 100", w2_timer0),
      ("SCU timer 1 on every line", w2_timer1)]

# ------------------------------------------------------------------ W3 SCU DMA

VRAM2 = 0x25E60000
DSTA = SCU + 0x7C


def fill_buf(t, addr, n, seed):
    """n longs at addr: seed, seed + 0x01010101, ..."""
    a = t.a
    a.li("r1", addr)
    a.li("r2", n)
    a.li("r3", seed)
    a.li("r4", 0x01010101)
    lp = a.lab("fb")
    a.label(lp)
    a("mov.l   r3,@r1\nadd     #4,r1\nadd     r4,r3\ndt      r2\nbf      %s" % lp)


def dma(t, level, src, dst, count, md=7, en=0x101, ad=0x101):
    base = SCU + 0x20 * level
    t.w("l", base + 0x00, src)
    t.w("l", base + 0x04, dst)
    t.w("l", base + 0x08, count)
    t.w("l", base + 0x0C, ad)
    t.w("l", base + 0x14, md)
    t.w("l", base + 0x10, en)


def w3_go(t):
    fill_buf(t, BUF, 64, 0x11223344)
    dma(t, 0, BUF, VRAM2, 256)
    t.poll("l", DSTA, 0x10, "clear", 2)
    t.check("l", VRAM2, 0x11223344, 3)
    t.check("l", VRAM2 + 252, 0x11223344 + 63 * 0x01010101, 4)


def w3_busy(t):
    fill_buf(t, BUF, 0x4000, 0x01020304)
    dma(t, 0, BUF, VRAM2, 0x10000)
    t.r("l", DSTA, "r2")
    t.check_reg("r2", 0x10, 2, mask=0x10)      # level 0 shows as running
    t.poll("l", DSTA, 0x10, "clear", 3)
    t.check("l", VRAM2 + 0xFFFC, 0x01020304 + 0x3FFF * 0x01010101, 4)


def w3_irq1(t):
    fill_buf(t, BUF, 16, 0x5000)
    t.zero_cnt(0x4A)
    t.ims(1 << 10)
    t.sr(0)
    dma(t, 1, BUF, VRAM2 + 0x1000, 64)
    t.wait_cnt(0x4A, 1, 2)
    t.check("l", VRAM2 + 0x1000 + 60, 0x5000 + 15 * 0x01010101, 3)


def w3_vblank(t):
    fill_buf(t, BUF, 16, 0x7000)
    t.w("l", VRAM2 + 0x2000, 0)
    t.zero_cnt(0x49)
    t.ims(1 << 9)
    t.sr(0)
    dma(t, 2, BUF, VRAM2 + 0x2000, 64, md=0, en=0x100)   # starts at V-blank IN
    t.wait_cnt(0x49, 1, 2)
    t.check("l", VRAM2 + 0x2000, 0x7000, 3)
    t.w("l", SCU + 0x50, 0)


def w3_indirect(t):
    fill_buf(t, BUF, 8, 0xA000)
    fill_buf(t, BUF + 0x100, 8, 0xB000)
    tab = BUF2
    for i, v in enumerate([32, VRAM2 + 0x3000, BUF, 32, VRAM2 + 0x3100, (BUF + 0x100) | 0x80000000]):
        t.w("l", tab + 4 * i, v)
    dma(t, 0, 0, tab, 0, md=0x01000007)
    t.poll("l", DSTA, 0x10, "clear", 2)
    t.check("l", VRAM2 + 0x3000, 0xA000, 3)
    t.check("l", VRAM2 + 0x311C, 0xB000 + 7 * 0x01010101, 4)


def w3_illegal(t):
    t.zero_cnt(0x4C)
    t.ims(1 << 12)
    t.sr(0)
    dma(t, 0, BUF, BUF2, 64)                     # high work RAM to itself: same bus
    t.wait_cnt(0x4C, 1, 2)


def w3_two(t):
    fill_buf(t, BUF, 256, 0xC000)
    t.zero_cnt(0x4A, 0x4B)
    t.ims((1 << 10) | (1 << 11))
    t.sr(0)
    dma(t, 0, BUF, VRAM2 + 0x4000, 1024)
    dma(t, 1, BUF, VRAM2 + 0x8000, 1024)
    t.wait_cnt(0x4B, 1, 2)
    t.wait_cnt(0x4A, 1, 3)
    t.poll("l", DSTA, 0x110, "clear", 4)


W3 = [("SCU DMA level 0, poll the status register", w3_go),
      ("SCU DMA status shows a long transfer running", w3_busy),
      ("SCU DMA level 1 end interrupt", w3_irq1),
      ("SCU DMA level 2 started by V-blank IN", w3_vblank),
      ("SCU DMA indirect mode", w3_indirect),
      ("SCU DMA illegal transfer interrupt", w3_illegal),
      ("SCU DMA two levels at once", w3_two)]

# ------------------------------------------------------------------ W4 SCU DSP

PPAF, PPD, PDA, PDD = SCU + 0x80, SCU + 0x84, SCU + 0x88, SCU + 0x8C


def dsp_load(t, prog):
    t.w("l", PPAF, 0x8000)                       # LE, PC 0
    for ins in [0x00001C00] + prog:              # MOV #0,CT0 first
        t.w("l", PPD, ins)


def dsp_run(t, code):
    t.w("l", PPAF, 0x10000)                      # EX
    t.poll("l", PPAF, 0x10000, "clear", code)


def w4_end(t):
    dsp_load(t, [0x80000005, 0xF0000000])        # MVI #5,MC0; END
    t.zero_cnt(0x45)
    t.ims(1 << 5)
    t.sr(0)
    dsp_run(t, 2)
    t.r("l", PPAF, "r2")
    t.check_reg("r2", 0, 3, mask=0x40000)        # END: no E flag
    t.vblanks(1, 4)
    t.check_cnt(0x45, 0, 0, 5)                   # and no interrupt
    t.w("l", PDA, 0)
    t.check("l", PDD, 5, 6)


def w4_endi(t):
    dsp_load(t, [0x80000009, 0xF8000000])        # MVI #9,MC0; ENDI
    t.zero_cnt(0x45)
    t.ims(1 << 5)
    t.sr(0)
    t.w("l", PPAF, 0x10000)                      # EX
    t.poll("l", PPAF, 0x40000, "set", 2)         # wait for E (reading clears it)
    t.r("l", PPAF, "r2")
    t.check_reg("r2", 0, 3, mask=0x50000)        # EX and E both clear now
    t.wait_cnt(0x45, 1, 4)


def w4_step(t):
    dsp_load(t, [0x80000007, 0x80000009, 0xF0000000])
    t.w("l", PPAF, 0x8000)                       # PC 0
    for k in range(1, 5):                        # the first step only fetches (plans/20)
        t.w("l", PPAF, 0x20000)                  # ES: one step
        t.r("l", PPAF, "r2")
        t.check_reg("r2", k, 1 + k, mask=0xFF)
    t.w("l", PDA, 0)
    t.check("l", PDD, 7, 6)
    t.check("l", PDD, 9, 7)


def w4_dma(t):
    fill_buf(t, BUF, 32, 0x100)
    dsp_load(t, [0x98000000 | (BUF >> 2),        # MVI #BUF/4,RA0
                 0xC0010020,                     # DMA D0,MC0,#32, 4 bytes on each time
                 0xD3400003,                     # JMP T0,3 (after MOV #0,CT0)
                 0x00000000,
                 0xF8000000])
    dsp_run(t, 2)
    t.w("l", PDA, 0)
    t.check("l", PDD, 0x100, 3)
    t.w("l", PDA, 31)
    t.check("l", PDD, 0x100 + 31 * 0x01010101, 4)


W4 = [("SCU DSP END: EX clears, no E flag, no interrupt", w4_end),
      ("SCU DSP ENDI: interrupt and E flag", w4_endi),
      ("SCU DSP step mode", w4_step),
      ("SCU DSP DMA with a JMP T0 wait", w4_dma)]

# ------------------------------------------------------------------ W5 SMPC

OREG = lambda i: 0x20100021 + 2 * i


def w5_simple(t):
    for code, cmd in enumerate((0x17, 0x19, 0x1A, 0x19, 0x08, 0x09, 0x07)):
        t.smpc(cmd, 2 + code)
        t.check("b", OREG(31), cmd, 10 + code)


def w5_status(t):
    t.smpc(0x10, 2, {0: 1, 1: 0, 2: 0xF0})
    t.check("b", OREG(31), 0x10, 3)
    t.r("b", SMPC_SR, "r2")
    t.check_reg("r2", 0, 4, mask=0x80)


def w5_continue(t):
    t.zero_cnt(0x47)
    t.ims(1 << 7)
    t.sr(0)
    t.smpc(0x10, 2, {0: 1, 1: 8, 2: 0xF0}, wait=False)
    t.wait_cnt(0x47, 1, 3)
    t.w("b", 0x20100001, 0x80)                   # continue
    t.wait_cnt(0x47, 2, 4)
    t.r("b", SMPC_SR, "r2")
    t.check_reg("r2", 0x80, 5, mask=0x80)        # pad data
    t.poll("b", SMPC_SF, 1, "clear", 6)


def w5_break(t):
    t.zero_cnt(0x47)
    t.ims(1 << 7)
    t.sr(0)
    t.smpc(0x10, 2, {0: 1, 1: 8, 2: 0xF0}, wait=False)
    t.wait_cnt(0x47, 1, 3)
    t.w("b", 0x20100001, 0x40)                   # break
    t.poll("b", SMPC_SF, 1, "clear", 4)
    t.vblanks(2, 5)
    t.check_cnt(0x47, 1, 1, 6)


def w5_resd(t):
    t.smpc(0x1A, 2)                              # RESDISA
    t.smpc(0x10, 3, {0: 1, 1: 0, 2: 0xF0})
    t.r("b", OREG(0), "r2")
    t.check_reg("r2", 0x40, 4, mask=0x40)
    t.smpc(0x19, 5)                              # RESENAB
    t.smpc(0x10, 6, {0: 1, 1: 0, 2: 0xF0})
    t.r("b", OREG(0), "r2")
    t.check_reg("r2", 0, 7, mask=0x40)


def w5_nmi(t):
    t.zero_cnt(NMI)
    t.w("l", NMI_SR, 0)
    t.smpc(0x18, 2)                              # NMIREQ
    t.wait_cnt(NMI, 1, 3)
    t.r("l", NMI_SR, "r2")                       # the NMI sets the mask to 15
    t.check_reg("r2", 0xF0, 4, mask=0xF0)


def w5_ckchg(t):
    t.zero_cnt(NMI)
    t.smpc(0x0F, 2)                              # CKCHG320
    t.wait_cnt(NMI, 1, 3)                        # the clock change ends with an NMI
    t.check("w", TVMD, 0, 4)                     # VDP2 was reset: display off
    t.w("w", TVMD, 0x8000)
    t.vblanks(2, 5)                              # the machine runs on


W5 = [("SMPC simple commands, SF and OREG31", w5_simple),
      ("SMPC INTBACK status only", w5_status),
      ("SMPC INTBACK continue to the pads (interrupts)", w5_continue),
      ("SMPC INTBACK break", w5_break),
      ("SMPC reset button enable and disable", w5_resd),
      ("SMPC NMIREQ gives the master an NMI", w5_nmi),
      ("SMPC clock change ends with an NMI", w5_ckchg)]

# ------------------------------------------------------------------ W6 CD block

CMOK, DRDY, CSCT, BFUL, PEND, DCHG, ESEL, EHST, ECPY, EFLS, SCDQ, MPED, MPCM = (
    0x1, 0x2, 0x4, 0x8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000)


def w6_status(t):
    t.cd([0x0000, 0, 0, 0], 2)
    a = t.a
    a("mov     r8,r0\nshlr8   r0\nand     #15,r0\nmov     r0,r2")
    ok = a.lab("ok")
    a("mov     #1,r3\ncmp/eq  r3,r2\nbt      %s\nmov     #2,r3\ncmp/eq  r3,r2\nbt      %s" % (ok, ok))
    t.fail(3)                                    # PAUSE or STANDBY
    a.label(ok)


def w6_hwinfo(t):
    t.cd([0x0100, 0, 0, 0], 2)
    t.check_reg("r10", 0, 3, mask=0xFF)          # no MPEG card: version 0
    t.check_reg("r8", 0, 4, mask=0x8000)         # not rejected


def w6_auth(t):
    t.cd([0xE000, 0, 0, 0], 2, EFLS)
    t.cd([0xE100, 0, 0, 0], 3)
    t.check_reg("r9", 4, 4)                      # a Saturn disc


def w6_mpeg_auth(t):
    # Mednafen cdb.c: authenticating the MPEG card ends with MPED, card or
    # not; asking afterwards gives 0 when there is no card.
    t.cd([0xE000, 0x0001, 0, 0], 2, MPED)
    t.cd([0xE100, 0x0001, 0, 0], 3)
    t.check_reg("r9", 0, 4)


def w6_mpeg_cmd(t):
    # Mednafen mpeg.c: with no card every MPEG command (0x90-0xAF) is
    # rejected, with MPCM raised; software probes for the card this way.
    t.cd([0x9300, 0, 0, 0], 2)
    t.check_reg("r8", 0xFF00, 3, mask=0xFF00)
    t.r("w", CD_HIRQ, "r2")
    t.check_reg("r2", MPCM, 4, mask=MPCM)
    t.cd([0x9000, 0, 0, 0], 5)
    t.check_reg("r8", 0xFF00, 6, mask=0xFF00)


def w6_init(t):
    a = t.a
    t.cd([0x0401, 0xFFFF, 0, 0], 2)              # soft reset
    # the periodic status comes back with the drive paused or on standby
    a.li("r4", CD_CR)
    a.li("r6", 4000000)
    lp, ok = a.lab("pr"), a.lab("ok")
    a.label(lp)
    a("mov.w   @r4,r0\nshlr8   r0\nmov     r0,r2\nand     #0x20,r0\ntst     r0,r0\nbt      %s" % (lp + "_n"))
    a("mov     r2,r0\nand     #15,r0\ncmp/eq  #1,r0\nbt      %s\ncmp/eq  #2,r0\nbt      %s" % (ok, ok))
    a.label(lp + "_n")
    a("dt      r6\nbf      %s" % lp)
    t.fail(3)
    a.label(ok)


def w6_play(t):
    t.cd([0x0400, 0xFFFF, 0, 0], 2)
    t.cd([0x4800, 0, 0x0000, 0x0000], 3)         # reset selector 0
    t.cd([0x3000, 0, 0x0000, 0], 4, ESEL)        # CD device to filter 0
    t.cd([0x1080, 0x0096, 0x0080, 0x0004], 5, CSCT)   # play FAD 150, 4 sectors
    t.poll("w", CD_HIRQ, PEND, "set", 6, 4000000)
    t.cd([0x5100, 0, 0x0000, 0], 7)              # sectors in partition 0
    t.check_reg("r11", 4, 8)
    t.cd([0x4800, 0, 0x0000, 0x0000], 9)


W6 = [("CD status: paused or on standby", w6_status),
      ("CD hardware info: no MPEG card", w6_hwinfo),
      ("CD disc check (EFLS, then 4)", w6_auth),
      ("CD MPEG card check ends (MPED, then 0)", w6_mpeg_auth),
      ("CD MPEG commands rejected with MPCM", w6_mpeg_cmd),
      ("CD init, periodic status comes back", w6_init),
      ("CD play: CSCT, PEND, sectors stored", w6_play)]

# ------------------------------------------------------------------ W7 sound

SRAM = 0x25A00000
SCSP = 0x25B00000

M68K = """        .base   0
        .long   $7fff0
        .long   start
        .org    $64
        .long   timer           ; level 1
        .org    $400
start:  move.w  #$5a5a,$1000.w
        move.w  #$0040,$100424  ; SCILV0: timer A at level 1
        move.w  #$0000,$100426
        move.w  #$0000,$100428
        move.w  #$0040,$100422  ; SCIRE: timer A
        move.w  #$0040,$10041e  ; SCIEB: timer A
        move.w  #$00f0,$100418  ; TIMA
        move.w  #$2000,sr
loop:   addq.w  #1,$1002.w
        move.w  $1004.w,d0
        cmp.w   $1006.w,d0
        beq.s   loop
        move.w  d0,$1006.w
        cmpi.w  #$55,d0
        bne.s   reply
        move.w  #$0020,$10042c  ; MCIPD: the SH-2's sound request
reply:  addq.w  #1,d0
        move.w  d0,$1008.w
        bra.s   loop
timer:  addq.w  #1,$100a.w
        move.w  #$0040,$100422
        rte
"""


def sound_data(prog):
    def d(a):
        a("        .align  4")
        a.label("m68k")
        words(a, prog)
    return d


def snd_load(t, n):
    a = t.a
    t.smpc(0x07, 2)                              # SNDOFF
    a.li("r1", "m68k")
    a.li("r2", SRAM)
    a.li("r3", n)
    lp = a.lab("cp")
    a.label(lp)
    a("mov.w   @r1+,r0\nmov.w   r0,@r2\nadd     #2,r2\ndt      r3\nbf      %s" % lp)
    for off in (0x1000, 0x1002, 0x1004, 0x1006, 0x1008, 0x100A):
        t.w("w", SRAM + off, 0)
    t.smpc(0x06, 3)                              # SNDON


def w7_mail(t):
    t.w("w", SRAM + 0x1004, 7)
    t.poll("w", SRAM + 0x1008, 0xFFFF, "eq", 2, val=8)
    t.w("w", SRAM + 0x1004, 20)
    t.poll("w", SRAM + 0x1008, 0xFFFF, "eq", 3, val=21)


def w7_alive(t):
    a = t.a
    t.r("w", SRAM + 0x1002, "r8")
    t.vblanks(1, 2)
    t.r("w", SRAM + 0x1002, "r2")
    ok = a.lab("ok")
    a("cmp/eq  r8,r2\nbf      %s" % ok)
    t.fail(3)
    a.label(ok)


def w7_timerb(t):
    t.w("w", SCSP + 0x42E, 0x0080)               # MCIRE: timer B
    t.w("w", SCSP + 0x41A, 0x00F0)               # TIMB
    t.poll("w", SCSP + 0x42C, 0x80, "set", 2)


def w7_68k_irq(t):
    a = t.a
    t.vblanks(1, 2)
    t.r("w", SRAM + 0x100A, "r2")
    a("tst     r2,r2")
    ok = a.lab("ok")
    a("bf      %s" % ok)
    t.fail(3)
    a.label(ok)


def w7_request(t):
    t.w("w", SCSP + 0x42E, 0x0020)
    t.w("w", SCSP + 0x42A, 0x0020)               # MCIEB: the 68000's request
    t.zero_cnt(0x46)
    t.ims(1 << 6)
    t.sr(0)
    t.w("w", SRAM + 0x1004, 0x55)
    t.wait_cnt(0x46, 1, 2)
    t.w("w", SCSP + 0x42A, 0)
    t.w("w", SCSP + 0x42E, 0x0020)


def w7_off(t):
    a = t.a
    t.smpc(0x07, 2)                              # SNDOFF
    t.r("w", SRAM + 0x1002, "r8")
    t.vblanks(1, 3)
    t.r("w", SRAM + 0x1002, "r2")
    ok = a.lab("ok")
    a("cmp/eq  r8,r2\nbt      %s" % ok)
    t.fail(4)
    a.label(ok)


def w7_tests(n):
    return [("sound CPU started, says hello", lambda t: (snd_load(t, n), t.poll("w", SRAM + 0x1000, 0xFFFF, "eq", 4, val=0x5A5A))),
            ("sound CPU answers through sound RAM", w7_mail),
            ("sound CPU keeps running", w7_alive),
            ("SCSP timer B seen by the SH-2 (MCIPD)", w7_timerb),
            ("SCSP timer A interrupts the 68000", w7_68k_irq),
            ("68000 sound request interrupt to the SH-2", w7_request),
            ("SNDOFF stops the 68000", w7_off)]

# ------------------------------------------------------------------ W8 on-chip


def w8_divu(t):
    t.w("l", 0xFFFFFF00, 7)                      # DVSR
    t.w("l", 0xFFFFFF04, 100)                    # DVDNT: start
    t.check("l", 0xFFFFFF14, 14, 2)              # read at once: the CPU waits
    t.check("l", 0xFFFFFF10, 2, 3)


def w8_divzero(t):
    t.w("l", 0xFFFFFF08, 0)
    t.w("l", 0xFFFFFF00, 0)
    t.w("l", 0xFFFFFF04, 5)
    t.r("l", 0xFFFFFF08, "r2")
    t.check_reg("r2", 1, 2, mask=1)              # OVF
    t.zero_cnt(0x70)
    t.w("l", 0xFFFFFF08, 2)                      # OVFIE
    t.sr(0)
    t.w("l", 0xFFFFFF04, 5)
    t.wait_cnt(0x70, 1, 3)


def w8_dmac(t):
    fill_buf(t, BUF, 64, 0x3000)
    t.w("l", 0xFFFFFFB0, 0)
    t.w("l", 0xFFFFFF80, BUF)                    # SAR0
    t.w("l", 0xFFFFFF84, BUF2)                   # DAR0
    t.w("l", 0xFFFFFF88, 64)                     # TCR0
    t.w("b", 0xFFFFFE71, 0)                      # DRCR0
    t.w("l", 0xFFFFFF8C, 0x5A01)                 # inc, inc, long, auto request, on
    t.w("l", 0xFFFFFFB0, 1)                      # DMAOR: DME
    t.poll("l", 0xFFFFFF8C, 2, "set", 2)         # TE
    t.check("l", BUF2 + 252, 0x3000 + 63 * 0x01010101, 3)
    t.w("l", 0xFFFFFF8C, 0)
    t.zero_cnt(0x71)
    t.sr(0)
    t.w("l", 0xFFFFFF88, 16)
    t.w("l", 0xFFFFFF80, BUF)
    t.w("l", 0xFFFFFF84, BUF2 + 0x1000)
    t.w("l", 0xFFFFFF8C, 0x5A05)                 # with IE
    t.wait_cnt(0x71, 1, 4)
    t.w("l", 0xFFFFFFB0, 0)


def frt_setup(t, frc):
    t.w("b", 0xFFFFFE10, 0)                      # TIER
    t.w("b", 0xFFFFFE16, 0)                      # TCR: clock / 8
    t.w("b", 0xFFFFFE17, 0)                      # TOCR: OCRA
    t.w("b", 0xFFFFFE14, 0x04)
    t.w("b", 0xFFFFFE15, 0x00)                   # OCRA = 0x0400
    t.w("b", 0xFFFFFE12, frc >> 8)
    t.w("b", 0xFFFFFE13, frc & 0xFF)
    t.r("b", 0xFFFFFE11, "r2")
    t.w("b", 0xFFFFFE11, 0)                      # FTCSR: flags cleared


def w8_frt(t):
    frt_setup(t, 0)
    t.poll("b", 0xFFFFFE11, 8, "set", 2)         # OCFA
    frt_setup(t, 0xFF00)
    t.poll("b", 0xFFFFFE11, 2, "set", 3)         # OVF
    frt_setup(t, 0)
    t.zero_cnt(0x74)
    t.w("b", 0xFFFFFE10, 0x08)                   # TIER: OCIAE
    t.sr(0)
    t.wait_cnt(0x74, 1, 4)
    t.w("b", 0xFFFFFE10, 0)


def w8_wdt(t):
    t.w("w", 0xFFFFFE80, 0xA500)                 # stopped
    t.w("w", 0xFFFFFE80, 0x5A00)                 # WTCNT = 0
    t.r("b", 0xFFFFFE80, "r2")
    t.w("w", 0xFFFFFE80, 0xA520)                 # interval timer, clock / 2, on
    t.poll("b", 0xFFFFFE80, 0x80, "set", 2)      # OVF
    t.zero_cnt(0x72)
    t.sr(0)
    t.wait_cnt(0x72, 1, 3)                       # the handler clears OVF and stops it
    t.w("w", 0xFFFFFE80, 0xA500)


W8 = [("division unit: read the result at once", w8_divu),
      ("division by zero: OVF flag and interrupt", w8_divzero),
      ("SH-2 DMA: TE flag and end interrupt", w8_dmac),
      ("FRT compare A, overflow and interrupt", w8_frt),
      ("watchdog interval timer: flag and interrupt", w8_wdt)]

# ------------------------------------------------------------------ W9 BIOS

UNSUP = 0x06000E00


def bios_call(t, ptr, code):
    """call through the pointer; it must be there and come back"""
    a = t.a
    t.r("l", ptr, "r8")
    a("tst     r8,r8")
    ok = a.lab("ok")
    a("bf      %s" % ok)
    t.fail(code)
    a.label(ok)
    a("mov     #0,r4\nmov     #0,r5\njsr     @r8\nnop")


def plain(ptr):
    def f(t):
        t.r("l", UNSUP, "r12")
        bios_call(t, ptr, 2)
        t.r("l", UNSUP, "r2")
        a = t.a
        ok = a.lab("ok")
        a("cmp/eq  r12,r2\nbt      %s" % ok)
        t.fail(3)                                # counted as "not provided"
        a.label(ok)
    return f


def w9_mask(t):
    a = t.a
    t.r("l", 0x06000344, "r8")
    a.li("r4", 0xFFFFFFFF)
    a.li("r5", 0)
    a("jsr     @r8\nnop")                        # SYS_CHGSCUIM(all, 0): unmask all
    t.r("l", 0x06000340, "r8")
    a.li("r4", 0xBFFE)
    a("jsr     @r8\nnop")                        # SYS_SETSCUIM
    t.check("l", 0x06000348, 0xBFFE, 3)


def w9_sem(t):
    a = t.a
    t.r("l", 0x06000330, "r8")
    a("jsr     @r8\nmov     #3,r4\nmov     r0,r2")
    t.check_reg("r2", 1, 2)
    t.r("l", 0x06000330, "r8")
    a("jsr     @r8\nmov     #3,r4\nmov     r0,r2")
    t.check_reg("r2", 0, 3)
    t.r("l", 0x06000334, "r8")
    a("jsr     @r8\nmov     #3,r4")


W9 = [("BIOS power-on memory clear (0x210)", plain(0x06000210)),
      ("BIOS CD init 1 (0x2DC)", plain(0x060002DC)),
      ("BIOS CD init 2 (0x29C)", plain(0x0600029C)),
      ("BIOS MPEG card check (0x274)", plain(0x06000274)),
      ("BIOS SCU mask calls", w9_mask),
      ("BIOS semaphores", w9_sem)]

# ------------------------------------------------------------------ W10 start-up

SBOX = 0x26080900          # cache-through: the slave's mailbox
S_ALIVE, S_WAKE, S_JOB, S_DONE, S_STOP = 0, 4, 8, 12, 16


def slave_code(a):
    a.label("slave_main")
    a.li("r10", SBOX)
    a.li("r11", 0xFFFFFE10)
    a("mov     #0,r0\nmov.b   r0,@r11         ; TIER\nadd     #1,r11")
    a.label("s_loop")
    a("mov.l   @r10,r0\nadd     #1,r0\nmov.l   r0,@r10         ; alive")
    a("mov.b   @r11,r0\ntst     #0x80,r0\nbt      s_job")
    a("mov     #0,r0\nmov.b   r0,@r11         ; ICF cleared\nmov.l   @(4,r10),r0\nadd     #1,r0\nmov.l   r0,@(4,r10)")
    a.label("s_job")
    a("mov.l   @(8,r10),r0\nmov.l   @(12,r10),r1\ncmp/eq  r0,r1\nbt      s_loop\nmov.l   r0,@(12,r10)\nbra     s_loop\nnop")


def w10_slave(t):
    a = t.a
    for off in (S_ALIVE, S_WAKE, S_JOB, S_DONE):
        t.w("l", SBOX + off, 0)
    t.r("l", 0x06000310, "r8")
    a.li("r4", 0x94)
    a.li("r5", "slave_main")
    # SYS_SETSINT writes into the table at VBR (Yabause bios.c): call it
    # with the BIOS's table, as a game does before it moves VBR
    a("stc     vbr,r9")
    a.li("r0", 0x06000000)
    a("ldc     r0,vbr\njsr     @r8\nnop\nldc     r9,vbr")
    t.smpc(0x02, 2)                              # SSHON
    t.poll("l", SBOX + S_ALIVE, 0xFFFF, "set", 3)


def w10_job(t):
    t.w("l", SBOX + S_JOB, 0x1234)
    t.poll("l", SBOX + S_DONE, 0xFFFFFFFF, "eq", 2, val=0x1234)
    t.w("l", SBOX + S_JOB, 0x77)
    t.poll("l", SBOX + S_DONE, 0xFFFFFFFF, "eq", 3, val=0x77)


def w10_wake(t):
    t.w("w", 0x21000000, 0)                      # SINIT: the slave's input capture
    t.poll("l", SBOX + S_WAKE, 0xFF, "eq", 2, val=1)
    t.w("w", 0x21000000, 0)
    t.poll("l", SBOX + S_WAKE, 0xFF, "eq", 3, val=2)


def w10_mixed(t):
    # a game's first second, waits interleaved: CD status, VDP1 plot, the
    # slave's job, a frame, the disc check
    t.cd([0x0000, 0, 0, 0], 2)
    vdp1_list(t)
    t.w("w", VDP1 + 0x04, 1)
    t.w("l", SBOX + S_JOB, 0x99)
    t.poll("w", VDP1 + 0x10, 2, "set", 3)
    t.poll("l", SBOX + S_DONE, 0xFFFFFFFF, "eq", 4, val=0x99)
    t.vblanks(1, 5)
    t.cd([0xE000, 0, 0, 0], 6, EFLS)
    t.cd([0xE100, 0, 0, 0], 7)
    t.check_reg("r9", 4, 8)


def w10_off(t):
    a = t.a
    t.smpc(0x03, 2)                              # SSHOFF
    t.vblanks(1, 3)
    t.r("l", SBOX + S_ALIVE, "r8")
    t.vblanks(1, 4)
    t.r("l", SBOX + S_ALIVE, "r2")
    ok = a.lab("ok")
    a("cmp/eq  r8,r2\nbt      %s" % ok)
    t.fail(5)
    a.label(ok)


W10 = [("slave started through the BIOS (SSHON)", w10_slave),
       ("slave does jobs through cache-through RAM", w10_job),
       ("slave woken through its FRT input capture", w10_wake),
       ("start-up waits in a row", w10_mixed),
       ("SSHOFF stops the slave", w10_off)]

# ------------------------------------------------------------------


def generate(name, tools):
    if name == "vdp1":
        return program("VDP1", W1)
    if name == "vdp2":
        return program("VDP2 and the SCU timers", W2)
    if name == "scudma":
        return program("SCU DMA", W3)
    if name == "scudsp":
        return program("SCU DSP", W4)
    if name == "smpc":
        return program("SMPC", W5)
    if name == "cd":
        return program("CD block", W6, disc="fill=DATA.BIN:10000")
    if name == "sound":
        prog = assemble(tools, M68K, "s68", "m68kasm")
        return program("sound", w7_tests(len(prog)), data=sound_data(prog))
    if name == "onchip":
        return program("SH-2 on-chip modules", W8)
    if name == "bios":
        return program("BIOS calls", W9)
    if name == "startup":
        return program("start-up order, two CPUs", W10, disc="stacks=0x06003000", slave=slave_code)
    raise SystemExit("unknown program " + name)


NAMES = ["vdp1", "vdp2", "scudma", "scudsp", "smpc", "cd", "sound", "onchip", "bios", "startup"]


def main():
    args = sys.argv[1:]
    if args == ["--list"]:
        print(" ".join(NAMES))
        return
    tools = "build"
    pos = []
    i = 0
    while i < len(args):
        if args[i] == "--tools":
            tools = args[i + 1]; i += 2
        else:
            pos.append(args[i]); i += 1
    name, out = pos
    open(out, "w").write(generate(name, tools))


if __name__ == "__main__":
    main()
