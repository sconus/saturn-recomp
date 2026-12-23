; TEST VDP1 jump modes (assign, call, return, skip assign) and the sprite draw end: the SCU interrupt (level 2, vector 0x4D), EDSR during and after the drawing and after the change, LOPR, COPR, MODR
; VDP2
; ENTRY h_end
; EXPECT r10=1 r8=0 r3=2 r5=1 r6=0x30 r7=0x30 r9=0x1000
; red, green (called), yellow (the called table), then the skipped blue and the end at 0x180; white is never reached
; PIXEL 0,0=F80000 3,3=F80000 4,0=00F800 8,0=F8F800 11,3=F8F800 12,0=000000
; PIXEL 13,3=000000
;
; Loader: a table of entries written with 16-bit writes
;   .long DEST, COUNT  then COUNT words, padded to 4 bytes   (copy)
;   .long DEST+1, COUNT, VALUE                              (fill)
;   .long 0                                                  (end)
; then the master waits for NWAIT V-blank IN edges and sleeps with
; interrupts masked.
        .base   0x06004000
start:  mova    table,r0
        mov     r0,r1
next:   mov.l   @r1+,r2
        tst     r2,r2
        bt      done
        mov.l   @r1+,r3
        mov     r2,r0
        tst     #1,r0
        bf      fill
copy:   mov.w   @r1+,r0
        mov.w   r0,@r2
        dt      r3
        bf/s    copy
        add     #2,r2
        add     #3,r1
        mov     #-4,r0
        and     r0,r1
        bra     next
        nop
fill:   add     #-1,r2
        mov.l   @r1+,r0
fl:     mov.w   r0,@r2
        dt      r3
        bf/s    fl
        add     #2,r2
        bra     next
        nop
done:   mova    vectors,r0
        ldc     r0,vbr
        mov.l   p_icr,r1
        mov     #1,r0
        mov.w   r0,@r1          ; ICR: vectors come from the SCU
        mov.l   p_scu,r12
        mov.l   v_ims,r0
        mov.l   r0,@r12         ; IMS: the sprite draw end only
        mov     #0,r10
        mov     #-1,r3
        mov.l   p_vdp1,r11
        mov     #0x10,r0
        ldc     r0,sr           ; level 2 and above
        mov     #1,r0
        mov.w   r0,@(4,r11)     ; PTMR = 1: draw now
        mov.w   @(0x10,r11),r0  ; EDSR at once: still drawing
        mov     r0,r8
        mov     #2,r2
        mov.l   p_tvstat,r1
w0:     mov.w   @r1,r0
        tst     #8,r0
        bf      w0
w1:     mov.w   @r1,r0
        tst     #8,r0
        bt      w1
        dt      r2
        bf      w0
        mov.w   @(0x10,r11),r0  ; EDSR after the change: BEF
        mov     r0,r5
        mov.w   @(0x12,r11),r0  ; LOPR
        mov     r0,r6
        mov.w   @(0x14,r11),r0  ; COPR
        mov     r0,r7
        mov.w   @(0x16,r11),r0  ; MODR
        mov     r0,r9
        mov.l   v_none,r0
        mov.l   r0,@r12         ; IMS: all masked
        mov     #-16,r0
        ldc     r0,sr
        sleep

; sprite draw end: count it, read EDSR, clear the IST bit
h_end:  mov.l   r0,@-r15
        add     #1,r10
        mov.w   @(0x10,r11),r0
        mov     r0,r3
        mov.l   v_ist,r0
        mov.l   r0,@(4,r12)
        mov.l   @r15+,r0
        rte
        nop
        .align  4
p_icr:  .long   0xFFFFFEE0
p_scu:  .long   0x25FE00A0
v_ims:  .long   0x9FFF
v_none: .long   0xBFFF
v_ist:  .long   0xFFFFDFFF
p_vdp1: .long   0x25D00000
p_tvstat: .long 0x25F80004
vectors:
        .space  0x4D*4
        .long   h_end
        .space  0x32*4
        .align  4
table:
        .long   0x25C00000, 64          ; command tables 0x000-0x07F: sysclip; red, assign 0x100; white (skipped over); end
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x013F, 0x00DF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x1004, 0x0020, 0x0000, 0x801F, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0003, 0x0000, 0x0003, 0x0003, 0x0000, 0x0003, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0xFFFF, 0x0000, 0x0000, 0x000A, 0x0000
        .word   0x000D, 0x0000, 0x000D, 0x0003, 0x000A, 0x0003, 0x0000, 0x0000
        .word   0x8000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .align  4
        .long   0x25C00100, 48          ; 0x100: green, call 0x200; 0x120: blue, skip and assign 0x180; 0x140 end
        .word   0x2004, 0x0040, 0x0000, 0x83E0, 0x0000, 0x0000, 0x0004, 0x0000
        .word   0x0007, 0x0000, 0x0007, 0x0003, 0x0004, 0x0003, 0x0000, 0x0000
        .word   0x5004, 0x0030, 0x0000, 0xFC00, 0x0000, 0x0000, 0x000C, 0x0000
        .word   0x000F, 0x0000, 0x000F, 0x0003, 0x000C, 0x0003, 0x0000, 0x0000
        .word   0x8000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .align  4
        .long   0x25C00180, 16          ; 0x180: end
        .word   0x8000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .align  4
        .long   0x25C00200, 16          ; 0x200: yellow, return
        .word   0x3004, 0x0000, 0x0000, 0x83FF, 0x0000, 0x0000, 0x0008, 0x0000
        .word   0x000B, 0x0000, 0x000B, 0x0003, 0x0008, 0x0003, 0x0000, 0x0000
        .align  4
        .long   0x25F800E0, 1          ; SPCTL
        .word   0x0020
        .align  4
        .long   0x25F800F0, 4          ; PRISA-PRISD
        .word   0x0606, 0x0606, 0x0606, 0x0606
        .align  4
        .long   0x25F80000, 1          ; TVMD: display on
        .word   0x8000
        .align  4
        .long   0x25D00000, 2          ; TVMR, FBCR
        .word   0x0000, 0x0000
        .align  4
        .long   0
