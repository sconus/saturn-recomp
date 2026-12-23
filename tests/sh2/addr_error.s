; TEST misaligned accesses raise vector 9, change nothing, and save the next instruction's address
; ENTRY ae_handler
; RECOMP fallback=3
; EXPECT r3=after3 r4=1 r5=7 r6=3 r15=0xF0000
start:
        mov.l   p_vbr,r1
        ldc     r1,vbr
        mov     #1,r4
        mov     #7,r5
        mov     #0,r6
        mov.l   @r4+,r5
        mov.w   r5,@r4
        mov.l   r5,@-r4
after3: sleep
ae_handler:
        add     #1,r6
        mov.l   @r15,r3
        rte
        nop
        .align  4
p_vbr:  .long   vectors
vectors:
        .long   0, 0, 0, 0, 0, 0, 0, 0, 0, ae_handler
