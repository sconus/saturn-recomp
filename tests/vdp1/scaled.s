; TEST VDP1 scaled sprites: two corners (enlarged, and mirrored when C is left of A), zoom points centre, lower right and upper left
; VDP2
; two corners (0,0)-(15,15): 16 dots read u = j * 8 / 16
; PIXEL 0,0=080000 1,0=080000 2,0=100000 14,15=400000 15,15=400000 16,0=000000
; PIXEL 0,16=000000
; zoom point centre (50,50), width 10, height 6: x 45-55, y 47-53; u = j * 8 / 11
; PIXEL 44,50=000000 45,50=080000 46,50=080000 47,50=100000 48,50=180000 49,50=180000
; PIXEL 50,50=200000 53,50=300000 54,50=380000 55,50=400000 56,50=000000 45,47=080000
; PIXEL 45,46=000000 45,53=080000 45,54=000000
; two corners (100,0)-(93,7): drawn from x 100 down to 93, mirrored
; PIXEL 100,0=080000 93,0=400000 99,3=100000 101,0=000000 92,0=000000
; zoom point lower right (150,40), width 7, height 3: x 143-150, y 37-40
; PIXEL 143,37=080000 150,40=400000 142,40=000000 150,36=000000 151,40=000000
; zoom point upper left (200,10), width 3, height 1: x 200-203 read u = 0, 2, 4, 6
; PIXEL 200,10=080000 201,10=180000 203,11=380000 204,10=000000 200,12=000000
; zoom point centre (250,50), odd width 7 and height 3: x 247-254 (the extra dot right), y 49-52 (below)
; PIXEL 246,50=000000 247,50=080000 254,50=400000 255,50=000000 247,48=000000 247,49=080000
; PIXEL 247,52=080000 247,53=000000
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
        .long   0x25C01000, 16          ; texture 8 x 8: column u has dot u + 1
        .word   0x1234, 0x5678, 0x1234, 0x5678, 0x1234, 0x5678, 0x1234, 0x5678
        .word   0x1234, 0x5678, 0x1234, 0x5678, 0x1234, 0x5678, 0x1234, 0x5678
        .align  4
        .long   0x25F00022, 15          ; colour RAM 0x11-0x1F: red = k
        .word   0x0001, 0x0002, 0x0003, 0x0004, 0x0005, 0x0006, 0x0007, 0x0008
        .word   0x0009, 0x000A, 0x000B, 0x000C, 0x000D, 0x000E, 0x000F
        .align  4
        .long   0x25C00000, 128          ; command tables from VDP1 VRAM 0
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x013F, 0x00DF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0001, 0x0000, 0x0000, 0x0010, 0x0200, 0x0108, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x000F, 0x000F, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0A01, 0x0000, 0x0000, 0x0010, 0x0200, 0x0108, 0x0032, 0x0032
        .word   0x000A, 0x0006, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0001, 0x0000, 0x0000, 0x0010, 0x0200, 0x0108, 0x0064, 0x0000
        .word   0x0000, 0x0000, 0x005D, 0x0007, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0F01, 0x0000, 0x0000, 0x0010, 0x0200, 0x0108, 0x0096, 0x0028
        .word   0x0007, 0x0003, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0501, 0x0000, 0x0000, 0x0010, 0x0200, 0x0108, 0x00C8, 0x000A
        .word   0x0003, 0x0001, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0A01, 0x0000, 0x0000, 0x0010, 0x0200, 0x0108, 0x00FA, 0x0032
        .word   0x0007, 0x0003, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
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
