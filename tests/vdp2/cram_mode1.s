; TEST colour RAM mode 1 (2048 RGB555 colours, no mirroring) and colour RAM address offsets
; NBG0, 2048-colour cells, lines 0-31: every dot colour 0x500 = colour 1280 (red)
; NBG1, 16 colours, offset 5 (x 256 colours), lines 32-63: dot 1 = colour 1281 (blue)
; NBG2, 16 colours, lines 64-95: not shown, because NBG0 uses 2048 colours
; NBG3, 16 colours, offset 1, lines 96-127: dot 1 = colour 257 (green); colour 1 is white
; VDP2
; PIXEL 0,0=F80000 319,31=F80000 0,32=0000F8 319,63=0000F8 0,64=000000 0,96=00F800
; PIXEL 319,127=00F800 0,128=000000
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
        .long   0x25F8000E, 1           ; RAMCTL: colour RAM mode 1 (written first: it decides how colour RAM writes land)
        .word   0x1000
        .align  4
        ; characters 1-4 (16 colours, 32 bytes each): every dot 1, 2, 3, 4
        .long   0x25E00021, 16, 0x1111
        .long   0x25E00041, 16, 0x2222
        .long   0x25E00061, 16, 0x3333
        .long   0x25E00081, 16, 0x4444
        .long   0x25E00401, 64, 0x0500     ; character 0x20: 2048 colours, every dot 0x500
        .long   0x25E04001, 4096, 0x0040     ; NBG0 page: character 0x40 (all dots 0) everywhere: 2048-colour character 0 would
        ; overlap the 16-colour characters 1-3
        .long   0x25E04001, 256, 0x0020     ; NBG0 cell rows 0-3: character 0x20
        .long   0x25E06201, 256, 0x0001     ; NBG1 rows 4-7
        .long   0x25E08401, 256, 0x0001     ; NBG2 rows 8-11
        .long   0x25E0A601, 256, 0x0001     ; NBG3 rows 12-15
        .long   0x25F00002, 1          ; colour 1: white
        .word   0x7FFF
        .align  4
        .long   0x25F00202, 1          ; colour 257: green
        .word   0x03E0
        .align  4
        .long   0x25F00A00, 2          ; colours 1280, 1281: red, blue
        .word   0x001F, 0x7C00
        .align  4
        .long   0x25F80020, 1           ; BGON: all four
        .word   0x000F
        .align  4
        .long   0x25F80028, 1           ; CHCTLA: NBG0 2048 colours
        .word   0x0020
        .align  4
        .long   0x25F800E4, 1           ; CRAOFA: NBG1 5, NBG3 1
        .word   0x1050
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
