; TEST VDP1 colour calculation: shadow, half luminance, half transparency (over RGB dots only), MSB on, Gouraud with half luminance and with half transparency
; VDP2
; over white: shadow halves the framebuffer; half luminance halves red; half transparency averages red and white
; PIXEL 0,0=787878 7,7=787878 8,0=780000 15,7=780000 16,0=F87878 23,7=F87878
; over palette dot 5 (blue): half transparency replaces, shadow leaves it, MSB on makes it RGB 0x8005
; PIXEL 24,0=F80000 32,0=0000F8 39,7=0000F8 40,0=280000 47,7=280000
; Gouraud 20 + 20 - 16 = 24 then halved; Gouraud 16 (no change) with half transparency over white; shadow over nothing
; PIXEL 48,0=606060 55,7=606060 56,0=F87878 63,7=F87878 64,0=000000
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
        .long   0x25C01800, 8          ; Gouraud tables: 20s, then 16s (no change)
        .word   0x5294, 0x5294, 0x5294, 0x5294, 0x4210, 0x4210, 0x4210, 0x4210
        .align  4
        .long   0x25F0000A, 1          ; colour RAM 5: blue
        .word   0x7C00
        .align  4
        .long   0x25C00000, 224          ; command tables from VDP1 VRAM 0
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x013F, 0x00DF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0017, 0x0000, 0x0017, 0x0007, 0x0000, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0001, 0x801F, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0007, 0x0000, 0x0007, 0x0007, 0x0000, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0002, 0x801F, 0x0000, 0x0000, 0x0008, 0x0000
        .word   0x000F, 0x0000, 0x000F, 0x0007, 0x0008, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0003, 0x801F, 0x0000, 0x0000, 0x0010, 0x0000
        .word   0x0017, 0x0000, 0x0017, 0x0007, 0x0010, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x0005, 0x0000, 0x0000, 0x0018, 0x0000
        .word   0x002F, 0x0000, 0x002F, 0x0007, 0x0018, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0003, 0x801F, 0x0000, 0x0000, 0x0018, 0x0000
        .word   0x001F, 0x0000, 0x001F, 0x0007, 0x0018, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0001, 0x801F, 0x0000, 0x0000, 0x0020, 0x0000
        .word   0x0027, 0x0000, 0x0027, 0x0007, 0x0020, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x8000, 0x801F, 0x0000, 0x0000, 0x0028, 0x0000
        .word   0x002F, 0x0000, 0x002F, 0x0007, 0x0028, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0006, 0xD294, 0x0000, 0x0000, 0x0030, 0x0000
        .word   0x0037, 0x0000, 0x0037, 0x0007, 0x0030, 0x0007, 0x0300, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0xFFFF, 0x0000, 0x0000, 0x0038, 0x0000
        .word   0x003F, 0x0000, 0x003F, 0x0007, 0x0038, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0007, 0x801F, 0x0000, 0x0000, 0x0038, 0x0000
        .word   0x003F, 0x0000, 0x003F, 0x0007, 0x0038, 0x0007, 0x0301, 0x0000
        .word   0x0004, 0x0000, 0x0001, 0x801F, 0x0000, 0x0000, 0x0040, 0x0000
        .word   0x0047, 0x0000, 0x0047, 0x0007, 0x0040, 0x0007, 0x0000, 0x0000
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
