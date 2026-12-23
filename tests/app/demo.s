; TEST app demo: the program packed into Demo.app by scripts/check.sh (plans/11-macos-app.md).
; At boot it reads a counter from backup RAM (byte 0x80 of it, after the "BackUpRam Format"
; header), adds one and writes it back. Every frame it waits for the start of V-blank, reads
; pad 1 with INTBACK and paints the back screen line by line: lines 0-111 are pad 1 (16 bands
; of 7 lines, bit 15 first: white when pressed, dark blue when not), lines 112-223 the boot
; counter (8 bands of 14 lines, bit 7 first: green when set, dark grey when not). The frame
; loop calls the painter through a computed address, so the app needs its second recompile pass.
; DISC
        .base   0x06004000
start:  mov.l   p_pv,r0         ; the address of paint_v, worked out at run time
        mov.l   c_mask,r1
        xor     r1,r0
        mov.l   p_vec,r1
        mov.l   r0,@r1
        mov.l   p_bup,r1
        mov.b   @r1,r0
        add     #1,r0
        mov.b   r0,@r1          ; backup RAM: one more boot
        mov.l   p_smpc,r0
        ldc     r0,gbr
        mov.l   p_vdp2,r8
        mov     #0,r1
        bsr     paint_all
        nop
        mov.l   p_bkta,r1
        mov.w   c_8000,r0
        mov.w   r0,@r1          ; BKTAU: a colour per line
        mov.w   c_0800,r0
        mov.w   r0,@(2,r1)      ; BKTAL: table at VRAM 0x1000
        mov.w   c_8000,r0
        mov.w   r0,@r8          ; TVMD: DISP, 320x224

loop:
w1:     mov.w   @(4,r8),r0      ; TVSTAT: wait while in V-blank
        tst     #8,r0
        bf      w1
w2:     mov.w   @(4,r8),r0      ; then for the next V-blank to start
        tst     #8,r0
        bt      w2
        bsr     intback
        nop
        mov.b   @(0x25,gbr),r0  ; OREG2, OREG3: port 1 data (0 = pressed)
        extu.b  r0,r1
        shll8   r1
        mov.b   @(0x27,gbr),r0
        extu.b  r0,r0
        or      r0,r1
        not     r1,r1
        mov.l   p_vec,r2        ; paint through an address kept in RAM, which
        mov.l   @r2,r2          ; the first recompile pass cannot follow
        jsr     @r2
        nop
        bra     loop
        nop

; reached only through the address in RAM: r1 = pad bits
paint_v:
        sts.l   pr,@-r15
        bsr     paint_all
        nop
        lds.l   @r15+,pr
        rts
        nop

; r1 = pad bits
paint_all:
        mov.l   p_tab,r4
        extu.w  r1,r5
        shll16  r5
        mov     #16,r3
        mov.w   c_dim1,r6
p1:     mov     r6,r7
        shll    r5              ; T = the next bit
        bf      p2
        mov.w   c_white,r7
p2:     mov     #7,r10
p3:     mov.w   r7,@r4
        dt      r10
        bf/s    p3
        add     #2,r4
        dt      r3
        bf      p1
        mov.l   p_bup,r1        ; the boot counter
        mov.b   @r1,r5
        shll16  r5
        shll8   r5
        mov     #8,r3
        mov.w   c_grey,r6
q1:     mov     r6,r7
        shll    r5
        bf      q2
        mov.w   c_green,r7
q2:     mov     #14,r10
q3:     mov.w   r7,@r4
        dt      r10
        bf/s    q3
        add     #2,r4
        dt      r3
        bf      q1
        rts
        nop

; INTBACK, pad data only, waiting on SF
intback:
i0:     mov.b   @(0x63,gbr),r0
        tst     #1,r0
        bf      i0
        mov     #1,r0
        mov.b   r0,@(0x63,gbr)  ; SF = 1
        mov     #0,r0
        mov.b   r0,@(0x01,gbr)  ; IREG0: no status
        mov     #8,r0
        mov.b   r0,@(0x03,gbr)  ; IREG1: pad data, 15-byte mode
        mov     #-16,r0
        mov.b   r0,@(0x05,gbr)  ; IREG2 = 0xF0
        mov     #0x10,r0
        mov.b   r0,@(0x1F,gbr)  ; COMREG: INTBACK
i1:     mov.b   @(0x63,gbr),r0
        tst     #1,r0
        bf      i1
        rts
        nop

c_8000: .word   0x8000
c_0800: .word   0x0800
c_white: .word  0x7FFF
c_dim1: .word   0x2800          ; blue 10
c_grey: .word   0x14A5          ; grey 5
c_green: .word  0x03E0          ; green 31
        .align  4
p_smpc: .long   0x20100000
p_vdp2: .long   0x25F80000
p_bkta: .long   0x25F800AC
p_tab:  .long   0x25E01000
p_bup:  .long   0x20180101
c_mask: .long   0x5A5A5A5A
p_vec:  .long   0x06003F00      ; work RAM word holding paint_v's address
p_pv:   .long   paint_v ^ 0x5A5A5A5A
