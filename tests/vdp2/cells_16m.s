; TEST NBG0 cells in 16M colours (32-bit dots: bit 31 = shown, B 23-16, G 15-8, R 7-0).
; Character 0x20: left 4 dots of each row 0x80FF8040, right 4 dots 0x80102030, every row;
; cell rows 0-3. NBG1 is turned on but not shown: 16M colours on NBG0 leaves no room for it.
; VDP2
; PIXEL 0,0=4080FF 3,0=4080FF 4,0=302010 7,31=302010 8,0=4080FF 319,31=302010
; PIXEL 0,32=000000 0,40=000000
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
        .long   0x25E00400, 128          ; character 0x20: 16M colours
        .word   0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040
        .word   0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030
        .word   0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040
        .word   0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030
        .word   0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040
        .word   0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030
        .word   0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040
        .word   0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030
        .word   0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040
        .word   0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030
        .word   0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040
        .word   0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030
        .word   0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040
        .word   0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030
        .word   0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040, 0x80FF, 0x8040
        .word   0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030, 0x8010, 0x2030
        .align  4
        .long   0x25E04001, 256, 0x0020     ; NBG0 cell rows 0-3: character 0x20
        .long   0x25E06201, 256, 0x0004     ; NBG1 rows 4-7: white
        .long   0x25F00000, 5          ; colour RAM: 0 black, 1 red, 2 green, 3 blue, 4 white
        .word   0x0000, 0x001F, 0x03E0, 0x7C00, 0x7FFF
        .align  4
        .long   0x25F80020, 1           ; BGON: NBG0, NBG1
        .word   0x0003
        .align  4
        .long   0x25F80028, 1           ; CHCTLA: NBG0 16M colours
        .word   0x0040
        .align  4
        .long   0x25F80030, 4           ; PNCN0-3: 1-word names
        .word   0x8000, 0x8000, 0x8000, 0x8000
        .long   0x25F80040, 8           ; maps: NBG0 page 2, NBG1 3, NBG2 4, NBG3 5
        .word   0x0202, 0x0202, 0x0303, 0x0303, 0x0404, 0x0404, 0x0505, 0x0505
        .long   0x25F80078, 4           ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F80088, 4           ; NBG1 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F800F8, 2           ; PRINA, PRINB: all 1
        .word   0x0101, 0x0101
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4
        .long   0
