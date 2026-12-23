; TEST black-screen report: the program never turns the display on and waits forever for a RAM word nobody writes
; DISC
; REPORT the program never turned the display on
; REPORT spends most of its time at 0x0600400
        .base   0x06004000
start:  mov.l   p_flag,r1
wait:   mov.l   @r1,r0
        cmp/eq  #1,r0
        bf      wait
        nop
        bra     start
        nop
        .align  4
p_flag: .long 0x06030000
