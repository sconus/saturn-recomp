; TEST shal, shar, shll, shlr, shll2/8/16, shlr2/8/16
; EXPECT r2=0x80000102 r3=1 r4=0xE0000040 r5=1 r6=0x80000102 r0=1 r7=0x60000040 r8=1
; EXPECT r9=0x204 r10=0x30000020 r11=0x8100 r12=0x00C00000 r13=0x00810000 r14=0x0000C000
start:
        mov.l   v,r1
        mov     r1,r2
        shal    r2
        movt    r3
        mov     r1,r4
        shar    r4
        movt    r5
        mov     r1,r6
        shll    r6
        movt    r0
        mov     r1,r7
        shlr    r7
        movt    r8
        mov     r1,r9
        shll2   r9
        mov     r1,r10
        shlr2   r10
        mov     r1,r11
        shll8   r11
        mov     r1,r12
        shlr8   r12
        mov     r1,r13
        shll16  r13
        mov     r1,r14
        shlr16  r14
        sleep
        .align  4
v:      .long   0xC0000081
