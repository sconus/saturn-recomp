; TEST mov.b/w/l Rm,@Rn and @Rm,Rn, with sign extension on loads
; EXPECT mem32[0x2000]=0x80FF7FFE mem32[0x2004]=0xDEADBEEF
; EXPECT r4=0xFFFFFF80 r5=0xFFFF80FF r6=0x80FF7FFE r7=0x7F
start:
        mov.l   p2000,r1
        mov     #-128,r2
        mov.b   r2,@r1          ; 0x2000 = 80
        mov     #-1,r2
        mov     r1,r3
        add     #1,r3
        mov.b   r2,@r3          ; 0x2001 = ff
        mov.w   w7ffe,r2
        add     #1,r3
        mov.w   r2,@r3          ; 0x2002 = 7ffe
        mov.l   deadbeef,r2
        add     #2,r3
        mov.l   r2,@r3          ; 0x2004 = deadbeef
        mov.b   @r1,r4
        mov.w   @r1,r5
        mov.l   @r1,r6
        mov     r1,r8
        add     #2,r8
        mov.b   @r8,r7
        sleep
        .align  4
p2000:  .long   0x2000
deadbeef: .long 0xDEADBEEF
w7ffe:  .word   0x7FFE
