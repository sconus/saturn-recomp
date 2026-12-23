; TEST VDP1 distorted sprites (a quarter turn, a triangle with C = D) and a diamond polygon whose diagonal lines get the extra dots that close the holes
; VDP2
; quarter turn A(7,0) B(7,7) C(0,7) D(0,0): dot (x, y) shows texture row 7 - x, column y
; PIXEL 7,0=080000 7,7=400000 0,0=400000 0,7=780000 3,5=680000 4,5=300000
; triangle A(20,0) B(27,0) C = D (20,7): line i runs x 20 to 27 - i reading u = j * 8 / (8 - i), row i
; PIXEL 27,0=400000 20,4=400000 21,4=500000 23,4=700000 24,4=000000 20,7=400000
; PIXEL 21,7=000000
; diamond (70,0) (77,7) (70,14) (63,7): (70,1), (70,7) and (71,0) come only from the extra dots
; PIXEL 70,0=00F800 70,1=00F800 71,0=00F800 69,0=000000 70,7=00F800 77,7=00F800
; PIXEL 77,6=00F800 78,7=000000 63,7=00F800 62,7=000000 70,14=00F800 70,15=000000
; PIXEL 64,6=00F800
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
        .long   0x25C01000, 16          ; texture 8 x 8: rows 0-3 dot u + 1, rows 4-7 dot u + 8
        .word   0x1234, 0x5678, 0x1234, 0x5678, 0x1234, 0x5678, 0x1234, 0x5678
        .word   0x89AB, 0xCDEF, 0x89AB, 0xCDEF, 0x89AB, 0xCDEF, 0x89AB, 0xCDEF
        .align  4
        .long   0x25F00022, 15          ; colour RAM 0x11-0x1F: red = k
        .word   0x0001, 0x0002, 0x0003, 0x0004, 0x0005, 0x0006, 0x0007, 0x0008
        .word   0x0009, 0x000A, 0x000B, 0x000C, 0x000D, 0x000E, 0x000F
        .align  4
        .long   0x25C00000, 80          ; command tables from VDP1 VRAM 0
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x013F, 0x00DF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0002, 0x0000, 0x0080, 0x0010, 0x0200, 0x0108, 0x0007, 0x0000
        .word   0x0007, 0x0007, 0x0000, 0x0007, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0002, 0x0000, 0x0080, 0x0010, 0x0200, 0x0108, 0x0014, 0x0000
        .word   0x001B, 0x0000, 0x0014, 0x0007, 0x0014, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x83E0, 0x0000, 0x0000, 0x0046, 0x0000
        .word   0x004D, 0x0007, 0x0046, 0x000E, 0x003F, 0x0007, 0x0000, 0x0000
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
