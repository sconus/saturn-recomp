; TEST VDP2 shadows from sprite type 3: normal shadow over NBG0 and the back screen, sprite shadow (MSB, also made by MSB on), transparent shadow with TPSDSL, a normal shadow below NBG0 does nothing
; VDP2
; normal shadow 0x07FE halves NBG0; 0x8010 is a sprite shadow (red halved); 0x8000 and MSB on over nothing are transparent shadows
; PIXEL 0,0=00007C 7,7=00007C 8,0=7C0000 16,0=00007C 24,0=00007C 31,7=00007C
; MSB on over red: sprite shadow; 0x27FE (priority 3) is below NBG0: nothing
; PIXEL 32,0=7C0000 40,0=0000F8 48,0=0000F8
; normal shadow over the back screen (white); a plain sprite
; PIXEL 0,40=7C7C7C 8,40=F80000 48,40=F8F8F8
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
        .word   0x0003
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
        .long   0x25F800E2, 1          ; SDCTL: TPSDSL, BKSDEN, N0SDEN
        .word   0x0121
        .align  4
        .long   0x25F00020, 1          ; colour RAM 0x10: red
        .word   0x001F
        .align  4
        .long   0x25C00000, 176          ; command tables from VDP1 VRAM 0
        .word   0x0009, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0000, 0x0000, 0x013F, 0x00DF, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x07FE, 0x0000, 0x0000, 0x0000, 0x0000
        .word   0x0007, 0x0000, 0x0007, 0x0007, 0x0000, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x8010, 0x0000, 0x0000, 0x0008, 0x0000
        .word   0x000F, 0x0000, 0x000F, 0x0007, 0x0008, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x8000, 0x0000, 0x0000, 0x0010, 0x0000
        .word   0x0017, 0x0000, 0x0017, 0x0007, 0x0010, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x8000, 0x0000, 0x0000, 0x0000, 0x0018, 0x0000
        .word   0x001F, 0x0000, 0x001F, 0x0007, 0x0018, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x0010, 0x0000, 0x0000, 0x0020, 0x0000
        .word   0x0027, 0x0000, 0x0027, 0x0007, 0x0020, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x8000, 0x0000, 0x0000, 0x0000, 0x0020, 0x0000
        .word   0x0027, 0x0000, 0x0027, 0x0007, 0x0020, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x27FE, 0x0000, 0x0000, 0x0028, 0x0000
        .word   0x002F, 0x0000, 0x002F, 0x0007, 0x0028, 0x0007, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x07FE, 0x0000, 0x0000, 0x0000, 0x0028
        .word   0x0007, 0x0028, 0x0007, 0x002F, 0x0000, 0x002F, 0x0000, 0x0000
        .word   0x0004, 0x0000, 0x0000, 0x0010, 0x0000, 0x0000, 0x0008, 0x0028
        .word   0x000F, 0x0028, 0x000F, 0x002F, 0x0008, 0x002F, 0x0000, 0x0000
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
