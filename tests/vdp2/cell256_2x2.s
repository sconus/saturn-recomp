; TEST NBG1 cells: 256 colours, 2x2 characters, 2-word names, flips of a whole 2x2 character, palette number
; VDP2
; PIXEL 0,0=F8F800 1,0=F80000 8,0=00F800 0,8=0000F8 8,8=F8F8F8 15,15=F8F8F8
; PIXEL 32,0=00F800 47,0=F8F800 40,0=F80000 32,8=F8F8F8
; PIXEL 64,15=F8F800 64,0=0000F8 72,15=00F800 64,7=0000F8
; PIXEL 111,15=F80000 96,0=404040 96,15=00F8F8 111,0=808080 110,15=F800F8 20,0=000000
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
        ; 2x2 character at VRAM 0x1000 (character number 0x80), 64 bytes a cell:
        ; cell 0 (top left) dots 1 with dot 5 at its top left, cell 1 dots 2,
        ; cell 2 (bottom left) dots 3, cell 3 dots 4
        .long   0x25E01000, 1
        .word   0x0501
        .align  4
        .long   0x25E01003, 31, 0x0101
        .long   0x25E01041, 32, 0x0202
        .long   0x25E01081, 32, 0x0303
        .long   0x25E010C1, 32, 0x0404
        ; 2-word names, page at VRAM 0x20000, 32 characters a row, 4 bytes each:
        ; bit 31 vflip, 30 hflip, 22-16 palette, 14-0 character
        .long   0x25E20000, 2           ; character 0,0
        .word   0x0000, 0x0080
        .long   0x25E20008, 2           ; character 2,0: horizontal flip
        .word   0x4000, 0x0080
        .long   0x25E20010, 2           ; character 4,0: vertical flip
        .word   0x8000, 0x0080
        .long   0x25E20018, 2           ; character 6,0: both flips, palette 0x10
        .word   0xC010, 0x0080
        ; colour RAM (mode 0)
        .long   0x25F00002, 5           ; 1 red, 2 green, 3 blue, 4 white, 5 yellow
        .word   0x001F, 0x03E0, 0x7C00, 0x7FFF, 0x03FF
        .align  4
        .long   0x25F00202, 5           ; 0x101 magenta, cyan, grey, dark grey, red
        .word   0x7C1F, 0x7FE0, 0x4210, 0x2108, 0x001F
        .align  4
        .long   0x25F80020, 1           ; BGON: NBG1
        .word   0x0002
        .align  4
        .long   0x25F80028, 1           ; CHCTLA: NBG1 256 colours, 2x2 characters
        .word   0x1100
        .align  4
        .long   0x25F80032, 1           ; PNCN1: 2-word names
        .word   0x0000
        .align  4
        .long   0x25F80044, 2           ; MPABN1/MPCDN1: every plane at 0x20 x 0x1000
        .word   0x2020, 0x2020
        .long   0x25F80088, 4           ; ZMXIN1..ZMYDN1: increments 1.0
        .word   0x0001, 0x0000, 0x0001, 0x0000
        .long   0x25F800F8, 1           ; PRINA: NBG1 priority 1
        .word   0x0100
        .align  4
        .long   0x25F80000, 1           ; TVMD: DISP, 320x224
        .word   0x8000
        .align  4
        .long   0
