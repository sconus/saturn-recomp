; TEST black-screen report names what a waiting loop waits for (plans/17): the master polls the CD block's HIRQ for MPST, which never comes (no MPEG card)
; DISC
; REPORT waiting for the CD block's HIRQ flag MPST (HIRQ at 0x25890008)
; REPORT Short note: WAITS ON CD MPST
; REPORT   it waits for the CD block's HIRQ flag MPST (HIRQ at 0x25890008)
        .base   0x06004000
start:  mov.l   p_hirq,r5
        mov.w   c_mpst,r6
w:      mov.w   @r5,r0
        tst     r6,r0
        bt      w
here:   bra     here
        nop
c_mpst: .word   0x2000
        .align  4
p_hirq: .long   0x25890008
