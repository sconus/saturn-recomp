; TEST mov #imm, mov Rm,Rn, PC-relative mov.w/mov.l and mova
; EXPECT r0=lit_l r1=0xFFFFFF80 r2=0x7F r3=0x7F r4=0xFFFF8001 r5=0x12345678 r6=0x1234
; EXPECT cycles=10
start:
        mov     #-128,r1
        mov     #127,r2
        mov     r2,r3
        mov.w   lit_w,r4
        mov.l   lit_l,r5
        mov.w   lit_w2,r6
        mova    lit_l,r0
        sleep
        .align  4
lit_l:  .long   0x12345678
lit_w:  .word   0x8001
lit_w2: .word   0x1234
