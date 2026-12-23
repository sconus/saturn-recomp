; TEST NBG0 map offset (MPOFN): 1-word names, 2x2-cell characters (pages of 0x800 bytes), map
; registers all page 0 and map offset 1, so the map is page 64 = VRAM 0x20000 (red characters),
; not page 0 at VRAM 0 (white characters).
; VDP2
; PIXEL 0,0=F80000 319,223=F80000 17,40=F80000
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
        .long   0x25E10001, 64, 0x1111  ; character name 0x200 at 0x10000: all colour 1 (red)
        .long   0x25E10081, 64, 0x4444  ; character name 0x201 at 0x10080: all colour 4 (white)
        .long   0x25E00001, 1024, 0x0201 ; page 0 at VRAM 0: white characters (must not show)
        .long   0x25E20001, 1024, 0x0200 ; page 64 at VRAM 0x20000: red characters
        .long   0x25F80028, 1           ; CHCTLA: NBG0 16 colours, 2x2-cell characters
        .word   0x0001
        .align  4
        .long   0x25F80030, 1           ; PNCN0: 1-word names
        .word   0x8000
        .align  4
        .long   0x25F8003C, 1           ; MPOFN: NBG0 map offset 1
        .word   0x0001
        .align  4
        .long   0x25F80040, 2           ; MPABN0, MPCDN0: page 0 for every plane
        .word   0x0000, 0x0000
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
