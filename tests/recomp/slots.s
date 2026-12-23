; TEST delay-slot corner cases: PR is set before a bsr slot, rts/jsr/braf read their target before the slot, rte masks SR
; ENTRY rte_ret
; EXPECT r1=ret1 r4=fake r6=0x3F3 r7=0 r8=1 r15=0xF0000
start:
        bsr     s1
        sts     pr,r1
ret1:   mov.l   p_s2,r3
        jsr     @r3
        mov     #0,r3
        sts     pr,r4
        mov     #bt1-bb,r7
        braf    r7
        mov     #0,r7
bb:     mov     #2,r8
        sleep
bt1:    mov     #1,r8
        mov.l   p_rte_ret,r0
        mov     #-1,r5
        mov.l   r5,@-r15
        mov.l   r0,@-r15
        rte
        nop
rte_ret:
        stc     sr,r6
        sleep
s1:     rts
        nop
s2:     mov.l   p_fake,r0
        mov.l   r0,@-r15
        rts
        lds.l   @r15+,pr
        .align  4
p_s2:   .long   s2
p_rte_ret: .long rte_ret
p_fake: .long   fake
fake:   .long   0
