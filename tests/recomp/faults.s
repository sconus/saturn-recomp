; TEST misaligned accesses in recompiled code, also in delay slots, go to the interpreter and raise vector 9
; ENTRY ae_handler
; EXPECT r6=4 r4=1 r5=7 pr=a3 r15=0xF0000
start:
        mova    vectors,r0
        ldc     r0,vbr
        mov     #1,r4
        mov     #7,r5
        mov     #0,r6
        mov.l   p_sub,r9
        clrt
        bt      a1              ; never taken: makes each return point a block start
        mov.l   @r4+,r5         ; fault 1
a1:     bt      a2
        bra     far
        mov.w   r5,@r4          ; fault 2, in a delay slot
a2:     bt      a3
        jsr     @r9
        mov.l   @r4,r5          ; fault 3, in a delay slot (PR already set)
a3:     bt      a4
        mov.l   r5,@-r4         ; fault 4
a4:     sleep
far:    mov     #99,r5
        sleep
sub:    mov     #98,r5
        rts
        nop
ae_handler:
        add     #1,r6
        rte
        nop
        .align  4
p_sub:  .long   sub
vectors:
        .long   0, 0, 0, 0, 0, 0, 0, 0, 0, ae_handler
