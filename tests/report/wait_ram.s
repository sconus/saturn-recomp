; TEST black-screen report names what a waiting loop waits for (plans/17): the master waits for a word in work RAM that nothing writes (the slave is off)
; DISC
; REPORT waiting for the word at 0x26070000 in work RAM to change (another CPU, an interrupt handler or a DMA must write it; the slave CPU is off)
; REPORT Short note: WAITS ON RAM 26070000
        .base   0x06004000
start:  mov.l   p_box,r5
        mov     #0,r0
        mov.l   r0,@r5
w:      mov.l   @r5,r1
        tst     r1,r1
        bt      w
here:   bra     here
        nop
        .align  4
p_box:  .long   0x26070000
