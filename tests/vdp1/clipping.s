; TEST VDP1 user clipping inside and outside (edges inclusive), local coordinates, and the system clipping corner
; VDP2
; inside (10,10)-(19,19)
; PIXEL 10,10=00F800 19,19=00F800 9,10=000000 10,9=000000 20,19=000000 5,5=000000
; outside (35,10)-(44,19)
; PIXEL 30,5=0000F8 34,10=0000F8 35,10=000000 44,19=000000 45,19=0000F8 40,20=0000F8
; local coordinates (100,100) move (0,0)-(3,3)
; PIXEL 100,100=F8F800 103,103=F8F800 104,103=000000 0,0=000000
; system clipping (99,59)
; PIXEL 90,50=F80000 99,59=F80000 100,59=000000 99,60=000000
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
        .long   0x25C00000, 176          ; command tables from VDP1 VRAM 0
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x013F, 0x00DF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0008, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x000A, 0x000A
        .word   0x0000, 0x0000, 0x0013, 0x0013, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0400, 0x83E0, 0x0000, 0x0000, 0x0005, 0x0005
        .word   0x0018, 0x0005, 0x0018, 0x0018, 0x0005, 0x0018, 0x0000, 0x0000
        .word   0x0008, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0023, 0x000A
        .word   0x0000, 0x0000, 0x002C, 0x0013, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0600, 0xFC00, 0x0000, 0x0000, 0x001E, 0x0005
        .word   0x0031, 0x0005, 0x0031, 0x0018, 0x001E, 0x0018, 0x0000, 0x0000
        .word   0x000A, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0064, 0x0064
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x83FF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0003, 0x0000, 0x0003, 0x0003, 0x0000, 0x0003, 0x0000, 0x0000
        .word   0x000A, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0063, 0x003B, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x801F, 0x0000, 0x0000, 0x005A, 0x0032
        .word   0x006D, 0x0032, 0x006D, 0x0045, 0x005A, 0x0045, 0x0000, 0x0000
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
