; TEST dmuls.l, dmulu.l, mul.l, muls.w, mulu.w, sts MACH/MACL
; EXPECT r3=0xFFFFFFFF r4=0xFFFFFFFA r5=2 r6=0xFFFFFFFA r7=0xFFFFFFFA r10=0xFFFFFFFB r11=0x0004FFFB
start:
        mov     #-2,r1
        mov     #3,r2
        dmuls.l r1,r2
        sts     mach,r3
        sts     macl,r4
        dmulu.l r1,r2
        sts     mach,r5
        sts     macl,r6
        mul.l   r1,r2
        sts     macl,r7
        mov.l   w1,r8
        mov     #5,r9
        muls.w  r8,r9
        sts     macl,r10
        mulu.w  r8,r9
        sts     macl,r11
        sleep
        .align  4
w1:     .long   0x0001FFFF
