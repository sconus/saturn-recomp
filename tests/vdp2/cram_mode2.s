; TEST colour RAM mode 2 (1024 RGB888 colours, 4 bytes each: B in bits 23-16, G 15-8, R 7-0),
; offsets in units of 256 colours with the top bit of the address dropped, and NBG1 RGB555 cells
; NBG0, 16 colours, offset 1, lines 0-31: dot 1 = colour 257 = 0x00123456
; NBG1, 32768-colour cells, lines 32-63: every dot 0xFC1F (blue 31, green 0, red 31)
; NBG2, 16 colours, offset 5, lines 64-95: colour 1281, top bit dropped: also colour 257
; NBG3, 16 colours, palette 2, lines 96-127: not shown, because NBG1 uses 32768 colours
; VDP2
; PIXEL 0,0=563412 319,31=563412 0,32=F800F8 319,63=F800F8 0,64=563412 319,95=563412
; PIXEL 0,96=000000 0,128=000000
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
        .long   0x25F8000E, 1           ; RAMCTL: colour RAM mode 2
        .word   0x2000
        .align  4
        ; characters 1-4 (16 colours, 32 bytes each): every dot 1, 2, 3, 4
        .long   0x25E00021, 16, 0x1111
        .long   0x25E00041, 16, 0x2222
        .long   0x25E00061, 16, 0x3333
        .long   0x25E00081, 16, 0x4444
        .long   0x25E00401, 64, 0xFC1F     ; character 0x20: 32768 colours, every dot 0xFC1F
        .long   0x25E04001, 256, 0x0001     ; NBG0 cell rows 0-3
        .long   0x25E06201, 256, 0x0020     ; NBG1 rows 4-7: character 0x20
        .long   0x25E08401, 256, 0x0001     ; NBG2 rows 8-11
        .long   0x25E0A601, 256, 0x2001     ; NBG3 rows 12-15, palette 2
        .long   0x25F00404, 2          ; colour 257: 0x00123456
        .word   0x0012, 0x3456
        .align  4
        .long   0x25F00084, 2          ; colour 33: 0x00ABCDEF
        .word   0x00AB, 0xCDEF
        .align  4
        .long   0x25F80020, 1           ; BGON: all four
        .word   0x000F
        .align  4
        .long   0x25F80028, 1           ; CHCTLA: NBG1 32768 colours
        .word   0x3000
        .align  4
        .long   0x25F800E4, 1           ; CRAOFA: NBG0 1, NBG2 5
        .word   0x0501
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
