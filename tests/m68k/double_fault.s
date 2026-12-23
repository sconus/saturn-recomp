; TEST an address error whose handler address is odd halts the CPU
; VECTOR 3 odd
; EXPECT halted=1 exceptions=1
        .base   $1000
        .equ    odd,$2001
start:  move.w  $2001,d0
        nop
