; TEST a jump to a computed address the recompiler cannot see: runs in the interpreter and is logged
; RECOMP fallback=2 (hidden and the sleep after it)
; EXPECT r0=3 r2=hidden
start:
        mov.l   half,r1
        shll    r1              ; r1 = hidden, unknown to the constant tracker
        mov     r1,r2
        jmp     @r1
        mov     #1,r0
        sleep
hidden: add     #2,r0
        sleep
        .align  4
half:   .long   hidden/2
