; TEST a switch through a table of 16-bit offsets (mova, mov.w @(r0,rN), braf)
; EXPECT r9=57 r8=8
start:
        mov     #0,r9
        mov     #0,r8
loop:   mov     r8,r0
        and     #3,r0
        add     r0,r0
        mov     r0,r1
        mova    wtab,r0
        mov.w   @(r0,r1),r1
        braf    r1
        nop
bbase:
        .align  4
wtab:   .word   c0-bbase, c1-bbase, c2-bbase, c3-bbase
c0:     bra     next
        add     #5,r9
c1:     bra     next
        shll2   r9
c2:     bra     next
        add     #-1,r9
c3:     bra     next
        neg     r9,r9
next:   add     #1,r8
        mov     #8,r0
        cmp/hs  r0,r8
        bf      loop
        sleep
