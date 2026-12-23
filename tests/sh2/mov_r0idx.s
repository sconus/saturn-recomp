; TEST mov with @(R0,Rn) and @(R0,Rm)
; EXPECT mem32[0x2010]=0x89ABCDEF mem16[0x2004]=0xCDEF mem8[0x2007]=0xEF
; EXPECT r3=0x89ABCDEF r4=0xFFFFCDEF r5=0xFFFFFFAB
start:
        mov.l   p2000,r1
        mov.l   val,r2
        mov     #16,r0
        mov.l   r2,@(r0,r1)
        mov     #4,r0
        mov.w   r2,@(r0,r1)
        mov     #7,r0
        mov.b   r2,@(r0,r1)
        mov     #16,r0
        mov.l   @(r0,r1),r3
        mov     #18,r0
        mov.w   @(r0,r1),r4
        mov     #17,r0
        mov.b   @(r0,r1),r5
        sleep
        .align  4
p2000:  .long   0x2000
val:    .long   0x89ABCDEF
