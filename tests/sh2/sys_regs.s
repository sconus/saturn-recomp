; TEST lds/sts and ldc/stc (register and stack forms) for PR, MACH, MACL, SR, GBR, VBR; SR mask
; EXPECT r7=0x11111111 r8=0x4000 r9=0xF0 r11=0x3F3 gbr=0x5000 mach=0x22222222 macl=0x33333333
; EXPECT r15=0xF0000 sr=0xF0 mem32[0xEFFE8]=0xF0 mem32[0xEFFFC]=0x11111111 mem32[0xEFFEC]=0x5000
start:
        mov.l   v1,r1
        mov.l   v2,r2
        mov.l   v3,r3
        lds     r1,pr
        lds     r2,mach
        lds     r3,macl
        sts.l   pr,@-r15
        sts.l   mach,@-r15
        sts.l   macl,@-r15
        mov.l   p_vbr,r4
        ldc     r4,vbr
        stc.l   vbr,@-r15
        mov.l   p_gbr,r5
        ldc     r5,gbr
        stc.l   gbr,@-r15
        stc.l   sr,@-r15
        mov     #0,r0
        lds     r0,pr
        lds     r0,mach
        lds     r0,macl
        ldc     r0,vbr
        ldc     r0,gbr
        mov     #-1,r10
        ldc     r10,sr
        stc     sr,r11
        ldc.l   @r15+,sr
        ldc.l   @r15+,gbr
        ldc.l   @r15+,vbr
        lds.l   @r15+,macl
        lds.l   @r15+,mach
        lds.l   @r15+,pr
        sts     pr,r7
        stc     vbr,r8
        stc     sr,r9
        sleep
        .align  4
v1:     .long   0x11111111
v2:     .long   0x22222222
v3:     .long   0x33333333
p_vbr:  .long   0x4000
p_gbr:  .long   0x5000
