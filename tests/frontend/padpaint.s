; TEST front end pad check (not a disc test: it never ends). Every frame it waits for the
; start of V-blank, reads both pads with INTBACK (pad data only, polled through SF) and paints
; the back screen line by line: lines 0-111 are port 1, lines 112-223 port 2, 16 bands of 7
; lines each for the 16 pad bits, bit 15 (Right) first. A pressed button's band is white, the
; rest dark blue (port 1) or dark red (port 2). Run by satview in scripts/check.sh.
; DISC
        .base   0x06004000
start:  mov.l   p_smpc,r0
        ldc     r0,gbr
        mov.l   p_vdp2,r8
        mov     #0,r1
        mov     #0,r2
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
        mov     #0,r2
        mov.b   @(0x29,gbr),r0  ; OREG4: port 2 status
        cmp/eq  #-15,r0         ; 0xF1: one pad
        bf      nopad2
        mov.b   @(0x2D,gbr),r0  ; OREG6, OREG7: port 2 data
        extu.b  r0,r2
        shll8   r2
        mov.b   @(0x2F,gbr),r0
        extu.b  r0,r0
        or      r0,r2
        not     r2,r2
nopad2: bsr     paint_all
        nop
        bra     loop
        nop

; paint both halves: r1 port 1 bits, r2 port 2 bits
paint_all:
        sts.l   pr,@-r15
        mov.l   p_tab,r4
        mov     r1,r5
        mov.w   c_dim1,r6
        bsr     paint
        nop
        mov     r2,r5
        mov.w   c_dim2,r6
        bsr     paint
        nop
        lds.l   @r15+,pr
        rts
        nop

; 16 bands of 7 lines from r4 (advanced), bits in r5 (bit 15 first), r6 = colour when not pressed
paint:  extu.w  r5,r5
        shll16  r5
        mov     #16,r3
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
c_dim2: .word   0x000A          ; red 10
        .align  4
p_smpc: .long   0x20100000
p_vdp2: .long   0x25F80000
p_bkta: .long   0x25F800AC
p_tab:  .long   0x25E01000
