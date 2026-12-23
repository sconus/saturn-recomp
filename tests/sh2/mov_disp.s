; TEST mov with @(disp,Rn) and @(disp,Rm)
; EXPECT mem32[0x2008]=0xA1B2C3D4 mem8[0x2001]=0xFE mem16[0x2004]=0xFFFE
; EXPECT r3=0xFFFFFFB2 r4=0xFFFFC3D4 r5=0xA1B2C3D4 mem32[0x203C]=0x2000
start:
        mov.l   p2000,r1
        mov.l   val,r2
        mov.l   r2,@(8,r1)
        mov     #-2,r0
        mov.b   r0,@(1,r1)
        mov.w   r0,@(4,r1)
        mov.b   @(9,r1),r0
        mov     r0,r3
        mov.w   @(10,r1),r0
        mov     r0,r4
        mov.l   @(8,r1),r5
        mov.l   r1,@(60,r1)
        sleep
        .align  4
p2000:  .long   0x2000
val:    .long   0xA1B2C3D4
