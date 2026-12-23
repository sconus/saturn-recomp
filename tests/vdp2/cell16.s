; TEST NBG0 cells: 16 colours, 1x1 characters, 1-word names, palette numbers, horizontal and vertical flip, transparent dots over a one-colour back screen
; VDP2
; PIXEL 0,0=F80000 1,0=F8F8F8 2,0=00F800 7,0=F80000 3,5=F80000 8,0=00F800
; PIXEL 16,0=0000F8 17,0=000000 32,0=F80000 33,0=00F800 38,0=F8F8F8 39,0=F80000
; PIXEL 48,7=F80000 49,7=F8F8F8 50,7=00F800 48,0=F80000 52,0=F80000 100,100=00F800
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
        ; character 1 at VRAM 0x20: row 0 = dots 1 2 0 0 0 0 0 1, rows 1-7 all 1
        .long   0x25E00020, 2
        .word   0x1200, 0x0001
        .long   0x25E00025, 14, 0x1111
        ; pattern names (page at VRAM 0x10000, 64 cells a row, 2 bytes each)
        ; bits 15-12 palette, 11 vflip, 10 hflip, 9-0 character
        .long   0x25E10000, 1           ; cell 0,0: char 1, palette 0
        .word   0x0001
        .align  4
        .long   0x25E10004, 1           ; cell 2,0: palette 1
        .word   0x1001
        .align  4
        .long   0x25E10008, 1           ; cell 4,0: horizontal flip
        .word   0x0401
        .align  4
        .long   0x25E1000C, 1           ; cell 6,0: vertical flip
        .word   0x0801
        .align  4
        ; colour RAM (mode 0): 1 red, 2 white, 17 blue
        .long   0x25F00002, 2
        .word   0x001F, 0x7FFF
        .long   0x25F00022, 1
        .word   0x7C00
        .align  4
        ; back screen: one colour, green, at VRAM 0x7FFFE
        .long   0x25E7FFFE, 1
        .word   0x03E0
        .align  4
        .long   0x25F800AC, 2           ; BKTAU/BKTAL: BKTA = 0x3FFFF
        .word   0x0003, 0xFFFF
        .long   0x25F80020, 1           ; BGON: NBG0
        .word   0x0001
        .align  4
        .long   0x25F80030, 1           ; PNCN0: 1-word names, mode 0
        .word   0x8000
        .align  4
        .long   0x25F80040, 2           ; MPABN0/MPCDN0: every plane at 8 x 0x2000
        .word   0x0808, 0x0808
        .long   0x25F80078, 4           ; ZMXIN0..ZMYDN0: increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F800F8, 1           ; PRINA: NBG0 priority 1
        .word   0x0001
        .align  4
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4
        .long   0
