; TEST mac.w without saturation (64-bit) and with saturation (32-bit, MACH bit 0), lds MACH/MACL
; EXPECT r3=0xFFFFFFFF r4=0xFFFFFF34 r7=1 r8=0x7FFFFFFF r11=0x12340000 r12=0x11
start:
        mova    tab_a,r0
        mov     r0,r1
        mova    tab_b,r0
        mov     r0,r2
        clrmac
        mac.w   @r1+,@r2+
        mac.w   @r1+,@r2+
        sts     mach,r3
        sts     macl,r4
        stc     sr,r0
        or      #2,r0
        ldc     r0,sr
        mov.l   big,r5
        lds     r5,macl
        mov     #0,r6
        lds     r6,mach
        mac.w   @r1+,@r2+
        sts     mach,r7
        sts     macl,r8
        mov.l   hi,r9
        lds     r9,mach
        mov     #5,r10
        lds     r10,macl
        mac.w   @r1+,@r2+
        sts     mach,r11
        sts     macl,r12
        sleep
        .align  4
big:    .long   0x7FFFFFF0
hi:     .long   0x12340000
tab_a:  .word   2, -30, 0x10, 3
tab_b:  .word   3, 7, 0x10, 4
