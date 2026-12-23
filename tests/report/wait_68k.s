; TEST black-screen report names what a waiting loop waits for (plans/17): the master waits for the 68000 to answer in sound RAM, but the sound CPU was never started
; DISC
; REPORT waiting for the 68000 to write sound RAM at 0x25A01000 (the sound CPU is off)
        .base   0x06004000
start:  mov.l   p_mail,r5
        mov     #0,r0
        mov.w   r0,@r5
w:      mov.w   @r5,r0
        cmp/eq  #1,r0
        bf      w
here:   bra     here
        nop
        .align  4
p_mail: .long   0x25A01000
