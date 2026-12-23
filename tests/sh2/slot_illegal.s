; TEST a branch in a delay slot raises vector 6 and saves the branch's address
; ENTRY slot_handler
; RECOMP fallback=2 (the handler returns into the middle of a block)
; EXPECT r2=1 r3=br r4=0 r15=0xF0000
start:
        mov.l   p_vbr,r1
        ldc     r1,vbr
        mov     #0,r2
        mov     #0,r4
br:     bra     target
        bra     target
        add     #1,r2
        sleep
target: mov     #1,r4
        sleep
slot_handler:
        mov.l   @r15,r3
        mov     r3,r0
        add     #4,r0
        mov.l   r0,@r15
        rte
        nop
        .align  4
p_vbr:  .long   vectors
vectors:
        .long   0, 0, 0, 0, 0, 0, slot_handler
