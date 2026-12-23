; TEST VDP1 Gouraud shading of polygons: across, down, and the clamp of each channel at 0 and 31
; VDP2
; across: red = round(31 j / 15), green and blue 16 + 16 - 16
; PIXEL 0,0=008080 7,5=708080 8,9=888080 15,0=F88080 15,15=F88080
; down: red = round(31 i / 7)
; PIXEL 27,0=008080 20,3=688080 27,4=908080 20,7=F88080
; clamp: red 31 + 31 - 16 stays 31, green 0 + 0 - 16 stays 0, blue 20 + 20 - 16 = 24
; PIXEL 40,0=F800C0 43,3=F800C0 44,3=000000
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
done:   mov.l   nwait,r2
        mov.l   p_tvstat,r1
w0:     mov.w   @r1,r0
        tst     #8,r0           ; VBLANK
        bf      w0
w1:     mov.w   @r1,r0
        tst     #8,r0
        bt      w1
        dt      r2
        bf      w0
        sleep
        .align  4
p_tvstat: .long 0x25F80004
nwait:  .long   2
        .align  4
table:
        .long   0x25F800E0, 1          ; SPCTL
        .word   0x0020
        .align  4
        .long   0x25F800F0, 4          ; PRISA-PRISD: every sprite register at priority 6
        .word   0x0606, 0x0606, 0x0606, 0x0606
        .align  4
        .long   0x25F80000, 1          ; TVMD: display on
        .word   0x8000
        .align  4
        .long   0x25C01800, 12          ; Gouraud tables at 0x1800, 0x1808, 0x1810
        .word   0x4200, 0x421F, 0x421F, 0x4200, 0x4200, 0x4200, 0x421F, 0x421F
        .word   0x501F, 0x501F, 0x501F, 0x501F
        .align  4
        .long   0x25C00000, 80          ; command tables from VDP1 VRAM 0
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x013F, 0x00DF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0004, 0xC210, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x000F, 0x0000, 0x000F, 0x000F, 0x0000, 0x000F, 0x0300, 0x0000
        .word   0x0004, 0x0000, 0x0004, 0xC210, 0x0000, 0x0000, 0x0014, 0x0000
        .word   0x001B, 0x0000, 0x001B, 0x0007, 0x0014, 0x0007, 0x0301, 0x0000
        .word   0x0004, 0x0000, 0x0004, 0xD01F, 0x0000, 0x0000, 0x0028, 0x0000
        .word   0x002B, 0x0000, 0x002B, 0x0003, 0x0028, 0x0003, 0x0302, 0x0000
        .word   0x8000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .align  4
        .long   0x25D00000, 2          ; TVMR, FBCR
        .word   0x0000, 0x0000
        .align  4
        .long   0x25D00004, 1          ; PTMR: start drawing
        .word   0x0001
        .align  4
        .long   0
