; TEST and, or, xor, tst (register and #imm forms)
; EXPECT r3=0xF000F000 r4=0xFFF0FFF0 r5=0x0FF00FF0 r6=0xC0 r7=0 r9=1 r10=0 r11=1
start:
        mov.l   v1,r1
        mov.l   v2,r2
        mov     r1,r3
        and     r2,r3
        mov     r1,r4
        or      r2,r4
        mov     r1,r5
        xor     r2,r5
        mov     r1,r0
        and     #0x3C,r0
        or      #0x0F,r0
        xor     #0xFF,r0
        mov     r0,r6
        tst     r1,r2
        movt    r7
        mov.l   v3,r8
        tst     r1,r8
        movt    r9
        tst     #0x40,r0
        movt    r10
        tst     #0x3F,r0
        movt    r11
        sleep
        .align  4
v1:     .long   0xF0F0F0F0
v2:     .long   0xFF00FF00
v3:     .long   0x0F0F0F0F
