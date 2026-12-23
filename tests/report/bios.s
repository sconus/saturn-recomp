; TEST black-screen report: the program calls a BIOS function we do not provide (through 0x0600026C), then waits
; DISC
; REPORT the program called a BIOS function we do not provide (1 times, the last from 0x0600400A, through 0x0600026C: CD player)
        .base   0x06004000
start:  nop                     ; the load below at an address that is not a multiple of 4
        mov.l   p_call,r0
        mov.l   @r0,r0
        jsr     @r0
        nop
        nop
here:   bra     here
        nop
        .align  4
p_call: .long 0x0600026C
