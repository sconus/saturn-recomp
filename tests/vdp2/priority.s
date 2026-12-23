; TEST priority numbers: higher wins, NBG0 wins a tie with NBG1, transparent dots show what is below, N3TPON shows dot code 0 of NBG3
; VDP2
; PIXEL 0,0=F80000 319,31=F80000 0,32=00F800 5,47=00F800 0,48=0000F8 319,79=0000F8
; PIXEL 0,80=F8F8F8 0,95=F8F8F8 0,96=F8F800 100,200=F8F800
;
; Loader: a table of entries written with 16-bit writes
;   .long DEST, COUNT  then COUNT words, padded to 4 bytes   (copy)
;   .long DEST+1, COUNT, VALUE                              (fill)
;   .long 0                                                  (end)
; then the master sleeps with interrupts masked.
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
done:   sleep
        .align  4
table:
        ; characters 1-4 (16 colours, 32 bytes each): every dot 1, 2, 3, 4
        .long   0x25E00021, 16, 0x1111
        .long   0x25E00041, 16, 0x2222
        .long   0x25E00061, 16, 0x3333
        .long   0x25E00081, 16, 0x4444
        ; pages (1-word names): NBG0 at 0x4000, NBG1 0x6000, NBG2 0x8000, NBG3 0xA000
        .long   0x25E04001, 256, 0x0001     ; NBG0 cell rows 0-3: red
        .long   0x25E06001, 512, 0x0002     ; NBG1 rows 0-7: green
        .long   0x25E08301, 256, 0x0003     ; NBG2 rows 6-9: blue
        .long   0x25E0A001, 768, 0x0004     ; NBG3 rows 0-11: white, then character 0
        ; colour RAM: 0 yellow, 1 red, 2 green, 3 blue, 4 white
        .long   0x25F00000, 5
        .word   0x03FF, 0x001F, 0x03E0, 0x7C00, 0x7FFF
        .align  4
        .long   0x25F80020, 1           ; BGON: all four, N3TPON
        .word   0x080F
        .align  4
        .long   0x25F80030, 4           ; PNCN0-3: 1-word names
        .word   0x8000, 0x8000, 0x8000, 0x8000
        .long   0x25F80040, 8           ; maps: NBG0 2, NBG1 3, NBG2 4, NBG3 5
        .word   0x0202, 0x0202, 0x0303, 0x0303, 0x0404, 0x0404, 0x0505, 0x0505
        .long   0x25F80078, 4           ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F80088, 4           ; NBG1 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F800F8, 2           ; PRINA: NBG0 3, NBG1 3; PRINB: NBG2 5, NBG3 2
        .word   0x0303, 0x0205
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4
        .long   0
