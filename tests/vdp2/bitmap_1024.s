; TEST NBG0 bitmap 1024x256 in 256 colours (1024 bytes a row): rows 0-3 red, except the
; first two dots of row 1, which are white. Row 2 starts red (it would be white if rows were
; read 512 dots apart). Rows from 4 are dot 0: transparent, black back screen.
; VDP2
; PIXEL 0,0=F80000 0,1=F8F8F8 1,1=F8F8F8 2,1=F80000 0,2=F80000 319,3=F80000 0,4=000000
;
; Same loader as back_lines.s.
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
        .long   0x25F00000, 5           ; colour RAM: 0 black, 1 red, 2 green, 3 blue, 4 white
        .word   0x0000, 0x001F, 0x03E0, 0x7C00, 0x7FFF
        .align  4
        .long   0x25E00001, 2048, 0x0101 ; bitmap rows 0-3 at VRAM 0: dot 1 (red)
        .long   0x25E00400, 1           ; row 1 (offset 1024): dots 4 4 (white)
        .word   0x0404
        .align  4
        .long   0x25F800AC, 2           ; BKTA = 0x30000 (x2 = 0x60000, all zero): black back screen
        .word   0x0003, 0x0000
        .long   0x25F80028, 1           ; CHCTLA: NBG0 256-colour bitmap, 1024x256
        .word   0x001A
        .align  4
        .long   0x25F80078, 4           ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F800F8, 1           ; PRINA: NBG0 priority 1
        .word   0x0001
        .align  4
        .long   0x25F80020, 1           ; BGON: NBG0
        .word   0x0001
        .align  4
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4
        .long   0
