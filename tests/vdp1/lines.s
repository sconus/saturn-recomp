; TEST VDP1 lines (rounding halves away from zero in both directions), a polyline, a Gouraud line and a mesh polygon
; VDP2
; line (0,0)-(10,4): y = round(4j / 10), one dot per step
; PIXEL 0,0=F8F8F8 2,1=F8F8F8 2,0=000000 5,2=F8F8F8 8,3=F8F8F8 8,4=000000
; PIXEL 9,4=F8F8F8 10,4=F8F8F8 11,4=000000
; line (0,10)-(4,12): y 10.5 and 11.5 round up; line (20,12)-(16,10): 11.5 and 10.5 round down
; PIXEL 1,11=F8F8F8 1,10=000000 3,12=F8F8F8 3,11=000000 19,11=F8F8F8 19,12=000000
; PIXEL 17,10=F8F8F8 17,11=000000 16,10=F8F8F8
; polyline (30,0) (40,0) (40,10) (30,10): the outline only
; PIXEL 35,0=F80000 40,5=F80000 35,10=F80000 30,5=F80000 35,5=000000
; mesh: only dots with x + y even
; PIXEL 50,0=00F800 51,0=000000 51,1=00F800 57,7=00F800 56,7=000000
; Gouraud line: red 16 + (16 + j) - 16
; PIXEL 0,20=800000 3,20=980000 8,20=C00000 9,20=000000
;
; Loader: a table of entries written with 16-bit writes
;   .long DEST, COUNT  then COUNT words, padded to 4 bytes   (copy)
;   .long DEST+1, COUNT, VALUE                              (fill)
;   .long 0                                                  (end)
; then the master waits for NWAIT V-blank IN edges and sleeps with
; interrupts masked.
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
done:   mov.l   nwait,r2
        mov.l   p_tvstat,r1
w0:     mov.w   @r1,r0
        tst     #8,r0           ; VBLANK
        bf      w0
w1:     mov.w   @r1,r0
        tst     #8,r0
        bt      w1
        dt      r2
        bf      w0
        sleep
        .align  4
p_tvstat: .long 0x25F80004
nwait:  .long   2
        .align  4
table:
        .long   0x25F800E0, 1          ; SPCTL
        .word   0x0020
        .align  4
        .long   0x25F800F0, 4          ; PRISA-PRISD: every sprite register at priority 6
        .word   0x0606, 0x0606, 0x0606, 0x0606
        .align  4
        .long   0x25F80000, 1          ; TVMD: display on
        .word   0x8000
        .align  4
        .long   0x25C01800, 2          ; Gouraud table at 0x1800: red 16 to 24
        .word   0x4210, 0x4218
        .align  4
        .long   0x25C00000, 128          ; command tables from VDP1 VRAM 0
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x013F, 0x00DF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0006, 0x0000, 0x0000, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x000A, 0x0004, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0006, 0x0000, 0x0000, 0xFFFF, 0x0000, 0x0000, 0x0000, 0x000A
        .word   0x0004, 0x000C, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0006, 0x0000, 0x0000, 0xFFFF, 0x0000, 0x0000, 0x0014, 0x000C
        .word   0x0010, 0x000A, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0005, 0x0000, 0x0000, 0x801F, 0x0000, 0x0000, 0x001E, 0x0000
        .word   0x0028, 0x0000, 0x0028, 0x000A, 0x001E, 0x000A, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0100, 0x83E0, 0x0000, 0x0000, 0x0032, 0x0000
        .word   0x0039, 0x0000, 0x0039, 0x0007, 0x0032, 0x0007, 0x0000, 0x0000
        .word   0x0006, 0x0000, 0x0004, 0x8010, 0x0000, 0x0000, 0x0000, 0x0014
        .word   0x0008, 0x0014, 0x0000, 0x0000, 0x0000, 0x0000, 0x0300, 0x0000
        .word   0x8000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .align  4
        .long   0x25D00000, 2          ; TVMR, FBCR
        .word   0x0000, 0x0000
        .align  4
        .long   0x25D00004, 1          ; PTMR: start drawing
        .word   0x0001
        .align  4
        .long   0
