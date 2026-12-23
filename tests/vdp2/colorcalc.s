; TEST colour calculation by ratio (top image side): NBG0 16:16 over NBG1, NBG1 31:1 over the back screen; colour offset A on NBG0 (with clamping) and offset B on the back screen
; VDP2
; PIXEL 0,0=8C00FF 319,31=8C00FF 0,32=0404F4 319,63=0404F4 0,64=008090 319,223=008090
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
        .long   0x25E04001, 256, 0x0001     ; NBG0 (page 0x4000) cell rows 0-3: red
        .long   0x25E06001, 512, 0x0003     ; NBG1 (page 0x6000) rows 0-7: blue
        .long   0x25F00002, 4               ; colour RAM: 1 red, 2 green, 3 blue, 4 white
        .word   0x001F, 0x03E0, 0x7C00, 0x7FFF
        .long   0x25E30000, 1               ; back screen colour (VRAM 0x30000): grey
        .word   0x4210
        .align  4
        .long   0x25F800AC, 2
        .word   0x0001, 0x8000
        .long   0x25F80020, 1               ; BGON: NBG0, NBG1
        .word   0x0003
        .align  4
        .long   0x25F80030, 2               ; PNCN0-1: 1-word names
        .word   0x8000, 0x8000
        .long   0x25F80040, 4               ; maps: NBG0 2, NBG1 3
        .word   0x0202, 0x0202, 0x0303, 0x0303
        .long   0x25F80078, 4               ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F80088, 4               ; NBG1 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F800F8, 1               ; PRINA: NBG0 3, NBG1 2
        .word   0x0203
        .align  4
        .long   0x25F800EC, 1               ; CCCTL: NBG0 and NBG1, ratio mode, top image side
        .word   0x0003
        .align  4
        .long   0x25F80108, 1               ; CCRNA: NBG1 0 (31:1), NBG0 15 (16:16)
        .word   0x000F
        .align  4
        .long   0x25F80110, 8               ; CLOFEN NBG0 + back, CLOFSL back = B, offsets A (+16, -16, +255), B (-128, 0, +16)
        .word   0x0021, 0x0020, 0x0010, 0x01F0, 0x00FF, 0x0180, 0x0000, 0x0010
        .long   0x25F80000, 1               ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4
        .long   0
