; TEST mov Rm,@-Rn and @Rm+,Rn, including Rn == Rm
; EXPECT r1=0x2009 r3=0x2010 r4=0x44 r5=0x3344 r6=0x11223344
; EXPECT mem32[0x200C]=0x11223344 mem16[0x200A]=0x3344 mem8[0x2009]=0x44
; EXPECT r7=0x11223344 mem32[0x202C]=0x2030 mem32[0x2028]=0x11223344
start:
        mov.l   p2010,r1
        mov.l   val,r2
        mov.l   r2,@-r1
        mov.w   r2,@-r1
        mov.b   r2,@-r1
        mov     r1,r3
        mov.b   @r3+,r4
        mov.w   @r3+,r5
        mov.l   @r3+,r6
        mov.l   p2030,r7
        mov.l   r7,@-r7         ; stores the old r7
        mov.l   r2,@-r7
        mov.l   @r7+,r7         ; the loaded value wins, no increment
        sleep
        .align  4
p2010:  .long   0x2010
p2030:  .long   0x2030
val:    .long   0x11223344
