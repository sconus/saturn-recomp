; TEST mac.l without and with saturation (S bit), clrmac, post-increment
; EXPECT r3=1 r4=0xFFFFFFFE r5=0x7FFF r6=0xFFFFFFFF r7=0xFFFF8000 r8=0
; EXPECT r1=tab_a_end r2=tab_b_end s=1
start:
        mova    tab_a,r0
        mov     r0,r1
        mova    tab_b,r0
        mov     r0,r2
        clrmac
        mac.l   @r1+,@r2+
        mac.l   @r1+,@r2+
        sts     mach,r3
        sts     macl,r4
        stc     sr,r0
        or      #2,r0
        ldc     r0,sr
        clrmac
        mac.l   @r1+,@r2+
        sts     mach,r5
        sts     macl,r6
        clrmac
        mac.l   @r1+,@r2+
        sts     mach,r7
        sts     macl,r8
        sleep
        .align  4
tab_a:  .long   0x10000, 0x7FFFFFFF, 0x7FFFFFFF, 0x80000001
tab_a_end:
tab_b:  .long   0x10000, 2, 0x7FFFFFFF, 0x7FFFFFFF
tab_b_end:
