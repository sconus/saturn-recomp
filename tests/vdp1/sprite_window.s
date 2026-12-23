; TEST VDP2 sprite window (SPWINEN, type 3): MSB dots are inside it and hide NBG0, a window-only dot is transparent, no MSB shadow; window 0 hides part of the sprite layer (WCTLC)
; VDP2
; 0x8000: window only, NBG0 hidden, the back screen shows; 0x8010: window and red, not halved; 0x0010 red
; PIXEL 0,0=F8F8F8 7,7=F8F8F8 8,0=F80000 16,0=F80000
; 0x2010 (priority 3) below NBG0; 0xA010: window hides NBG0, the sprite shows
; PIXEL 24,0=0000F8 32,0=F80000 39,7=F80000 40,0=0000F8
; window 0 hides the sprite layer at x 48-55
; PIXEL 48,0=0000F8 55,7=0000F8 56,0=F80000 63,7=F80000 64,0=0000F8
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
        .word   0x0013
        .align  4
        .long   0x25F800F0, 4          ; PRISA-PRISD: every sprite register at priority 6
        .word   0x0606, 0x0606, 0x0606, 0x0606
        .align  4
        .long   0x25F80000, 1          ; TVMD: display on
        .word   0x8000
        .align  4
        .long   0x25E00021, 16, 0x1111     ; character 1: every dot 1
        .long   0x25E04001, 256, 0x0001     ; NBG0 page at 0x4000: cell rows 0-3
        .long   0x25F00002, 1          ; colour RAM 1: blue
        .word   0x7C00
        .align  4
        .long   0x25F80020, 1          ; BGON: NBG0
        .word   0x0001
        .align  4
        .long   0x25F80030, 1          ; PNCN0: 1-word names
        .word   0x8000
        .align  4
        .long   0x25F80040, 2          ; NBG0 map: page 2
        .word   0x0202, 0x0202
        .align  4
        .long   0x25F80078, 4          ; NBG0 increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .align  4
        .long   0x25F800F8, 1          ; PRINA: NBG0 priority
        .word   0x0004
        .align  4
        .long   0x25E10000, 1          ; back screen colour: white
        .word   0x7FFF
        .align  4
        .long   0x25F800AC, 2          ; BKTA: 0x10000
        .word   0x0000, 0x8000
        .align  4
        .long   0x25F800F0, 1          ; PRISA: S0 6, S1 3
        .word   0x0306
        .align  4
        .long   0x25F800D0, 1          ; WCTLA: NBG0 hidden inside the sprite window
        .word   0x0020
        .align  4
        .long   0x25F800D4, 1          ; WCTLC: the sprite layer hidden inside window 0
        .word   0x0200
        .align  4
        .long   0x25F800C0, 4          ; window 0: x 48-55 (hi-res units), all lines
        .word   0x0060, 0x0000, 0x006E, 0x00DF
        .align  4
        .long   0x25F00020, 1          ; colour RAM 0x10: red
        .word   0x001F
        .align  4
        .long   0x25C00000, 128          ; command tables from VDP1 VRAM 0
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x013F, 0x00DF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x8000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0007, 0x0000, 0x0007, 0x0007, 0x0000, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x8010, 0x0000, 0x0000, 0x0008, 0x0000
        .word   0x000F, 0x0000, 0x000F, 0x0007, 0x0008, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x0010, 0x0000, 0x0000, 0x0010, 0x0000
        .word   0x0017, 0x0000, 0x0017, 0x0007, 0x0010, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x2010, 0x0000, 0x0000, 0x0018, 0x0000
        .word   0x001F, 0x0000, 0x001F, 0x0007, 0x0018, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0xA010, 0x0000, 0x0000, 0x0020, 0x0000
        .word   0x0027, 0x0000, 0x0027, 0x0007, 0x0020, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x0010, 0x0000, 0x0000, 0x0030, 0x0000
        .word   0x003F, 0x0000, 0x003F, 0x0007, 0x0030, 0x0007, 0x0000, 0x0000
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
