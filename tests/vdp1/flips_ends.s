; TEST VDP1 texture reading: horizontal and vertical flip, transparent dot 0 and SPD, end codes (the second one ends the line, counted once per texture dot when scaled up), ECD
; VDP2
; A: dots 1-8; B: the same flipped horizontally
; PIXEL 0,0=080000 7,0=400000 0,2=400000 7,2=080000 8,0=000000
; C: 1 0 3 0 5 0 7 0, dot 0 transparent; D: with SPD dot 0 is drawn (0x10 white)
; PIXEL 0,4=080000 1,4=000000 2,4=180000 7,4=000000 1,6=F8F8F8 2,6=180000
; E: 1 F 2 3 F 4 5 6, the first end code is skipped, the second ends the line; F: ECD draws F
; PIXEL 0,8=080000 1,8=000000 2,8=100000 3,8=180000 4,8=000000 7,8=000000
; PIXEL 1,10=780000 4,10=780000 7,10=300000
; G: rows 1 and 2 flipped vertically
; PIXEL 0,12=100000 7,12=100000 0,13=080000
; E scaled to 16 dots: each texture dot twice; the doubled F counts once, the next F ends the line
; PIXEL 0,16=080000 1,16=080000 2,16=000000 3,16=000000 4,16=100000 7,16=180000
; PIXEL 8,16=000000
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
        .long   0x25C01000, 16          ; textures: A 0x1000, C 0x1008, E 0x1010, G 0x1018 (8 x 2)
        .word   0x1234, 0x5678, 0x0000, 0x0000, 0x1030, 0x5070, 0x0000, 0x0000
        .word   0x1F23, 0xF456, 0x0000, 0x0000, 0x1111, 0x1111, 0x2222, 0x2222
        .align  4
        .long   0x25F00020, 1          ; colour RAM 0x10: white
        .word   0x7FFF
        .align  4
        .long   0x25F00022, 15          ; colour RAM 0x11-0x1F: red = k
        .word   0x0001, 0x0002, 0x0003, 0x0004, 0x0005, 0x0006, 0x0007, 0x0008
        .word   0x0009, 0x000A, 0x000B, 0x000C, 0x000D, 0x000E, 0x000F
        .align  4
        .long   0x25C00000, 160          ; command tables from VDP1 VRAM 0
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x013F, 0x00DF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0010, 0x0200, 0x0101, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0010, 0x0000, 0x0000, 0x0010, 0x0200, 0x0101, 0x0000, 0x0002
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0010, 0x0201, 0x0101, 0x0000, 0x0004
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0040, 0x0010, 0x0201, 0x0101, 0x0000, 0x0006
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0010, 0x0202, 0x0101, 0x0000, 0x0008
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0080, 0x0010, 0x0202, 0x0101, 0x0000, 0x000A
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0020, 0x0000, 0x0000, 0x0010, 0x0203, 0x0102, 0x0000, 0x000C
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0001, 0x0000, 0x0000, 0x0010, 0x0202, 0x0101, 0x0000, 0x0010
        .word   0x0000, 0x0000, 0x000F, 0x0010, 0x0000, 0x0000, 0x0000, 0x0000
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
