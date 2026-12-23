; TEST NBG0 bitmap 512x256 in 256 colours with a bitmap palette number, over an NBG1 bitmap in 32768 RGB colours with transparent dots, over a one-colour back screen
; VDP2
; PIXEL 0,0=F80000 319,9=F80000 0,10=00F800 0,5=0000F8 1,5=F8F8F8 2,5=00F8F8 3,5=F8F800
; PIXEL 0,50=00F8F8 0,100=808080 1,100=F80000 2,100=00F8F8 319,223=00F8F8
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
        ; NBG0 bitmap at VRAM 0 (512 bytes a row): rows 0-9 dot 1, rows 10-19
        ; dot 2, row 5 starts with dots 3 4 0 5
        .long   0x25E00001, 2560, 0x0101
        .long   0x25E01401, 2560, 0x0202
        .long   0x25E00A00, 2
        .word   0x0304, 0x0005
        ; NBG1 bitmap at VRAM 0x40000 (1024 bytes a row): all cyan, row 100
        ; starts with a transparent dot (MSB 0) and a red one
        .long   0x25E40001, 131072, 0xFFE0
        .long   0x25E59000, 2
        .word   0x0000, 0x801F
        ; back screen colour at VRAM 0x30000
        .long   0x25E30000, 1
        .word   0x4210
        .align  4
        .long   0x25F800AC, 2           ; BKTA = 0x18000
        .word   0x0001, 0x8000
        ; colour RAM 0x101-0x105: red, green, blue, white, yellow
        .long   0x25F00202, 5
        .word   0x001F, 0x03E0, 0x7C00, 0x7FFF, 0x03FF
        .align  4
        .long   0x25F80020, 1           ; BGON: NBG0, NBG1
        .word   0x0003
        .align  4
        .long   0x25F80028, 3           ; CHCTLA: NBG1 32768-colour bitmap, NBG0 256-colour bitmap; CHCTLB; BMPNA: NBG0 palette 1
        .word   0x3212, 0x0000, 0x0001
        .align  4
        .long   0x25F8003C, 1           ; MPOFN: NBG1 bitmap at 2 x 0x20000
        .word   0x0020
        .align  4
        .long   0x25F80078, 4           ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F80088, 4           ; NBG1 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F800F8, 1           ; PRINA: NBG0 2, NBG1 1
        .word   0x0102
        .align  4
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4
        .long   0
