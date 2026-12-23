; TEST VDP2 sprite layer type 3 against NBG0 (priority 4): colour RAM offset, priority registers, a tie the sprite wins, priority 0, colour calculation on the colour RAM MSB with ratio register 1 over NBG0 and the back screen, colour offset
; VDP2
; PR 0 (6): red + offset; PR 1 (3): NBG0 blue; PR 2 (4): tie, the sprite; PR 3 (0): not shown
; PIXEL 0,0=F81000 7,7=F81000 8,0=0000F8 16,0=F81000 24,0=0000F8 48,0=0000F8
; CC 1 (ratio 16), colour RAM MSB 1: red 248 x 15 / 32 = 116, blue 248 x 17 / 32 = 131, then the offset; over the back screen (black)
; PIXEL 32,0=741083 39,7=741083 40,40=741000 48,40=000000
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
        .word   0x3003
        .align  4
        .long   0x25F800F0, 4          ; PRISA-PRISD: every sprite register at priority 6
        .word   0x0606, 0x0606, 0x0606, 0x0606
        .align  4
        .long   0x25F80000, 1          ; TVMD: display on
        .word   0x8000
        .align  4
        .long   0x25E00021, 16, 0x1111     ; character 1: every dot 1
        .long   0x25E04001, 256, 0x0001     ; NBG0 page at 0x4000: cell rows 0-3
        .long   0x25F00002, 1          ; colour RAM 1: blue
        .word   0x7C00
        .align  4
        .long   0x25F80020, 1          ; BGON: NBG0
        .word   0x0001
        .align  4
        .long   0x25F80030, 1          ; PNCN0: 1-word names
        .word   0x8000
        .align  4
        .long   0x25F80040, 2          ; NBG0 map: page 2
        .word   0x0202, 0x0202
        .align  4
        .long   0x25F80078, 4          ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .align  4
        .long   0x25F800F8, 1          ; PRINA: NBG0 priority
        .word   0x0004
        .align  4
        .long   0x25F800F0, 2          ; PRISA: S0 6, S1 3; PRISB: S2 4, S3 0
        .word   0x0306, 0x0004
        .align  4
        .long   0x25F80100, 1          ; CCRSA: S1 ratio 16
        .word   0x1000
        .align  4
        .long   0x25F800EC, 1          ; CCCTL: SPCCEN
        .word   0x0040
        .align  4
        .long   0x25F80110, 5          ; CLOFEN: sprite; CLOFSL: offset A; A = +0, +16, +0
        .word   0x0040, 0x0000, 0x0000, 0x0010, 0x0000
        .align  4
        .long   0x25F800E6, 1          ; CRAOFB: sprite colour RAM offset 0x100
        .word   0x0010
        .align  4
        .long   0x25F00220, 1          ; colour RAM 0x110: red
        .word   0x001F
        .align  4
        .long   0x25F00222, 1          ; colour RAM 0x111: red with the MSB
        .word   0x801F
        .align  4
        .long   0x25C00000, 128          ; command tables from VDP1 VRAM 0
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x013F, 0x00DF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x0010, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0007, 0x0000, 0x0007, 0x0007, 0x0000, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x2010, 0x0000, 0x0000, 0x0008, 0x0000
        .word   0x000F, 0x0000, 0x000F, 0x0007, 0x0008, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x4010, 0x0000, 0x0000, 0x0010, 0x0000
        .word   0x0017, 0x0000, 0x0017, 0x0007, 0x0010, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x6010, 0x0000, 0x0000, 0x0018, 0x0000
        .word   0x001F, 0x0000, 0x001F, 0x0007, 0x0018, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x0811, 0x0000, 0x0000, 0x0020, 0x0000
        .word   0x0027, 0x0000, 0x0027, 0x0007, 0x0020, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x0811, 0x0000, 0x0000, 0x0028, 0x0028
        .word   0x002F, 0x0028, 0x002F, 0x002F, 0x0028, 0x002F, 0x0000, 0x0000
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
