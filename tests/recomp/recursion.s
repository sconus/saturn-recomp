; TEST recursive fibonacci and factorial: bsr, jsr through a literal pool, PR saved on the stack
; EXPECT r9=144 r10=3628800 r15=0xF0000
start:
        mov     #12,r4
        mov.l   p_fib,r1
        jsr     @r1
        nop
        mov     r0,r9
        mov     #10,r4
        bsr     fact
        nop
        mov     r0,r10
        sleep
fib:    mov     #2,r0
        cmp/ge  r0,r4
        bt      fib_rec
        rts
        mov     r4,r0
fib_rec:
        sts.l   pr,@-r15
        mov.l   r8,@-r15
        mov.l   r4,@-r15
        bsr     fib
        add     #-1,r4
        mov     r0,r8
        mov.l   @r15,r4
        bsr     fib
        add     #-2,r4
        add     r8,r0
        mov.l   @r15+,r4
        mov.l   @r15+,r8
        lds.l   @r15+,pr
        rts
        nop
fact:   tst     r4,r4
        bf      fact_rec
        rts
        mov     #1,r0
fact_rec:
        sts.l   pr,@-r15
        mov.l   r4,@-r15
        bsr     fact
        add     #-1,r4
        mov.l   @r15+,r4
        mul.l   r4,r0
        lds.l   @r15+,pr
        rts
        sts     macl,r0
        .align  4
p_fib:  .long   fib
