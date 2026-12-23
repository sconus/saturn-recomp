; TEST an undefined opcode raises vector 4 and saves its own address
; ENTRY ill_handler
; RECOMP fallback=2 (the handler returns into the middle of a block)
; EXPECT r2=11 r3=bad r15=0xF0000
start:
        mov.l   p_vbr,r1
        ldc     r1,vbr
        mov     #0,r2
bad:    .word   0xFFFF
        add     #1,r2
        sleep
ill_handler:
        mov.l   @r15,r3
        mov     r3,r0
        add     #2,r0
        mov.l   r0,@r15
        rte
        add     #10,r2
        .align  4
p_vbr:  .long   vectors
vectors:
        .long   0, 0, 0, 0, ill_handler
