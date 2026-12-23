; TEST mov with @(disp,GBR), ldc Rm,GBR and stc GBR,Rn
; EXPECT mem32[0x200C]=0x8899AABB mem16[0x2002]=0xAABB mem8[0x2001]=0xBB
; EXPECT r2=0x8899AABB r3=0xFFFFAABB r4=0xFFFFFF99 r5=0x2000 gbr=0x2000
start:
        mov.l   p2000,r1
        ldc     r1,gbr
        mov.l   val,r0
        mov.l   r0,@(12,gbr)
        mov.w   r0,@(2,gbr)
        mov.b   r0,@(1,gbr)
        mov.l   @(12,gbr),r0
        mov     r0,r2
        mov.w   @(14,gbr),r0
        mov     r0,r3
        mov.b   @(13,gbr),r0
        mov     r0,r4
        stc     gbr,r5
        sleep
        .align  4
p2000:  .long   0x2000
val:    .long   0x8899AABB
