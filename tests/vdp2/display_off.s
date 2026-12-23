; TEST display off (TVMD DISP = 0) with BDCLMD = 0: the whole screen is black, not the red back screen
; VDP2
; PIXEL 0,0=000000 319,223=000000 160,100=000000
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
        .long   0x25E40000, 1           ; back screen colour: red
        .word   0x001F
        .align  4
        .long   0x25F800AC, 2           ; BKTA = 0x20000 (x2 = 0x40000), one colour
        .word   0x0002, 0x0000
        .long   0x25F80000, 1           ; TVMD: DISP = 0, BDCLMD = 0, 320x224
        .word   0x0000
        .align  4
        .long   0
