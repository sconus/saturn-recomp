; TEST back screen with one colour per line (BKCLMD), table at VRAM 0x40000, 320x224
; VDP2
; PIXEL 0,0=F80000 319,99=F80000 0,100=0000F8 160,223=0000F8 5,150=0000F8
;
; Every picture test uses the same loader: a table of entries
;   .long DEST, COUNT  then COUNT words of data, padded to 4 bytes (copy)
;   .long DEST+1, COUNT, VALUE                                 (fill)
;   .long 0                                                     (end)
; written with 16-bit writes, then the master sleeps with interrupts masked.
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
        ; back screen table: lines 0-99 red, 100-223 blue (RGB555: B 14-10, G 9-5, R 4-0)
        .long   0x25E40001, 100, 0x001F
        .long   0x25E400C9, 124, 0x7C00
        .long   0x25F800AC, 2           ; BKTAU: per line, BKTA = 0x20000 (x2 = 0x40000)
        .word   0x8002, 0x0000
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4
        .long   0
