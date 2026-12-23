; TEST VDP1 at 8 bits a dot, 1024 x 256 (TVM 1) shown on a 640-dot screen as sprite type 8: low 8 bits written, colour calculation ignored, priority bit
; VDP2
; at x 600: 0x05 (priority bit 0: red), 0x85 (priority bit 1: S1 is 0, not shown)
; PIXEL 600,0=F80000 607,7=F80000 608,0=000000 615,7=000000 599,0=000000
; polygons 0x0006 (half luminance ignored at 8 bits) and a 16-colour sprite: bank 0x40 + 3
; PIXEL 0,10=00F800 7,17=00F800 20,10=00F800 27,17=00F800 630,20=0000F8 637,27=0000F8
; PIXEL 638,27=000000 639,223=000000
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
        .word   0x0008
        .align  4
        .long   0x25F800F0, 4          ; PRISA-PRISD: every sprite register at priority 6
        .word   0x0606, 0x0606, 0x0606, 0x0606
        .align  4
        .long   0x25F80000, 1          ; TVMD: display on
        .word   0x8002
        .align  4
        .long   0x25C01000, 64          ; texture 16 x 8, 256 colours: 0x05 then 0x85
        .word   0x0505, 0x0505, 0x0505, 0x0505, 0x8585, 0x8585, 0x8585, 0x8585
        .word   0x0505, 0x0505, 0x0505, 0x0505, 0x8585, 0x8585, 0x8585, 0x8585
        .word   0x0505, 0x0505, 0x0505, 0x0505, 0x8585, 0x8585, 0x8585, 0x8585
        .word   0x0505, 0x0505, 0x0505, 0x0505, 0x8585, 0x8585, 0x8585, 0x8585
        .word   0x0505, 0x0505, 0x0505, 0x0505, 0x8585, 0x8585, 0x8585, 0x8585
        .word   0x0505, 0x0505, 0x0505, 0x0505, 0x8585, 0x8585, 0x8585, 0x8585
        .word   0x0505, 0x0505, 0x0505, 0x0505, 0x8585, 0x8585, 0x8585, 0x8585
        .word   0x0505, 0x0505, 0x0505, 0x0505, 0x8585, 0x8585, 0x8585, 0x8585
        .align  4
        .long   0x25C01080, 16          ; texture 8 x 8, 16 colours: dot 3
        .word   0x3333, 0x3333, 0x3333, 0x3333, 0x3333, 0x3333, 0x3333, 0x3333
        .word   0x3333, 0x3333, 0x3333, 0x3333, 0x3333, 0x3333, 0x3333, 0x3333
        .align  4
        .long   0x25F800F0, 1          ; PRISA: S0 priority 6, S1 0 (not shown)
        .word   0x0006
        .align  4
        .long   0x25F0000A, 1          ; colour RAM 5: red
        .word   0x001F
        .align  4
        .long   0x25F0000C, 1          ; colour RAM 6: green
        .word   0x03E0
        .align  4
        .long   0x25F00086, 1          ; colour RAM 0x43: blue
        .word   0x7C00
        .align  4
        .long   0x25C00000, 96          ; command tables from VDP1 VRAM 0
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x03FF, 0x00FF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0020, 0x0000, 0x0200, 0x0208, 0x0258, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x0006, 0x0000, 0x0000, 0x0000, 0x000A
        .word   0x0007, 0x000A, 0x0007, 0x0011, 0x0000, 0x0011, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0002, 0x0006, 0x0000, 0x0000, 0x0014, 0x000A
        .word   0x001B, 0x000A, 0x001B, 0x0011, 0x0014, 0x0011, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0040, 0x0210, 0x0108, 0x0276, 0x0014
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x8000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .align  4
        .long   0x25D00000, 2          ; TVMR, FBCR
        .word   0x0001, 0x0000
        .align  4
        .long   0x25D00004, 1          ; PTMR: start drawing
        .word   0x0001
        .align  4
        .long   0
