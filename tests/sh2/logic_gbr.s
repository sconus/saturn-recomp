; TEST and.b/or.b/xor.b/tst.b #imm,@(R0,GBR) and tas.b
; EXPECT mem32[0x2000]=0x0AAF0F0F r3=1 r4=0 r6=1 r7=0 mem8[0x2010]=0x80
start:
        mov.l   p2000,r1
        ldc     r1,gbr
        mov.l   init,r2
        mov.l   r2,@r1
        mov     #0,r0
        and.b   #0x0F,@(r0,gbr)
        mov     #1,r0
        or.b    #0x0F,@(r0,gbr)
        mov     #2,r0
        xor.b   #0xFF,@(r0,gbr)
        mov     #3,r0
        tst.b   #0xF0,@(r0,gbr)
        movt    r3
        tst.b   #0x01,@(r0,gbr)
        movt    r4
        mov.l   p2010,r5
        tas.b   @r5
        movt    r6
        tas.b   @r5
        movt    r7
        sleep
        .align  4
p2000:  .long   0x2000
p2010:  .long   0x2010
init:   .long   0x5AA5F00F
