; TEST NBG2 with 2x1-page planes and four planes in the map, scrolled across page and plane edges; NBG3 scrolled past the end of its map (wrap) on top
; VDP2
; PIXEL 0,0=F80000 7,0=F80000 8,0=F8F8F8 319,7=F8F8F8 0,8=00F800 23,8=00F800 24,8=0000F8
; PIXEL 319,111=0000F8 0,111=00F800 0,112=00F800 24,112=F8F8F8 319,223=F8F8F8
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
        ; NBG2 (1-word names, 0x2000 a page, planes of 2x1 pages):
        ; plane A (map value 2 -> 0x4000): page 0 character 1, page 1 character 2
        ; plane B (4 -> 0x8000): page 0 character 3, page 1 character 4
        ; planes C and D (8 -> 0x10000): page 0 character 4, page 1 character 2
        .long   0x25E04001, 4096, 0x0001
        .long   0x25E06001, 4096, 0x0002
        .long   0x25E08001, 4096, 0x0003
        .long   0x25E0A001, 4096, 0x0004
        .long   0x25E10001, 4096, 0x0004
        .long   0x25E12001, 4096, 0x0002
        ; NBG3 (1x1-page planes): plane A (12 -> 0x18000) cell row 0 character 4,
        ; plane B (13 -> 0x1A000) cell row 0 character 1, the rest transparent
        .long   0x25E18001, 64, 0x0004
        .long   0x25E1A001, 64, 0x0001
        ; colour RAM: 1 red, 2 green, 3 blue, 4 white
        .long   0x25F00002, 4
        .word   0x001F, 0x03E0, 0x7C00, 0x7FFF
        .long   0x25F80020, 1           ; BGON: NBG2, NBG3
        .word   0x000C
        .align  4
        .long   0x25F80034, 2           ; PNCN2, PNCN3: 1-word names
        .word   0x8000, 0x8000
        .long   0x25F8003A, 1           ; PLSZ: NBG2 2x1 pages
        .word   0x0010
        .align  4
        .long   0x25F80048, 4           ; MPABN2, MPCDN2, MPABN3, MPCDN3
        .word   0x0402, 0x0808, 0x0D0C, 0x0C0C
        .long   0x25F80090, 4           ; SCXN2 1000, SCYN2 400, SCXN3 2040, SCYN3 0
        .word   1000, 400, 2040, 0
        .long   0x25F800FA, 1           ; PRINB: NBG2 1, NBG3 2
        .word   0x0201
        .align  4
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4
        .long   0
