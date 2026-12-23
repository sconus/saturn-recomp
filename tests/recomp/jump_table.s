; TEST a switch through a table of 32-bit addresses (mova, mov.l @(r0,rN), jmp)
; EXPECT r9=0xFFFFFF88 r8=6
start:
        mov     #0,r9
        mov     #0,r8
loop:   mov     r8,r1
        shll2   r1
        mova    table,r0
        mov.l   @(r0,r1),r2
        jmp     @r2
        nop
        .align  4
table:  .long   case0, case1, case2, case3, case4, case5
case0:  bra     next
        add     #1,r9
case1:  bra     next
        add     #10,r9
case2:  shll    r9
        bra     next
        nop
case3:  bra     next
        add     #-3,r9
case4:  mov     #100,r0
        bra     next
        add     r0,r9
case5:  bra     next
        not     r9,r9
next:   add     #1,r8
        mov     #6,r0
        cmp/hs  r0,r8
        bf      loop
        sleep
